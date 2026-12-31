#include "renderer/shadow_pass.hpp"

#include <mod/logger.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "hooks/gl_hooks.hpp"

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

void UploadMat4IfPresent(GLuint program, const char* name, const Mat4& mat) {
    const GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glUniformMatrix4fv(loc, 1, GL_FALSE, mat.m);
    }
}

struct ShadowPassScopeGuard {
    bool& flag;
    explicit ShadowPassScopeGuard(bool& f) : flag(f) { flag = true; }
    ~ShadowPassScopeGuard() { flag = false; }
};

}  // namespace

ShadowPass::~ShadowPass() {
    Shutdown();
}

bool ShadowPass::Init(ShaderManager& shaders) {
    shaders_ = &shaders;
    has_valid_shadow_map_ = false;
    in_pass_ = false;

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT) {
        owner_ctx_ = cur_ctx;
        depth_program_ = shaders_->GetOrBuildProgram(
            "shadow_depth",
            "world/shadow_depth.vert",
            "world/shadow_depth.frag");
    } else {
        depth_program_ = 0;
    }

    const std::string sample_snippet = shaders_->LoadShaderText("world/shadow_sample.glsl");
    if (logger) {
        logger->Info("ShadowPass: initialized (depth_prog=%u, sample_snippet=%zu bytes)",
                     static_cast<unsigned int>(depth_program_),
                     sample_snippet.size());
    }
    return !sample_snippet.empty();
}

void ShadowPass::Render(FBOManager& fbos,
                        const FrameState& fs,
                        const GraphicsConfig& cfg,
                        const std::function<void()>& render_casters) {
    if (in_pass_) {
        return;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        has_valid_shadow_map_ = false;
        return;
    }
    if (cur_ctx != owner_ctx_) {
        owner_ctx_ = cur_ctx;
        depth_program_ = 0;
        has_valid_shadow_map_ = false;
    }

    if (!cfg.shadows_enabled || !fbos.IsShadowReady() || fs.shadow_strength <= 0.01f ||
        !render_casters) {
        has_valid_shadow_map_ = false;
        return;
    }

    const FBO& shadow_fbo = fbos.Shadow();
    if (shadow_fbo.fbo == 0 || shadow_fbo.depth == 0 || shadow_fbo.width <= 0 ||
        shadow_fbo.height <= 0) {
        has_valid_shadow_map_ = false;
        return;
    }

    ShadowPassScopeGuard reentrancy_guard(in_pass_);

    const float half_extent = std::clamp(cfg.shadow_distance, 20.0f, 200.0f);
    const int shadow_res = std::max(shadow_fbo.width, 1);
    shadow_vp_ = BuildTexelSnappedShadowVP(
        fs.cam_pos,
        fs.sun_dir,
        half_extent,
        shadow_res,
        1.0f,
        half_extent * 3.0f);

    last_shadow_distance_ = half_extent;
    last_shadow_resolution_ = static_cast<float>(shadow_res);
    last_shadow_strength_ = std::clamp(cfg.shadow_strength * fs.shadow_strength, 0.0f, 1.0f);

    GLStateGuard guard;

    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);
    GLint prev_depth_func = GL_LESS;
    glGetIntegerv(GL_DEPTH_FUNC, &prev_depth_func);
    const GLboolean prev_poly_offset = glIsEnabled(GL_POLYGON_OFFSET_FILL);
    GLfloat prev_poly_factor = 0.0f;
    GLfloat prev_poly_units = 0.0f;
    glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &prev_poly_factor);
    glGetFloatv(GL_POLYGON_OFFSET_UNITS, &prev_poly_units);
    GLfloat prev_clear_depth = 1.0f;
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, &prev_clear_depth);

    glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo.fbo);
    glViewport(0, 0, shadow_fbo.width, shadow_fbo.height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);

    glClearDepthf(1.0f);
    glClear(GL_DEPTH_BUFFER_BIT);

    if (depth_program_ == 0 && shaders_) {
        depth_program_ = shaders_->GetOrBuildProgram(
            "shadow_depth",
            "world/shadow_depth.vert",
            "world/shadow_depth.frag");
    }
    if (depth_program_ > 0) {
        glUseProgram(depth_program_);
        UploadMat4IfPresent(depth_program_, "u_shadowVP", shadow_vp_);
        static const Mat4 kIdentity = {{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        }};
        UploadMat4IfPresent(depth_program_, "u_model", kIdentity);
    }

    render_casters();

    // Restore states not tracked by GLStateGuard.
    glClearDepthf(prev_clear_depth);
    glPolygonOffset(prev_poly_factor, prev_poly_units);
    if (prev_poly_offset) {
        glEnable(GL_POLYGON_OFFSET_FILL);
    } else {
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    glDepthFunc(static_cast<GLenum>(prev_depth_func));
    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);

    has_valid_shadow_map_ = true;
}

const Mat4& ShadowPass::GetShadowVP() const {
    return shadow_vp_;
}

bool ShadowPass::HasValidShadowMap() const {
    return has_valid_shadow_map_;
}

void ShadowPass::BindShadowSampler(GLuint program,
                                   int tex_unit,
                                   const FBOManager& fbos,
                                   const GraphicsConfig& cfg) const {
    if (program == 0 || eglGetCurrentContext() == EGL_NO_CONTEXT) {
        return;
    }

    const bool active = has_valid_shadow_map_ && cfg.shadows_enabled && fbos.IsShadowReady() &&
                        fbos.Shadow().depth != 0 && tex_unit >= 0;

    GLint prev_prog = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    const bool switched = (static_cast<GLuint>(prev_prog) != program);
    if (switched) {
        glUseProgram(program);
    }

    if (active) {
        GLint prev_active = GL_TEXTURE0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + tex_unit));
        glBindTexture(GL_TEXTURE_2D, fbos.Shadow().depth);
        glActiveTexture(static_cast<GLenum>(prev_active));
    }

    UploadIntIfPresent(program, "u_igfxShadowMap", tex_unit);
    UploadMat4IfPresent(program, "u_igfxShadowVP", shadow_vp_);
    UploadFloatIfPresent(program, "u_igfxHasShadowMap", active ? 1.0f : 0.0f);
    UploadFloatIfPresent(program, "u_igfxShadowDistance", last_shadow_distance_);
    UploadFloatIfPresent(program, "u_igfxShadowResolution", last_shadow_resolution_);
    UploadFloatIfPresent(program, "u_igfxShadowStrength", active ? last_shadow_strength_ : 0.0f);

    if (switched) {
        glUseProgram(static_cast<GLuint>(prev_prog));
    }
}

void ShadowPass::Shutdown() {
    shaders_ = nullptr;
    owner_ctx_ = EGL_NO_CONTEXT;
    depth_program_ = 0;
    has_valid_shadow_map_ = false;
    in_pass_ = false;
}

}  // namespace igfx
