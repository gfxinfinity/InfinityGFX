#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <functional>

#include "core/config.hpp"
#include "core/lighting_math.hpp"
#include "hooks/game_bridge.hpp"
#include "renderer/fbo_manager.hpp"
#include "renderer/shader_manager.hpp"

namespace igfx {

/// Milestone 4 real-time camera-centered, texel-snapped directional shadow map pass.
/// Re-entrancy safe against recursive RenderScene/CRenderer calls and fully preserves
/// OpenGL ES state via GLStateGuard + explicit color mask / polygon offset restore.
class ShadowPass {
public:
    static constexpr int kShadowTexUnit = 5;

    ShadowPass() = default;
    ~ShadowPass();

    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;
    ShadowPass(ShadowPass&&) = delete;
    ShadowPass& operator=(ShadowPass&&) = delete;

    /// Loads `world/shadow_depth.vert/.frag` and `world/shadow_sample.glsl` via `shaders`.
    bool Init(ShaderManager& shaders);

    /// Renders directional shadow casters inside `render_casters` into `fbos.Shadow()`.
    /// Safe no-op when shadows are disabled, ShadowFBO is incomplete, sun strength is ~0,
    /// or a shadow pass is already executing on this thread.
    void Render(FBOManager& fbos,
                const FrameState& fs,
                const GraphicsConfig& cfg,
                const std::function<void()>& render_casters);

    /// Returns the most recent texel-snapped light-space view-projection matrix.
    const Mat4& GetShadowVP() const;

    /// True if the last `Render()` produced a valid shadow map for the current EGL context.
    bool HasValidShadowMap() const;

    /// Binds `fbos.Shadow().depth` onto `tex_unit` and uploads shadow uniforms to `program`.
    void BindShadowSampler(GLuint program,
                           int tex_unit,
                           const FBOManager& fbos,
                           const GraphicsConfig& cfg) const;

    /// Restores nothing global (only drops references/context state); safe on unload.
    void Shutdown();

private:
    ShaderManager* shaders_ = nullptr;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
    GLuint depth_program_ = 0;
    Mat4 shadow_vp_{};
    bool has_valid_shadow_map_ = false;
    bool in_pass_ = false;
    float last_shadow_distance_ = 95.0f;
    float last_shadow_resolution_ = 2048.0f;
    float last_shadow_strength_ = 0.0f;
};

}  // namespace igfx
