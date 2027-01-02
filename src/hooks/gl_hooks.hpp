#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <array>
#include <functional>
#include <string>

class IAML;

namespace igfx {

/// Runtime OpenGL ES capability summary probed from the active EGL context.
struct GLCaps {
    int major_version = 2;
    int minor_version = 0;
    bool has_rgba16f = false;
    bool has_r11g11b10f = false;
    bool has_depth_texture = false;
    bool has_oes_depth24 = false;
    bool has_blit_framebuffer = false;
    std::string renderer;
    std::string version_str;
};

/// RAII OpenGL ES state saver/restorer to prevent state leaks into RenderWare or FLA 7.6.
/// Safe to construct when no EGL context is current (becomes a no-op).
/// Must be used on the GL render thread.
class GLStateGuard {
public:
    static constexpr int kSavedTextureUnits = 4;

    GLStateGuard();
    ~GLStateGuard();

    GLStateGuard(const GLStateGuard&) = delete;
    GLStateGuard& operator=(const GLStateGuard&) = delete;
    GLStateGuard(GLStateGuard&&) = delete;
    GLStateGuard& operator=(GLStateGuard&&) = delete;

private:
    bool active_ = false;
    bool is_es3_ = false;
    EGLContext saved_ctx_ = EGL_NO_CONTEXT;

    GLint draw_fbo_ = 0;
    GLint read_fbo_ = 0;
    GLint viewport_[4] = {0, 0, 0, 0};
    GLboolean scissor_test_ = GL_FALSE;
    GLint scissor_box_[4] = {0, 0, 0, 0};
    GLboolean blend_ = GL_FALSE;
    GLint blend_src_rgb_ = GL_ONE;
    GLint blend_dst_rgb_ = GL_ZERO;
    GLint blend_src_alpha_ = GL_ONE;
    GLint blend_dst_alpha_ = GL_ZERO;
    GLboolean depth_test_ = GL_FALSE;
    GLboolean depth_writemask_ = GL_TRUE;
    GLboolean cull_face_ = GL_FALSE;
    GLint active_texture_ = GL_TEXTURE0;
    std::array<GLint, kSavedTextureUnits> tex_binding_2d_{};
    GLint program_ = 0;
    GLint vao_ = 0;
};

/// Probes the currently active GLES context safely (handles both ES 2.0 and ES 3.x),
/// caches the result for GetGLCaps(), and returns it.
/// Must be called on the GL render thread.
GLCaps ProbeGLCaps();

/// Returns the most recently probed GLCaps (defaults to ES 2.0 if not yet probed).
/// Must be called on the GL render thread.
const GLCaps& GetGLCaps();

using SwapBuffersCallback = std::function<void(int width, int height)>;
using UseProgramCallback = std::function<void(GLuint program)>;

/// Installs EGL hooks (`eglCreateContext` ES 2 -> 3 upgrade with fallback, and `eglSwapBuffers`)
/// using AML symbol lookup. Every lookup is null-checked and logged.
/// Returns true if both hooks are installed.
bool InstallGLHooks(IAML* aml, SwapBuffersCallback on_before_swap);

/// Installs a re-entrancy-guarded `glUseProgram` hook on `libGLESv3.so`/`libGLESv2.so`
/// so live `u_igfx*` uniforms can be uploaded directly to GTA:SA's patched 3D shaders
/// on GraphicsThread. Returns true when installed.
bool InstallUseProgramHook(IAML* aml, UseProgramCallback on_use_program);

}  // namespace igfx
