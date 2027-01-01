#pragma once

#include <EGL/egl.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <vector>

#include "core/config.hpp"
#include "core/gesture.hpp"
#include "hooks/gl_hooks.hpp"

#if defined(INFINITYGFX_HAS_IMGUI)
struct ImGuiContext;
#endif

namespace igfx {

/// Touch-friendly Dear ImGui configuration menu overlay for InfinityGFX.
/// Never intercepts gameplay touches while closed (`IsOpen() == false`).
class MenuUI {
public:
    struct MenuCallbacks {
        std::function<void(Preset)> on_preset;
        std::function<void()> on_reload_shaders;
        std::function<void()> on_save_config;
    };

    MenuUI() = default;
    ~MenuUI();

    MenuUI(const MenuUI&) = delete;
    MenuUI& operator=(const MenuUI&) = delete;
    MenuUI(MenuUI&&) = delete;
    MenuUI& operator=(MenuUI&&) = delete;

    /// Initializes the ImGui context and OpenGL ES renderer backend for the active
    /// EGL context (`#version 300 es` on ES 3.0+, `#version 100` otherwise).
    /// Must be called on the GL render thread with a current EGL context.
    bool Init(const GLCaps& caps);

    /// Tears down ImGui and backend state. Safe to call even if context was lost.
    void Shutdown();

    /// Processes touch input through GestureDetector first, toggling `open_` on gesture.
    /// Always returns `false` when `open_` was `false` (never steals gameplay touches).
    /// Consumes touch input (`true`) and queues pointer events for ImGui when open.
    bool HandleTouch(const TouchEvent& ev,
                     int screen_w,
                     int screen_h,
                     int required_fingers);

    /// Draws the configuration overlay onto the currently bound framebuffer.
    /// Must be called on the GL render thread (caller should wrap in GLStateGuard).
    void Render(GraphicsConfig& cfg,
                float frame_ms,
                int screen_w,
                int screen_h,
                const MenuCallbacks& cbs,
                const char* status_text = nullptr);

    bool IsOpen() const;

private:
    struct QueuedTouch {
        float x = 0.0f;
        float y = 0.0f;
        bool has_button = false;
        bool button_down = false;
    };

    void EnqueueTouchLocked(const QueuedTouch& qt);

    std::atomic<bool> open_{false};
    std::mutex touch_mutex_;
    GestureDetector gesture_;
    int imgui_pointer_id_ = -1;
    std::vector<QueuedTouch> pending_touches_;

    bool initialized_ = false;
    EGLContext owner_ctx_ = EGL_NO_CONTEXT;
#if defined(INFINITYGFX_HAS_IMGUI)
    ImGuiContext* ctx_ = nullptr;
#endif
};

using MenuCallbacks = MenuUI::MenuCallbacks;

}  // namespace igfx
