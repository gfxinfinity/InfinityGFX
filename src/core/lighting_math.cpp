#include "core/lighting_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace igfx {

namespace {

bool IsFiniteVec3(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 DefaultSunDir() {
    constexpr double kX = 0.4;
    constexpr double kY = 0.35;
    constexpr double kZ = 0.847;
    const double inv_len = 1.0 / std::sqrt(kX * kX + kY * kY + kZ * kZ);
    return Vec3{
        static_cast<float>(kX * inv_len),
        static_cast<float>(kY * inv_len),
        static_cast<float>(kZ * inv_len),
    };
}

Vec3 NormalizeOrZero(Vec3 v) {
    if (!IsFiniteVec3(v)) {
        return Vec3{};
    }
    const double dx = static_cast<double>(v.x);
    const double dy = static_cast<double>(v.y);
    const double dz = static_cast<double>(v.z);
    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(len >= 1e-5)) {
        return Vec3{};
    }
    const double inv_len = 1.0 / len;
    return Vec3{
        static_cast<float>(dx * inv_len),
        static_cast<float>(dy * inv_len),
        static_cast<float>(dz * inv_len),
    };
}

float Dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(Vec3 a, Vec3 b) {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

bool IsValidPointLight(const PointLightData& light) {
    return IsFiniteVec3(light.pos) && IsFiniteVec3(light.color) &&
           std::isfinite(light.radius) && std::isfinite(light.intensity) &&
           light.radius > 0.0f && light.intensity > 0.0f;
}

double DistSq(Vec3 a, Vec3 b) {
    const double dx = static_cast<double>(a.x) - static_cast<double>(b.x);
    const double dy = static_cast<double>(a.y) - static_cast<double>(b.y);
    const double dz = static_cast<double>(a.z) - static_cast<double>(b.z);
    return dx * dx + dy * dy + dz * dz;
}

Mat4 BuildOrtho(float left, float right, float bottom, float top, float z_near, float z_far) {
    Mat4 out;
    const float rl = right - left;
    const float tb = top - bottom;
    const float fn = z_far - z_near;

    out.m[0] = 2.0f / rl;
    out.m[5] = 2.0f / tb;
    out.m[10] = -2.0f / fn;
    out.m[12] = -(right + left) / rl;
    out.m[13] = -(top + bottom) / tb;
    out.m[14] = -(z_far + z_near) / fn;
    out.m[15] = 1.0f;
    return out;
}

Mat4 BuildViewFromBasis(Vec3 right, Vec3 up, Vec3 forward, float tx, float ty, float tz) {
    Mat4 out;
    // Column 0
    out.m[0] = right.x;
    out.m[1] = up.x;
    out.m[2] = -forward.x;
    out.m[3] = 0.0f;
    // Column 1
    out.m[4] = right.y;
    out.m[5] = up.y;
    out.m[6] = -forward.y;
    out.m[7] = 0.0f;
    // Column 2
    out.m[8] = right.z;
    out.m[9] = up.z;
    out.m[10] = -forward.z;
    out.m[11] = 0.0f;
    // Column 3
    out.m[12] = tx;
    out.m[13] = ty;
    out.m[14] = tz;
    out.m[15] = 1.0f;
    return out;
}

}  // namespace

Vec3 SafeNormalizeSunDir(Vec3 raw_sun_dir) {
    if (!IsFiniteVec3(raw_sun_dir)) {
        return DefaultSunDir();
    }
    const double dx = static_cast<double>(raw_sun_dir.x);
    const double dy = static_cast<double>(raw_sun_dir.y);
    const double dz = static_cast<double>(raw_sun_dir.z);
    const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(len) || len < 1e-5) {
        return DefaultSunDir();
    }
    const double inv_len = 1.0 / len;
    return Vec3{
        static_cast<float>(dx * inv_len),
        static_cast<float>(dy * inv_len),
        static_cast<float>(dz * inv_len),
    };
}

std::vector<PointLightData> SelectClosestLights(const std::vector<PointLightData>& all,
                                                Vec3 cam_pos,
                                                std::size_t max_count) {
    if (max_count == 0 || all.empty() || !IsFiniteVec3(cam_pos)) {
        return {};
    }

    struct Candidate {
        double dist_sq;
        std::size_t index;
    };

    std::vector<Candidate> candidates;
    candidates.reserve(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (IsValidPointLight(all[i])) {
            candidates.push_back(Candidate{DistSq(all[i].pos, cam_pos), i});
        }
    }

    if (candidates.empty()) {
        return {};
    }

    const std::size_t keep = std::min(max_count, candidates.size());
    std::partial_sort(candidates.begin(),
                      candidates.begin() + static_cast<std::ptrdiff_t>(keep),
                      candidates.end(),
                      [](const Candidate& a, const Candidate& b) {
                          if (a.dist_sq != b.dist_sq) {
                              return a.dist_sq < b.dist_sq;
                          }
                          return a.index < b.index;
                      });

    std::vector<PointLightData> result;
    result.reserve(keep);
    for (std::size_t i = 0; i < keep; ++i) {
        result.push_back(all[candidates[i].index]);
    }
    return result;
}

Mat4 BuildTexelSnappedShadowVP(Vec3 cam_pos,
                               Vec3 sun_dir,
                               float half_extent,
                               int shadow_res,
                               float z_near,
                               float z_far) {
    const Vec3 safe_cam = IsFiniteVec3(cam_pos) ? cam_pos : Vec3{};
    const Vec3 dir = SafeNormalizeSunDir(sun_dir);
    const float safe_half_extent =
        (std::isfinite(half_extent) && half_extent > 1e-5f) ? half_extent : 50.0f;

    float safe_z_near = std::isfinite(z_near) ? z_near : 1.0f;
    float safe_z_far = std::isfinite(z_far) ? z_far : 200.0f;
    if (std::fabs(safe_z_far - safe_z_near) < 1e-4f) {
        safe_z_near = 1.0f;
        safe_z_far = 200.0f;
    }

    // GTA: SA is Z-up; switch reference up to +Y when sun is near zenith/nadir.
    const Vec3 world_up = (std::fabs(dir.z) > 0.99f) ? Vec3{0.0f, 1.0f, 0.0f}
                                                     : Vec3{0.0f, 0.0f, 1.0f};

    const Vec3 forward = Vec3{-dir.x, -dir.y, -dir.z};
    const Vec3 right = NormalizeOrZero(Cross(forward, world_up));
    const Vec3 up = NormalizeOrZero(Cross(right, forward));

    const int safe_res = std::max(shadow_res, 1);
    const float texel_size = (2.0f * safe_half_extent) / static_cast<float>(safe_res);

    const float proj_right = Dot(safe_cam, right);
    const float proj_up = Dot(safe_cam, up);
    const float proj_dir = Dot(safe_cam, dir);

    const float snapped_right = std::round(proj_right / texel_size) * texel_size;
    const float snapped_up = std::round(proj_up / texel_size) * texel_size;

    // Position light eye at the midpoint of [z_near, z_far] behind snapped_target along +dir.
    const float back_offset = 0.5f * (safe_z_near + safe_z_far);
    const Mat4 look_at = BuildViewFromBasis(
        right, up, forward, -snapped_right, -snapped_up, -(proj_dir + back_offset));
    const Mat4 ortho = BuildOrtho(
        -safe_half_extent, safe_half_extent, -safe_half_extent, safe_half_extent, safe_z_near, safe_z_far);

    return MultiplyMat4(ortho, look_at);
}

Mat4 MultiplyMat4(const Mat4& a, const Mat4& b) {
    Mat4 out;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            out.m[col * 4 + row] = sum;
        }
    }
    return out;
}

Vec3 TransformPoint(const Mat4& mat, Vec3 p) {
    const float x = mat.m[0] * p.x + mat.m[4] * p.y + mat.m[8] * p.z + mat.m[12];
    const float y = mat.m[1] * p.x + mat.m[5] * p.y + mat.m[9] * p.z + mat.m[13];
    const float z = mat.m[2] * p.x + mat.m[6] * p.y + mat.m[10] * p.z + mat.m[14];
    const float w = mat.m[3] * p.x + mat.m[7] * p.y + mat.m[11] * p.z + mat.m[15];

    if (std::fabs(w) > 1e-7f && w != 1.0f) {
        const float inv_w = 1.0f / w;
        return Vec3{x * inv_w, y * inv_w, z * inv_w};
    }
    return Vec3{x, y, z};
}

}  // namespace igfx
