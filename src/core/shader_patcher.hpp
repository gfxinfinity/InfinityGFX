#pragma once

#include <cstdint>
#include <string>

namespace igfx {

enum class ShaderKind {
    Unknown = 0,
    World,
    Vehicle,
    Ped,
    Water,
    Foliage,
    Sky,
};

inline constexpr uint32_t kIgfxFlagFoliage = 1u << 28;
inline constexpr uint32_t kIgfxFlagWater   = 1u << 29;
inline constexpr uint32_t kIgfxFlagSky     = 1u << 30;

struct PatchResult {
    bool patched = false;
    ShaderKind kind = ShaderKind::Unknown;
    std::string vs;
    std::string fs;
};

struct PatchOptions {
    const char* extra_vs_hook = nullptr;
    const char* extra_fs_hook = nullptr;
    const char* water_fs_hook = nullptr;
    const char* foliage_vs_hook = nullptr;
    const char* vehicle_fs_hook = nullptr;
};

/// Returns human-readable name for a ShaderKind ("Unknown", "World", etc.).
const char* ShaderKindName(ShaderKind k);

/// Classifies a RenderWare Mobile ES 1.00 vertex/fragment shader pair.
/// Null-safe on `vs_src` and `fs_src`.
ShaderKind ClassifyShader(uint32_t rq_flags, const char* vs_src, const char* fs_src);

/// Idempotently patches a RenderWare Mobile ES 1.00 shader pair in-place.
/// Preserves `#version` on line 1 and leaves existing attributes/varyings/uniforms verbatim.
PatchResult PatchShaderSource(uint32_t rq_flags, const char* vs_src, const char* fs_src);

/// Idempotently patches a shader pair with optional custom VS/FS hook snippets
/// injected at `/* IGFX_VS_HOOK */` and `/* IGFX_FS_HOOK */` inside `main()`.
PatchResult PatchShaderSource(uint32_t rq_flags,
                              const char* vs_src,
                              const char* fs_src,
                              const PatchOptions& options);

}  // namespace igfx
