#include "test_harness.hpp"
#include "core/config.hpp"

#include <string>

namespace {

void ExpectConfigsEqual(const igfx::GraphicsConfig& a, const igfx::GraphicsConfig& b) {
    IGFX_EXPECT_EQ(static_cast<int>(a.preset), static_cast<int>(b.preset));
    IGFX_EXPECT_EQ(a.hdr_enabled, b.hdr_enabled);
    IGFX_EXPECT_EQ(a.bloom_enabled, b.bloom_enabled);
    IGFX_EXPECT_NEAR(a.bloom_intensity, b.bloom_intensity, 1e-5);
    IGFX_EXPECT_EQ(a.tone_mapping_enabled, b.tone_mapping_enabled);
    IGFX_EXPECT_NEAR(a.exposure, b.exposure, 1e-5);
    IGFX_EXPECT_NEAR(a.warmth, b.warmth, 1e-5);
    IGFX_EXPECT_NEAR(a.saturation, b.saturation, 1e-5);
    IGFX_EXPECT_EQ(a.fxaa_enabled, b.fxaa_enabled);
    IGFX_EXPECT_EQ(a.shadows_enabled, b.shadows_enabled);
    IGFX_EXPECT_EQ(a.shadow_resolution, b.shadow_resolution);
    IGFX_EXPECT_NEAR(a.shadow_distance, b.shadow_distance, 1e-5);
    IGFX_EXPECT_NEAR(a.shadow_strength, b.shadow_strength, 1e-5);
    IGFX_EXPECT_EQ(a.water_enabled, b.water_enabled);
    IGFX_EXPECT_EQ(a.water_refraction, b.water_refraction);
    IGFX_EXPECT_EQ(a.foliage_wind_enabled, b.foliage_wind_enabled);
    IGFX_EXPECT_NEAR(a.foliage_wind_strength, b.foliage_wind_strength, 1e-5);
    IGFX_EXPECT_EQ(a.foliage_proximity_bend, b.foliage_proximity_bend);
    IGFX_EXPECT_EQ(a.clouds_enabled, b.clouds_enabled);
    IGFX_EXPECT_NEAR(a.cloud_scale, b.cloud_scale, 1e-5);
    IGFX_EXPECT_EQ(a.cloud_steps, b.cloud_steps);
    IGFX_EXPECT_EQ(a.godrays_enabled, b.godrays_enabled);
    IGFX_EXPECT_NEAR(a.godrays_strength, b.godrays_strength, 1e-5);
    IGFX_EXPECT_EQ(a.max_point_lights, b.max_point_lights);
    IGFX_EXPECT_EQ(a.menu_toggle_fingers, b.menu_toggle_fingers);
}

}  // namespace

IGFX_TEST(ConfigPresetDefaults) {
    const igfx::GraphicsConfig high = igfx::MakePreset(igfx::Preset::High);
    IGFX_EXPECT_EQ(std::string(igfx::PresetName(high.preset)), std::string("High"));
    IGFX_EXPECT_TRUE(high.hdr_enabled);
    IGFX_EXPECT_TRUE(high.bloom_enabled);
    IGFX_EXPECT_NEAR(high.bloom_intensity, 0.35f, 1e-5);
    IGFX_EXPECT_TRUE(high.tone_mapping_enabled);
    IGFX_EXPECT_NEAR(high.exposure, 1.05f, 1e-5);
    IGFX_EXPECT_NEAR(high.warmth, 0.06f, 1e-5);
    IGFX_EXPECT_NEAR(high.saturation, 1.04f, 1e-5);
    IGFX_EXPECT_TRUE(high.fxaa_enabled);
    IGFX_EXPECT_TRUE(high.shadows_enabled);
    IGFX_EXPECT_EQ(high.shadow_resolution, 2048);
    IGFX_EXPECT_NEAR(high.shadow_distance, 95.0f, 1e-5);
    IGFX_EXPECT_NEAR(high.shadow_strength, 0.65f, 1e-5);
    IGFX_EXPECT_TRUE(high.water_enabled);
    IGFX_EXPECT_TRUE(high.water_refraction);
    IGFX_EXPECT_TRUE(high.foliage_wind_enabled);
    IGFX_EXPECT_NEAR(high.foliage_wind_strength, 1.0f, 1e-5);
    IGFX_EXPECT_TRUE(high.foliage_proximity_bend);
    IGFX_EXPECT_TRUE(high.clouds_enabled);
    IGFX_EXPECT_NEAR(high.cloud_scale, 0.5f, 1e-5);
    IGFX_EXPECT_EQ(high.cloud_steps, 24);
    IGFX_EXPECT_TRUE(high.godrays_enabled);
    IGFX_EXPECT_NEAR(high.godrays_strength, 0.55f, 1e-5);
    IGFX_EXPECT_EQ(high.max_point_lights, 16);
    IGFX_EXPECT_EQ(high.menu_toggle_fingers, 3);

    const igfx::GraphicsConfig med = igfx::MakePreset(igfx::Preset::Medium);
    IGFX_EXPECT_EQ(std::string(igfx::PresetName(med.preset)), std::string("Medium"));
    IGFX_EXPECT_TRUE(med.hdr_enabled);
    IGFX_EXPECT_NEAR(med.bloom_intensity, 0.30f, 1e-5);
    IGFX_EXPECT_TRUE(med.fxaa_enabled);
    IGFX_EXPECT_EQ(med.shadow_resolution, 1024);
    IGFX_EXPECT_NEAR(med.shadow_distance, 70.0f, 1e-5);
    IGFX_EXPECT_TRUE(med.water_refraction);
    IGFX_EXPECT_TRUE(!med.foliage_proximity_bend);
    IGFX_EXPECT_NEAR(med.cloud_scale, 0.35f, 1e-5);
    IGFX_EXPECT_EQ(med.cloud_steps, 16);
    IGFX_EXPECT_NEAR(med.godrays_strength, 0.40f, 1e-5);
    IGFX_EXPECT_EQ(med.max_point_lights, 8);

    const igfx::GraphicsConfig low = igfx::MakePreset(igfx::Preset::Low);
    IGFX_EXPECT_EQ(std::string(igfx::PresetName(low.preset)), std::string("Low"));
    IGFX_EXPECT_TRUE(!low.hdr_enabled);
    IGFX_EXPECT_TRUE(!low.bloom_enabled);
    IGFX_EXPECT_TRUE(!low.fxaa_enabled);
    IGFX_EXPECT_TRUE(low.shadows_enabled);
    IGFX_EXPECT_EQ(low.shadow_resolution, 512);
    IGFX_EXPECT_NEAR(low.shadow_distance, 45.0f, 1e-5);
    IGFX_EXPECT_TRUE(!low.water_refraction);
    IGFX_EXPECT_TRUE(!low.foliage_proximity_bend);
    IGFX_EXPECT_TRUE(low.clouds_enabled);
    IGFX_EXPECT_NEAR(low.cloud_scale, 0.25f, 1e-5);
    IGFX_EXPECT_EQ(low.cloud_steps, 8);
    IGFX_EXPECT_TRUE(!low.godrays_enabled);
    IGFX_EXPECT_EQ(low.max_point_lights, 4);
}

IGFX_TEST(ConfigSerializeParseRoundTrip) {
    const igfx::Preset presets[] = {
        igfx::Preset::Low,
        igfx::Preset::Medium,
        igfx::Preset::High,
    };

    for (igfx::Preset p : presets) {
        const igfx::GraphicsConfig expected = igfx::MakePreset(p);
        const std::string ini = igfx::SerializeConfig(expected);

        // Start from a deliberately different preset to ensure every field is restored.
        igfx::GraphicsConfig parsed =
            igfx::MakePreset(p == igfx::Preset::Low ? igfx::Preset::High : igfx::Preset::Low);
        std::string err;
        IGFX_EXPECT_TRUE(igfx::ParseConfig(ini, parsed, &err));
        IGFX_EXPECT_TRUE(err.empty());
        ExpectConfigsEqual(expected, parsed);
    }
}

IGFX_TEST(ConfigCommentsWhitespaceAndPartialOverride) {
    const std::string ini =
        "\r\n"
        "  # Full-line hash comment\r\n"
        "  ; Semicolon comment\r\n"
        "  [InfinityGFX]  \r\n"
        "  hdr_enabled = YES \r\n"
        "  BLOOM_ENABLED = 0\r\n"
        "  fxaa_enabled = FaLsE\r\n"
        "  water_refraction = 1\r\n"
        "  exposure = 1.75  \r\n"
        "  menu_toggle_fingers = 4\r\n";

    igfx::GraphicsConfig out = igfx::MakePreset(igfx::Preset::Low);
    std::string err;
    IGFX_EXPECT_TRUE(igfx::ParseConfig(ini, out, &err));
    IGFX_EXPECT_TRUE(err.empty());

    // Overridden fields
    IGFX_EXPECT_TRUE(out.hdr_enabled);
    IGFX_EXPECT_TRUE(!out.bloom_enabled);
    IGFX_EXPECT_TRUE(!out.fxaa_enabled);
    IGFX_EXPECT_TRUE(out.water_refraction);
    IGFX_EXPECT_NEAR(out.exposure, 1.75f, 1e-5);
    IGFX_EXPECT_EQ(out.menu_toggle_fingers, 4);

    // Untouched Low preset fields must remain intact
    IGFX_EXPECT_EQ(static_cast<int>(out.preset), static_cast<int>(igfx::Preset::Low));
    IGFX_EXPECT_EQ(out.shadow_resolution, 512);
    IGFX_EXPECT_NEAR(out.shadow_distance, 45.0f, 1e-5);
    IGFX_EXPECT_NEAR(out.cloud_scale, 0.25f, 1e-5);
    IGFX_EXPECT_EQ(out.cloud_steps, 8);
    IGFX_EXPECT_EQ(out.max_point_lights, 4);
    IGFX_EXPECT_NEAR(out.warmth, 0.06f, 1e-5);
    IGFX_EXPECT_NEAR(out.saturation, 1.04f, 1e-5);
}

IGFX_TEST(ConfigClampingAndCorruptedValues) {
    const std::string ini =
        "shadow_resolution=9999\n"
        "cloud_steps=13\n"
        "max_point_lights=100\n"
        "cloud_scale=0.10\n"
        "exposure=-5\n"
        "warmth=2.5\n"
        "saturation=10.0\n"
        "bloom_intensity=-1.0\n"
        "shadow_distance=500.0\n"
        "shadow_strength=3.0\n"
        "foliage_wind_strength=-0.2\n"
        "godrays_strength=9.0\n"
        "menu_toggle_fingers=9\n"
        "bloom_enabled=maybe\n"
        "preset=ultra\n"
        "exposure=NaN\n"
        "malformed_line_without_equals\n";

    igfx::GraphicsConfig out = igfx::MakePreset(igfx::Preset::High);
    std::string err;
    IGFX_EXPECT_TRUE(!igfx::ParseConfig(ini, out, &err));
    IGFX_EXPECT_TRUE(!err.empty());

    // Snapped and clamped values
    IGFX_EXPECT_EQ(out.shadow_resolution, 2048);
    IGFX_EXPECT_EQ(out.cloud_steps, 16);
    IGFX_EXPECT_EQ(out.max_point_lights, 16);
    IGFX_EXPECT_NEAR(out.cloud_scale, 0.25f, 1e-5);
    IGFX_EXPECT_NEAR(out.exposure, 0.25f, 1e-5);  // NaN skipped, -5 clamped to 0.25f
    IGFX_EXPECT_NEAR(out.warmth, 0.5f, 1e-5);
    IGFX_EXPECT_NEAR(out.saturation, 1.6f, 1e-5);
    IGFX_EXPECT_NEAR(out.bloom_intensity, 0.0f, 1e-5);
    IGFX_EXPECT_NEAR(out.shadow_distance, 200.0f, 1e-5);
    IGFX_EXPECT_NEAR(out.shadow_strength, 1.0f, 1e-5);
    IGFX_EXPECT_NEAR(out.foliage_wind_strength, 0.0f, 1e-5);
    IGFX_EXPECT_NEAR(out.godrays_strength, 2.0f, 1e-5);
    IGFX_EXPECT_EQ(out.menu_toggle_fingers, 5);

    // Invalid non-numeric values preserve prior High values
    IGFX_EXPECT_TRUE(out.bloom_enabled);
    IGFX_EXPECT_EQ(static_cast<int>(out.preset), static_cast<int>(igfx::Preset::High));
}
