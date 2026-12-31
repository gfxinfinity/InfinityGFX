#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "core/config.hpp"
#include "hooks/game_bridge.hpp"
#include "renderer/fbo_manager.hpp"
#include "renderer/shader_manager.hpp"

namespace igfx {

/// Milestone 5 rebuilt sky atmosphere, half-res raymarched volumetric clouds
/// (fly-through safe), and depth-aware radial sun god rays.
/// Outputs into `FBOManager::Cloud()` and `FBOManager::GodRay()` for compositing
/// inside `PostProcess::Render`.
class SkyCloudsPass {
public:
    SkyCloudsPass() = default;
    ~SkyCloudsPass();

    SkyCloudsPass(const SkyCloudsPass&) = delete;
    SkyCloudsPass& operator=(const SkyCloudsPass&) = delete;
    SkyCloudsPass(SkyCloudsPass&&) = delete;
    SkyCloudsPass& operator=(SkyCloudsPass&&) = delete;

    /// Loads `sky/volumetric_clouds.frag` and `sky/godrays.frag` via `shaders`.
    bool Init(ShaderManager& shaders);

    /// Renders half-res volumetric clouds into `fbos.Cloud()`.
    void RenderClouds(const FBOManager& fbos,
                      const FrameState& fs,
                      const GraphicsConfig& cfg,
                      float frame_index);

    /// Renders half-res depth-aware sun god rays into `fbos.GodRay()`.
    void RenderGodRays(const FBOManager& fbos,
                       const FrameState& fs,
                       const GraphicsConfig& cfg);

    GLuint CloudTexture() const;
    GLuint GodRayTexture() const;

    void Shutdown();

private:
    bool EnsureVAO();
    void ResetHandlesNoDelete();

    ShaderManager* shaders_ = nullptr;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
    GLuint vao_ = 0;
    GLuint cloud_tex_ = 0;
    GLuint godray_tex_ = 0;
};

}  // namespace igfx
