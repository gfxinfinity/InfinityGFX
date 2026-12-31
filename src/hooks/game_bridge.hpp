#pragma once

#include <functional>
#include <vector>

#include "core/config.hpp"
#include "core/gesture.hpp"
#include "core/lighting_math.hpp"

class IAML;

namespace igfx {

/// Live per-frame snapshot read from GTA: San Andreas v2.10 (arm64-v8a) runtime symbols.
/// Every field falls back to a safe finite default if the corresponding symbol is missing
/// or holds an invalid value.
struct FrameState {
    Vec3 cam_pos;
    Vec3 sun_dir;
    Vec3 sun_color;
    Vec3 ambient_color;
    Vec3 fog_color;
    Vec3 sky_top;
    Vec3 sky_bottom;
    float far_clip = 500.0f;
    float shadow_strength = 0.65f;
    float water_alpha = 1.0f;
    float wind = 0.25f;
    float underwaterness = 0.0f;
    float sun_glare = 0.0f;
    float foggyness_sf = 0.0f;
    float heat_haze = 0.0f;
    float clock_seconds = 0.0f;
    int screen_w = 0;
    int screen_h = 0;
    std::vector<PointLightData> lights;
    bool valid = false;
};

struct GameBridgeCallbacks {
    std::function<void()> on_scene_begin;
    std::function<void()> on_before_water;
    std::function<void()> on_scene_end_before_2d;
    std::function<void(const std::function<void()>& render_casters)> on_shadow_pass;
    std::function<void(bool active)> on_grass_scope;
    std::function<bool(const TouchEvent& ev, int screen_w, int screen_h)> on_touch;
};

/// Installs symbol-resolved hooks against verified GTA: SA v2.10 `.dynsym` exports
/// in `libGTASA.so` and resolves runtime state data pointers.
/// Uses zero hardcoded offsets and never touches FLA 7.6 entity pool limits.
/// Returns true when the core frame boundary hooks (`RenderScene`, `Render2dStuff`)
/// are installed; optional hooks/data symbols degrade cleanly with log warnings.
bool InstallGameBridgeHooks(IAML* aml, GameBridgeCallbacks cbs);

/// Reads live camera, timecycle, weather, cloud, clock, screen, and capped closest
/// point-light state from resolved v2.10 symbols. Null-safe on every symbol.
FrameState CaptureFrameState(const GraphicsConfig& cfg);

/// True while executing inside `CGrassRenderer::DrawTriPlants` on the calling thread.
bool IsInGrassDraw();

/// True while executing inside the shadow caster pass callback on the calling thread.
bool IsInShadowPass();

}  // namespace igfx
