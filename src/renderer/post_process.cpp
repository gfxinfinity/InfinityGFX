#include "renderer/post_process.hpp"

#include <mod/logger.h>

#include <algorithm>

#include "hooks/gl_hooks.hpp"

namespace igfx {

namespace {

GLuint CompileInlineShader(GLenum stage, const char* src) {
    const GLuint s = glCreateShader(stage);
    if (s == 0) {
        return 0;
    }
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log_buf[512] = {};
        glGetShaderInfoLog(s, sizeof(log_buf), nullptr, log_buf);
        if (logger) {
            logger->Error("PostProcess: fallback shader compile failed: %s", log_buf);
        }
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint BuildFallbackProgram() {
    static constexpr const char* kVert300 =
        "#version 300 es\n"
        "out vec2 v_uv;\n"
        "void main() {\n"
        "    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,\n"
        "                    (gl_VertexID == 2) ? 3.0 : -1.0);\n"
        "    v_uv = pos * 0.5 + 0.5;\n"
        "    gl_Position = vec4(pos, 0.0, 1.0);\n"
        "}\n";
    static constexpr const char* kFrag300 =
        "#version 300 es\n"
        "precision mediump float;\n"
        "uniform sampler2D u_tex;\n"
        "in vec2 v_uv;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    fragColor = vec4(texture(u_tex, v_uv).rgb, 1.0);\n"
        "}\n";

    const GLuint vs = CompileInlineShader(GL_VERTEX_SHADER, kVert300);
    if (vs == 0) {
        return 0;
    }
    const GLuint fs = CompileInlineShader(GL_FRAGMENT_SHADER, kFrag300);
    if (fs == 0) {
        glDeleteShader(vs);
        return 0;
    }

    const GLuint prog = glCreateProgram();
    if (prog == 0) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        return 0;
    }

    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDetachShader(prog, vs);
    glDetachShader(prog, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        char log_buf[512] = {};
        glGetProgramInfoLog(prog, sizeof(log_buf), nullptr, log_buf);
        if (logger) {
            logger->Error("PostProcess: fallback program link failed: %s", log_buf);
        }
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

}  // namespace

PostProcess::~PostProcess() {
    Shutdown();
}

void PostProcess::ResetHandlesNoDelete() {
    owner_ctx_ = EGL_NO_CONTEXT;
    empty_vao_ = 0;
    fallback_prog_ = 0;
    fallback_tex_loc_ = -1;
    fallback_failed_ = false;
    cached_depth_fbo_ = 0;
    cached_depth_obj_ = 0;
    cached_depth_is_tex_ = false;
    down_u_ = BloomDownUniforms{};
    up_u_ = BloomUpUniforms{};
    comp_u_ = CompositeUniforms{};
}

bool PostProcess::Init(ShaderManager& shaders) {
    shaders_ = &shaders;
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx != EGL_NO_CONTEXT && GetGLCaps().major_version >= 3) {
        EnsureVAO(cur_ctx);
    }
    return true;
}

void PostProcess::SetOptionalPasses(GLuint cloud_tex, GLuint godray_tex) {
    cloud_tex_ = cloud_tex;
    godray_tex_ = godray_tex;
}

bool PostProcess::EnsureVAO(EGLContext cur_ctx) {
    if (owner_ctx_ != EGL_NO_CONTEXT && owner_ctx_ != cur_ctx) {
        ResetHandlesNoDelete();
    }
    if (empty_vao_ != 0) {
        return true;
    }
    glGenVertexArrays(1, &empty_vao_);
    if (empty_vao_ == 0) {
        if (logger) {
            logger->Error("PostProcess: glGenVertexArrays failed");
        }
        return false;
    }
    owner_ctx_ = cur_ctx;
    return true;
}

bool PostProcess::QuerySceneDepthIsTexture(const FBO& scene) {
    if (scene.fbo == 0 || scene.depth == 0) {
        return false;
    }
    if (cached_depth_fbo_ == scene.fbo && cached_depth_obj_ == scene.depth) {
        return cached_depth_is_tex_;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
    GLint obj_type = GL_NONE;
    glGetFramebufferAttachmentParameteriv(
        GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &obj_type);

    cached_depth_fbo_ = scene.fbo;
    cached_depth_obj_ = scene.depth;
    cached_depth_is_tex_ = (obj_type == GL_TEXTURE);
    return cached_depth_is_tex_;
}

const PostProcess::BloomDownUniforms& PostProcess::GetDownUniforms(GLuint prog) {
    if (down_u_.prog == prog) {
        return down_u_;
    }
    down_u_.prog = prog;
    down_u_.u_tex = glGetUniformLocation(prog, "u_tex");
    down_u_.u_texel_size = glGetUniformLocation(prog, "u_texel_size");
    down_u_.u_threshold = glGetUniformLocation(prog, "u_threshold");
    down_u_.u_is_first_pass = glGetUniformLocation(prog, "u_is_first_pass");
    return down_u_;
}

const PostProcess::BloomUpUniforms& PostProcess::GetUpUniforms(GLuint prog) {
    if (up_u_.prog == prog) {
        return up_u_;
    }
    up_u_.prog = prog;
    up_u_.u_tex = glGetUniformLocation(prog, "u_tex");
    up_u_.u_texel_size = glGetUniformLocation(prog, "u_texel_size");
    up_u_.u_scatter = glGetUniformLocation(prog, "u_scatter");
    return up_u_;
}

const PostProcess::CompositeUniforms& PostProcess::GetCompositeUniforms(GLuint prog) {
    if (comp_u_.prog == prog) {
        return comp_u_;
    }
    comp_u_.prog = prog;
    comp_u_.u_scene_tex = glGetUniformLocation(prog, "u_scene_tex");
    comp_u_.u_bloom_tex = glGetUniformLocation(prog, "u_bloom_tex");
    comp_u_.u_mist_tex = glGetUniformLocation(prog, "u_mist_tex");
    comp_u_.u_depth_tex = glGetUniformLocation(prog, "u_depth_tex");
    comp_u_.u_cloud_tex = glGetUniformLocation(prog, "u_cloud_tex");
    comp_u_.u_godray_tex = glGetUniformLocation(prog, "u_godray_tex");
    comp_u_.u_texel_size = glGetUniformLocation(prog, "u_texel_size");
    comp_u_.u_bloom_enabled = glGetUniformLocation(prog, "u_bloom_enabled");
    comp_u_.u_bloom_intensity = glGetUniformLocation(prog, "u_bloom_intensity");
    comp_u_.u_mist_intensity = glGetUniformLocation(prog, "u_mist_intensity");
    comp_u_.u_tone_mapping = glGetUniformLocation(prog, "u_tone_mapping");
    comp_u_.u_exposure = glGetUniformLocation(prog, "u_exposure");
    comp_u_.u_warmth = glGetUniformLocation(prog, "u_warmth");
    comp_u_.u_saturation = glGetUniformLocation(prog, "u_saturation");
    comp_u_.u_contrast = glGetUniformLocation(prog, "u_contrast");
    comp_u_.u_vignette = glGetUniformLocation(prog, "u_vignette");
    comp_u_.u_split_tone = glGetUniformLocation(prog, "u_split_tone");
    comp_u_.u_fxaa = glGetUniformLocation(prog, "u_fxaa");
    comp_u_.u_has_depth = glGetUniformLocation(prog, "u_has_depth");
    comp_u_.u_has_clouds = glGetUniformLocation(prog, "u_has_clouds");
    comp_u_.u_clouds_live = glGetUniformLocation(prog, "u_clouds_live");
    comp_u_.u_cloud_steps = glGetUniformLocation(prog, "u_cloud_steps");
    comp_u_.u_has_godrays = glGetUniformLocation(prog, "u_has_godrays");
    comp_u_.u_has_mist = glGetUniformLocation(prog, "u_has_mist");
    comp_u_.u_godrays_strength = glGetUniformLocation(prog, "u_godrays_strength");
    return comp_u_;
}

void PostProcess::FallbackBlit(const FBOManager& fbos,
                               GLuint target_fbo,
                               int vp_x,
                               int vp_y,
                               int vp_w,
                               int vp_h) {
    const FBO& scene = fbos.Scene();
    const GLCaps& caps = GetGLCaps();

    // Direct glBlitFramebuffer is valid on ES 3.0 when formats match (non-HDR).
    if (!fbos.IsHDR() && caps.has_blit_framebuffer && scene.fbo != 0) {
        const GLenum filter =
            (scene.width == vp_w && scene.height == vp_h) ? GL_NEAREST : GL_LINEAR;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_fbo);
        glBlitFramebuffer(0, 0, scene.width, scene.height,
                          vp_x, vp_y, vp_x + vp_w, vp_y + vp_h,
                          GL_COLOR_BUFFER_BIT, filter);
        return;
    }

    if (fallback_prog_ == 0 && !fallback_failed_) {
        fallback_prog_ = BuildFallbackProgram();
        if (fallback_prog_ != 0) {
            fallback_tex_loc_ = glGetUniformLocation(fallback_prog_, "u_tex");
        } else {
            fallback_failed_ = true;
        }
    }
    if (fallback_prog_ == 0 || empty_vao_ == 0) {
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, target_fbo);
    glViewport(vp_x, vp_y, vp_w, vp_h);
    glUseProgram(fallback_prog_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene.color);
    if (fallback_tex_loc_ >= 0) {
        glUniform1i(fallback_tex_loc_, 0);
    }
    glBindVertexArray(empty_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void PostProcess::Render(const FBOManager& fbos,
                         const FrameState& fs,
                         const GraphicsConfig& cfg,
                         int backbuffer_w,
                         int backbuffer_h) {
    const FBO& scene = fbos.Scene();
    if (!fbos.IsSceneReady() || scene.color == 0 ||
        scene.width <= 0 || scene.height <= 0) {
        return;
    }
    RenderFromTexture(scene.color,
                      scene.width,
                      scene.height,
                      fbos,
                      fs,
                      cfg,
                      backbuffer_w,
                      backbuffer_h,
                      true);
}

void PostProcess::RenderFromTexture(GLuint scene_color_tex,
                                    int scene_w,
                                    int scene_h,
                                    const FBOManager& fbos,
                                    const FrameState& fs,
                                    const GraphicsConfig& cfg,
                                    int backbuffer_w,
                                    int backbuffer_h,
                                    bool allow_depth_passes) {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return;
    }

    const FBO& scene = fbos.Scene();
    if (scene_color_tex == 0 || scene_w <= 0 || scene_h <= 0 ||
        backbuffer_w <= 0 || backbuffer_h <= 0) {
        return;
    }

    GLint target_fbo_i = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target_fbo_i);
    const GLuint target_fbo = static_cast<GLuint>(target_fbo_i);

    GLint cur_vp[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, cur_vp);
    const int vp_x = (cur_vp[2] > 0 && cur_vp[3] > 0) ? cur_vp[0] : 0;
    const int vp_y = (cur_vp[2] > 0 && cur_vp[3] > 0) ? cur_vp[1] : 0;
    const int vp_w = (cur_vp[2] > 0 && cur_vp[3] > 0) ? cur_vp[2] : backbuffer_w;
    const int vp_h = (cur_vp[2] > 0 && cur_vp[3] > 0) ? cur_vp[3] : backbuffer_h;

    GLStateGuard guard;

    GLboolean prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_color_mask);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    if (GetGLCaps().major_version < 3 || !EnsureVAO(cur_ctx)) {
        glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
        return;
    }

    glBindVertexArray(empty_vao_);

    const GLuint composite_prog = shaders_
                                      ? shaders_->GetOrBuildProgram("post_composite",
                                                                    "post/fullscreen.vert",
                                                                    "post/composite.frag")
                                      : 0;
    last_composite_prog_ = composite_prog;
    if (composite_prog == 0) {
        if (allow_depth_passes) {
            FallbackBlit(fbos, target_fbo, vp_x, vp_y, vp_w, vp_h);
        }
        glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
        return;
    }

    // 1. Dual-Kawase 5-mip bloom pyramid (optional).
    bool bloom_active = false;
    const int mip_count = fbos.BloomMipCount();
    if (cfg.bloom_enabled && cfg.bloom_intensity > 0.001f && mip_count > 0) {
        const GLuint down_prog = shaders_->GetOrBuildProgram(
            "post_bloom_down", "post/fullscreen.vert", "post/bloom_down.frag");
        const GLuint up_prog = shaders_->GetOrBuildProgram(
            "post_bloom_up", "post/fullscreen.vert", "post/bloom_up.frag");
        last_bloom_down_prog_ = down_prog;
        last_bloom_up_prog_ = up_prog;

        if (down_prog != 0 && up_prog != 0) {
            const BloomDownUniforms& du = GetDownUniforms(down_prog);
            glUseProgram(down_prog);
            glDisable(GL_BLEND);
            glActiveTexture(GL_TEXTURE0);
            if (du.u_tex >= 0) {
                glUniform1i(du.u_tex, 0);
            }
            if (du.u_threshold >= 0) {
                const float bloom_thresh = std::clamp(cfg.bloom_threshold, 0.4f, 1.0f);
                glUniform1f(du.u_threshold, bloom_thresh);
            }

            int built_mips = 0;
            for (int i = 0; i < mip_count; ++i) {
                const FBO& dst = fbos.BloomMip(i);
                const GLuint src_tex = (i == 0) ? scene_color_tex : fbos.BloomMip(i - 1).color;
                const int src_w = (i == 0) ? scene_w : fbos.BloomMip(i - 1).width;
                const int src_h = (i == 0) ? scene_h : fbos.BloomMip(i - 1).height;
                if (dst.fbo == 0 || dst.color == 0 || src_tex == 0 ||
                    dst.width <= 0 || dst.height <= 0 || src_w <= 0 || src_h <= 0) {
                    break;
                }

                glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
                glViewport(0, 0, dst.width, dst.height);
                glBindTexture(GL_TEXTURE_2D, src_tex);
                if (du.u_texel_size >= 0) {
                    glUniform2f(du.u_texel_size,
                                1.0f / static_cast<float>(src_w),
                                1.0f / static_cast<float>(src_h));
                }
                if (du.u_is_first_pass >= 0) {
                    glUniform1f(du.u_is_first_pass, (i == 0) ? 1.0f : 0.0f);
                }
                glDrawArrays(GL_TRIANGLES, 0, 3);
                ++built_mips;
            }

            if (built_mips > 1) {
                const BloomUpUniforms& uu = GetUpUniforms(up_prog);
                glUseProgram(up_prog);
                glEnable(GL_BLEND);
                glBlendFunc(GL_ONE, GL_ONE);
                glActiveTexture(GL_TEXTURE0);
                if (uu.u_tex >= 0) {
                    glUniform1i(uu.u_tex, 0);
                }
                if (uu.u_scatter >= 0) {
                    // Wide soft scatter creates creamy atmospheric light mist around lamps.
                    glUniform1f(uu.u_scatter, 0.68f);
                }

                for (int i = built_mips - 1; i >= 1; --i) {
                    const FBO& src = fbos.BloomMip(i);
                    const FBO& dst = fbos.BloomMip(i - 1);
                    glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
                    glViewport(0, 0, dst.width, dst.height);
                    glBindTexture(GL_TEXTURE_2D, src.color);
                    if (uu.u_texel_size >= 0) {
                        glUniform2f(uu.u_texel_size,
                                    1.0f / static_cast<float>(src.width),
                                    1.0f / static_cast<float>(src.height));
                    }
                    glDrawArrays(GL_TRIANGLES, 0, 3);
                }
                glDisable(GL_BLEND);
            }

            bloom_active = (built_mips > 0);
        }
    }

    // 2. Final ACES-lite composite pass -> target_fbo.
    const bool has_depth_tex = allow_depth_passes && fbos.IsSceneReady() && QuerySceneDepthIsTexture(scene);
    const bool has_clouds = allow_depth_passes && (cloud_tex_ != 0 && cfg.clouds_enabled);
    const bool has_godrays = allow_depth_passes && (godray_tex_ != 0 && cfg.godrays_enabled);

    glBindFramebuffer(GL_FRAMEBUFFER, target_fbo);
    glViewport(vp_x, vp_y, vp_w, vp_h);
    glDisable(GL_BLEND);
    glUseProgram(composite_prog);

    const CompositeUniforms& cu = GetCompositeUniforms(composite_prog);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_color_tex);
    if (cu.u_scene_tex >= 0) {
        glUniform1i(cu.u_scene_tex, 0);
    }

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloom_active ? fbos.BloomMip(0).color : 0);
    if (cu.u_bloom_tex >= 0) {
        glUniform1i(cu.u_bloom_tex, 1);
    }

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, has_depth_tex ? scene.depth : 0);
    if (cu.u_depth_tex >= 0) {
        glUniform1i(cu.u_depth_tex, 2);
    }

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, has_clouds ? cloud_tex_ : 0);
    if (cu.u_cloud_tex >= 0) {
        glUniform1i(cu.u_cloud_tex, 3);
    }

    // GLStateGuard preserves texture units 0..3; explicitly save/restore units 4 and 5 when used.
    GLint prev_tex4 = 0;
    if (has_godrays) {
        glActiveTexture(GL_TEXTURE4);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex4);
        glBindTexture(GL_TEXTURE_2D, godray_tex_);
    }
    if (cu.u_godray_tex >= 0) {
        glUniform1i(cu.u_godray_tex, has_godrays ? 4 : 1);
    }

    const int mist_idx = (mip_count >= 4) ? 3 : ((mip_count >= 2) ? (mip_count - 1) : 0);
    const bool has_mist = bloom_active && fbos.BloomMip(mist_idx).color != 0;
    GLint prev_tex5 = 0;
    if (has_mist) {
        glActiveTexture(GL_TEXTURE5);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex5);
        glBindTexture(GL_TEXTURE_2D, fbos.BloomMip(mist_idx).color);
    }
    if (cu.u_mist_tex >= 0) {
        glUniform1i(cu.u_mist_tex, has_mist ? 5 : 1);
    }
    if (cu.u_has_mist >= 0) {
        glUniform1f(cu.u_has_mist, has_mist ? 1.0f : 0.0f);
    }

    if (cu.u_texel_size >= 0) {
        glUniform2f(cu.u_texel_size,
                    1.0f / static_cast<float>(scene_w),
                    1.0f / static_cast<float>(scene_h));
    }
    if (cu.u_bloom_enabled >= 0) {
        glUniform1f(cu.u_bloom_enabled, bloom_active ? 1.0f : 0.0f);
    }
    if (cu.u_bloom_intensity >= 0) {
        glUniform1f(cu.u_bloom_intensity, std::max(0.0f, cfg.bloom_intensity));
    }
    if (cu.u_mist_intensity >= 0) {
        glUniform1f(cu.u_mist_intensity, std::max(0.0f, cfg.mist_intensity));
    }
    if (cu.u_tone_mapping >= 0) {
        glUniform1f(cu.u_tone_mapping, cfg.tone_mapping_enabled ? 1.0f : 0.0f);
    }
    if (cu.u_exposure >= 0) {
        glUniform1f(cu.u_exposure, cfg.exposure);
    }
    if (cu.u_warmth >= 0) {
        glUniform1f(cu.u_warmth, cfg.warmth);
    }
    if (cu.u_saturation >= 0) {
        glUniform1f(cu.u_saturation, cfg.saturation);
    }
    if (cu.u_contrast >= 0) {
        glUniform1f(cu.u_contrast, cfg.contrast);
    }
    if (cu.u_vignette >= 0) {
        glUniform1f(cu.u_vignette, cfg.vignette);
    }
    if (cu.u_split_tone >= 0) {
        glUniform1f(cu.u_split_tone, cfg.split_tone);
    }
    if (cu.u_fxaa >= 0) {
        glUniform1f(cu.u_fxaa, cfg.fxaa_enabled ? 1.0f : 0.0f);
    }
    if (cu.u_has_depth >= 0) {
        glUniform1f(cu.u_has_depth, has_depth_tex ? 1.0f : 0.0f);
    }
    if (cu.u_has_clouds >= 0) {
        glUniform1f(cu.u_has_clouds, has_clouds ? 1.0f : 0.0f);
    }
    if (cu.u_clouds_live >= 0) {
        // Screen-space 2D clouds disabled until SceneDepth is active on GraphicsThread.
        glUniform1f(cu.u_clouds_live, 0.0f);
    }
    if (cu.u_cloud_steps >= 0) {
        glUniform1i(cu.u_cloud_steps, std::clamp(cfg.cloud_steps, 4, 24));
    }
    if (cu.u_has_godrays >= 0) {
        glUniform1f(cu.u_has_godrays, has_godrays ? 1.0f : 0.0f);
    }
    if (cu.u_godrays_strength >= 0) {
        glUniform1f(cu.u_godrays_strength, cfg.godrays_strength);
    }

    shaders_->SetSharedUniforms(composite_prog, fs, cfg);

    glDrawArrays(GL_TRIANGLES, 0, 3);

    if (has_mist) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex5));
    }
    if (has_godrays) {
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex4));
    }

    glColorMask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
}

void PostProcess::Shutdown() {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT || cur_ctx != owner_ctx_) {
        ResetHandlesNoDelete();
        shaders_ = nullptr;
        return;
    }

    if (empty_vao_ != 0) {
        glDeleteVertexArrays(1, &empty_vao_);
    }
    if (fallback_prog_ != 0) {
        glDeleteProgram(fallback_prog_);
    }

    ResetHandlesNoDelete();
    shaders_ = nullptr;
}

}  // namespace igfx
