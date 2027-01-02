#include "renderer/shader_manager.hpp"

#include <mod/iaml.h>
#include <mod/logger.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

#include "core/shader_patcher.hpp"
#include "generated/embedded_shaders.hpp"

namespace igfx {

namespace {

constexpr const char* kGTASALibName = "libGTASA.so";
constexpr const char* kBuildSourceSym = "_ZN8RQShader11BuildSourceEjPPKcS2_";
constexpr std::size_t kLogChunkBytes = 900u;

std::mutex g_active_mgr_mutex;
ShaderManager* g_active_mgr = nullptr;
bool g_build_source_hooked = false;

// Verified v2.10 export: static void RQShader::BuildSource(uint32_t, const char**, const char**).
DECL_HOOKv(RQShader_BuildSource, uint32_t flags, const char** vs_src, const char** fs_src);

void LogErrorChunked(const char* header, const std::string& text) {
    if (!logger) {
        return;
    }
    if (text.empty()) {
        logger->Error("%s (empty info log)", header);
        return;
    }
    logger->Error("%s", header);
    std::size_t offset = 0;
    while (offset < text.size()) {
        const std::size_t len = std::min(kLogChunkBytes, text.size() - offset);
        const std::string chunk = text.substr(offset, len);
        logger->Error("%s", chunk.c_str());
        offset += len;
    }
}

bool HasNonWhitespace(const std::string& s) {
    for (unsigned char c : s) {
        if (!std::isspace(c)) {
            return true;
        }
    }
    return false;
}

std::string StripTrailingSeparators(std::string path) {
    while (!path.empty() && (path.back() == '/' || path.back() == '\\')) {
        path.pop_back();
    }
    return path;
}

std::string JoinPath(const std::string& dir, const char* rel_path) {
    std::string rel = rel_path ? rel_path : "";
    while (!rel.empty() && (rel.front() == '/' || rel.front() == '\\')) {
        rel.erase(rel.begin());
    }
    if (dir.empty()) {
        return rel;
    }
    return dir + "/" + rel;
}

bool HasParentTraversal(const char* rel_path) {
    if (!rel_path) {
        return false;
    }
    std::string_view sv(rel_path);
    std::size_t pos = 0;
    while (pos < sv.size()) {
        const std::size_t sep = sv.find_first_of("/\\", pos);
        const std::string_view seg =
            (sep == std::string_view::npos) ? sv.substr(pos) : sv.substr(pos, sep - pos);
        if (seg == "..") {
            return true;
        }
        if (sep == std::string_view::npos) {
            break;
        }
        pos = sep + 1;
    }
    return false;
}

void* ResolveGameSymbol(IAML* aml_iface, const char* sym_name) {
    if (!aml_iface || !sym_name) {
        return nullptr;
    }
    void* game_handle = aml_iface->GetLibHandle(kGTASALibName);
    if (game_handle) {
        void* sym = aml_iface->GetSym(game_handle, sym_name);
        if (sym) {
            return sym;
        }
    }
    const uintptr_t game_base = aml_iface->GetLib(kGTASALibName);
    if (game_base == 0) {
        return nullptr;
    }
    const uintptr_t sym_addr = aml_iface->GetSym(game_base, sym_name);
    if (sym_addr == 0) {
        return nullptr;
    }
    return reinterpret_cast<void*>(sym_addr);
}

std::string ReadShaderInfoLog(GLuint shader) {
    GLint log_len = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_len);
    if (log_len <= 1) {
        return {};
    }
    std::vector<char> buf(static_cast<std::size_t>(log_len), '\0');
    GLsizei written = 0;
    glGetShaderInfoLog(shader, log_len, &written, buf.data());
    return std::string(buf.data(), written > 0 ? static_cast<std::size_t>(written) : 0u);
}

std::string ReadProgramInfoLog(GLuint program) {
    GLint log_len = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &log_len);
    if (log_len <= 1) {
        return {};
    }
    std::vector<char> buf(static_cast<std::size_t>(log_len), '\0');
    GLsizei written = 0;
    glGetProgramInfoLog(program, log_len, &written, buf.data());
    return std::string(buf.data(), written > 0 ? static_cast<std::size_t>(written) : 0u);
}

GLuint CompileStage(GLenum stage, const std::string& source, const char* path_label) {
    GLuint shader = glCreateShader(stage);
    if (shader == 0) {
        if (logger) {
            logger->Error("ShaderManager: glCreateShader(0x%x) failed for '%s'",
                          static_cast<unsigned int>(stage),
                          path_label ? path_label : "(null)");
        }
        return 0;
    }

    const char* src_ptr = source.c_str();
    const GLint src_len = static_cast<GLint>(source.size());
    glShaderSource(shader, 1, &src_ptr, &src_len);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        const std::string info = ReadShaderInfoLog(shader);
        const std::string header =
            std::string("ShaderManager: GLSL compile failed for '") +
            (path_label ? path_label : "(null)") + "':";
        LogErrorChunked(header.c_str(), info);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

uint64_t Fnv1a64Update(uint64_t hash, const void* data, std::size_t len) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= static_cast<uint64_t>(bytes[i]);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string MakePatchCacheKey(uint32_t rq_flags,
                              const std::string& vs_hook,
                              const std::string& fs_hook,
                              const std::string& water_fs_hook,
                              const std::string& foliage_vs_hook,
                              const std::string& vehicle_fs_hook,
                              const char* vs_src,
                              const char* fs_src) {
    const std::string vs(vs_src ? vs_src : "");
    const std::string fs(fs_src ? fs_src : "");

    // Combine hash with lengths to minimize collision risk while staying compact.
    uint64_t h = 14695981039346656037ull;
    h = Fnv1a64Update(h, &rq_flags, sizeof(rq_flags));
    h = Fnv1a64Update(h, vs_hook.data(), vs_hook.size());
    h = Fnv1a64Update(h, "\x01", 1);
    h = Fnv1a64Update(h, fs_hook.data(), fs_hook.size());
    h = Fnv1a64Update(h, "\x02", 1);
    h = Fnv1a64Update(h, water_fs_hook.data(), water_fs_hook.size());
    h = Fnv1a64Update(h, "\x03", 1);
    h = Fnv1a64Update(h, foliage_vs_hook.data(), foliage_vs_hook.size());
    h = Fnv1a64Update(h, "\x04", 1);
    h = Fnv1a64Update(h, vehicle_fs_hook.data(), vehicle_fs_hook.size());
    h = Fnv1a64Update(h, "\x05", 1);
    h = Fnv1a64Update(h, vs.data(), vs.size());
    h = Fnv1a64Update(h, "\x06", 1);
    h = Fnv1a64Update(h, fs.data(), fs.size());

    std::string key;
    key.reserve(28u + vs.size() + fs.size() + vs_hook.size() + fs_hook.size() +
                water_fs_hook.size() + foliage_vs_hook.size() + vehicle_fs_hook.size());
    key.append(reinterpret_cast<const char*>(&rq_flags), sizeof(rq_flags));
    key.append(reinterpret_cast<const char*>(&h), sizeof(h));
    key.append(vs_hook);
    key.push_back('\0');
    key.append(fs_hook);
    key.push_back('\0');
    key.append(water_fs_hook);
    key.push_back('\0');
    key.append(foliage_vs_hook);
    key.push_back('\0');
    key.append(vehicle_fs_hook);
    key.push_back('\0');
    key.append(vs);
    key.push_back('\0');
    key.append(fs);
    return key;
}

void HookOf_RQShader_BuildSource(uint32_t flags, const char** fs_src, const char** vs_src) {
    if (!orig_RQShader_BuildSource) {
        return;
    }
    orig_RQShader_BuildSource(flags, fs_src, vs_src);

    if (!fs_src || !vs_src || !*fs_src || !*vs_src) {
        return;
    }

    uint32_t effective_flags = flags;
    if (IsInGrassDraw()) {
        effective_flags |= kIgfxFlagFoliage;
    }

    // Verified from GTASA 2.10 RQ_Command_rqBuildShader crash dump:
    // RQShader::BuildSource(flags, pixelOut, vertexOut) outputs FS first, VS second.
    // Guard stage roles before patching so a fragment hook can never enter a VS.
    const bool first_is_fs = (std::strstr(*fs_src, "gl_FragColor") != nullptr);
    const bool second_is_vs = (std::strstr(*vs_src, "gl_Position") != nullptr);
    if (first_is_fs && second_is_vs) {
        ShaderManager::PatchCallbackBridge(effective_flags, vs_src, fs_src);
        return;
    }
    const bool first_is_vs = (std::strstr(*fs_src, "gl_Position") != nullptr);
    const bool second_is_fs = (std::strstr(*vs_src, "gl_FragColor") != nullptr);
    if (first_is_vs && second_is_fs) {
        ShaderManager::PatchCallbackBridge(effective_flags, fs_src, vs_src);
        return;
    }
}

}  // namespace

void ShaderManager::PatchCallbackBridge(uint32_t rq_flags,
                                        const char** vs_src,
                                        const char** fs_src) {
    std::lock_guard<std::mutex> lock(g_active_mgr_mutex);
    if (g_active_mgr && g_active_mgr->active_) {
        g_active_mgr->OnBuildSource(rq_flags, vs_src, fs_src);
    }
}

ShaderManager::~ShaderManager() {
    Shutdown();
}

bool ShaderManager::Init(IAML* aml_iface, const std::string& external_shaders_dir) {
    external_shaders_dir_ = StripTrailingSeparators(external_shaders_dir);
    active_ = true;

    {
        std::lock_guard<std::mutex> lock(g_active_mgr_mutex);
        g_active_mgr = this;
    }

    if (logger) {
        logger->Info("ShaderManager: external shaders dir = '%s'",
                     external_shaders_dir_.empty() ? "(embedded only)"
                                                   : external_shaders_dir_.c_str());
    }

    if (!aml_iface) {
        if (logger) {
            logger->Error("ShaderManager: Init called with null IAML interface");
        }
        return false;
    }

    if (!g_build_source_hooked) {
        void* sym = ResolveGameSymbol(aml_iface, kBuildSourceSym);
        if (!sym) {
            if (logger) {
                logger->Error("ShaderManager: MISS hook symbol %s", kBuildSourceSym);
            }
            return false;
        }
        orig_RQShader_BuildSource = nullptr;
        aml_iface->Hook(sym,
                        reinterpret_cast<void*>(&HookOf_RQShader_BuildSource),
                        reinterpret_cast<void**>(&orig_RQShader_BuildSource));
        if (!orig_RQShader_BuildSource) {
            if (logger) {
                logger->Error("ShaderManager: Hook(%s @ %p) left orig pointer null",
                              kBuildSourceSym, sym);
            }
            return false;
        }
        g_build_source_hooked = true;
        if (logger) {
            logger->Info("ShaderManager: HIT hook symbol %s @ %p (orig=%p)",
                         kBuildSourceSym,
                         sym,
                         reinterpret_cast<void*>(orig_RQShader_BuildSource));
        }
    }

    return true;
}

std::string ShaderManager::LoadShaderText(const char* rel_path) {
    if (!rel_path || rel_path[0] == '\0') {
        if (logger) {
            logger->Warn("ShaderManager: LoadShaderText called with empty rel_path");
        }
        return {};
    }

    if (HasParentTraversal(rel_path)) {
        if (logger) {
            logger->Warn("ShaderManager: rejected unsafe shader path '%s'", rel_path);
        }
        return {};
    }

    if (!external_shaders_dir_.empty()) {
        const std::string full_path = JoinPath(external_shaders_dir_, rel_path);
        std::ifstream file(full_path.c_str(), std::ios::in | std::ios::binary);
        if (file.is_open()) {
            std::string contents((std::istreambuf_iterator<char>(file)),
                                 std::istreambuf_iterator<char>());
            if (!file.bad() && !contents.empty() && HasNonWhitespace(contents)) {
                return contents;
            }
            if (logger) {
                logger->Warn(
                    "ShaderManager: external shader '%s' is empty; falling back to embedded '%s'",
                    full_path.c_str(), rel_path);
            }
        } else if (logger) {
            logger->Warn(
                "ShaderManager: external shader '%s' missing; falling back to embedded '%s'",
                full_path.c_str(), rel_path);
        }
    } else if (logger) {
        logger->Warn("ShaderManager: no external shader dir configured; using embedded '%s'",
                     rel_path);
    }

    const char* embedded_src = embedded::Find(rel_path);
    if (embedded_src && embedded_src[0] != '\0') {
        return std::string(embedded_src);
    }

    if (logger) {
        logger->Error("ShaderManager: embedded shader '%s' not found", rel_path);
    }
    return {};
}

GLuint ShaderManager::GetOrBuildProgram(const char* cache_key,
                                        const char* vert_path,
                                        const char* frag_path) {
    if (!cache_key || cache_key[0] == '\0' || !vert_path || !frag_path) {
        if (logger) {
            logger->Error("ShaderManager: GetOrBuildProgram called with null/empty argument");
        }
        return 0;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        if (logger) {
            logger->Error("ShaderManager: GetOrBuildProgram('%s') called with no active EGL context",
                          cache_key);
        }
        return 0;
    }

    if (owner_ctx_ != EGL_NO_CONTEXT && owner_ctx_ != cur_ctx) {
        if (logger) {
            logger->Warn("ShaderManager: EGL context changed; dropping stale program cache");
        }
        ClearProgramsNoDelete();
    }
    owner_ctx_ = cur_ctx;

    const std::string key(cache_key);
    const auto it = programs_.find(key);
    if (it != programs_.end()) {
        return it->second;
    }

    const std::string vert_src = LoadShaderText(vert_path);
    const std::string frag_src = LoadShaderText(frag_path);
    if (vert_src.empty() || frag_src.empty()) {
        if (logger) {
            logger->Error(
                "ShaderManager: missing shader source for program '%s' (vert='%s', frag='%s')",
                cache_key, vert_path, frag_path);
        }
        programs_[key] = 0;
        return 0;
    }

    const GLuint vs = CompileStage(GL_VERTEX_SHADER, vert_src, vert_path);
    if (vs == 0) {
        programs_[key] = 0;
        return 0;
    }

    const GLuint fs = CompileStage(GL_FRAGMENT_SHADER, frag_src, frag_path);
    if (fs == 0) {
        glDeleteShader(vs);
        programs_[key] = 0;
        return 0;
    }

    const GLuint prog = glCreateProgram();
    if (prog == 0) {
        if (logger) {
            logger->Error("ShaderManager: glCreateProgram failed for '%s'", cache_key);
        }
        glDeleteShader(vs);
        glDeleteShader(fs);
        programs_[key] = 0;
        return 0;
    }

    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);

    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        const std::string info = ReadProgramInfoLog(prog);
        const std::string header =
            std::string("ShaderManager: GLSL link failed for '") + cache_key +
            "' (" + vert_path + " + " + frag_path + "):";
        LogErrorChunked(header.c_str(), info);
        glDetachShader(prog, vs);
        glDetachShader(prog, fs);
        glDeleteShader(vs);
        glDeleteShader(fs);
        glDeleteProgram(prog);
        programs_[key] = 0;
        return 0;
    }

    glDetachShader(prog, vs);
    glDetachShader(prog, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    programs_[key] = prog;
    if (logger) {
        logger->Info("ShaderManager: built program '%s' (id=%u, vs='%s', fs='%s')",
                     cache_key, static_cast<unsigned int>(prog), vert_path, frag_path);
    }
    return prog;
}

void ShaderManager::ClearProgramsNoDelete() {
    programs_.clear();
    uniform_locs_.clear();
    owner_ctx_ = EGL_NO_CONTEXT;
}

void ShaderManager::ReloadCustomShaders() {
    const std::size_t count = programs_.size();
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && cur_ctx == owner_ctx_) {
        for (const auto& kv : programs_) {
            if (kv.second != 0) {
                glDeleteProgram(kv.second);
            }
        }
    }
    ClearProgramsNoDelete();
    if (logger) {
        logger->Info("ShaderManager: cleared %zu cached custom programs for hot-reload", count);
    }
}

const ShaderManager::SharedUniformLocs& ShaderManager::GetUniformLocs(GLuint program) {
    const auto it = uniform_locs_.find(program);
    if (it != uniform_locs_.end()) {
        return it->second;
    }

    SharedUniformLocs locs;
    locs.sun_dir = glGetUniformLocation(program, "u_igfxSunDir");
    locs.sun_color = glGetUniformLocation(program, "u_igfxSunColor");
    locs.ambient_color = glGetUniformLocation(program, "u_igfxAmbientColor");
    locs.fog_color = glGetUniformLocation(program, "u_igfxFogColor");
    locs.time = glGetUniformLocation(program, "u_igfxTime");
    locs.wind = glGetUniformLocation(program, "u_igfxWind");
    locs.exposure = glGetUniformLocation(program, "u_igfxExposure");
    locs.shadow_strength = glGetUniformLocation(program, "u_igfxShadowStrength");
    locs.enabled = glGetUniformLocation(program, "u_igfxEnabled");
    locs.cam_pos = glGetUniformLocation(program, "u_igfxCamPos");
    locs.sky_top = glGetUniformLocation(program, "u_igfxSkyTop");
    locs.sky_bottom = glGetUniformLocation(program, "u_igfxSkyBottom");
    locs.far_clip = glGetUniformLocation(program, "u_igfxFarClip");
    locs.water_alpha = glGetUniformLocation(program, "u_igfxWaterAlpha");
    locs.underwaterness = glGetUniformLocation(program, "u_igfxUnderwaterness");
    locs.sun_glare = glGetUniformLocation(program, "u_igfxSunGlare");
    locs.foggyness_sf = glGetUniformLocation(program, "u_igfxFoggynessSF");
    locs.heat_haze = glGetUniformLocation(program, "u_igfxHeatHaze");
    locs.resolution = glGetUniformLocation(program, "u_igfxResolution");
    locs.water_refraction = glGetUniformLocation(program, "u_igfxWaterRefraction");
    locs.has_depth_copy = glGetUniformLocation(program, "u_igfxHasDepthCopy");
    locs.scene_color_copy = glGetUniformLocation(program, "u_igfxSceneColorCopy");
    locs.scene_depth_copy = glGetUniformLocation(program, "u_igfxSceneDepthCopy");
    locs.wind_strength = glGetUniformLocation(program, "u_igfxWindStrength");
    locs.proximity_bend = glGetUniformLocation(program, "u_igfxProximityBend");

    return uniform_locs_.emplace(program, locs).first->second;
}

bool ShaderManager::SetSharedUniformsIfBound(GLuint program,
                                             const FrameState& fs,
                                             const GraphicsConfig& cfg) {
    if (program == 0) {
        return false;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return false;
    }
    if (owner_ctx_ != EGL_NO_CONTEXT && owner_ctx_ != cur_ctx) {
        ClearProgramsNoDelete();
    }
    owner_ctx_ = cur_ctx;

    const SharedUniformLocs& u = GetUniformLocs(program);
    if (u.enabled < 0) {
        return false;
    }

    glUniform1f(u.enabled, 1.0f);
    if (u.sun_dir >= 0) {
        glUniform3f(u.sun_dir, fs.sun_dir.x, fs.sun_dir.y, fs.sun_dir.z);
    }
    if (u.sun_color >= 0) {
        glUniform3f(u.sun_color, fs.sun_color.x, fs.sun_color.y, fs.sun_color.z);
    }
    if (u.ambient_color >= 0) {
        glUniform3f(u.ambient_color, fs.ambient_color.x, fs.ambient_color.y, fs.ambient_color.z);
    }
    if (u.fog_color >= 0) {
        glUniform3f(u.fog_color, fs.fog_color.x, fs.fog_color.y, fs.fog_color.z);
    }
    if (u.time >= 0) {
        glUniform1f(u.time, fs.clock_seconds);
    }
    if (u.wind >= 0) {
        glUniform1f(u.wind, fs.wind);
    }
    if (u.exposure >= 0) {
        glUniform1f(u.exposure, cfg.exposure);
    }
    if (u.shadow_strength >= 0) {
        const float sh_val = cfg.shadows_enabled
                                 ? std::clamp(fs.shadow_strength * cfg.shadow_strength, 0.0f, 1.0f)
                                 : 0.0f;
        glUniform1f(u.shadow_strength, sh_val);
    }
    if (u.cam_pos >= 0) {
        glUniform3f(u.cam_pos, fs.cam_pos.x, fs.cam_pos.y, fs.cam_pos.z);
    }
    if (u.sky_top >= 0) {
        glUniform3f(u.sky_top, fs.sky_top.x, fs.sky_top.y, fs.sky_top.z);
    }
    if (u.sky_bottom >= 0) {
        glUniform3f(u.sky_bottom, fs.sky_bottom.x, fs.sky_bottom.y, fs.sky_bottom.z);
    }
    if (u.far_clip >= 0) {
        glUniform1f(u.far_clip, fs.far_clip);
    }
    if (u.water_alpha >= 0) {
        glUniform1f(u.water_alpha, fs.water_alpha);
    }
    if (u.underwaterness >= 0) {
        glUniform1f(u.underwaterness, fs.underwaterness);
    }
    if (u.sun_glare >= 0) {
        glUniform1f(u.sun_glare, fs.sun_glare);
    }
    if (u.foggyness_sf >= 0) {
        glUniform1f(u.foggyness_sf, fs.foggyness_sf);
    }
    if (u.heat_haze >= 0) {
        glUniform1f(u.heat_haze, fs.heat_haze);
    }
    if (u.resolution >= 0) {
        glUniform2f(u.resolution,
                    static_cast<float>(fs.screen_w),
                    static_cast<float>(fs.screen_h));
    }
    if (u.water_refraction >= 0) {
        glUniform1f(u.water_refraction, (cfg.water_enabled && cfg.water_refraction) ? 1.0f : 0.0f);
    }
    if (u.wind_strength >= 0) {
        glUniform1f(u.wind_strength, cfg.foliage_wind_enabled ? cfg.foliage_wind_strength : 0.0f);
    }
    if (u.proximity_bend >= 0) {
        glUniform1f(u.proximity_bend,
                    (cfg.foliage_wind_enabled && cfg.foliage_proximity_bend) ? 1.0f : 0.0f);
    }
    return true;
}

void ShaderManager::SetSharedUniforms(GLuint program,
                                      const FrameState& fs,
                                      const GraphicsConfig& cfg) {
    if (program == 0) {
        return;
    }

    GLint prev_program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_program);
    const bool switched = (static_cast<GLuint>(prev_program) != program);
    if (switched) {
        glUseProgram(program);
    }

    const SharedUniformLocs& u = GetUniformLocs(program);
    if (u.sun_dir >= 0) {
        glUniform3f(u.sun_dir, fs.sun_dir.x, fs.sun_dir.y, fs.sun_dir.z);
    }
    if (u.sun_color >= 0) {
        glUniform3f(u.sun_color, fs.sun_color.x, fs.sun_color.y, fs.sun_color.z);
    }
    if (u.ambient_color >= 0) {
        glUniform3f(u.ambient_color, fs.ambient_color.x, fs.ambient_color.y, fs.ambient_color.z);
    }
    if (u.fog_color >= 0) {
        glUniform3f(u.fog_color, fs.fog_color.x, fs.fog_color.y, fs.fog_color.z);
    }
    if (u.time >= 0) {
        glUniform1f(u.time, fs.clock_seconds);
    }
    if (u.wind >= 0) {
        glUniform1f(u.wind, fs.wind);
    }
    if (u.exposure >= 0) {
        glUniform1f(u.exposure, cfg.exposure);
    }
    if (u.shadow_strength >= 0) {
        const float sh_val = cfg.shadows_enabled
                                 ? std::clamp(fs.shadow_strength * cfg.shadow_strength, 0.0f, 1.0f)
                                 : 0.0f;
        glUniform1f(u.shadow_strength, sh_val);
    }
    if (u.enabled >= 0) {
        glUniform1f(u.enabled, 1.0f);
    }
    if (u.cam_pos >= 0) {
        glUniform3f(u.cam_pos, fs.cam_pos.x, fs.cam_pos.y, fs.cam_pos.z);
    }
    if (u.sky_top >= 0) {
        glUniform3f(u.sky_top, fs.sky_top.x, fs.sky_top.y, fs.sky_top.z);
    }
    if (u.sky_bottom >= 0) {
        glUniform3f(u.sky_bottom, fs.sky_bottom.x, fs.sky_bottom.y, fs.sky_bottom.z);
    }
    if (u.far_clip >= 0) {
        glUniform1f(u.far_clip, fs.far_clip);
    }
    if (u.water_alpha >= 0) {
        glUniform1f(u.water_alpha, fs.water_alpha);
    }
    if (u.underwaterness >= 0) {
        glUniform1f(u.underwaterness, fs.underwaterness);
    }
    if (u.sun_glare >= 0) {
        glUniform1f(u.sun_glare, fs.sun_glare);
    }
    if (u.foggyness_sf >= 0) {
        glUniform1f(u.foggyness_sf, fs.foggyness_sf);
    }
    if (u.heat_haze >= 0) {
        glUniform1f(u.heat_haze, fs.heat_haze);
    }
    if (u.resolution >= 0) {
        glUniform2f(u.resolution,
                    static_cast<float>(fs.screen_w),
                    static_cast<float>(fs.screen_h));
    }
    if (u.water_refraction >= 0) {
        glUniform1f(u.water_refraction, (cfg.water_enabled && cfg.water_refraction) ? 1.0f : 0.0f);
    }
    if (u.wind_strength >= 0) {
        glUniform1f(u.wind_strength, cfg.foliage_wind_enabled ? cfg.foliage_wind_strength : 0.0f);
    }
    if (u.proximity_bend >= 0) {
        glUniform1f(u.proximity_bend,
                    (cfg.foliage_wind_enabled && cfg.foliage_proximity_bend) ? 1.0f : 0.0f);
    }

    if (switched) {
        glUseProgram(static_cast<GLuint>(prev_program));
    }
}

void ShaderManager::SetExtraHooks(const char* vs_hook, const char* fs_hook) {
    std::lock_guard<std::mutex> lock(patch_mutex_);
    extra_vs_hook_ = vs_hook ? vs_hook : "";
    extra_fs_hook_ = fs_hook ? fs_hook : "";
}

void ShaderManager::SetWaterFoliageHooks(const char* water_fs_hook, const char* foliage_vs_hook) {
    std::lock_guard<std::mutex> lock(patch_mutex_);
    water_fs_hook_ = water_fs_hook ? water_fs_hook : "";
    foliage_vs_hook_ = foliage_vs_hook ? foliage_vs_hook : "";
}

void ShaderManager::SetVehicleHook(const char* vehicle_fs_hook) {
    std::lock_guard<std::mutex> lock(patch_mutex_);
    vehicle_fs_hook_ = vehicle_fs_hook ? vehicle_fs_hook : "";
}

void ShaderManager::OnBuildSource(uint32_t rq_flags, const char** vs_src, const char** fs_src) {
    std::lock_guard<std::mutex> lock(patch_mutex_);

    const std::string key = MakePatchCacheKey(rq_flags,
                                              extra_vs_hook_,
                                              extra_fs_hook_,
                                              water_fs_hook_,
                                              foliage_vs_hook_,
                                              vehicle_fs_hook_,
                                              *vs_src,
                                              *fs_src);
    const auto cached = patched_cache_.find(key);
    if (cached != patched_cache_.end()) {
        *vs_src = cached->second.vs.c_str();
        *fs_src = cached->second.fs.c_str();
        return;
    }

    PatchOptions opts;
    opts.extra_vs_hook = extra_vs_hook_.empty() ? nullptr : extra_vs_hook_.c_str();
    opts.extra_fs_hook = extra_fs_hook_.empty() ? nullptr : extra_fs_hook_.c_str();
    opts.water_fs_hook = water_fs_hook_.empty() ? nullptr : water_fs_hook_.c_str();
    opts.foliage_vs_hook = foliage_vs_hook_.empty() ? nullptr : foliage_vs_hook_.c_str();
    opts.vehicle_fs_hook = vehicle_fs_hook_.empty() ? nullptr : vehicle_fs_hook_.c_str();

    PatchResult res = PatchShaderSource(rq_flags, *vs_src, *fs_src, opts);
    if (!res.patched || res.vs.empty() || res.fs.empty()) {
        // Leave original RenderWare shader pointers untouched verbatim.
        return;
    }

    PatchedPair pair;
    pair.vs = std::move(res.vs);
    pair.fs = std::move(res.fs);

    const auto inserted = patched_cache_.emplace(key, std::move(pair));
    *vs_src = inserted.first->second.vs.c_str();
    *fs_src = inserted.first->second.fs.c_str();

    if (logger) {
        logger->Info("ShaderManager: patched %s shader (flags=0x%x, cache_size=%zu)",
                     ShaderKindName(res.kind),
                     static_cast<unsigned int>(rq_flags),
                     patched_cache_.size());
    }
}

void ShaderManager::Shutdown() {
    {
        std::lock_guard<std::mutex> lock(g_active_mgr_mutex);
        active_ = false;
        if (g_active_mgr == this) {
            g_active_mgr = nullptr;
        }
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && cur_ctx == owner_ctx_) {
        for (const auto& kv : programs_) {
            if (kv.second != 0) {
                glDeleteProgram(kv.second);
            }
        }
    }
    ClearProgramsNoDelete();

    std::lock_guard<std::mutex> lock(patch_mutex_);
    patched_cache_.clear();
}

}  // namespace igfx
