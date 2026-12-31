#pragma once

#include <cstddef>
#include <vector>

namespace igfx {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

/// 4x4 matrix in column-major OpenGL order: `m[col * 4 + row]`.
struct Mat4 {
    float m[16] = {};
};

struct PointLightData {
    Vec3 pos;
    Vec3 color;
    float radius = 0.0f;
    float intensity = 0.0f;
};

/// Normalizes `raw_sun_dir`, rejecting zero/tiny length (< 1e-5f) or NaN/Inf components
/// by returning the normalized default warm angled vector {0.4f, 0.35f, 0.847f}.
Vec3 SafeNormalizeSunDir(Vec3 raw_sun_dir);

/// Filters invalid lights (intensity <= 0, radius <= 0, or any NaN/Inf component) and
/// returns up to `max_count` lights sorted ascending by squared distance to `cam_pos`.
std::vector<PointLightData> SelectClosestLights(const std::vector<PointLightData>& all,
                                                Vec3 cam_pos,
                                                std::size_t max_count);

/// Builds a column-major OpenGL `ortho * lookAt` directional shadow view-projection matrix
/// in GTA: SA Z-up coordinates, snapping `cam_pos` along light-space right/up axes to
/// exact texel increments to prevent shadow edge swimming.
Mat4 BuildTexelSnappedShadowVP(Vec3 cam_pos,
                               Vec3 sun_dir,
                               float half_extent,
                               int shadow_res,
                               float z_near,
                               float z_far);

/// Multiplies two column-major 4x4 matrices (`a * b`).
Mat4 MultiplyMat4(const Mat4& a, const Mat4& b);

/// Transforms a 3D point `(p.x, p.y, p.z, 1.0f)` by `mat` with perspective divide.
Vec3 TransformPoint(const Mat4& mat, Vec3 p);

}  // namespace igfx
