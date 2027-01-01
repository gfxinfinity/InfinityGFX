#pragma once

#include <string>

namespace igfx {

enum class Preset {
    Low = 0,
    Medium = 1,
    High = 2,
};

struct GraphicsConfig {
    Preset preset = Preset::High;

    bool hdr_enabled = true;
    bool bloom_enabled = true;
    float bloom_intensity = 0.35f;  // [0.0f, 2.0f]
    float mist_intensity = 0.75f;   // [0.0f, 2.0f] (wide atmospheric glow)
    bool tone_mapping_enabled = true;
    float exposure = 1.05f;         // [0.25f, 4.0f]
    float warmth = 0.06f;           // [-0.5f, 0.5f]
    float saturation = 1.04f;       // [0.5f, 1.6f]
    float contrast = 0.12f;         // [0.0f, 0.5f] (S-curve strength)
    float vignette = 0.10f;         // [0.0f, 0.5f]
    float bloom_threshold = 0.78f;  // [0.4f, 1.0f]
    float split_tone = 1.0f;        // [0.0f, 2.0f] (cool shadow / warm highlight mix)
    bool fxaa_enabled = true;

    bool shadows_enabled = true;
    int shadow_resolution = 2048;   // 512, 1024, or 2048
    float shadow_distance = 95.0f;  // [20.0f, 200.0f]
    float shadow_strength = 0.65f;  // [0.0f, 1.0f]

    bool water_enabled = true;
    bool water_refraction = true;

    bool foliage_wind_enabled = true;
    float foliage_wind_strength = 1.0f;  // [0.0f, 2.0f]
    bool foliage_proximity_bend = true;

    bool clouds_enabled = true;
    float cloud_scale = 0.5f;       // [0.25f, 0.5f] (presets: 0.25f, 0.35f, 0.5f)
    int cloud_steps = 24;           // 8, 16, or 24

    bool godrays_enabled = true;
    float godrays_strength = 0.55f; // [0.0f, 2.0f]

    int max_point_lights = 16;      // 4, 8, or 16
    int menu_toggle_fingers = 3;    // [2, 5]
};

/// Returns a preset tuned for Oppo Find X9s (High = 60 FPS default).
GraphicsConfig MakePreset(Preset p);

/// Returns "Low", "Medium", or "High".
const char* PresetName(Preset p);

/// Serializes all configuration fields into an [InfinityGFX] INI section.
std::string SerializeConfig(const GraphicsConfig& cfg);

/// Parses INI overrides into `out`.
/// Missing fields preserve their existing values in `out` so partial overrides work cleanly.
/// Out-of-range numeric values are clamped/snapped to allowed bounds.
/// Records malformed lines/values in `*err` (when non-null) and returns true only if no
/// syntax or invalid-value errors were encountered.
bool ParseConfig(const std::string& ini, GraphicsConfig& out, std::string* err = nullptr);

}  // namespace igfx
