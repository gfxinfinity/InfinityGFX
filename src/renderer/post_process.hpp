#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "core/config.hpp"
#include "hooks/game_bridge.hpp"
#include "renderer/fbo_manager.hpp"
#include "renderer/shader_manager.hpp"

namespace igfx {

/// Milestone 2 post-processing renderer: Dual-Kawase 5-mip bloom pyramid and
/// ACES-lite filmic composite (with classic SA warmth, subtle timecyc haze,
/// optional FXAA, and M5 optional cloud/godray texture hooks).
/// Must be used on the GL render thread.
class PostProcess {
public:
    PostProcess() = default;
    ~PostProcess();

    PostProcess(const PostProcess&) = delete;
    PostProcess& operator=(const PostProcess&) = delete;
    PostProcess(PostProcess&&) = delete;
    PostProcess& operator=(PostProcess&&) = delete;

    /// Binds `shaders` for lazy/hot-reloadable program lookup and prepares GPU state
    /// when an EGL context is current.
    bool Init(ShaderManager& shaders);

    /// Registers optional M5 atmospheric pass textures (`0` = disabled).
    void SetOptionalPasses(GLuint cloud_tex, GLuint godray_tex);

    /// Runs Kawase bloom (when enabled) and composites `fbos.Scene()` to the currently
    /// bound framebuffer inside an RAII `GLStateGuard` using an empty triangle VAO.
    /// Falls back cleanly to direct blit if the composite shader fails to compile.
    void Render(const FBOManager& fbos,
                const FrameState& fs,
                const GraphicsConfig& cfg,
                int backbuffer_w,
                int backbuffer_h);

    /// Same pipeline reading from an explicit scene color texture (used by the
    /// GraphicsThread backbuffer-copy path when GTA:SA runs RenderScene off the GL thread).
    /// When `allow_depth_passes` is false, depth-dependent haze/clouds/godrays are skipped
    /// while Kawase bloom, exposure, warmth, ACES-lite tone mapping, saturation, FXAA,
    /// and dither run normally.
    void RenderFromTexture(GLuint scene_color_tex,
                           int scene_w,
                           int scene_h,
                           const FBOManager& fbos,
                           const FrameState& fs,
                           const GraphicsConfig& cfg,
                           int backbuffer_w,
                           int backbuffer_h,
                           bool allow_depth_passes);

    /// Returns the last compiled GL program IDs (0 means missing/failed compile).
    GLuint LastCompositeProgram() const { return last_composite_prog_; }
    GLuint LastBloomDownProgram() const { return last_bloom_down_prog_; }
    GLuint LastBloomUpProgram() const { return last_bloom_up_prog_; }

    /// Releases owned GL resources (VAO and fallback program) if the owning EGL
    /// context is current, otherwise drops handles safely.
    void Shutdown();

private:
    struct BloomDownUniforms {
        GLuint prog = 0;
        GLint u_tex = -1;
        GLint u_texel_size = -1;
        GLint u_threshold = -1;
        GLint u_is_first_pass = -1;
    };

    struct BloomUpUniforms {
        GLuint prog = 0;
        GLint u_tex = -1;
        GLint u_texel_size = -1;
        GLint u_scatter = -1;
    };

    struct CompositeUniforms {
        GLuint prog = 0;
        GLint u_scene_tex = -1;
        GLint u_bloom_tex = -1;
        GLint u_mist_tex = -1;
        GLint u_depth_tex = -1;
        GLint u_cloud_tex = -1;
        GLint u_godray_tex = -1;
        GLint u_texel_size = -1;
        GLint u_bloom_enabled = -1;
        GLint u_bloom_intensity = -1;
        GLint u_mist_intensity = -1;
        GLint u_tone_mapping = -1;
        GLint u_exposure = -1;
        GLint u_warmth = -1;
        GLint u_saturation = -1;
        GLint u_contrast = -1;
        GLint u_vignette = -1;
        GLint u_split_tone = -1;
        GLint u_fxaa = -1;
        GLint u_has_depth = -1;
        GLint u_has_clouds = -1;
        GLint u_clouds_live = -1;
        GLint u_cloud_steps = -1;
        GLint u_has_godrays = -1;
        GLint u_has_mist = -1;
        GLint u_godrays_strength = -1;
    };

    void ResetHandlesNoDelete();
    bool EnsureVAO(EGLContext cur_ctx);
    bool QuerySceneDepthIsTexture(const FBO& scene);
    void FallbackBlit(const FBOManager& fbos,
                      GLuint target_fbo,
                      int vp_x,
                      int vp_y,
                      int vp_w,
                      int vp_h);
    const BloomDownUniforms& GetDownUniforms(GLuint prog);
    const BloomUpUniforms& GetUpUniforms(GLuint prog);
    const CompositeUniforms& GetCompositeUniforms(GLuint prog);

    ShaderManager* shaders_ = nullptr;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
    GLuint empty_vao_ = 0;

    GLuint cloud_tex_ = 0;
    GLuint godray_tex_ = 0;

    GLuint fallback_prog_ = 0;
    GLint fallback_tex_loc_ = -1;
    bool fallback_failed_ = false;
    GLuint last_composite_prog_ = 0;
    GLuint last_bloom_down_prog_ = 0;
    GLuint last_bloom_up_prog_ = 0;

    GLuint cached_depth_fbo_ = 0;
    GLuint cached_depth_obj_ = 0;
    bool cached_depth_is_tex_ = false;

    BloomDownUniforms down_u_{};
    BloomUpUniforms up_u_{};
    CompositeUniforms comp_u_{};
};

}  // namespace igfx
