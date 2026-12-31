#pragma once

#include <array>
#include <cstddef>

namespace igfx {

/// Touch input event passed to GestureDetector::OnTouch.
/// `type`: 0 = UP, 1 = DOWN, 2 = MOVE.
struct TouchEvent {
    int type = 0;
    int pointer_id = 0;
    int x = 0;
    int y = 0;
    double time_sec = 0.0;
};

/// Non-intrusive touch gesture detector for toggling the InfinityGFX ImGui menu.
///
/// Primary gesture: simultaneous multi-finger tap (>= required_fingers, default 3,
/// clamped to [2, 5]) pressed and released within 0.6s, firing once on final release.
///
/// Secondary fallback gesture: 3 consecutive single-finger quick taps (UP within 0.35s
/// of DOWN, consecutive taps within 0.45s gap) strictly inside the top-right 15%
/// corner box (x >= screen_w * 0.85f && y <= screen_h * 0.15f).
class GestureDetector {
public:
    static constexpr std::size_t kMaxPointers = 10;
    static constexpr int kMinFingers = 2;
    static constexpr int kMaxFingers = 5;
    static constexpr int kDefaultFingers = 3;

    static constexpr double kMultiTapMaxDurationSec = 0.6;
    static constexpr double kCornerTapMaxHoldSec = 0.35;
    static constexpr double kCornerTapMaxGapSec = 0.45;
    static constexpr int kCornerRequiredTaps = 3;

    void SetRequiredFingers(int fingers);
    int GetRequiredFingers() const;
    void Reset();

    bool OnTouch(const TouchEvent& ev, int screen_w, int screen_h, bool menu_open);

private:
    struct ActivePointer {
        bool active = false;
        int pointer_id = 0;
        int x = 0;
        int y = 0;
        double down_time_sec = 0.0;
    };

    int required_fingers_ = kDefaultFingers;

    std::array<ActivePointer, kMaxPointers> pointers_{};
    std::size_t active_count_ = 0;

    // Multi-finger simultaneous tap sequence spanning 0 -> N -> 0 active pointers.
    double seq_start_time_sec_ = 0.0;
    bool seq_armed_ = false;
    bool seq_disarmed_ = false;

    // Top-right corner triple-tap fallback state.
    bool corner_candidate_active_ = false;
    int corner_pointer_id_ = 0;
    double corner_down_time_sec_ = 0.0;
    int corner_tap_count_ = 0;
    double last_corner_tap_up_time_sec_ = 0.0;

    int FindPointerIndex(int pointer_id) const;
    void RemovePointerAt(std::size_t idx);
    static bool IsInTopRightCorner(int x, int y, int screen_w, int screen_h);
    void ResetCornerState();
};

}  // namespace igfx
