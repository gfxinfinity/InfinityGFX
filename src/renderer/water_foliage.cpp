#include "renderer/water_foliage.hpp"

#include <mod/logger.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace igfx {

namespace {

void UploadFloatIfPresent(GLuint program, const char* name, float value) {
    const GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glUniform1f(loc, value);
    }
}

void UploadIntIfPresent(GLuint program, const char* name, int value) {
    const GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glUniform1i(loc, value);
    }
}

void UploadVec2IfPresent(GLuint program, const char* name, float x, float y) {
    const GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glUniform2f(loc, x, y);
    }
}

void UploadVec3IfPresent(GLuint program, const char* name, const Vec3& v) {
    const GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glUniform3f(loc, v.x, v.y, v.z);
    }
}

float SanitizeFinite(float v, float fallback) {
    return std::isfinite(v) ? v : fallback;
}

}  // namespace

WaterFoliagePass::~WaterFoliagePass() {
    Shutdown();
}

bool WaterFoliagePass::Init(ShaderManager& shaders) {
    shaders_ = &shaders;
    logged_resolve_fallback_ = false;
    return ReloadHooks();
}

bool WaterFoliagePass::ReloadHooks() {
    if (!shaders_) {
        return false;
    }

    const std::string water_hook = shaders_->LoadShaderText("water/water.frag");
    const std::string foliage_hook = shaders_->LoadShaderText("foliage/wind_sway.glsl");

    shaders_->SetWaterFoliageHooks(
        water_hook.empty() ? nullptr : water_hook.c_str(),
        foliage_hook.empty() ? nullptr : foliage_hook.c_str());

    if (logger) {
        logger->Info("WaterFoliagePass: hooks loaded (water=%zu bytes, foliage=%zu bytes)",
                     water_hook.size(),
                     foliage_hook.size());
    }

    return !water_hook.empty() && !foliage_hook.empty();
}

void WaterFoliagePass::OnBeforeWater(FBOManager& fbos,
                                     const FrameState& fs,
                                     const GraphicsConfig& cfg) {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != owner_ctx_) {
        units_bound_ = false;
        color_unit_bound_ = false;
        depth_unit_bound_ = false;
        prev_tex6_ = 0;
        prev_tex7_ = 0;
        owner_ctx_ = cur_ctx;
    }

    int res_w = fs.screen_w;
    int res_h = fs.screen_h;
    if (fbos.IsSceneReady() && fbos.Scene().width > 0 && fbos.Scene().height > 0) {
        res_w = fbos.Scene().width;
        res_h = fbos.Scene().height;
    }

    water_state_.time = SanitizeFinite(fs.clock_seconds, 0.0f);
    water_state_.wind = std::clamp(SanitizeFinite(fs.wind, 0.25f), 0.0f, 4.0f);
    water_state_.sun_dir = SafeNormalizeSunDir(fs.sun_dir);
    water_state_.sun_color = fs.sun_color;
    water_state_.ambient_color = fs.ambient_color;
    water_state_.fog_color = fs.fog_color;
    water_state_.sky_top = fs.sky_top;
    water_state_.sky_bottom = fs.sky_bottom;
    water_state_.cam_pos = fs.cam_pos;
    water_state_.far_clip = std::max(SanitizeFinite(fs.far_clip, 500.0f), 50.0f);
    water_state_.water_alpha = std::clamp(SanitizeFinite(fs.water_alpha, 1.0f), 0.0f, 1.0f);
    water_state_.has_depth_copy = 0.0f;
    water_state_.water_refraction = 0.0f;
    water_state_.resolution_x = static_cast<float>(std::max(1, res_w));
    water_state_.resolution_y = static_cast<float>(std::max(1, res_h));
    water_state_.enabled = cfg.water_enabled ? 1.0f : 0.0f;
    water_state_.color_copy_unit = kWaterColorTexUnit;
    water_state_.depth_copy_unit = kWaterDepthTexUnit;

    if (!cfg.water_enabled || cur_ctx == EGL_NO_CONTEXT) {
        return;
    }

    // TBDR safety: always resolve SceneFBO into separate SceneCopy textures before reading.
    const bool resolved = fbos.ResolveSceneForWater();
    const FBO& copy = fbos.SceneCopy();
    const bool has_color_copy =
        resolved && fbos.IsWaterResolveReady() && copy.color != 0 &&
        copy.width > 0 && copy.height > 0;
    const bool has_depth_copy = has_color_copy && (copy.depth != 0);

    if (!has_depth_copy) {
        if (!logged_resolve_fallback_ && logger) {
            logger->Warn(
                "WaterFoliagePass: SceneCopy resolve unavailable (resolved=%d ready=%d color=%u depth=%u); "
                "degrading water without depth absorption/refraction",
                resolved ? 1 : 0,
                fbos.IsWaterResolveReady() ? 1 : 0,
                static_cast<unsigned int>(copy.color),
                static_cast<unsigned int>(copy.depth));
            logged_resolve_fallback_ = true;
        }
    } else {
        water_state_.resolution_x = static_cast<float>(copy.width);
        water_state_.resolution_y = static_cast<float>(copy.height);
        water_state_.has_depth_copy = 1.0f;
        water_state_.water_refraction = cfg.water_refraction ? 1.0f : 0.0f;

        GLint max_units = 8;
        glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_units);
        if (max_units > kWaterDepthTexUnit) {
            GLint prev_active = GL_TEXTURE0;
            glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
            if (prev_active < GL_TEXTURE0) {
                prev_active = GL_TEXTURE0;
            }

            if (!units_bound_) {
                glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterColorTexUnit));
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex6_);
                glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterDepthTexUnit));
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex7_);
                units_bound_ = true;
            }

            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterColorTexUnit));
            glBindTexture(GL_TEXTURE_2D, copy.color);
            color_unit_bound_ = true;

            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterDepthTexUnit));
            glBindTexture(GL_TEXTURE_2D, copy.depth);
            depth_unit_bound_ = true;

            glActiveTexture(static_cast<GLenum>(prev_active));
        } else {
            water_state_.has_depth_copy = 0.0f;
            water_state_.water_refraction = 0.0f;
        }
    }

    GLint cur_prog = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &cur_prog);
    if (cur_prog > 0) {
        ApplyWaterUniforms(static_cast<GLuint>(cur_prog));
    }
}

void WaterFoliagePass::RestoreWaterTextureUnits() {
    if (!units_bound_) {
        return;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && cur_ctx == owner_ctx_) {
        GLint prev_active = GL_TEXTURE0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
        if (prev_active < GL_TEXTURE0) {
            prev_active = GL_TEXTURE0;
        }

        if (color_unit_bound_) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterColorTexUnit));
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex6_));
        }
        if (depth_unit_bound_) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kWaterDepthTexUnit));
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex7_));
        }
        glActiveTexture(static_cast<GLenum>(prev_active));
    }

    units_bound_ = false;
    color_unit_bound_ = false;
    depth_unit_bound_ = false;
    prev_tex6_ = 0;
    prev_tex7_ = 0;
}

void WaterFoliagePass::ApplyGrassState(bool entering,
                                       const FrameState& fs,
                                       const GraphicsConfig& cfg) {
    foliage_state_.in_grass_draw = entering;
    foliage_state_.cam_pos = fs.cam_pos;
    foliage_state_.time = SanitizeFinite(fs.clock_seconds, 0.0f);
    foliage_state_.wind =
        cfg.foliage_wind_enabled ? std::clamp(SanitizeFinite(fs.wind, 0.25f), 0.0f, 4.0f) : 0.0f;
    foliage_state_.wind_strength =
        cfg.foliage_wind_enabled ? std::clamp(cfg.foliage_wind_strength, 0.0f, 2.0f) : 0.0f;
    foliage_state_.proximity_bend =
        (entering && cfg.foliage_wind_enabled && cfg.foliage_proximity_bend) ? 1.0f : 0.0f;
    foliage_state_.enabled = (entering && cfg.foliage_wind_enabled) ? 1.0f : 0.0f;

    // Compute smooth wind + proximity bend direction vector for diagnostics/uniforms.
    const float angle = foliage_state_.time * 0.45f;
    const float mag = foliage_state_.wind * foliage_state_.wind_strength;
    foliage_state_.bend_vec = {
        std::cos(angle) * mag,
        std::sin(angle) * mag * 0.6f,
        0.0f,
    };

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return;
    }

    GLint cur_prog = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &cur_prog);
    if (cur_prog > 0) {
        ApplyFoliageUniforms(static_cast<GLuint>(cur_prog));
    }
}

void WaterFoliagePass::ApplyWaterUniforms(GLuint program) const {
    if (program == 0 || eglGetCurrentContext() == EGL_NO_CONTEXT) {
        return;
    }

    GLint prev_prog = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    const bool switched = (static_cast<GLuint>(prev_prog) != program);
    if (switched) {
        glUseProgram(program);
    }

    UploadFloatIfPresent(program, "u_igfxTime", water_state_.time);
    UploadFloatIfPresent(program, "u_igfxWind", water_state_.wind);
    UploadVec3IfPresent(program, "u_igfxSunDir", water_state_.sun_dir);
    UploadVec3IfPresent(program, "u_igfxSunColor", water_state_.sun_color);
    UploadVec3IfPresent(program, "u_igfxAmbientColor", water_state_.ambient_color);
    UploadVec3IfPresent(program, "u_igfxFogColor", water_state_.fog_color);
    UploadVec3IfPresent(program, "u_igfxSkyTop", water_state_.sky_top);
    UploadVec3IfPresent(program, "u_igfxSkyBottom", water_state_.sky_bottom);
    UploadVec3IfPresent(program, "u_igfxCamPos", water_state_.cam_pos);
    UploadFloatIfPresent(program, "u_igfxFarClip", water_state_.far_clip);
    UploadFloatIfPresent(program, "u_igfxWaterRefraction", water_state_.water_refraction);
    UploadFloatIfPresent(program, "u_igfxWaterAlpha", water_state_.water_alpha);
    UploadFloatIfPresent(program, "u_igfxHasDepthCopy", water_state_.has_depth_copy);
    UploadVec2IfPresent(program, "u_igfxResolution", water_state_.resolution_x, water_state_.resolution_y);
    UploadIntIfPresent(program, "u_igfxSceneColorCopy", water_state_.color_copy_unit);
    UploadIntIfPresent(program, "u_igfxSceneDepthCopy", water_state_.depth_copy_unit);
    UploadFloatIfPresent(program, "u_igfxEnabled", water_state_.enabled);

    if (switched) {
        glUseProgram(static_cast<GLuint>(prev_prog));
    }
}

void WaterFoliagePass::ApplyFoliageUniforms(GLuint program) const {
    if (program == 0 || eglGetCurrentContext() == EGL_NO_CONTEXT) {
        return;
    }

    GLint prev_prog = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    const bool switched = (static_cast<GLuint>(prev_prog) != program);
    if (switched) {
        glUseProgram(program);
    }

    UploadVec3IfPresent(program, "u_igfxCamPos", foliage_state_.cam_pos);
    UploadFloatIfPresent(program, "u_igfxWind", foliage_state_.wind);
    UploadFloatIfPresent(program, "u_igfxWindStrength", foliage_state_.wind_strength);
    UploadFloatIfPresent(program, "u_igfxProximityBend", foliage_state_.proximity_bend);
    UploadFloatIfPresent(program, "u_igfxTime", foliage_state_.time);
    UploadFloatIfPresent(program, "u_igfxEnabled", foliage_state_.enabled);

    if (switched) {
        glUseProgram(static_cast<GLuint>(prev_prog));
    }
}

bool WaterFoliagePass::IsInGrassScope() const {
    return foliage_state_.in_grass_draw;
}

const WaterFoliagePass::WaterUniformState& WaterFoliagePass::WaterState() const {
    return water_state_;
}

const WaterFoliagePass::FoliageUniformState& WaterFoliagePass::FoliageState() const {
    return foliage_state_;
}

void WaterFoliagePass::Shutdown() {
    RestoreWaterTextureUnits();
    if (shaders_) {
        shaders_->SetWaterFoliageHooks(nullptr, nullptr);
        shaders_ = nullptr;
    }
    owner_ctx_ = EGL_NO_CONTEXT;
    water_state_ = WaterUniformState{};
    foliage_state_ = FoliageUniformState{};
    logged_resolve_fallback_ = false;
}

}  // namespace igfx
