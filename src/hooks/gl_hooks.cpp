#include "hooks/gl_hooks.hpp"

#include <mod/iaml.h>
#include <mod/logger.h>

#include <cctype>
#include <cstddef>
#include <mutex>
#include <string_view>
#include <utility>

namespace igfx {

namespace {

constexpr const char* kEGLLibName = "libEGL.so";
constexpr const char* kGLES3LibName = "libGLESv3.so";
constexpr const char* kGLES2LibName = "libGLESv2.so";
constexpr std::size_t kMaxAttribPairs = 64;

GLCaps g_caps;
EGLContext g_caps_context = EGL_NO_CONTEXT;

std::mutex g_hook_mutex;
SwapBuffersCallback g_on_before_swap;
UseProgramCallback g_on_use_program;
bool g_create_context_hooked = false;
bool g_swap_buffers_hooked = false;
bool g_use_program_hooked = false;

bool IsDigitChar(char c) {
    return c >= '0' && c <= '9';
}

bool ParsePositiveInt(std::string_view text, std::size_t& pos, int& out_val) {
    if (pos >= text.size() || !IsDigitChar(text[pos])) {
        return false;
    }
    int value = 0;
    while (pos < text.size() && IsDigitChar(text[pos])) {
        const int digit = text[pos] - '0';
        if (value <= 1000) {
            value = value * 10 + digit;
        }
        ++pos;
    }
    out_val = value;
    return true;
}

bool ParseGLESVersionString(std::string_view version_str, int& major, int& minor) {
    major = 2;
    minor = 0;

    constexpr std::string_view kPrefix = "OpenGL ES ";
    std::size_t pos = version_str.find(kPrefix);
    if (pos == std::string_view::npos) {
        return false;
    }
    pos += kPrefix.size();

    int parsed_major = 0;
    if (!ParsePositiveInt(version_str, pos, parsed_major)) {
        return false;
    }
    int parsed_minor = 0;
    if (pos < version_str.size() && version_str[pos] == '.') {
        ++pos;
        if (!ParsePositiveInt(version_str, pos, parsed_minor)) {
            parsed_minor = 0;
        }
    }

    major = parsed_major;
    minor = parsed_minor;
    return true;
}

bool IsCurrentContextES3() {
    EGLContext ctx = eglGetCurrentContext();
    if (ctx == EGL_NO_CONTEXT) {
        return false;
    }
    if (g_caps_context == ctx) {
        return g_caps.major_version >= 3;
    }
    const GLubyte* raw_version = glGetString(GL_VERSION);
    if (!raw_version) {
        return false;
    }
    int major = 2;
    int minor = 0;
    ParseGLESVersionString(reinterpret_cast<const char*>(raw_version), major, minor);
    return major >= 3;
}

void RecordExtension(std::string_view ext,
                     bool& has_color_buffer_float,
                     bool& has_color_buffer_half_float,
                     bool& has_oes_depth_texture,
                     bool& has_oes_depth24) {
    if (ext == "GL_EXT_color_buffer_float") {
        has_color_buffer_float = true;
    } else if (ext == "GL_EXT_color_buffer_half_float") {
        has_color_buffer_half_float = true;
    } else if (ext == "GL_OES_depth_texture") {
        has_oes_depth_texture = true;
    } else if (ext == "GL_OES_depth24") {
        has_oes_depth24 = true;
    }
}

void* ResolveNamedLibSymbol(IAML* aml_iface, const char* lib_name, const char* sym_name) {
    if (!aml_iface || !lib_name || !sym_name) {
        return nullptr;
    }

    void* handle = aml_iface->GetLibHandle(lib_name);
    if (handle) {
        void* sym = aml_iface->GetSym(handle, sym_name);
        if (sym) {
            if (logger) {
                logger->Info("GLHooks: resolved %s via GetLibHandle(%s) = %p",
                             sym_name, lib_name, sym);
            }
            return sym;
        }
    }

    const uintptr_t base = aml_iface->GetLib(lib_name);
    if (base == 0) {
        return nullptr;
    }

    const uintptr_t sym_addr = aml_iface->GetSym(base, sym_name);
    if (sym_addr == 0) {
        return nullptr;
    }

    void* sym = reinterpret_cast<void*>(sym_addr);
    if (logger) {
        logger->Info("GLHooks: resolved %s via GetLib(%s) = %p",
                     sym_name, lib_name, sym);
    }
    return sym;
}

void* ResolveEGLSymbol(IAML* aml_iface, const char* sym_name) {
    void* sym = ResolveNamedLibSymbol(aml_iface, kEGLLibName, sym_name);
    if (!sym && logger) {
        logger->Error("GLHooks: failed to resolve %s from %s", sym_name, kEGLLibName);
    }
    return sym;
}

DECL_HOOK(void, glUseProgram, GLuint program) {
    if (!orig_glUseProgram) {
        return;
    }
    orig_glUseProgram(program);

    if (program == 0) {
        return;
    }

    static thread_local bool in_use_program_hook = false;
    if (in_use_program_hook) {
        return;
    }
    in_use_program_hook = true;

    UseProgramCallback cb;
    {
        std::lock_guard<std::mutex> lock(g_hook_mutex);
        cb = g_on_use_program;
    }
    if (cb) {
        cb(program);
    }

    in_use_program_hook = false;
}

DECL_HOOK(EGLContext, eglCreateContext, EGLDisplay dpy, EGLConfig config,
          EGLContext share_context, const EGLint* attrib_list) {
    if (!orig_eglCreateContext) {
        return EGL_NO_CONTEXT;
    }

    if (attrib_list != nullptr) {
        EGLint upgraded[kMaxAttribPairs * 2 + 1];
        std::size_t out_idx = 0;
        bool attempted_upgrade = false;
        bool saw_none = false;

        for (std::size_t i = 0; i < kMaxAttribPairs; ++i) {
            const EGLint key = attrib_list[i * 2];
            if (key == EGL_NONE) {
                upgraded[out_idx++] = EGL_NONE;
                saw_none = true;
                break;
            }
            const EGLint val = attrib_list[i * 2 + 1];
            upgraded[out_idx++] = key;
            if (key == EGL_CONTEXT_CLIENT_VERSION && val == 2) {
                upgraded[out_idx++] = 3;
                attempted_upgrade = true;
            } else {
                upgraded[out_idx++] = val;
            }
        }

        if (saw_none && attempted_upgrade) {
            if (logger) {
                logger->Info("GLHooks: eglCreateContext attempting ES 2 -> ES 3.0 upgrade");
            }
            EGLContext upgraded_ctx = orig_eglCreateContext(dpy, config, share_context, upgraded);
            if (upgraded_ctx != EGL_NO_CONTEXT) {
                if (logger) {
                    logger->Info("GLHooks: eglCreateContext ES 3.0 upgrade succeeded (%p)",
                                 upgraded_ctx);
                }
                return upgraded_ctx;
            }
            const EGLint egl_err = eglGetError();
            if (logger) {
                logger->Warn(
                    "GLHooks: eglCreateContext ES 3.0 upgrade failed (eglError=0x%x); "
                    "falling back to original attrib_list",
                    static_cast<unsigned int>(egl_err));
            }
        }
    }

    return orig_eglCreateContext(dpy, config, share_context, attrib_list);
}

DECL_HOOK(EGLBoolean, eglSwapBuffers, EGLDisplay dpy, EGLSurface surface) {
    if (!orig_eglSwapBuffers) {
        return EGL_FALSE;
    }

    static thread_local bool in_swap_hook = false;
    if (!in_swap_hook) {
        in_swap_hook = true;

        EGLContext cur_ctx = eglGetCurrentContext();
        if (cur_ctx != EGL_NO_CONTEXT &&
            dpy != EGL_NO_DISPLAY &&
            surface != EGL_NO_SURFACE &&
            eglGetCurrentSurface(EGL_DRAW) == surface) {
            if (g_caps_context != cur_ctx) {
                ProbeGLCaps();
            }

            EGLint width = 0;
            EGLint height = 0;
            const EGLBoolean ok_w = eglQuerySurface(dpy, surface, EGL_WIDTH, &width);
            const EGLBoolean ok_h = eglQuerySurface(dpy, surface, EGL_HEIGHT, &height);
            if (ok_w == EGL_TRUE && ok_h == EGL_TRUE && width > 0 && height > 0) {
                SwapBuffersCallback cb;
                {
                    std::lock_guard<std::mutex> lock(g_hook_mutex);
                    cb = g_on_before_swap;
                }
                if (cb) {
                    GLStateGuard guard;
                    cb(static_cast<int>(width), static_cast<int>(height));
                }
            }
        }

        in_swap_hook = false;
    }

    return orig_eglSwapBuffers(dpy, surface);
}

}  // namespace

GLStateGuard::GLStateGuard() {
    saved_ctx_ = eglGetCurrentContext();
    if (saved_ctx_ == EGL_NO_CONTEXT) {
        return;
    }

    active_ = true;
    is_es3_ = IsCurrentContextES3();

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &draw_fbo_);
    if (is_es3_) {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo_);
    } else {
        read_fbo_ = draw_fbo_;
    }

    glGetIntegerv(GL_VIEWPORT, viewport_);
    scissor_test_ = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, scissor_box_);

    blend_ = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_BLEND_SRC_RGB, &blend_src_rgb_);
    glGetIntegerv(GL_BLEND_DST_RGB, &blend_dst_rgb_);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend_src_alpha_);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &blend_dst_alpha_);

    depth_test_ = glIsEnabled(GL_DEPTH_TEST);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_writemask_);
    cull_face_ = glIsEnabled(GL_CULL_FACE);

    glGetIntegerv(GL_ACTIVE_TEXTURE, &active_texture_);
    if (active_texture_ < GL_TEXTURE0) {
        active_texture_ = GL_TEXTURE0;
    }
    for (int i = 0; i < kSavedTextureUnits; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex_binding_2d_[static_cast<std::size_t>(i)]);
    }
    glActiveTexture(static_cast<GLenum>(active_texture_));

    glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
    if (is_es3_) {
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
    }
}

GLStateGuard::~GLStateGuard() {
    if (!active_) {
        return;
    }
    if (eglGetCurrentContext() != saved_ctx_) {
        return;
    }

    if (is_es3_) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw_fbo_));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fbo_));
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(draw_fbo_));
    }

    glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
    if (scissor_test_) {
        glEnable(GL_SCISSOR_TEST);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
    glScissor(scissor_box_[0], scissor_box_[1], scissor_box_[2], scissor_box_[3]);

    if (blend_) {
        glEnable(GL_BLEND);
    } else {
        glDisable(GL_BLEND);
    }
    glBlendFuncSeparate(static_cast<GLenum>(blend_src_rgb_),
                        static_cast<GLenum>(blend_dst_rgb_),
                        static_cast<GLenum>(blend_src_alpha_),
                        static_cast<GLenum>(blend_dst_alpha_));

    if (depth_test_) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    glDepthMask(depth_writemask_);

    if (cull_face_) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }

    for (int i = 0; i < kSavedTextureUnits; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D,
                      static_cast<GLuint>(tex_binding_2d_[static_cast<std::size_t>(i)]));
    }
    glActiveTexture(static_cast<GLenum>(active_texture_));

    glUseProgram(static_cast<GLuint>(program_));
    if (is_es3_) {
        glBindVertexArray(static_cast<GLuint>(vao_));
    }
}

GLCaps ProbeGLCaps() {
    GLCaps caps;
    EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        if (logger) {
            logger->Warn("GLHooks: ProbeGLCaps called with no active EGL context");
        }
        return caps;
    }

    const GLubyte* raw_renderer = glGetString(GL_RENDERER);
    if (raw_renderer) {
        caps.renderer = reinterpret_cast<const char*>(raw_renderer);
    }

    const GLubyte* raw_version = glGetString(GL_VERSION);
    if (raw_version) {
        caps.version_str = reinterpret_cast<const char*>(raw_version);
        ParseGLESVersionString(caps.version_str, caps.major_version, caps.minor_version);
    }

    if (caps.major_version >= 3) {
        GLint gl_major = 0;
        GLint gl_minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &gl_major);
        glGetIntegerv(GL_MINOR_VERSION, &gl_minor);
        if (gl_major >= 3) {
            caps.major_version = gl_major;
            caps.minor_version = gl_minor;
        }
    }

    bool has_color_buffer_float = false;
    bool has_color_buffer_half_float = false;
    bool has_oes_depth_texture = false;
    bool has_oes_depth24 = false;

    if (caps.major_version >= 3) {
        GLint num_extensions = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &num_extensions);
        for (GLint i = 0; i < num_extensions; ++i) {
            const GLubyte* ext = glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
            if (ext) {
                RecordExtension(reinterpret_cast<const char*>(ext),
                                has_color_buffer_float,
                                has_color_buffer_half_float,
                                has_oes_depth_texture,
                                has_oes_depth24);
            }
        }
    } else {
        const GLubyte* ext_bytes = glGetString(GL_EXTENSIONS);
        if (ext_bytes) {
            std::string_view all_ext(reinterpret_cast<const char*>(ext_bytes));
            std::size_t pos = 0;
            while (pos < all_ext.size()) {
                while (pos < all_ext.size() &&
                       std::isspace(static_cast<unsigned char>(all_ext[pos]))) {
                    ++pos;
                }
                const std::size_t start = pos;
                while (pos < all_ext.size() &&
                       !std::isspace(static_cast<unsigned char>(all_ext[pos]))) {
                    ++pos;
                }
                if (pos > start) {
                    RecordExtension(all_ext.substr(start, pos - start),
                                    has_color_buffer_float,
                                    has_color_buffer_half_float,
                                    has_oes_depth_texture,
                                    has_oes_depth24);
                }
            }
        }
    }

    // Core ES 3.0 allows sampling RGBA16F/R11F_G11F_B10F; color-renderability requires
    // EXT_color_buffer_float (both) or EXT_color_buffer_half_float (RGBA16F).
    caps.has_rgba16f = (caps.major_version >= 3) &&
                       (has_color_buffer_float || has_color_buffer_half_float);
    caps.has_r11g11b10f = (caps.major_version >= 3) && has_color_buffer_float;
    caps.has_depth_texture = (caps.major_version >= 3) || has_oes_depth_texture;
    caps.has_oes_depth24 = has_oes_depth24;
    caps.has_blit_framebuffer = (caps.major_version >= 3);

    g_caps = caps;
    g_caps_context = cur_ctx;

    if (logger) {
        logger->Info(
            "GLHooks: probed GLES %d.%d | renderer='%s' | version='%s' | "
            "rgba16f=%d r11g11b10f=%d depth_tex=%d oes_depth24=%d blit=%d",
            caps.major_version,
            caps.minor_version,
            caps.renderer.c_str(),
            caps.version_str.c_str(),
            caps.has_rgba16f ? 1 : 0,
            caps.has_r11g11b10f ? 1 : 0,
            caps.has_depth_texture ? 1 : 0,
            caps.has_oes_depth24 ? 1 : 0,
            caps.has_blit_framebuffer ? 1 : 0);
    }

    return caps;
}

const GLCaps& GetGLCaps() {
    return g_caps;
}

bool InstallGLHooks(IAML* aml_iface, SwapBuffersCallback on_before_swap) {
    {
        std::lock_guard<std::mutex> lock(g_hook_mutex);
        g_on_before_swap = std::move(on_before_swap);
    }

    if (!aml_iface) {
        if (logger) {
            logger->Error("GLHooks: InstallGLHooks called with null IAML interface");
        }
        return false;
    }

    if (!g_create_context_hooked) {
        void* sym = ResolveEGLSymbol(aml_iface, "eglCreateContext");
        if (sym) {
            aml_iface->Hook(sym,
                            reinterpret_cast<void*>(&HookOf_eglCreateContext),
                            reinterpret_cast<void**>(&orig_eglCreateContext));
            if (orig_eglCreateContext != nullptr) {
                g_create_context_hooked = true;
                if (logger) {
                    logger->Info("GLHooks: hooked eglCreateContext (orig=%p)",
                                 reinterpret_cast<void*>(orig_eglCreateContext));
                }
            } else if (logger) {
                logger->Error("GLHooks: Hook(eglCreateContext) left orig pointer null");
            }
        } else if (logger) {
            logger->Error("GLHooks: missed hook eglCreateContext");
        }
    }

    if (!g_swap_buffers_hooked) {
        void* sym = ResolveEGLSymbol(aml_iface, "eglSwapBuffers");
        if (sym) {
            aml_iface->Hook(sym,
                            reinterpret_cast<void*>(&HookOf_eglSwapBuffers),
                            reinterpret_cast<void**>(&orig_eglSwapBuffers));
            if (orig_eglSwapBuffers != nullptr) {
                g_swap_buffers_hooked = true;
                if (logger) {
                    logger->Info("GLHooks: hooked eglSwapBuffers (orig=%p)",
                                 reinterpret_cast<void*>(orig_eglSwapBuffers));
                }
            } else if (logger) {
                logger->Error("GLHooks: Hook(eglSwapBuffers) left orig pointer null");
            }
        } else if (logger) {
            logger->Error("GLHooks: missed hook eglSwapBuffers");
        }
    }

    return g_create_context_hooked && g_swap_buffers_hooked;
}

bool InstallUseProgramHook(IAML* aml_iface, UseProgramCallback on_use_program) {
    {
        std::lock_guard<std::mutex> lock(g_hook_mutex);
        g_on_use_program = std::move(on_use_program);
    }

    if (!aml_iface) {
        return false;
    }
    if (g_use_program_hooked) {
        return true;
    }

    void* sym = ResolveNamedLibSymbol(aml_iface, kGLES3LibName, "glUseProgram");
    if (!sym) {
        sym = ResolveNamedLibSymbol(aml_iface, kGLES2LibName, "glUseProgram");
    }
    if (!sym) {
        if (logger) {
            logger->Error("GLHooks: missed hook glUseProgram in %s/%s",
                          kGLES3LibName, kGLES2LibName);
        }
        return false;
    }

    aml_iface->Hook(sym,
                    reinterpret_cast<void*>(&HookOf_glUseProgram),
                    reinterpret_cast<void**>(&orig_glUseProgram));
    if (orig_glUseProgram != nullptr) {
        g_use_program_hooked = true;
        if (logger) {
            logger->Info("GLHooks: hooked glUseProgram (orig=%p)",
                         reinterpret_cast<void*>(orig_glUseProgram));
        }
        return true;
    }

    if (logger) {
        logger->Error("GLHooks: Hook(glUseProgram) left orig pointer null");
    }
    return false;
}

}  // namespace igfx
