#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#include "core/config.hpp"
#include "hooks/game_bridge.hpp"

class IAML;

namespace igfx {

/// Owns the `RQShader::BuildSource` hook, hot-reloadable external GLSL loading with
/// embedded shader fallback, custom GLSL ES program compilation/linking cache, and
/// shared InfinityGFX uniform setters.
class ShaderManager {
public:
    ShaderManager() = default;
    ~ShaderManager();

    ShaderManager(const ShaderManager&) = delete;
    ShaderManager& operator=(const ShaderManager&) = delete;
    ShaderManager(ShaderManager&&) = delete;
    ShaderManager& operator=(ShaderManager&&) = delete;

    /// Hooks `_ZN8RQShader11BuildSourceEjPPKcS2_` in `libGTASA.so` and configures
    /// the external shader override directory for hot-reload.
    /// Null-checked and logs hit/miss cleanly; returns true if the hook installed.
    bool Init(IAML* aml, const std::string& external_shaders_dir);

    /// Loads GLSL text from `<external_shaders_dir>/<rel_path>` first.
    /// If missing or empty/whitespace, logs a warning and falls back cleanly to
    /// `igfx::embedded::Find(rel_path)`. Returns empty string if neither exists.
    std::string LoadShaderText(const char* rel_path);

    /// Returns a cached custom GLES program or compiles & links it from `vert_path` and
    /// `frag_path`. Logs full GLSL info logs on compile/link errors and returns `0`
    /// cleanly without aborting. Must be called on the GL render thread.
    GLuint GetOrBuildProgram(const char* cache_key,
                             const char* vert_path,
                             const char* frag_path);

    /// Deletes all cached custom programs so the next frame rebuilds them from
    /// disk / embedded fallback. Must be called on the GL render thread.
    void ReloadCustomShaders();

    /// Uploads shared `u_igfx*` uniforms to `program` (silently skipping absent ones).
    /// Restores the previously bound program if different.
    void SetSharedUniforms(GLuint program, const FrameState& fs, const GraphicsConfig& cfg);

    /// Fast-path uniform upload for already-bound `program` inside the `glUseProgram` hook.
    /// Returns true if `program` is a patched InfinityGFX shader (`u_igfxEnabled` present).
    /// Never calls `glUseProgram` (zero recursion risk).
    bool SetSharedUniformsIfBound(GLuint program, const FrameState& fs, const GraphicsConfig& cfg);

    /// Sets optional extra GLSL hook snippets injected into patched RQShader stages.
    /// Existing cached patched strings remain alive for RenderWare pointer safety.
    void SetExtraHooks(const char* vs_hook, const char* fs_hook);

    /// Sets M3 ShaderKind-isolated hook snippets:
    /// - `water_fs_hook` is injected ONLY into `ShaderKind::Water` fragment shaders.
    /// - `foliage_vs_hook` is injected ONLY into `ShaderKind::Foliage` vertex shaders.
    void SetWaterFoliageHooks(const char* water_fs_hook, const char* foliage_vs_hook);

    /// Sets the ShaderKind::Vehicle metallic-flake clearcoat fragment hook snippet.
    void SetVehicleHook(const char* vehicle_fs_hook);

    /// Detaches the active `RQShader::BuildSource` handler (hook becomes passthrough)
    /// and deletes cached GL programs if the owning EGL context is current.
    void Shutdown();

    /// Invoked by the RQShader::BuildSource hook trampoline to patch shader sources in-place.
    static void PatchCallbackBridge(uint32_t rq_flags, const char** vs_src, const char** fs_src);

private:
    struct PatchedPair {
        std::string vs;
        std::string fs;
    };

    struct SharedUniformLocs {
        GLint sun_dir = -1;
        GLint sun_color = -1;
        GLint ambient_color = -1;
        GLint fog_color = -1;
        GLint time = -1;
        GLint wind = -1;
        GLint exposure = -1;
        GLint shadow_strength = -1;
        GLint enabled = -1;
        GLint cam_pos = -1;
        GLint sky_top = -1;
        GLint sky_bottom = -1;
        GLint far_clip = -1;
        GLint water_alpha = -1;
        GLint underwaterness = -1;
        GLint sun_glare = -1;
        GLint foggyness_sf = -1;
        GLint heat_haze = -1;
        GLint resolution = -1;
        GLint water_refraction = -1;
        GLint has_depth_copy = -1;
        GLint scene_color_copy = -1;
        GLint scene_depth_copy = -1;
        GLint wind_strength = -1;
        GLint proximity_bend = -1;
    };

    void OnBuildSource(uint32_t rq_flags, const char** vs_src, const char** fs_src);
    void ClearProgramsNoDelete();
    const SharedUniformLocs& GetUniformLocs(GLuint program);

    std::string external_shaders_dir_;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
    std::unordered_map<std::string, GLuint> programs_;
    std::unordered_map<GLuint, SharedUniformLocs> uniform_locs_;

    std::mutex patch_mutex_;
    std::string extra_vs_hook_;
    std::string extra_fs_hook_;
    std::string water_fs_hook_;
    std::string foliage_vs_hook_;
    std::string vehicle_fs_hook_;
    // Node-based map guarantees pointer stability of PatchedPair::vs/fs c_str() across inserts.
    std::unordered_map<std::string, PatchedPair> patched_cache_;

    bool active_ = false;
};

}  // namespace igfx
