#include "ui/menu.hpp"

#include <GLES3/gl3.h>
#include <mod/logger.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#if defined(INFINITYGFX_HAS_IMGUI)
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#endif

namespace igfx {

namespace {

constexpr int kTouchUp = 0;
constexpr int kTouchDown = 1;
constexpr int kTouchMove = 2;

constexpr std::size_t kMaxPendingTouches = 256u;
constexpr float kTouchScale = 2.2f;

#if defined(INFINITYGFX_HAS_IMGUI)

bool DiscreteIntButtons(const char* label,
                        int& value,
                        const int* options,
                        const char* const* option_labels,
                        int count) {
    bool changed = false;
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    for (int i = 0; i < count; ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        const bool selected = (value == options[i]);
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.88f, 1.0f));
        }
        ImGui::PushID(i);
        if (ImGui::Button(option_labels[i])) {
            if (value != options[i]) {
                value = options[i];
                changed = true;
            }
        }
        ImGui::PopID();
        if (selected) {
            ImGui::PopStyleColor();
        }
    }
    return changed;
}

#endif  // INFINITYGFX_HAS_IMGUI

}  // namespace

MenuUI::~MenuUI() {
    Shutdown();
}

bool MenuUI::Init(const GLCaps& caps) {
#if !defined(INFINITYGFX_HAS_IMGUI)
    (void)caps;
    return false;
#else
    const EGLContext cur_ctx = eglGetCurrentContext();
    if (cur_ctx == EGL_NO_CONTEXT) {
        return false;
    }

    if (initialized_ && owner_ctx_ == cur_ctx && ctx_ != nullptr) {
        return true;
    }

    if (initialized_ || ctx_ != nullptr) {
        Shutdown();
    }

    IMGUI_CHECKVERSION();
    ctx_ = ImGui::CreateContext();
    if (!ctx_) {
        if (logger) {
            logger->Error("MenuUI: ImGui::CreateContext failed");
        }
        return false;
    }

    ImGui::SetCurrentContext(ctx_);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 10.0f;
    style.FrameRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.FramePadding = ImVec2(10.0f, 8.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.GrabMinSize = 18.0f;
    style.ScrollbarSize = 22.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.08f, 0.11f, 0.88f);
    style.Colors[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.13f, 0.18f, 0.95f);
    style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.14f, 0.24f, 0.38f, 0.95f);
    style.ScaleAllSizes(kTouchScale);
    io.FontGlobalScale = kTouchScale;

    const char* glsl_version = (caps.major_version >= 3) ? "#version 300 es" : "#version 100";
    if (!ImGui_ImplOpenGL3_Init(glsl_version)) {
        if (logger) {
            logger->Error("MenuUI: ImGui_ImplOpenGL3_Init(%s) failed", glsl_version);
        }
        ImGui::DestroyContext(ctx_);
        ctx_ = nullptr;
        return false;
    }

    owner_ctx_ = cur_ctx;
    initialized_ = true;

    if (logger) {
        logger->Info("MenuUI: initialized Dear ImGui (%s, scale=%.1f)",
                     glsl_version, static_cast<double>(kTouchScale));
    }
    return true;
#endif
}

void MenuUI::Shutdown() {
#if defined(INFINITYGFX_HAS_IMGUI)
    if (ctx_ != nullptr) {
        ImGui::SetCurrentContext(ctx_);
        const EGLContext cur_ctx = eglGetCurrentContext();
        if (initialized_ && cur_ctx != EGL_NO_CONTEXT && cur_ctx == owner_ctx_) {
            ImGui_ImplOpenGL3_Shutdown();
        }
        ImGui::DestroyContext(ctx_);
        ctx_ = nullptr;
    }
#endif
    initialized_ = false;
    owner_ctx_ = EGL_NO_CONTEXT;
    {
        std::lock_guard<std::mutex> lock(touch_mutex_);
        pending_touches_.clear();
        imgui_pointer_id_ = -1;
    }
}

void MenuUI::EnqueueTouchLocked(const QueuedTouch& qt) {
    if (pending_touches_.size() >= kMaxPendingTouches) {
        pending_touches_.erase(pending_touches_.begin());
    }
    pending_touches_.push_back(qt);
}

bool MenuUI::HandleTouch(const TouchEvent& ev,
                         int screen_w,
                         int screen_h,
                         int required_fingers) {
    std::lock_guard<std::mutex> lock(touch_mutex_);

    gesture_.SetRequiredFingers(required_fingers);
    const bool was_open = open_.load(std::memory_order_relaxed);
    const bool toggled = gesture_.OnTouch(ev, screen_w, screen_h, was_open);

    if (toggled) {
        const bool now_open = !was_open;
        open_.store(now_open, std::memory_order_release);
        imgui_pointer_id_ = -1;
        if (!now_open) {
            pending_touches_.clear();
            EnqueueTouchLocked({static_cast<float>(ev.x), static_cast<float>(ev.y), true, false});
        }
        if (logger) {
            logger->Info("MenuUI: %s via touch gesture", now_open ? "opened" : "closed");
        }
        // Never steal the final UP event when transitioning closed -> open so gameplay
        // receives a matching UP for the gesture's fingers.
        return was_open;
    }

    if (!was_open) {
        // Never steal gameplay touches while menu is closed.
        return false;
    }

    if (ev.type == kTouchDown) {
        if (imgui_pointer_id_ < 0) {
            imgui_pointer_id_ = ev.pointer_id;
            EnqueueTouchLocked(
                {static_cast<float>(ev.x), static_cast<float>(ev.y), true, true});
        }
    } else if (ev.type == kTouchMove) {
        if (ev.pointer_id == imgui_pointer_id_) {
            EnqueueTouchLocked(
                {static_cast<float>(ev.x), static_cast<float>(ev.y), false, false});
        }
    } else if (ev.type == kTouchUp) {
        if (ev.pointer_id == imgui_pointer_id_) {
            EnqueueTouchLocked(
                {static_cast<float>(ev.x), static_cast<float>(ev.y), true, false});
            imgui_pointer_id_ = -1;
        }
    }

    return true;
}

void MenuUI::Render(GraphicsConfig& cfg,
                    float frame_ms,
                    int screen_w,
                    int screen_h,
                    const MenuCallbacks& cbs,
                    const char* status_text) {
#if !defined(INFINITYGFX_HAS_IMGUI)
    (void)cfg;
    (void)frame_ms;
    (void)screen_w;
    (void)screen_h;
    (void)cbs;
    return;
#else
    if (!open_.load(std::memory_order_acquire) || !initialized_ || ctx_ == nullptr) {
        return;
    }
    if (screen_w <= 0 || screen_h <= 0) {
        return;
    }

    ImGui::SetCurrentContext(ctx_);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(screen_w), static_cast<float>(screen_h));
    io.DeltaTime = (std::isfinite(frame_ms) && frame_ms > 0.0f)
                       ? std::clamp(frame_ms / 1000.0f, 1.0f / 240.0f, 0.25f)
                       : (1.0f / 60.0f);

    std::vector<QueuedTouch> drained;
    {
        std::lock_guard<std::mutex> lock(touch_mutex_);
        drained.swap(pending_touches_);
    }

    if (!drained.empty()) {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        for (const QueuedTouch& qt : drained) {
            io.AddMousePosEvent(qt.x, qt.y);
            if (qt.has_button) {
                io.AddMouseButtonEvent(0, qt.button_down);
            }
        }
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    const float win_w = std::clamp(static_cast<float>(screen_w) * 0.56f, 420.0f, 980.0f);
    const float win_h = std::clamp(static_cast<float>(screen_h) * 0.84f, 360.0f, 920.0f);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2(static_cast<float>(screen_w) * 0.04f, static_cast<float>(screen_h) * 0.08f),
        ImGuiCond_FirstUseEver);

    bool window_open = true;
    if (ImGui::Begin("InfinityGFX v2.0 (arm64)", &window_open, ImGuiWindowFlags_NoCollapse)) {
        const float safe_ms = (std::isfinite(frame_ms) && frame_ms > 0.01f) ? frame_ms : 16.67f;
        const float fps = 1000.0f / safe_ms;
        ImGui::Text("FPS: %.1f (%.2f ms) | Preset: %s",
                    static_cast<double>(fps),
                    static_cast<double>(safe_ms),
                    PresetName(cfg.preset));
        if (status_text && status_text[0] != '\0') {
            ImGui::TextWrapped("%s", status_text);
        }
        ImGui::Separator();

        // Preset selector buttons
        ImGui::TextUnformatted("Preset:");
        ImGui::SameLine();
        const Preset presets[3] = {Preset::Low, Preset::Medium, Preset::High};
        for (int i = 0; i < 3; ++i) {
            if (i > 0) {
                ImGui::SameLine();
            }
            const bool active = (cfg.preset == presets[i]);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.88f, 1.0f));
            }
            if (ImGui::Button(PresetName(presets[i]))) {
                const int kept_fingers = cfg.menu_toggle_fingers;
                cfg = MakePreset(presets[i]);
                cfg.menu_toggle_fingers = kept_fingers;
                if (cbs.on_preset) {
                    cbs.on_preset(presets[i]);
                }
            }
            if (active) {
                ImGui::PopStyleColor();
            }
        }
        ImGui::Separator();

        if (ImGui::CollapsingHeader("Lighting", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox("HDR Rendering", &cfg.hdr_enabled);
            static constexpr int kLightOpts[3] = {4, 8, 16};
            static constexpr const char* kLightLabels[3] = {"4", "8", "16"};
            DiscreteIntButtons("Max Point Lights:", cfg.max_point_lights,
                               kLightOpts, kLightLabels, 3);
        }

        if (ImGui::CollapsingHeader("Water & Foliage")) {
            ImGui::Checkbox("Enhanced Water", &cfg.water_enabled);
            ImGui::Checkbox("Water Refraction", &cfg.water_refraction);
            ImGui::Checkbox("Foliage Wind", &cfg.foliage_wind_enabled);
            ImGui::SliderFloat("Wind Strength", &cfg.foliage_wind_strength, 0.0f, 2.0f, "%.2f");
            ImGui::Checkbox("Proximity Bend", &cfg.foliage_proximity_bend);
        }

        if (ImGui::CollapsingHeader("Shadows")) {
            ImGui::Checkbox("Dynamic Shadows", &cfg.shadows_enabled);
            static constexpr int kShadowRes[3] = {512, 1024, 2048};
            static constexpr const char* kShadowLabels[3] = {"512", "1024", "2048"};
            DiscreteIntButtons("Shadow Resolution:", cfg.shadow_resolution,
                               kShadowRes, kShadowLabels, 3);
            ImGui::SliderFloat("Shadow Distance", &cfg.shadow_distance, 20.0f, 200.0f, "%.0f m");
            ImGui::SliderFloat("Shadow Strength", &cfg.shadow_strength, 0.0f, 1.0f, "%.2f");
        }

        if (ImGui::CollapsingHeader("Sky & Clouds")) {
            ImGui::Checkbox("Volumetric Clouds (needs SceneDepth)", &cfg.clouds_enabled);
            ImGui::SliderFloat("Cloud Scale", &cfg.cloud_scale, 0.25f, 0.50f, "%.2f");
            static constexpr int kCloudSteps[3] = {8, 16, 24};
            static constexpr const char* kCloudLabels[3] = {"8", "16", "24"};
            DiscreteIntButtons("Cloud Steps:", cfg.cloud_steps,
                               kCloudSteps, kCloudLabels, 3);
            ImGui::Checkbox("God Rays", &cfg.godrays_enabled);
            ImGui::SliderFloat("God Rays Strength", &cfg.godrays_strength, 0.0f, 2.0f, "%.2f");
        }

        if (ImGui::CollapsingHeader("Post-Process")) {
            ImGui::Checkbox("Bloom", &cfg.bloom_enabled);
            ImGui::SliderFloat("Bloom Intensity", &cfg.bloom_intensity, 0.0f, 2.0f, "%.2f");
            ImGui::SliderFloat("Bloom Threshold", &cfg.bloom_threshold, 0.40f, 1.00f, "%.2f");
            ImGui::SliderFloat("Mist Intensity", &cfg.mist_intensity, 0.0f, 2.0f, "%.2f");
            ImGui::Checkbox("Tone Mapping", &cfg.tone_mapping_enabled);
            ImGui::SliderFloat("Exposure", &cfg.exposure, 0.25f, 4.0f, "%.2f");
            ImGui::SliderFloat("Warmth", &cfg.warmth, -0.50f, 0.50f, "%.2f");
            ImGui::SliderFloat("Saturation", &cfg.saturation, 0.50f, 1.60f, "%.2f");
            ImGui::SliderFloat("Split-Tone", &cfg.split_tone, 0.0f, 2.0f, "%.2f");
            ImGui::SliderFloat("Contrast", &cfg.contrast, 0.0f, 0.50f, "%.2f");
            ImGui::SliderFloat("Vignette", &cfg.vignette, 0.0f, 0.50f, "%.2f");
            ImGui::Checkbox("FXAA", &cfg.fxaa_enabled);
            ImGui::SliderInt("Toggle Fingers", &cfg.menu_toggle_fingers, 2, 5);
        }

        ImGui::Separator();
        if (ImGui::Button("Reload Shaders")) {
            if (cbs.on_reload_shaders) {
                cbs.on_reload_shaders();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Save Config")) {
            if (cbs.on_save_config) {
                cbs.on_save_config();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset")) {
            const int kept_fingers = cfg.menu_toggle_fingers;
            cfg = MakePreset(Preset::High);
            cfg.menu_toggle_fingers = kept_fingers;
        }
        ImGui::SameLine();
        if (ImGui::Button("Close")) {
            window_open = false;
        }
    }
    ImGui::End();

    if (!window_open) {
        open_.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(touch_mutex_);
        pending_touches_.clear();
        imgui_pointer_id_ = -1;
    }

    ImGui::Render();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, screen_w, screen_h);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#endif
}

bool MenuUI::IsOpen() const {
    return open_.load(std::memory_order_acquire);
}

}  // namespace igfx
