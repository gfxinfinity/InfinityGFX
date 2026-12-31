#include "renderer/sky_clouds.hpp"

#include <mod/logger.h>

#include <algorithm>
#include <cmath>

#include "core/lighting_math.hpp"
#include "hooks/gl_hooks.hpp"

namespace igfx {

namespace {

bool IsSceneDepthTexture(GLuint depth_handle) {
    return depth_handle != 0 && glIsTexture(depth_handle) == GL_TRUE;
}

void UploadFloatIfPresent(GLuint prog, const char* name, float v) {
    const GLint loc = glGetUniformLocation(prog, name);
    if (loc >= 0) {
        glUniform1f(loc, v);
    }
}

void UploadIntIfPresent(GLuint prog, const char* name, int v) {
    const GLint loc = glGetUniformLocation(prog, name);
    if (loc >= 0) {
        glUniform1i(loc, v);
    }
}

void UploadVec2IfPresent(GLuint prog, const char* name, float x, float y) {
    const GLint loc = glGetUniformLocation(prog, name);
    if (loc >= 0) {
        glUniform2f(loc, x, y);
    }
}

void UploadVec3IfPresent(GLuint prog, const char* name, const Vec3& v) {
    const GLint loc = glGetUniformLocation(prog, name);
    if (loc >= 0) {
        glUniform3f(loc, v.x, v.y, v.z);
    }
}

}  // namespace

SkyCloudsPass::~SkyCloudsPass() {
    Shutdown();
}

bool SkyCloudsPass::Init(ShaderManager& shaders) {
    shaders_ = &shaders;
    cloud_tex_ = 0;
    godray_tex_ = 0;

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && GetGLCaps().major_version >= 3) {
        if (cur_ctx != owner_ctx_) {
            ResetHandlesNoDelete();
            owner_ctx_ = cur_ctx;
        }
        EnsureVAO();
        shaders_->GetOrBuildProgram("volumetric_clouds", "post/fullscreen.vert", "sky/volumetric_clouds.frag");
        shaders_->GetOrBuildProgram("godrays", "post/fullscreen.vert", "sky/godrays.frag");
    }

    if (logger) {
        logger->Info("SkyCloudsPass: initialized");
    }
    return true;
}

bool SkyCloudsPass::EnsureVAO() {
    if (vao_ != 0) {
        return true;
    }
    if (GetGLCaps().major_version < 3) {
        return false;
    }
    glGenVertexArrays(1, &vao_);
    return vao_ != 0;
}

void SkyCloudsPass::ResetHandlesNoDelete() {
    vao_ = 0;
    cloud_tex_ = 0;
    godray_tex_ = 0;
}

void SkyCloudsPass::RenderClouds(const FBOManager& fbos,
                                 const FrameState& fs,
                                 const GraphicsConfig& cfg,
                                 float frame_index) {
    cloud_tex_ = 0;
    if (!cfg.clouds_enabled || !shaders_ || GetGLCaps().major_version < 3) {
        return;
    }

    const FBO& cloud_fbo = fbos.Cloud();
    if (cloud_fbo.fbo == 0 || cloud_fbo.color == 0 || cloud_fbo.width <= 0 ||
        cloud_fbo.height <= 0) {
        return;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return;
    }
    if (cur_ctx != owner_ctx_) {
        ResetHandlesNoDelete();
        owner_ctx_ = cur_ctx;
    }
    if (!EnsureVAO()) {
        return;
    }

    const GLuint prog = shaders_->GetOrBuildProgram(
        "volumetric_clouds",
        "post/fullscreen.vert",
        "sky/volumetric_clouds.frag");
    if (prog == 0) {
        return;
    }

    const Vec3 sun_dir = SafeNormalizeSunDir(fs.sun_dir);
    const bool has_depth = fbos.IsSceneReady() && IsSceneDepthTexture(fbos.Scene().depth);

    GLStateGuard guard;
    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);

    glBindFramebuffer(GL_FRAMEBUFFER, cloud_fbo.fbo);
    glViewport(0, 0, cloud_fbo.width, cloud_fbo.height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glUseProgram(prog);
    glBindVertexArray(vao_);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, has_depth ? fbos.Scene().depth : 0);
    UploadIntIfPresent(prog, "u_scene_depth", 0);
    UploadFloatIfPresent(prog, "u_has_depth", has_depth ? 1.0f : 0.0f);

    UploadVec3IfPresent(prog, "u_sun_dir", sun_dir);
    UploadVec3IfPresent(prog, "u_sun_color", fs.sun_color);
    UploadVec3IfPresent(prog, "u_sky_top", fs.sky_top);
    UploadVec3IfPresent(prog, "u_sky_bottom", fs.sky_bottom);
    UploadVec3IfPresent(prog, "u_cam_pos", fs.cam_pos);
    UploadFloatIfPresent(prog, "u_time", std::isfinite(fs.clock_seconds) ? fs.clock_seconds : 0.0f);
    UploadFloatIfPresent(prog, "u_wind", std::clamp(fs.wind, 0.0f, 4.0f));
    UploadIntIfPresent(prog, "u_steps", std::clamp(cfg.cloud_steps, 4, 32));
    UploadFloatIfPresent(prog, "u_frame_index", frame_index);
    UploadFloatIfPresent(prog, "u_far_clip", std::max(fs.far_clip, 50.0f));
    UploadVec2IfPresent(
        prog,
        "u_resolution",
        static_cast<float>(cloud_fbo.width),
        static_cast<float>(cloud_fbo.height));

    glDrawArrays(GL_TRIANGLES, 0, 3);

    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    cloud_tex_ = cloud_fbo.color;
}

void SkyCloudsPass::RenderGodRays(const FBOManager& fbos,
                                  const FrameState& fs,
                                  const GraphicsConfig& cfg) {
    godray_tex_ = 0;
    if (!cfg.godrays_enabled || cfg.godrays_strength <= 0.001f || !shaders_ ||
        GetGLCaps().major_version < 3) {
        return;
    }

    const FBO& godray_fbo = fbos.GodRay();
    const FBO& scene_fbo = fbos.Scene();
    if (godray_fbo.fbo == 0 || godray_fbo.color == 0 || godray_fbo.width <= 0 ||
        godray_fbo.height <= 0 || !fbos.IsSceneReady() || scene_fbo.color == 0) {
        return;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return;
    }
    if (cur_ctx != owner_ctx_) {
        ResetHandlesNoDelete();
        owner_ctx_ = cur_ctx;
    }
    if (!EnsureVAO()) {
        return;
    }

    const GLuint prog = shaders_->GetOrBuildProgram(
        "godrays",
        "post/fullscreen.vert",
        "sky/godrays.frag");
    if (prog == 0) {
        return;
    }

    const Vec3 sun_dir = SafeNormalizeSunDir(fs.sun_dir);
    // Approximate sun screen UV from normalized sun vector elevation and azimuth
    // (smooth visibility fade when sun drops below horizon).
    const float sun_u = std::clamp(0.5f + sun_dir.x * 0.45f, -0.25f, 1.25f);
    const float sun_v = std::clamp(0.45f + sun_dir.z * 0.55f, -0.25f, 1.25f);
    const float horizon_vis = std::clamp((sun_dir.z + 0.05f) / 0.28f, 0.0f, 1.0f);
    const float sun_vis = horizon_vis * std::clamp(0.65f + fs.sun_glare * 0.35f, 0.0f, 1.0f);
    const bool has_depth = IsSceneDepthTexture(scene_fbo.depth);

    GLStateGuard guard;
    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);

    glBindFramebuffer(GL_FRAMEBUFFER, godray_fbo.fbo);
    glViewport(0, 0, godray_fbo.width, godray_fbo.height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glUseProgram(prog);
    glBindVertexArray(vao_);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_fbo.color);
    UploadIntIfPresent(prog, "u_scene_color", 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, has_depth ? scene_fbo.depth : 0);
    UploadIntIfPresent(prog, "u_scene_depth", 1);
    UploadFloatIfPresent(prog, "u_has_depth", has_depth ? 1.0f : 0.0f);

    UploadVec2IfPresent(prog, "u_sun_screen_uv", sun_u, sun_v);
    UploadFloatIfPresent(prog, "u_sun_visibility", sun_vis);
    UploadVec3IfPresent(prog, "u_sun_color", fs.sun_color);
    UploadFloatIfPresent(prog, "u_strength", std::clamp(cfg.godrays_strength, 0.0f, 2.0f));
    UploadFloatIfPresent(prog, "u_density", 0.92f);
    UploadFloatIfPresent(prog, "u_decay", 0.95f);

    glDrawArrays(GL_TRIANGLES, 0, 3);

    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    godray_tex_ = godray_fbo.color;
}

GLuint SkyCloudsPass::CloudTexture() const {
    return cloud_tex_;
}

GLuint SkyCloudsPass::GodRayTexture() const {
    return godray_tex_;
}

void SkyCloudsPass::Shutdown() {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (vao_ != 0 && cur_ctx != EGL_NO_CONTEXT && cur_ctx == owner_ctx_) {
        glDeleteVertexArrays(1, &vao_);
    }
    ResetHandlesNoDelete();
    owner_ctx_ = EGL_NO_CONTEXT;
    shaders_ = nullptr;
}

}  // namespace igfx
