#include "test_harness.hpp"
#include "core/lighting_math.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace {

float VecLength(igfx::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

bool AllFinite(const igfx::Mat4& mat) {
    for (float v : mat.m) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    return true;
}

igfx::Vec3 CrossVec(igfx::Vec3 a, igfx::Vec3 b) {
    return igfx::Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

igfx::Vec3 NormalizeVec(igfx::Vec3 v) {
    const float len = VecLength(v);
    return igfx::Vec3{v.x / len, v.y / len, v.z / len};
}

}  // namespace

IGFX_TEST(SafeNormalizeSunDirNormalizesValidVector) {
    const igfx::Vec3 n = igfx::SafeNormalizeSunDir(igfx::Vec3{3.0f, 4.0f, 12.0f});
    IGFX_EXPECT_NEAR(VecLength(n), 1.0f, 1e-5f);
    IGFX_EXPECT_NEAR(n.x, 3.0f / 13.0f, 1e-5f);
    IGFX_EXPECT_NEAR(n.y, 4.0f / 13.0f, 1e-5f);
    IGFX_EXPECT_NEAR(n.z, 12.0f / 13.0f, 1e-5f);

    const igfx::Vec3 huge = igfx::SafeNormalizeSunDir(igfx::Vec3{1e25f, 0.0f, 0.0f});
    IGFX_EXPECT_NEAR(VecLength(huge), 1.0f, 1e-5f);
    IGFX_EXPECT_NEAR(huge.x, 1.0f, 1e-5f);
}

IGFX_TEST(SafeNormalizeSunDirHandlesZeroAndNonFiniteSafely) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    const igfx::Vec3 expected_default = NormalizeVec(igfx::Vec3{0.4f, 0.35f, 0.847f});

    const igfx::Vec3 inputs[] = {
        igfx::Vec3{0.0f, 0.0f, 0.0f},
        igfx::Vec3{1e-6f, -1e-6f, 0.0f},
        igfx::Vec3{nan, 0.0f, 1.0f},
        igfx::Vec3{0.0f, inf, 1.0f},
        igfx::Vec3{0.0f, 1.0f, -inf},
    };

    for (const igfx::Vec3& raw : inputs) {
        const igfx::Vec3 out = igfx::SafeNormalizeSunDir(raw);
        IGFX_EXPECT_TRUE(std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z));
        IGFX_EXPECT_NEAR(VecLength(out), 1.0f, 1e-5f);
        IGFX_EXPECT_NEAR(out.x, expected_default.x, 1e-5f);
        IGFX_EXPECT_NEAR(out.y, expected_default.y, 1e-5f);
        IGFX_EXPECT_NEAR(out.z, expected_default.z, 1e-5f);
    }
}

IGFX_TEST(SelectClosestLightsReturnsClosestInDistanceOrder) {
    const igfx::Vec3 cam{10.0f, 20.0f, 5.0f};
    const std::vector<igfx::PointLightData> lights = {
        igfx::PointLightData{{30.0f, 20.0f, 5.0f}, {1.0f, 0.0f, 0.0f}, 10.0f, 1.0f},  // d=20
        igfx::PointLightData{{12.0f, 20.0f, 5.0f}, {0.0f, 1.0f, 0.0f}, 10.0f, 1.0f},  // d=2
        igfx::PointLightData{{10.0f, 25.0f, 5.0f}, {0.0f, 0.0f, 1.0f}, 10.0f, 1.0f},  // d=5
        igfx::PointLightData{{11.0f, 20.0f, 5.0f}, {1.0f, 1.0f, 0.0f}, 10.0f, 1.0f},  // d=1
        igfx::PointLightData{{10.0f, 20.0f, 14.0f}, {1.0f, 0.0f, 1.0f}, 10.0f, 1.0f}, // d=9
    };

    const auto selected = igfx::SelectClosestLights(lights, cam, 3);
    IGFX_EXPECT_EQ(selected.size(), std::size_t(3));
    IGFX_EXPECT_NEAR(selected[0].pos.x, 11.0f, 1e-5f);
    IGFX_EXPECT_NEAR(selected[1].pos.x, 12.0f, 1e-5f);
    IGFX_EXPECT_NEAR(selected[2].pos.y, 25.0f, 1e-5f);

    const auto all_valid = igfx::SelectClosestLights(lights, cam, 16);
    IGFX_EXPECT_EQ(all_valid.size(), std::size_t(5));
}

IGFX_TEST(SelectClosestLightsFiltersInvalidAndNonFinite) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const igfx::Vec3 cam{0.0f, 0.0f, 0.0f};

    const std::vector<igfx::PointLightData> lights = {
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 5.0f, 0.0f},   // zero intensity
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 5.0f, -2.0f},  // negative intensity
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 0.0f, 1.0f},   // zero radius
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, -3.0f, 1.0f},  // negative radius
        igfx::PointLightData{{nan, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 5.0f, 1.0f},   // NaN pos
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, inf, 1.0f}, 5.0f, 1.0f},    // Inf color
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, nan, 1.0f},    // NaN radius
        igfx::PointLightData{{1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 5.0f, inf},    // Inf intensity
        igfx::PointLightData{{8.0f, 0.0f, 0.0f}, {0.5f, 0.6f, 0.7f}, 12.0f, 0.8f},  // valid
    };

    const auto selected = igfx::SelectClosestLights(lights, cam, 8);
    IGFX_EXPECT_EQ(selected.size(), std::size_t(1));
    IGFX_EXPECT_NEAR(selected[0].pos.x, 8.0f, 1e-5f);
    IGFX_EXPECT_NEAR(selected[0].intensity, 0.8f, 1e-5f);
}

IGFX_TEST(SelectClosestLightsHandlesZeroMaxAndEmptyInput) {
    const igfx::Vec3 cam{0.0f, 0.0f, 0.0f};
    const std::vector<igfx::PointLightData> empty;
    IGFX_EXPECT_EQ(igfx::SelectClosestLights(empty, cam, 4).size(), std::size_t(0));
    IGFX_EXPECT_EQ(igfx::SelectClosestLights(empty, cam, 0).size(), std::size_t(0));

    const std::vector<igfx::PointLightData> one = {
        igfx::PointLightData{{2.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, 5.0f, 1.0f},
    };
    IGFX_EXPECT_EQ(igfx::SelectClosestLights(one, cam, 0).size(), std::size_t(0));
}

IGFX_TEST(BuildTexelSnappedShadowVPHandlesZenithSunAndBounds) {
    const igfx::Mat4 zenith_vp = igfx::BuildTexelSnappedShadowVP(
        igfx::Vec3{0.0f, 0.0f, 0.0f},
        igfx::Vec3{0.0f, 0.0f, 1.0f},
        50.0f,
        1024,
        1.0f,
        201.0f);
    IGFX_EXPECT_TRUE(AllFinite(zenith_vp));

    // Origin sits at NDC (0, 0, 0) and frustum corners map into [-1, +1].
    const igfx::Vec3 ndc_origin = igfx::TransformPoint(zenith_vp, igfx::Vec3{0.0f, 0.0f, 0.0f});
    IGFX_EXPECT_NEAR(ndc_origin.x, 0.0f, 1e-5f);
    IGFX_EXPECT_NEAR(ndc_origin.y, 0.0f, 1e-5f);
    IGFX_EXPECT_NEAR(ndc_origin.z, 0.0f, 1e-5f);

    const igfx::Vec3 ndc_top = igfx::TransformPoint(zenith_vp, igfx::Vec3{50.0f, -50.0f, 100.0f});
    IGFX_EXPECT_NEAR(ndc_top.x, 1.0f, 1e-5f);
    IGFX_EXPECT_NEAR(ndc_top.y, -1.0f, 1e-5f);
    IGFX_EXPECT_NEAR(ndc_top.z, -1.0f, 1e-5f);

    // Nadir and near-zenith should also remain finite.
    IGFX_EXPECT_TRUE(AllFinite(igfx::BuildTexelSnappedShadowVP(
        igfx::Vec3{10.0f, 20.0f, 30.0f}, igfx::Vec3{0.0f, 0.0f, -1.0f}, 40.0f, 512, -100.0f, 100.0f)));
    IGFX_EXPECT_TRUE(AllFinite(igfx::BuildTexelSnappedShadowVP(
        igfx::Vec3{10.0f, 20.0f, 30.0f}, igfx::Vec3{0.01f, 0.01f, 1.0f}, 40.0f, 0, 1.0f, 1.0f)));
}

IGFX_TEST(BuildTexelSnappedShadowVPSnapsSubTexelCameraMoves) {
    const igfx::Vec3 raw_sun{0.4f, 0.35f, 0.847f};
    const igfx::Vec3 dir = igfx::SafeNormalizeSunDir(raw_sun);
    const igfx::Vec3 forward{-dir.x, -dir.y, -dir.z};
    const igfx::Vec3 world_up{0.0f, 0.0f, 1.0f};
    const igfx::Vec3 right = NormalizeVec(CrossVec(forward, world_up));
    const igfx::Vec3 up = NormalizeVec(CrossVec(right, forward));

    const float half_extent = 50.0f;
    const int shadow_res = 1024;
    const float texel_size = (2.0f * half_extent) / static_cast<float>(shadow_res);

    // Start on an exact texel grid intersection in light space, then shift by a sub-texel offset.
    const igfx::Vec3 base_cam{
        right.x * (10.0f * texel_size) + up.x * (-20.0f * texel_size) + dir.x * 15.0f,
        right.y * (10.0f * texel_size) + up.y * (-20.0f * texel_size) + dir.y * 15.0f,
        right.z * (10.0f * texel_size) + up.z * (-20.0f * texel_size) + dir.z * 15.0f,
    };
    const igfx::Vec3 sub_texel_cam{
        base_cam.x + right.x * (0.23f * texel_size) - up.x * (0.31f * texel_size),
        base_cam.y + right.y * (0.23f * texel_size) - up.y * (0.31f * texel_size),
        base_cam.z + right.z * (0.23f * texel_size) - up.z * (0.31f * texel_size),
    };

    const igfx::Mat4 vp_a = igfx::BuildTexelSnappedShadowVP(
        base_cam, raw_sun, half_extent, shadow_res, 1.0f, 250.0f);
    const igfx::Mat4 vp_b = igfx::BuildTexelSnappedShadowVP(
        sub_texel_cam, raw_sun, half_extent, shadow_res, 1.0f, 250.0f);

    for (int i = 0; i < 16; ++i) {
        IGFX_EXPECT_NEAR(vp_a.m[i], vp_b.m[i], 1e-5f);
    }

    // Moving by a full texel along light-space right must step the shadow matrix by 1 texel.
    const igfx::Vec3 full_texel_cam{
        base_cam.x + right.x * texel_size,
        base_cam.y + right.y * texel_size,
        base_cam.z + right.z * texel_size,
    };
    const igfx::Mat4 vp_c = igfx::BuildTexelSnappedShadowVP(
        full_texel_cam, raw_sun, half_extent, shadow_res, 1.0f, 250.0f);
    IGFX_EXPECT_NEAR(vp_a.m[12] - vp_c.m[12], 2.0f / static_cast<float>(shadow_res), 1e-5f);
}

IGFX_TEST(MultiplyMat4AndTransformPoint) {
    igfx::Mat4 translate;
    translate.m[0] = 1.0f;
    translate.m[5] = 1.0f;
    translate.m[10] = 1.0f;
    translate.m[15] = 1.0f;
    translate.m[12] = 10.0f;
    translate.m[13] = -4.0f;
    translate.m[14] = 2.0f;

    igfx::Mat4 scale;
    scale.m[0] = 2.0f;
    scale.m[5] = 3.0f;
    scale.m[10] = 4.0f;
    scale.m[15] = 1.0f;

    const igfx::Mat4 trs = igfx::MultiplyMat4(translate, scale);
    const igfx::Vec3 p = igfx::TransformPoint(trs, igfx::Vec3{1.0f, 2.0f, 3.0f});
    IGFX_EXPECT_NEAR(p.x, 12.0f, 1e-5f);
    IGFX_EXPECT_NEAR(p.y, 2.0f, 1e-5f);
    IGFX_EXPECT_NEAR(p.z, 14.0f, 1e-5f);
}
