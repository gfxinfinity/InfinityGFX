#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <mod/amlmod.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>

#include "core/config.hpp"
#include "generated/embedded_shaders.hpp"
#include "hooks/game_bridge.hpp"
#include "hooks/gl_hooks.hpp"
#include "renderer/fbo_manager.hpp"
#include "renderer/post_process.hpp"
#include "renderer/shader_manager.hpp"
#include "renderer/shadow_pass.hpp"
#include "renderer/sky_clouds.hpp"
#include "renderer/water_foliage.hpp"
#include "ui/menu.hpp"

#ifdef __ANDROID__
#include <android/log.h>
#endif

MYMOD("com.infinitygfx.gtasa", "InfinityGFX", "1.0.0", "InfinityGFX Team")

namespace {

void LogInfo(const char* msg) {
    if (logger) {
        logger->Info("%s", msg);
    }
#ifdef __ANDROID__
    else {
        __android_log_print(ANDROID_LOG_INFO, "InfinityGFX", "%s", msg);
    }
#endif
}

std::string JoinPath(const char* dir, const char* rel) {
    if (!dir || dir[0] == '\0' || !rel || rel[0] == '\0') {
        return {};
    }
    std::string out(dir);
    if (out.back() != '/' && out.back() != '\\') {
        out.push_back('/');
    }
    out.append(rel);
    return out;
}

class PassthroughBlitter {
public:
    ~PassthroughBlitter() { Destroy(); }

    void ResetHandlesNoDelete() {
        program_ = 0;
        vbo_ = 0;
        vao_ = 0;
        tex_loc_ = -1;
        failed_ = false;
        is_es3_ = false;
        owner_ctx_ = EGL_NO_CONTEXT;
    }

    void Destroy() {
        const EGLContext cur_ctx = eglGetCurrentContext();
        if (cur_ctx == EGL_NO_CONTEXT || cur_ctx != owner_ctx_) {
            ResetHandlesNoDelete();
            return;
        }
        if (program_ != 0) {
            glDeleteProgram(program_);
        }
        if (vbo_ != 0) {
            glDeleteBuffers(1, &vbo_);
        }
        if (vao_ != 0 && is_es3_) {
            glDeleteVertexArrays(1, &vao_);
        }
        ResetHandlesNoDelete();
    }

    bool Draw(GLuint src_tex, int vp_x, int vp_y, int vp_w, int vp_h, bool is_es3) {
        if (src_tex == 0 || vp_w <= 0 || vp_h <= 0) {
            return false;
        }
        const EGLContext cur_ctx = eglGetCurrentContext();
        if (cur_ctx == EGL_NO_CONTEXT) {
            return false;
        }
        if (owner_ctx_ != EGL_NO_CONTEXT && owner_ctx_ != cur_ctx) {
            ResetHandlesNoDelete();
        }
        if (program_ == 0 && !failed_) {
            if (!Init(cur_ctx, is_es3)) {
                failed_ = true;
                return false;
            }
        }
        if (program_ == 0 || vbo_ == 0) {
            return false;
        }

        GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
        glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);

        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glViewport(vp_x, vp_y, vp_w, vp_h);

        glUseProgram(program_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, src_tex);
        if (tex_loc_ >= 0) {
            glUniform1i(tex_loc_, 0);
        }

        GLint prev_vbo = 0;
        if (is_es3 && vao_ != 0) {
            glBindVertexArray(vao_);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        } else {
            glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
            glBindBuffer(GL_ARRAY_BUFFER, vbo_);
            glEnableVertexAttribArray(0);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
            glVertexAttribPointer(
                1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                reinterpret_cast<const void*>(static_cast<std::uintptr_t>(2u * sizeof(float))));
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prev_vbo));
        }

        glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
        return true;
    }

private:
    static GLuint Compile(GLenum type, const char* src) {
        GLuint s = glCreateShader(type);
        if (s == 0) {
            return 0;
        }
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = GL_FALSE;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (ok != GL_TRUE) {
            char log_buf[512] = {};
            glGetShaderInfoLog(s, sizeof(log_buf), nullptr, log_buf);
            if (logger) {
                logger->Error("PassthroughBlitter: shader compile failed: %s", log_buf);
            }
            glDeleteShader(s);
            return 0;
        }
        return s;
    }

    bool Init(EGLContext cur_ctx, bool is_es3) {
        static constexpr const char* kVert300 =
            "#version 300 es\n"
            "in vec2 a_pos;\n"
            "in vec2 a_uv;\n"
            "out vec2 v_uv;\n"
            "void main() {\n"
            "    v_uv = a_uv;\n"
            "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
            "}\n";
        static constexpr const char* kFrag300 =
            "#version 300 es\n"
            "precision mediump float;\n"
            "uniform sampler2D u_tex;\n"
            "in vec2 v_uv;\n"
            "out vec4 fragColor;\n"
            "void main() {\n"
            "    fragColor = texture(u_tex, v_uv);\n"
            "}\n";
        static constexpr const char* kVert100 =
            "#version 100\n"
            "attribute vec2 a_pos;\n"
            "attribute vec2 a_uv;\n"
            "varying vec2 v_uv;\n"
            "void main() {\n"
            "    v_uv = a_uv;\n"
            "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
            "}\n";
        static constexpr const char* kFrag100 =
            "#version 100\n"
            "precision mediump float;\n"
            "uniform sampler2D u_tex;\n"
            "varying vec2 v_uv;\n"
            "void main() {\n"
            "    gl_FragColor = texture2D(u_tex, v_uv);\n"
            "}\n";

        const GLuint vs = Compile(GL_VERTEX_SHADER, is_es3 ? kVert300 : kVert100);
        if (vs == 0) {
            return false;
        }
        const GLuint fs = Compile(GL_FRAGMENT_SHADER, is_es3 ? kFrag300 : kFrag100);
        if (fs == 0) {
            glDeleteShader(vs);
            return false;
        }

        const GLuint prog = glCreateProgram();
        if (prog == 0) {
            glDeleteShader(vs);
            glDeleteShader(fs);
            return false;
        }

        glAttachShader(prog, vs);
        glAttachShader(prog, fs);
        glBindAttribLocation(prog, 0, "a_pos");
        glBindAttribLocation(prog, 1, "a_uv");
        glLinkProgram(prog);
        glDetachShader(prog, vs);
        glDetachShader(prog, fs);
        glDeleteShader(vs);
        glDeleteShader(fs);

        GLint linked = GL_FALSE;
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            char log_buf[512] = {};
            glGetProgramInfoLog(prog, sizeof(log_buf), nullptr, log_buf);
            if (logger) {
                logger->Error("PassthroughBlitter: program link failed: %s", log_buf);
            }
            glDeleteProgram(prog);
            return false;
        }

        static constexpr float kQuadVerts[16] = {
            -1.0f, -1.0f, 0.0f, 0.0f,
             1.0f, -1.0f, 1.0f, 0.0f,
            -1.0f,  1.0f, 0.0f, 1.0f,
             1.0f,  1.0f, 1.0f, 1.0f,
        };

        GLint prev_vbo = 0;
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);

        GLuint vbo = 0;
        glGenBuffers(1, &vbo);
        if (vbo == 0) {
            glDeleteProgram(prog);
            return false;
        }

        GLuint vao = 0;
        if (is_es3) {
            glGenVertexArrays(1, &vao);
            if (vao != 0) {
                glBindVertexArray(vao);
            }
        }

        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, GL_STATIC_DRAW);

        if (is_es3 && vao != 0) {
            glEnableVertexAttribArray(0);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
            glVertexAttribPointer(
                1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                reinterpret_cast<const void*>(static_cast<std::uintptr_t>(2u * sizeof(float))));
        }

        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prev_vbo));

        program_ = prog;
        vbo_ = vbo;
        vao_ = vao;
        tex_loc_ = glGetUniformLocation(prog, "u_tex");
        is_es3_ = is_es3;
        owner_ctx_ = cur_ctx;
        return true;
    }

    GLuint program_ = 0;
    GLuint vbo_ = 0;
    GLuint vao_ = 0;
    GLint tex_loc_ = -1;
    bool failed_ = false;
    bool is_es3_ = false;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
};

std::mutex g_config_mutex;
igfx::GraphicsConfig g_config = igfx::MakePreset(igfx::Preset::High);
std::string g_config_file_path;
std::string g_external_shaders_dir;

igfx::FBOManager g_fbo_mgr;
igfx::ShaderManager g_shader_mgr;
igfx::PostProcess g_post_process;
igfx::ShadowPass g_shadow_pass;
igfx::SkyCloudsPass g_sky_clouds;
igfx::WaterFoliagePass g_water_foliage;
float g_frame_index = 0.0f;
igfx::MenuUI g_menu;
PassthroughBlitter g_blitter;

std::atomic<int> g_last_swap_w{0};
std::atomic<int> g_last_swap_h{0};

// Render-thread-only frame state.
EGLContext g_probed_ctx = EGL_NO_CONTEXT;
bool g_scene_fbo_bound = false;
GLint g_prev_draw_fbo = 0;
GLint g_prev_read_fbo = 0;
GLint g_prev_viewport[4] = {0, 0, 0, 0};
int g_scene_target_w = 0;
int g_scene_target_h = 0;
igfx::FrameState g_frame_state;

bool g_has_prev_swap_time = false;
std::chrono::steady_clock::time_point g_prev_swap_time;
float g_smoothed_frame_ms = 16.67f;

void LoadConfigFromDisk() {
    igfx::GraphicsConfig loaded = igfx::MakePreset(igfx::Preset::High);
    if (!g_config_file_path.empty()) {
        std::ifstream in(g_config_file_path.c_str(), std::ios::in | std::ios::binary);
        if (in.is_open()) {
            const std::string contents((std::istreambuf_iterator<char>(in)),
                                       std::istreambuf_iterator<char>());
            if (!in.bad()) {
                std::string err;
                if (igfx::ParseConfig(contents, loaded, &err)) {
                    if (logger) {
                        logger->Info("Config: loaded %s (preset=%s)",
                                     g_config_file_path.c_str(),
                                     igfx::PresetName(loaded.preset));
                    }
                } else if (logger) {
                    logger->Warn("Config: loaded %s with warnings:\n%s",
                                 g_config_file_path.c_str(),
                                 err.c_str());
                }
            }
        } else if (logger) {
            logger->Info("Config: %s not found; using default High preset",
                         g_config_file_path.c_str());
        }
    } else if (logger) {
        logger->Warn("Config: AML config path unavailable; using default High preset");
    }

    std::lock_guard<std::mutex> lock(g_config_mutex);
    g_config = loaded;
}

bool SaveConfigToDisk(const igfx::GraphicsConfig& cfg_to_save) {
    if (g_config_file_path.empty()) {
        if (logger) {
            logger->Warn("Config: cannot save InfinityGFX.ini (config path is empty)");
        }
        return false;
    }

    std::ofstream out(g_config_file_path.c_str(),
                      std::ios::out | std::ios::trunc | std::ios::binary);
    if (!out.is_open()) {
        if (logger) {
            logger->Error("Config: failed to open %s for writing", g_config_file_path.c_str());
        }
        return false;
    }

    const std::string serialized = igfx::SerializeConfig(cfg_to_save);
    out.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
    out.flush();
    if (!out.good()) {
        if (logger) {
            logger->Error("Config: write error while saving %s", g_config_file_path.c_str());
        }
        return false;
    }

    if (logger) {
        logger->Info("Config: saved settings to %s", g_config_file_path.c_str());
    }
    return true;
}

std::atomic<int64_t> g_last_render_scene_ms{0};

int64_t NowSteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void OnSceneBegin() {
    // Record that RenderScene executed (even on main game thread) so GraphicsThread
    // skips PostProcess automatically on pause map, main menu, and loading screens.
    g_last_render_scene_ms.store(NowSteadyMs(), std::memory_order_relaxed);
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return;
    }

    if (g_probed_ctx != cur_ctx) {
        igfx::ProbeGLCaps();
        g_probed_ctx = cur_ctx;
    }
    const igfx::GLCaps& caps = igfx::GetGLCaps();

    igfx::GraphicsConfig cfg_copy;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_copy = g_config;
    }

    g_water_foliage.RestoreWaterTextureUnits();

    const igfx::FrameState fs = igfx::CaptureFrameState(cfg_copy);
    g_frame_state = fs;
    int w = fs.screen_w;
    int h = fs.screen_h;
    if (w <= 0 || h <= 0) {
        w = g_last_swap_w.load(std::memory_order_relaxed);
        h = g_last_swap_h.load(std::memory_order_relaxed);
    }
    if (w <= 0 || h <= 0) {
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        w = vp[2];
        h = vp[3];
    }
    if (w <= 0 || h <= 0) {
        EGLDisplay dpy = eglGetCurrentDisplay();
        EGLSurface surf = eglGetCurrentSurface(EGL_DRAW);
        if (dpy != EGL_NO_DISPLAY && surf != EGL_NO_SURFACE) {
            EGLint ew = 0;
            EGLint eh = 0;
            if (eglQuerySurface(dpy, surf, EGL_WIDTH, &ew) == EGL_TRUE &&
                eglQuerySurface(dpy, surf, EGL_HEIGHT, &eh) == EGL_TRUE) {
                w = static_cast<int>(ew);
                h = static_cast<int>(eh);
            }
        }
    }

    if (w <= 0 || h <= 0) {
        return;
    }

    if (!g_fbo_mgr.EnsureTargets(w, h, cfg_copy, caps) || !g_fbo_mgr.IsSceneReady()) {
        return;
    }

    GLint prev_draw_fbo = 0;
    GLint prev_read_fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_draw_fbo);
    if (caps.major_version >= 3) {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);
    } else {
        prev_read_fbo = prev_draw_fbo;
    }
    glGetIntegerv(GL_VIEWPORT, g_prev_viewport);

    g_prev_draw_fbo = prev_draw_fbo;
    g_prev_read_fbo = prev_read_fbo;
    g_scene_target_w = w;
    g_scene_target_h = h;
    g_scene_fbo_bound = true;

    const igfx::FBO& scene = g_fbo_mgr.Scene();
    glBindFramebuffer(GL_FRAMEBUFFER, scene.fbo);
    glViewport(0, 0, scene.width, scene.height);

    // Clear SceneFBO cleanly (RwCameraClear may run before RenderScene).
    const GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_depth_mask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prev_depth_mask);
    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);
    GLfloat prev_clear_color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prev_clear_color);

    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(fs.sky_bottom.x, fs.sky_bottom.y, fs.sky_bottom.z, 1.0f);
    glClearDepthf(1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glClearColor(prev_clear_color[0], prev_clear_color[1], prev_clear_color[2], prev_clear_color[3]);
    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    glDepthMask(prev_depth_mask);
    if (prev_scissor) {
        glEnable(GL_SCISSOR_TEST);
    }
}

void OnBeforeWater() {
    igfx::GraphicsConfig cfg_copy;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_copy = g_config;
    }
    g_water_foliage.OnBeforeWater(g_fbo_mgr, g_frame_state, cfg_copy);
}

void OnGrassScope(bool active) {
    igfx::GraphicsConfig cfg_copy;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_copy = g_config;
    }
    g_water_foliage.ApplyGrassState(active, g_frame_state, cfg_copy);
}

std::atomic<bool> g_scene_composited_this_frame{false};
GLuint g_bb_copy_fbo = 0;
GLuint g_bb_copy_tex = 0;
int g_bb_copy_w = 0;
int g_bb_copy_h = 0;
EGLContext g_bb_copy_ctx = EGL_NO_CONTEXT;
bool g_logged_bb_fallback = false;
GLenum g_last_copy_err = GL_NO_ERROR;
GLenum g_last_pp_err = GL_NO_ERROR;
uint32_t g_pp_frames = 0;
uint32_t g_scene_gl_frames = 0;
uint32_t g_patched_draws = 0;
bool g_use_prog_hook_ok = false;
igfx::FrameState g_gt_frame_state{};
const char* g_last_path_name = "Init";

void OnUseProgram(GLuint program) {
    // Runs strictly on GraphicsThread inside our re-entrancy-guarded glUseProgram hook.
    if (!g_gt_frame_state.valid) {
        return;
    }
    igfx::GraphicsConfig cfg_copy;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_copy = g_config;
    }
    if (g_shader_mgr.SetSharedUniformsIfBound(program, g_gt_frame_state, cfg_copy)) {
        ++g_patched_draws;
    }
}

void DestroyBackbufferCopy() {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && cur_ctx == g_bb_copy_ctx) {
        if (g_bb_copy_fbo != 0) {
            glDeleteFramebuffers(1, &g_bb_copy_fbo);
        }
        if (g_bb_copy_tex != 0) {
            glDeleteTextures(1, &g_bb_copy_tex);
        }
    }
    g_bb_copy_fbo = 0;
    g_bb_copy_tex = 0;
    g_bb_copy_w = 0;
    g_bb_copy_h = 0;
    g_bb_copy_ctx = EGL_NO_CONTEXT;
}

bool EnsureBackbufferCopy(int w, int h, EGLContext cur_ctx) {
    if (w <= 0 || h <= 0 || cur_ctx == EGL_NO_CONTEXT) {
        return false;
    }
    if (cur_ctx != g_bb_copy_ctx) {
        g_bb_copy_fbo = 0;
        g_bb_copy_tex = 0;
        g_bb_copy_w = 0;
        g_bb_copy_h = 0;
        g_bb_copy_ctx = cur_ctx;
    }
    if (g_bb_copy_fbo != 0 && g_bb_copy_tex != 0 && g_bb_copy_w == w && g_bb_copy_h == h) {
        return true;
    }
    if (g_bb_copy_tex == 0) {
        glGenTextures(1, &g_bb_copy_tex);
        if (g_bb_copy_tex == 0) {
            return false;
        }
    }
    if (g_bb_copy_fbo == 0) {
        glGenFramebuffers(1, &g_bb_copy_fbo);
        if (g_bb_copy_fbo == 0) {
            glDeleteTextures(1, &g_bb_copy_tex);
            g_bb_copy_tex = 0;
            return false;
        }
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_bb_copy_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    glBindFramebuffer(GL_FRAMEBUFFER, g_bb_copy_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_bb_copy_tex, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        glDeleteFramebuffers(1, &g_bb_copy_fbo);
        glDeleteTextures(1, &g_bb_copy_tex);
        g_bb_copy_fbo = 0;
        g_bb_copy_tex = 0;
        g_bb_copy_w = 0;
        g_bb_copy_h = 0;
        return false;
    }

    g_bb_copy_w = w;
    g_bb_copy_h = h;
    return true;
}

void OnShadowPass(const std::function<void()>& render_casters) {
    igfx::GraphicsConfig cfg_copy;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_copy = g_config;
    }
    g_shadow_pass.Render(g_fbo_mgr, g_frame_state, cfg_copy, render_casters);
}

void OnSceneEndBefore2D() {
    g_water_foliage.RestoreWaterTextureUnits();
    if (!g_scene_fbo_bound) {
        return;
    }
    g_scene_fbo_bound = false;

    const igfx::GLCaps& caps = igfx::GetGLCaps();
    const GLuint target_draw_fbo = static_cast<GLuint>(g_prev_draw_fbo);
    const GLuint target_read_fbo = static_cast<GLuint>(g_prev_read_fbo);

    // Restore the game's original framebuffer and viewport BEFORE Render2dStuff runs
    // so all GTA: SA HUD, radar, and menus draw untouched onto the default surface.
    if (caps.major_version >= 3) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_draw_fbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, target_read_fbo);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, target_draw_fbo);
    }

    const int vp_x = (g_prev_viewport[2] > 0 && g_prev_viewport[3] > 0) ? g_prev_viewport[0] : 0;
    const int vp_y = (g_prev_viewport[2] > 0 && g_prev_viewport[3] > 0) ? g_prev_viewport[1] : 0;
    const int vp_w = (g_prev_viewport[2] > 0 && g_prev_viewport[3] > 0)
                         ? g_prev_viewport[2]
                         : ((g_scene_target_w > 0) ? g_scene_target_w : g_fbo_mgr.Scene().width);
    const int vp_h = (g_prev_viewport[2] > 0 && g_prev_viewport[3] > 0)
                         ? g_prev_viewport[3]
                         : ((g_scene_target_h > 0) ? g_scene_target_h : g_fbo_mgr.Scene().height);
    if (vp_w > 0 && vp_h > 0) {
        glViewport(vp_x, vp_y, vp_w, vp_h);
    }

    const igfx::FBO& scene = g_fbo_mgr.Scene();
    if (!g_fbo_mgr.IsSceneReady() || scene.color == 0) {
        return;
    }

    if (caps.major_version >= 3) {
        igfx::GraphicsConfig cfg_copy;
        {
            std::lock_guard<std::mutex> lock(g_config_mutex);
            cfg_copy = g_config;
        }
        g_sky_clouds.RenderClouds(g_fbo_mgr, g_frame_state, cfg_copy, g_frame_index);
        g_sky_clouds.RenderGodRays(g_fbo_mgr, g_frame_state, cfg_copy);
        g_frame_index += 1.0f;
        if (g_frame_index > 10000.0f) {
            g_frame_index = 0.0f;
        }
        g_post_process.SetOptionalPasses(g_sky_clouds.CloudTexture(), g_sky_clouds.GodRayTexture());
        g_post_process.Render(g_fbo_mgr, g_frame_state, cfg_copy, vp_w, vp_h);
        g_scene_composited_this_frame.store(true, std::memory_order_relaxed);
        ++g_scene_gl_frames;
        g_last_path_name = "SceneFBO";
        return;
    }

    igfx::GLStateGuard guard;

    // ES 2.0 passthrough fallback back to the restored target FBO.
    // On ES 3.0, glBlitFramebuffer between RGBA16F and RGBA8 default FBO can raise
    // GL_INVALID_OPERATION, so use PassthroughBlitter for HDR/ES2/scaled targets and
    // glBlitFramebuffer for matching LDR ES 3.0 targets.
    if (!g_fbo_mgr.IsHDR() &&
        caps.has_blit_framebuffer &&
        scene.fbo != 0 &&
        vp_x == 0 && vp_y == 0 &&
        scene.width == vp_w && scene.height == vp_h) {
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_draw_fbo);
        glBlitFramebuffer(0, 0, scene.width, scene.height,
                          0, 0, vp_w, vp_h,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, target_draw_fbo);
    if (!g_blitter.Draw(scene.color, vp_x, vp_y, vp_w, vp_h, caps.major_version >= 3) &&
        caps.has_blit_framebuffer && scene.fbo != 0) {
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_draw_fbo);
        glBlitFramebuffer(0, 0, scene.width, scene.height,
                          vp_x, vp_y, vp_x + vp_w, vp_y + vp_h,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
}

bool OnTouch(const igfx::TouchEvent& ev, int screen_w, int screen_h) {
    int required_fingers = 3;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        required_fingers = g_config.menu_toggle_fingers;
    }

    const int sw = (screen_w > 0) ? screen_w : g_last_swap_w.load(std::memory_order_relaxed);
    const int sh = (screen_h > 0) ? screen_h : g_last_swap_h.load(std::memory_order_relaxed);
    return g_menu.HandleTouch(ev, sw, sh, required_fingers);
}

void OnBeforeSwap(int width, int height) {
    const auto now = std::chrono::steady_clock::now();
    if (g_has_prev_swap_time) {
        const float dt_ms = std::chrono::duration<float, std::milli>(now - g_prev_swap_time).count();
        if (dt_ms > 0.1f && dt_ms < 1000.0f) {
            g_smoothed_frame_ms = g_smoothed_frame_ms * 0.9f + dt_ms * 0.1f;
        }
    }
    g_prev_swap_time = now;
    g_has_prev_swap_time = true;

    g_last_swap_w.store(width, std::memory_order_relaxed);
    g_last_swap_h.store(height, std::memory_order_relaxed);

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && g_probed_ctx != cur_ctx) {
        igfx::ProbeGLCaps();
        g_probed_ctx = cur_ctx;
    }

    igfx::GraphicsConfig cfg_local;
    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        cfg_local = g_config;
    }

    // GTA:SA Android v2.10 executes RenderScene/Render2dStuff on the main game thread
    // (where eglGetCurrentContext() == EGL_NO_CONTEXT) and submits GL work to a dedicated
    // GraphicsThread. When the main-thread scene hooks couldn't bind SceneFBO, run our
    // ES 3.0+ post-process pipeline directly here on GraphicsThread right before swap.
    const bool already_composited = g_scene_composited_this_frame.exchange(false, std::memory_order_relaxed);
    const int64_t last_scene_ms = g_last_render_scene_ms.load(std::memory_order_relaxed);
    const bool scene_recently_active = (last_scene_ms > 0) && ((NowSteadyMs() - last_scene_ms) <= 250);
    if (!already_composited && scene_recently_active && cur_ctx != EGL_NO_CONTEXT && width > 0 && height > 0) {
        const igfx::GLCaps& caps = igfx::GetGLCaps();
        if (caps.major_version >= 3) {
            igfx::GLStateGuard pp_guard;
            if (g_fbo_mgr.EnsureTargets(width, height, cfg_local, caps) &&
                EnsureBackbufferCopy(width, height, cur_ctx)) {
                if (!g_logged_bb_fallback && logger) {
                    logger->Info(
                        "InfinityGFX: GraphicsThread active (GLES %d.%d, %s) — running live PostProcess (%dx%d)",
                        caps.major_version,
                        caps.minor_version,
                        caps.renderer.c_str(),
                        width,
                        height);
                    g_logged_bb_fallback = true;
                }
                // Drain any prior GL error so we can detect copy failure cleanly.
                while (glGetError() != GL_NO_ERROR) {}
                glDisable(GL_SCISSOR_TEST);

                // Prefer glBlitFramebuffer from default framebuffer (0) into g_bb_copy_fbo.
                // Unlike glCopyTexSubImage2D, glBlitFramebuffer handles mismatched backbuffer
                // formats (RGB565/RGB8/RGBA8/SRGB8_ALPHA8) cleanly on GLES 3.0+ drivers.
                glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                glReadBuffer(GL_BACK);
                (void)glGetError();  // Ignore if driver doesn't need explicit glReadBuffer(GL_BACK)
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_bb_copy_fbo);
                glBlitFramebuffer(0, 0, width, height,
                                  0, 0, width, height,
                                  GL_COLOR_BUFFER_BIT, GL_NEAREST);
                GLenum copy_err = glGetError();
                const char* copy_mode = "BlitOK";

                // Fallback to glCopyTexImage2D if glBlitFramebuffer failed.
                if (copy_err != GL_NO_ERROR) {
                    while (glGetError() != GL_NO_ERROR) {}
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, g_bb_copy_tex);
                    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, width, height, 0);
                    copy_err = glGetError();
                    copy_mode = "CopyOK";
                }

                g_last_copy_err = copy_err;
                if (copy_err == GL_NO_ERROR) {
                    const igfx::FrameState fs = igfx::CaptureFrameState(cfg_local);
                    g_frame_state = fs;
                    g_gt_frame_state = fs;
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    glViewport(0, 0, width, height);
                    g_post_process.SetOptionalPasses(0, 0);
                    g_post_process.RenderFromTexture(
                        g_bb_copy_tex,
                        width,
                        height,
                        g_fbo_mgr,
                        fs,
                        cfg_local,
                        width,
                        height,
                        false);
                    g_last_pp_err = glGetError();
                    ++g_pp_frames;
                    g_last_path_name = copy_mode;
                } else {
                    g_last_path_name = "CopyErr";
                    static bool logged_copy_err = false;
                    if (!logged_copy_err && logger) {
                        logger->Error("InfinityGFX: backbuffer capture failed (err=0x%x); skipping PostProcess",
                                      static_cast<unsigned int>(copy_err));
                        logged_copy_err = true;
                    }
                }
            }
        }
    }

    if (!g_menu.IsOpen()) {
        return;
    }

    igfx::GLStateGuard guard;
    if (!g_menu.Init(igfx::GetGLCaps())) {
        return;
    }

    bool reload_requested = false;
    bool save_requested = false;

    igfx::MenuCallbacks cbs;
    cbs.on_preset = [](igfx::Preset p) {
        if (logger) {
            logger->Info("MenuUI: applied preset '%s'", igfx::PresetName(p));
        }
    };
    cbs.on_reload_shaders = [&reload_requested]() { reload_requested = true; };
    cbs.on_save_config = [&save_requested]() { save_requested = true; };

    char status_buf[360];
    const igfx::GLCaps& diag_caps = igfx::GetGLCaps();
    std::snprintf(
        status_buf,
        sizeof(status_buf),
        "GLES %d.%d | Path: %s | Frames: pp=%u sc=%u dr=%u\nFBO: %s (%dx%d) | CopyErr=0x%x PPErr=0x%x | UPHook=%d\nProgs: comp=%u down=%u up=%u | Exp=%.2f Warm=%.2f Sat=%.2f",
        diag_caps.major_version,
        diag_caps.minor_version,
        g_last_path_name,
        g_pp_frames,
        g_scene_gl_frames,
        g_patched_draws,
        g_fbo_mgr.IsSceneReady() ? "OK" : "NO",
        width,
        height,
        static_cast<unsigned int>(g_last_copy_err),
        static_cast<unsigned int>(g_last_pp_err),
        g_use_prog_hook_ok ? 1 : 0,
        static_cast<unsigned int>(g_post_process.LastCompositeProgram()),
        static_cast<unsigned int>(g_post_process.LastBloomDownProgram()),
        static_cast<unsigned int>(g_post_process.LastBloomUpProgram()),
        static_cast<double>(cfg_local.exposure),
        static_cast<double>(cfg_local.warmth),
        static_cast<double>(cfg_local.saturation));

    g_menu.Render(cfg_local, g_smoothed_frame_ms, width, height, cbs, status_buf);

    {
        std::lock_guard<std::mutex> lock(g_config_mutex);
        g_config = cfg_local;
    }

    if (reload_requested) {
        const std::string world_fs_hook = g_shader_mgr.LoadShaderText("world/faithful_lighting.glsl");
        g_shader_mgr.SetExtraHooks(nullptr, world_fs_hook.empty() ? nullptr : world_fs_hook.c_str());
        const std::string vehicle_fs_hook = g_shader_mgr.LoadShaderText("vehicle/metal_flake.glsl");
        g_shader_mgr.SetVehicleHook(vehicle_fs_hook.empty() ? nullptr : vehicle_fs_hook.c_str());
        g_water_foliage.ReloadHooks();
        g_shader_mgr.ReloadCustomShaders();
    }
    if (save_requested) {
        SaveConfigToDisk(cfg_local);
    }
}

}  // namespace

ON_MOD_LOAD() {
    IAML* aml_iface = ResolveAMLInterface();

    LogInfo("========================================");
    LogInfo("InfinityGFX v1.0.0 (arm64-v8a) loaded");
    LogInfo("========================================");

    if (aml_iface) {
        const char* config_path = aml_iface->GetConfigPath();
        const char* data_path = aml_iface->GetDataPath();
        if (logger) {
            logger->Info("AML ConfigPath: %s", config_path ? config_path : "(null)");
            logger->Info("AML DataPath:   %s", data_path ? data_path : "(null)");
        }
        g_config_file_path = JoinPath(config_path, "InfinityGFX.ini");
        g_external_shaders_dir = JoinPath(config_path, "InfinityGFX/shaders");
    } else if (logger) {
        logger->Warn("AML interface pointer is null; running in degraded standalone mode");
    }

    LoadConfigFromDisk();

    if (aml_iface) {
        g_shader_mgr.Init(aml_iface, g_external_shaders_dir);
        const std::string world_fs_hook = g_shader_mgr.LoadShaderText("world/faithful_lighting.glsl");
        if (!world_fs_hook.empty()) {
            g_shader_mgr.SetExtraHooks(nullptr, world_fs_hook.c_str());
        }
        const std::string vehicle_fs_hook = g_shader_mgr.LoadShaderText("vehicle/metal_flake.glsl");
        if (!vehicle_fs_hook.empty()) {
            g_shader_mgr.SetVehicleHook(vehicle_fs_hook.c_str());
        }
        g_post_process.Init(g_shader_mgr);
        g_shadow_pass.Init(g_shader_mgr);
        g_sky_clouds.Init(g_shader_mgr);
        g_water_foliage.Init(g_shader_mgr);
        igfx::InstallGLHooks(aml_iface, OnBeforeSwap);
        g_use_prog_hook_ok = igfx::InstallUseProgramHook(aml_iface, OnUseProgram);

        igfx::GameBridgeCallbacks bridge_cbs;
        bridge_cbs.on_scene_begin = OnSceneBegin;
        bridge_cbs.on_before_water = OnBeforeWater;
        bridge_cbs.on_scene_end_before_2d = OnSceneEndBefore2D;
        bridge_cbs.on_shadow_pass = OnShadowPass;
        bridge_cbs.on_grass_scope = OnGrassScope;
        bridge_cbs.on_touch = OnTouch;
        igfx::InstallGameBridgeHooks(aml_iface, bridge_cbs);
    }

    // Touch embedded shader table so build-time shader generation is verified.
    (void)igfx::embedded::Find("post/composite.frag");
}

ON_MOD_UNLOAD() {
    DestroyBackbufferCopy();
    g_water_foliage.Shutdown();
    g_sky_clouds.Shutdown();
    g_shadow_pass.Shutdown();
    g_post_process.Shutdown();
    g_menu.Shutdown();
    g_blitter.Destroy();
    g_fbo_mgr.Destroy();
    g_shader_mgr.Shutdown();
}
