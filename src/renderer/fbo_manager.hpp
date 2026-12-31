#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <array>

#include "core/config.hpp"
#include "hooks/gl_hooks.hpp"

namespace igfx {

struct FBO {
    GLuint fbo = 0;
    GLuint color = 0;
    GLuint depth = 0;
    int width = 0;
    int height = 0;
    GLenum color_internal_fmt = 0;
};

/// Owns all offscreen render targets: HDR SceneFBO, TBDR-safe water resolve copy,
/// depth-only ShadowFBO, 5-level bloom pyramid, CloudFBO, and GodRayFBO.
/// Must be used on the GL render thread.
class FBOManager {
public:
    static constexpr int kBloomMipCount = 5;

    FBOManager() = default;
    ~FBOManager();

    FBOManager(const FBOManager&) = delete;
    FBOManager& operator=(const FBOManager&) = delete;
    FBOManager(FBOManager&&) = delete;
    FBOManager& operator=(FBOManager&&) = delete;

    /// Ensures all FBO targets match `(w, h)` and relevant config/capability flags.
    /// Recreates only when dimensions, `hdr_enabled`, `shadow_resolution`, `cloud_scale`,
    /// capabilities, or the owning EGL context changed.
    bool EnsureTargets(int w, int h, const GraphicsConfig& cfg, const GLCaps& caps);

    /// Blits `SceneFBO` color and depth into separate `SceneCopy` read textures using
    /// `glBlitFramebuffer` on ES 3.0+ inside `GLStateGuard` to avoid TBDR read-write hazards.
    /// Returns false if unavailable or incomplete.
    bool ResolveSceneForWater();

    bool IsSceneReady() const;
    bool IsWaterResolveReady() const;
    bool IsShadowReady() const;
    bool IsHDR() const;

    const FBO& Scene() const;
    const FBO& SceneCopy() const;
    const FBO& Shadow() const;
    const FBO& Cloud() const;
    const FBO& GodRay() const;
    const FBO& BloomMip(int i) const;
    int BloomMipCount() const;

    void Destroy();

private:
    void ResetHandlesNoDelete();
    void DestroyFBO(FBO& target, bool depth_is_rbo);

    FBO scene_{};
    FBO scene_copy_{};
    FBO shadow_{};
    FBO cloud_{};
    FBO godray_{};
    std::array<FBO, kBloomMipCount> bloom_mips_{};
    int bloom_mip_count_ = 0;

    bool scene_depth_is_rbo_ = false;
    bool scene_ready_ = false;
    bool water_resolve_ready_ = false;
    bool shadow_ready_ = false;
    bool hdr_active_ = false;

    bool initialized_ = false;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
    int last_w_ = 0;
    int last_h_ = 0;
    bool last_hdr_enabled_ = false;
    int last_shadow_res_ = 0;
    float last_cloud_scale_ = 0.0f;
    int last_major_version_ = 0;
    bool last_has_rgba16f_ = false;
    bool last_has_r11g11b10f_ = false;
    bool last_has_depth_tex_ = false;
    bool last_has_oes_depth24_ = false;
    bool last_has_blit_ = false;
};

}  // namespace igfx
