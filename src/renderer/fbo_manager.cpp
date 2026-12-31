#include "renderer/fbo_manager.hpp"

#include <mod/logger.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace igfx {

namespace {

struct ColorFormatSpec {
    GLenum internal_fmt = 0;
    GLenum format = 0;
    GLenum type = 0;
    bool is_hdr = false;
};

struct DepthFormatSpec {
    GLenum internal_fmt = 0;
    GLenum format = 0;
    GLenum type = 0;
    bool is_rbo = false;
};

const char* ColorFormatName(GLenum fmt) {
    switch (fmt) {
        case GL_RGBA16F:
            return "GL_RGBA16F";
        case GL_R11F_G11F_B10F:
            return "GL_R11F_G11F_B10F";
        case GL_RGBA8:
            return "GL_RGBA8";
        case GL_RGBA:
            return "GL_RGBA";
        default:
            return "UNKNOWN";
    }
}

GLuint CreateColorTexture(int w, int h, const ColorFormatSpec& spec) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (tex == 0) {
        return 0;
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 static_cast<GLint>(spec.internal_fmt),
                 w,
                 h,
                 0,
                 spec.format,
                 spec.type,
                 nullptr);
    return tex;
}

GLuint CreateDepthTexture(int w, int h, const DepthFormatSpec& spec, bool is_es3) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (tex == 0) {
        return 0;
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (is_es3) {
        // Keep compare mode NONE so ES 1.00 / ES 3.00 sampler2D lookups work cleanly.
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    }
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 static_cast<GLint>(spec.internal_fmt),
                 w,
                 h,
                 0,
                 spec.format,
                 spec.type,
                 nullptr);
    return tex;
}

GLuint CreateDepthRenderbuffer(int w, int h, GLenum internal_fmt) {
    GLuint rbo = 0;
    glGenRenderbuffers(1, &rbo);
    if (rbo == 0) {
        return 0;
    }
    GLint prev_rbo = 0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, internal_fmt, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, static_cast<GLuint>(prev_rbo));
    return rbo;
}

int BuildColorCandidates(const GraphicsConfig& cfg,
                         const GLCaps& caps,
                         std::array<ColorFormatSpec, 3>& out_candidates) {
    int count = 0;
    if (cfg.hdr_enabled && caps.major_version >= 3) {
        if (caps.has_rgba16f) {
            out_candidates[static_cast<std::size_t>(count++)] = {
                GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, true};
        }
        if (caps.has_r11g11b10f) {
            out_candidates[static_cast<std::size_t>(count++)] = {
                GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, true};
        }
    }
    if (caps.major_version >= 3) {
        out_candidates[static_cast<std::size_t>(count++)] = {
            GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false};
    } else {
        out_candidates[static_cast<std::size_t>(count++)] = {
            GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE, false};
    }
    return count;
}

int BuildDepthCandidates(const GLCaps& caps,
                         bool allow_rbo_fallback,
                         std::array<DepthFormatSpec, 4>& out_candidates) {
    int count = 0;
    const bool use_depth_tex = caps.has_depth_texture || (caps.major_version >= 3);
    const bool use_depth24 = (caps.major_version >= 3) || caps.has_oes_depth24;

    if (use_depth_tex) {
        if (caps.major_version >= 3) {
            if (use_depth24) {
                out_candidates[static_cast<std::size_t>(count++)] = {
                    GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, false};
            }
            out_candidates[static_cast<std::size_t>(count++)] = {
                GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, false};
        } else {
            if (use_depth24) {
                out_candidates[static_cast<std::size_t>(count++)] = {
                    GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, false};
            }
            out_candidates[static_cast<std::size_t>(count++)] = {
                GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, false};
        }
    }

    if (allow_rbo_fallback) {
        if (use_depth24) {
            out_candidates[static_cast<std::size_t>(count++)] = {
                GL_DEPTH_COMPONENT24, 0, 0, true};
        }
        out_candidates[static_cast<std::size_t>(count++)] = {
            GL_DEPTH_COMPONENT16, 0, 0, true};
    }

    return count;
}

void DeleteTargetRaw(FBO& target, bool depth_is_rbo) {
    if (target.fbo != 0) {
        glDeleteFramebuffers(1, &target.fbo);
    }
    if (target.color != 0) {
        glDeleteTextures(1, &target.color);
    }
    if (target.depth != 0) {
        if (depth_is_rbo) {
            glDeleteRenderbuffers(1, &target.depth);
        } else {
            glDeleteTextures(1, &target.depth);
        }
    }
    target = FBO{};
}

bool TryCreateColorDepthFBO(int w,
                            int h,
                            const ColorFormatSpec& color_spec,
                            const DepthFormatSpec& depth_spec,
                            bool is_es3,
                            FBO& out_fbo,
                            GLenum& out_status) {
    out_fbo = FBO{};
    out_status = GL_FRAMEBUFFER_COMPLETE;

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (fbo == 0) {
        out_status = 0;
        return false;
    }

    GLuint color = CreateColorTexture(w, h, color_spec);
    if (color == 0) {
        glDeleteFramebuffers(1, &fbo);
        out_status = 0;
        return false;
    }

    GLuint depth = depth_spec.is_rbo
                       ? CreateDepthRenderbuffer(w, h, depth_spec.internal_fmt)
                       : CreateDepthTexture(w, h, depth_spec, is_es3);
    if (depth == 0) {
        glDeleteTextures(1, &color);
        glDeleteFramebuffers(1, &fbo);
        out_status = 0;
        return false;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    if (depth_spec.is_rbo) {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    } else {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    }

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        out_status = status;
        FBO temp{};
        temp.fbo = fbo;
        temp.color = color;
        temp.depth = depth;
        DeleteTargetRaw(temp, depth_spec.is_rbo);
        return false;
    }

    out_fbo.fbo = fbo;
    out_fbo.color = color;
    out_fbo.depth = depth;
    out_fbo.width = w;
    out_fbo.height = h;
    out_fbo.color_internal_fmt = color_spec.internal_fmt;
    return true;
}

bool TryCreateColorOnlyFBO(int w,
                           int h,
                           const ColorFormatSpec& color_spec,
                           FBO& out_fbo,
                           GLenum& out_status) {
    out_fbo = FBO{};
    out_status = GL_FRAMEBUFFER_COMPLETE;

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (fbo == 0) {
        out_status = 0;
        return false;
    }

    GLuint color = CreateColorTexture(w, h, color_spec);
    if (color == 0) {
        glDeleteFramebuffers(1, &fbo);
        out_status = 0;
        return false;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        out_status = status;
        FBO temp{};
        temp.fbo = fbo;
        temp.color = color;
        DeleteTargetRaw(temp, false);
        return false;
    }

    out_fbo.fbo = fbo;
    out_fbo.color = color;
    out_fbo.width = w;
    out_fbo.height = h;
    out_fbo.color_internal_fmt = color_spec.internal_fmt;
    return true;
}

bool CreateColorOnlyWithFallback(int w,
                                 int h,
                                 const ColorFormatSpec& preferred,
                                 bool is_es3,
                                 const char* debug_name,
                                 FBO& out_fbo) {
    GLenum status = GL_FRAMEBUFFER_COMPLETE;
    if (TryCreateColorOnlyFBO(w, h, preferred, out_fbo, status)) {
        return true;
    }
    if (logger) {
        logger->Warn("FBOManager: %s (%dx%d, %s) incomplete (status=0x%x); trying RGBA8 fallback",
                     debug_name, w, h, ColorFormatName(preferred.internal_fmt),
                     static_cast<unsigned int>(status));
    }

    const ColorFormatSpec fallback = is_es3
                                         ? ColorFormatSpec{GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false}
                                         : ColorFormatSpec{GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE, false};
    if (preferred.internal_fmt == fallback.internal_fmt) {
        return false;
    }
    if (TryCreateColorOnlyFBO(w, h, fallback, out_fbo, status)) {
        return true;
    }
    if (logger) {
        logger->Error("FBOManager: %s (%dx%d) failed with fallback (status=0x%x)",
                      debug_name, w, h, static_cast<unsigned int>(status));
    }
    return false;
}

bool TryCreateDepthOnlyFBO(int size,
                           const DepthFormatSpec& depth_spec,
                           bool is_es3,
                           FBO& out_fbo,
                           GLenum& out_status) {
    out_fbo = FBO{};
    out_status = GL_FRAMEBUFFER_COMPLETE;

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (fbo == 0) {
        out_status = 0;
        return false;
    }

    GLuint depth = CreateDepthTexture(size, size, depth_spec, is_es3);
    if (depth == 0) {
        glDeleteFramebuffers(1, &fbo);
        out_status = 0;
        return false;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    if (is_es3) {
        const GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        glReadBuffer(GL_NONE);
    }

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        out_status = status;
        FBO temp{};
        temp.fbo = fbo;
        temp.depth = depth;
        DeleteTargetRaw(temp, false);
        return false;
    }

    out_fbo.fbo = fbo;
    out_fbo.depth = depth;
    out_fbo.width = size;
    out_fbo.height = size;
    return true;
}

}  // namespace

FBOManager::~FBOManager() {
    Destroy();
}

void FBOManager::ResetHandlesNoDelete() {
    scene_ = FBO{};
    scene_copy_ = FBO{};
    shadow_ = FBO{};
    cloud_ = FBO{};
    godray_ = FBO{};
    bloom_mips_.fill(FBO{});
    bloom_mip_count_ = 0;

    scene_depth_is_rbo_ = false;
    scene_ready_ = false;
    water_resolve_ready_ = false;
    shadow_ready_ = false;
    hdr_active_ = false;
    initialized_ = false;
    owner_ctx_ = EGL_NO_CONTEXT;
}

void FBOManager::DestroyFBO(FBO& target, bool depth_is_rbo) {
    DeleteTargetRaw(target, depth_is_rbo);
}

void FBOManager::Destroy() {
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT || cur_ctx != owner_ctx_) {
        ResetHandlesNoDelete();
        return;
    }

    DestroyFBO(scene_, scene_depth_is_rbo_);
    DestroyFBO(scene_copy_, scene_depth_is_rbo_);
    DestroyFBO(shadow_, false);
    DestroyFBO(cloud_, false);
    DestroyFBO(godray_, false);
    for (int i = 0; i < kBloomMipCount; ++i) {
        DestroyFBO(bloom_mips_[static_cast<std::size_t>(i)], false);
    }

    ResetHandlesNoDelete();
}

bool FBOManager::EnsureTargets(int w, int h, const GraphicsConfig& cfg, const GLCaps& caps) {
    if (w <= 0 || h <= 0) {
        return false;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return false;
    }

    // If the EGL context was recreated (e.g. Android pause/resume), drop stale IDs without deleting.
    if (owner_ctx_ != EGL_NO_CONTEXT && owner_ctx_ != cur_ctx) {
        if (logger) {
            logger->Warn("FBOManager: EGL context changed; dropping stale handles and rebuilding");
        }
        ResetHandlesNoDelete();
    }

    GLint max_tex_size = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex_size);
    if (max_tex_size < 64) {
        max_tex_size = 2048;
    }

    const int target_w = std::min(w, static_cast<int>(max_tex_size));
    const int target_h = std::min(h, static_cast<int>(max_tex_size));
    const int shadow_res = std::max(1, std::min(cfg.shadow_resolution, static_cast<int>(max_tex_size)));
    const float cloud_scale = std::clamp(cfg.cloud_scale, 0.1f, 1.0f);

    if (initialized_ &&
        owner_ctx_ == cur_ctx &&
        last_w_ == target_w &&
        last_h_ == target_h &&
        last_hdr_enabled_ == cfg.hdr_enabled &&
        last_shadow_res_ == shadow_res &&
        std::fabs(last_cloud_scale_ - cloud_scale) < 1e-4f &&
        last_major_version_ == caps.major_version &&
        last_has_rgba16f_ == caps.has_rgba16f &&
        last_has_r11g11b10f_ == caps.has_r11g11b10f &&
        last_has_depth_tex_ == caps.has_depth_texture &&
        last_has_oes_depth24_ == caps.has_oes_depth24 &&
        last_has_blit_ == caps.has_blit_framebuffer) {
        return scene_ready_;
    }

    GLStateGuard guard;
    // Bind textures strictly on unit 0 so GLStateGuard restores every unit we touch.
    glActiveTexture(GL_TEXTURE0);
    Destroy();
    owner_ctx_ = cur_ctx;

    const bool is_es3 = caps.major_version >= 3;

    // 1. SceneFBO (with color format & depth format fallback)
    std::array<ColorFormatSpec, 3> color_candidates{};
    const int color_count = BuildColorCandidates(cfg, caps, color_candidates);
    std::array<DepthFormatSpec, 4> depth_candidates{};
    const int depth_count = BuildDepthCandidates(caps, true, depth_candidates);

    ColorFormatSpec chosen_color{};
    DepthFormatSpec chosen_depth{};
    for (int ci = 0; ci < color_count && !scene_ready_; ++ci) {
        for (int di = 0; di < depth_count && !scene_ready_; ++di) {
            GLenum status = GL_FRAMEBUFFER_COMPLETE;
            if (TryCreateColorDepthFBO(target_w,
                                       target_h,
                                       color_candidates[static_cast<std::size_t>(ci)],
                                       depth_candidates[static_cast<std::size_t>(di)],
                                       is_es3,
                                       scene_,
                                       status)) {
                chosen_color = color_candidates[static_cast<std::size_t>(ci)];
                chosen_depth = depth_candidates[static_cast<std::size_t>(di)];
                scene_depth_is_rbo_ = chosen_depth.is_rbo;
                scene_ready_ = true;
                hdr_active_ = chosen_color.is_hdr;
            } else if (logger) {
                logger->Warn(
                    "FBOManager: SceneFBO (%dx%d, %s, depth_rbo=%d) incomplete (status=0x%x)",
                    target_w,
                    target_h,
                    ColorFormatName(color_candidates[static_cast<std::size_t>(ci)].internal_fmt),
                    depth_candidates[static_cast<std::size_t>(di)].is_rbo ? 1 : 0,
                    static_cast<unsigned int>(status));
            }
        }
    }

    if (!scene_ready_) {
        if (logger) {
            logger->Error("FBOManager: failed to create any complete SceneFBO for %dx%d",
                          target_w, target_h);
        }
        chosen_color = is_es3 ? ColorFormatSpec{GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false}
                              : ColorFormatSpec{GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE, false};
    }

    // 2. SceneColorCopy + SceneDepthCopy (TBDR-safe read textures for water)
    if (scene_ready_ && is_es3 && caps.has_blit_framebuffer && !chosen_depth.is_rbo) {
        GLenum status = GL_FRAMEBUFFER_COMPLETE;
        if (TryCreateColorDepthFBO(target_w,
                                   target_h,
                                   chosen_color,
                                   chosen_depth,
                                   is_es3,
                                   scene_copy_,
                                   status)) {
            water_resolve_ready_ = true;
        } else {
            water_resolve_ready_ = false;
            if (logger) {
                logger->Warn(
                    "FBOManager: SceneCopy (%dx%d, %s) incomplete (status=0x%x); water resolve disabled",
                    target_w,
                    target_h,
                    ColorFormatName(chosen_color.internal_fmt),
                    static_cast<unsigned int>(status));
            }
        }
    } else if (logger && scene_ready_) {
        logger->Warn(
            "FBOManager: water resolve unavailable (es3=%d, blit=%d, depth_rbo=%d); "
            "degrading cleanly",
            is_es3 ? 1 : 0,
            caps.has_blit_framebuffer ? 1 : 0,
            chosen_depth.is_rbo ? 1 : 0);
    }

    // 3. ShadowFBO (depth-only square texture FBO)
    if (caps.has_depth_texture || is_es3) {
        std::array<DepthFormatSpec, 4> shadow_candidates{};
        const int shadow_count = BuildDepthCandidates(caps, false, shadow_candidates);
        for (int si = 0; si < shadow_count && !shadow_ready_; ++si) {
            GLenum status = GL_FRAMEBUFFER_COMPLETE;
            if (TryCreateDepthOnlyFBO(shadow_res,
                                      shadow_candidates[static_cast<std::size_t>(si)],
                                      is_es3,
                                      shadow_,
                                      status)) {
                shadow_ready_ = true;
            } else if (logger) {
                logger->Warn("FBOManager: ShadowFBO (%dx%d) incomplete (status=0x%x)",
                             shadow_res, shadow_res, static_cast<unsigned int>(status));
            }
        }
        if (!shadow_ready_ && logger) {
            logger->Error("FBOManager: ShadowFBO disabled after completeness failures (%dx%d)",
                          shadow_res, shadow_res);
        }
    } else if (logger) {
        logger->Warn("FBOManager: depth textures unsupported; ShadowFBO disabled");
    }

    // 4. Bloom mip pyramid (5 descending half-res levels, min 4x4)
    int mip_w = target_w;
    int mip_h = target_h;
    bloom_mip_count_ = 0;
    for (int i = 0; i < kBloomMipCount; ++i) {
        mip_w = std::max(4, mip_w / 2);
        mip_h = std::max(4, mip_h / 2);
        if (CreateColorOnlyWithFallback(mip_w,
                                        mip_h,
                                        chosen_color,
                                        is_es3,
                                        "BloomMip",
                                        bloom_mips_[static_cast<std::size_t>(i)])) {
            ++bloom_mip_count_;
        } else {
            break;
        }
    }

    // 5. CloudFBO (scaled resolution)
    const int cloud_w = std::clamp(
        static_cast<int>(static_cast<float>(target_w) * cloud_scale), 4, static_cast<int>(max_tex_size));
    const int cloud_h = std::clamp(
        static_cast<int>(static_cast<float>(target_h) * cloud_scale), 4, static_cast<int>(max_tex_size));
    CreateColorOnlyWithFallback(cloud_w, cloud_h, chosen_color, is_es3, "CloudFBO", cloud_);

    // 6. GodRayFBO (half-res)
    const int godray_w = std::max(4, target_w / 2);
    const int godray_h = std::max(4, target_h / 2);
    CreateColorOnlyWithFallback(godray_w, godray_h, chosen_color, is_es3, "GodRayFBO", godray_);

    initialized_ = true;
    last_w_ = target_w;
    last_h_ = target_h;
    last_hdr_enabled_ = cfg.hdr_enabled;
    last_shadow_res_ = shadow_res;
    last_cloud_scale_ = cloud_scale;
    last_major_version_ = caps.major_version;
    last_has_rgba16f_ = caps.has_rgba16f;
    last_has_r11g11b10f_ = caps.has_r11g11b10f;
    last_has_depth_tex_ = caps.has_depth_texture;
    last_has_oes_depth24_ = caps.has_oes_depth24;
    last_has_blit_ = caps.has_blit_framebuffer;

    if (logger) {
        logger->Info(
            "FBOManager: targets ready %dx%d | scene=%d fmt=%s hdr=%d | water_copy=%d | "
            "shadow=%d (%dx%d) | bloom_mips=%d | cloud=%dx%d | godray=%dx%d",
            target_w,
            target_h,
            scene_ready_ ? 1 : 0,
            scene_ready_ ? ColorFormatName(scene_.color_internal_fmt) : "NONE",
            hdr_active_ ? 1 : 0,
            water_resolve_ready_ ? 1 : 0,
            shadow_ready_ ? 1 : 0,
            shadow_.width,
            shadow_.height,
            bloom_mip_count_,
            cloud_.width,
            cloud_.height,
            godray_.width,
            godray_.height);
    }

    return scene_ready_;
}

bool FBOManager::ResolveSceneForWater() {
    if (!water_resolve_ready_ || !scene_ready_ ||
        scene_.fbo == 0 || scene_copy_.fbo == 0 ||
        scene_depth_is_rbo_) {
        return false;
    }

    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT || cur_ctx != owner_ctx_) {
        return false;
    }

    GLStateGuard guard;
    // glBlitFramebuffer respects GL_SCISSOR_TEST on ES 3.0; disable to copy full target.
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, scene_.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_copy_.fbo);
    glBlitFramebuffer(0,
                      0,
                      scene_.width,
                      scene_.height,
                      0,
                      0,
                      scene_copy_.width,
                      scene_copy_.height,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                      GL_NEAREST);
    return true;
}

bool FBOManager::IsSceneReady() const {
    return scene_ready_;
}

bool FBOManager::IsWaterResolveReady() const {
    return water_resolve_ready_;
}

bool FBOManager::IsShadowReady() const {
    return shadow_ready_;
}

bool FBOManager::IsHDR() const {
    return hdr_active_;
}

const FBO& FBOManager::Scene() const {
    return scene_;
}

const FBO& FBOManager::SceneCopy() const {
    return scene_copy_;
}

const FBO& FBOManager::Shadow() const {
    return shadow_;
}

const FBO& FBOManager::Cloud() const {
    return cloud_;
}

const FBO& FBOManager::GodRay() const {
    return godray_;
}

const FBO& FBOManager::BloomMip(int i) const {
    static const FBO kEmpty{};
    if (i < 0 || i >= bloom_mip_count_) {
        return kEmpty;
    }
    return bloom_mips_[static_cast<std::size_t>(i)];
}

int FBOManager::BloomMipCount() const {
    return bloom_mip_count_;
}

}  // namespace igfx
