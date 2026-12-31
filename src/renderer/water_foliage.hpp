#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "core/config.hpp"
#include "core/lighting_math.hpp"
#include "hooks/game_bridge.hpp"
#include "renderer/fbo_manager.hpp"
#include "renderer/shader_manager.hpp"

namespace igfx {

/// Milestone 3 water depth-resolve & interactive vegetation pass.
/// Resolves SceneFBO color/depth into TBDR-safe SceneCopy textures before water draws
/// and tracks grass draw scope + wind/proximity uniforms for ShaderKind::Foliage.
/// Must be used on the GL render thread.
class WaterFoliagePass {
public:
    static constexpr int kWaterColorTexUnit = 6;
    static constexpr int kWaterDepthTexUnit = 7;

    struct WaterUniformState {
        float time = 0.0f;
        float wind = 0.0f;
        Vec3 sun_dir{0.0f, 0.0f, 1.0f};
        Vec3 sun_color{1.0f, 0.94f, 0.84f};
        Vec3 ambient_color{0.35f, 0.38f, 0.44f};
        Vec3 fog_color{0.72f, 0.78f, 0.86f};
        Vec3 sky_top{0.28f, 0.48f, 0.82f};
        Vec3 sky_bottom{0.76f, 0.82f, 0.90f};
        Vec3 cam_pos{0.0f, 0.0f, 0.0f};
        float far_clip = 500.0f;
        float water_refraction = 0.0f;
        float water_alpha = 1.0f;
        float has_depth_copy = 0.0f;
        float resolution_x = 1.0f;
        float resolution_y = 1.0f;
        float enabled = 0.0f;
        int color_copy_unit = kWaterColorTexUnit;
        int depth_copy_unit = kWaterDepthTexUnit;
    };

    struct FoliageUniformState {
        bool in_grass_draw = false;
        Vec3 cam_pos{0.0f, 0.0f, 0.0f};
        float wind = 0.0f;
        float wind_strength = 0.0f;
        float proximity_bend = 0.0f;
        Vec3 bend_vec{0.0f, 0.0f, 0.0f};
        float time = 0.0f;
        float enabled = 0.0f;
    };

    WaterFoliagePass() = default;
    ~WaterFoliagePass();

    WaterFoliagePass(const WaterFoliagePass&) = delete;
    WaterFoliagePass& operator=(const WaterFoliagePass&) = delete;
    WaterFoliagePass(WaterFoliagePass&&) = delete;
    WaterFoliagePass& operator=(WaterFoliagePass&&) = delete;

    /// Loads `water/water.frag` and `foliage/wind_sway.glsl` via `shaders` and registers
    /// them as ShaderKind-isolated RQShader hooks (`ShaderKind::Water` and `ShaderKind::Foliage`).
    bool Init(ShaderManager& shaders);

    /// Re-loads external/embedded water & foliage hook snippets into `ShaderManager`.
    bool ReloadHooks();

    /// Resolves `SceneFBO` into `SceneCopy` via `fbos.ResolveSceneForWater()`, binds resolved
    /// color and depth textures onto free high units (6 and 7) while preserving active texture
    /// state, and updates water uniforms (degrading cleanly without depth tinting if resolve fails).
    void OnBeforeWater(FBOManager& fbos, const FrameState& fs, const GraphicsConfig& cfg);

    /// Restores texture bindings on units 6 and 7 saved by `OnBeforeWater`.
    /// Safe to call even if no water textures were bound.
    void RestoreWaterTextureUnits();

    /// Tracks grass draw scope (`CGrassRenderer::DrawTriPlants`) and computes wind +
    /// optional player/vehicle proximity bend uniforms.
    void ApplyGrassState(bool entering, const FrameState& fs, const GraphicsConfig& cfg);

    /// Uploads the latest water uniform state to `program` (silently skipping absent locations).
    void ApplyWaterUniforms(GLuint program) const;

    /// Uploads the latest foliage uniform state to `program` (silently skipping absent locations).
    void ApplyFoliageUniforms(GLuint program) const;

    bool IsInGrassScope() const;
    const WaterUniformState& WaterState() const;
    const FoliageUniformState& FoliageState() const;

    /// Restores any bound texture units and clears ShaderManager M3 hooks.
    void Shutdown();

private:
    ShaderManager* shaders_ = nullptr;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;

    WaterUniformState water_state_{};
    FoliageUniformState foliage_state_{};

    bool units_bound_ = false;
    bool color_unit_bound_ = false;
    bool depth_unit_bound_ = false;
    GLint prev_tex6_ = 0;
    GLint prev_tex7_ = 0;
    bool logged_resolve_fallback_ = false;
};

}  // namespace igfx
