#include "core/gesture.hpp"

#include <algorithm>
#include <cmath>

namespace igfx {

namespace {

constexpr int kTouchUp = 0;
constexpr int kTouchDown = 1;
constexpr int kTouchMove = 2;

}  // namespace

void GestureDetector::SetRequiredFingers(int fingers) {
    required_fingers_ = std::clamp(fingers, kMinFingers, kMaxFingers);
}

int GestureDetector::GetRequiredFingers() const {
    return required_fingers_;
}

void GestureDetector::Reset() {
    pointers_.fill(ActivePointer{});
    active_count_ = 0;
    seq_start_time_sec_ = 0.0;
    seq_armed_ = false;
    seq_disarmed_ = false;
    ResetCornerState();
}

int GestureDetector::FindPointerIndex(int pointer_id) const {
    for (std::size_t i = 0; i < active_count_; ++i) {
        if (pointers_[i].active && pointers_[i].pointer_id == pointer_id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void GestureDetector::RemovePointerAt(std::size_t idx) {
    if (idx >= active_count_) {
        return;
    }
    --active_count_;
    if (idx != active_count_) {
        pointers_[idx] = pointers_[active_count_];
    }
    pointers_[active_count_] = ActivePointer{};
}

bool GestureDetector::IsInTopRightCorner(int x, int y, int screen_w, int screen_h) {
    if (screen_w <= 0 || screen_h <= 0) {
        return false;
    }
    if (x < 0 || y < 0 || x > screen_w) {
        return false;
    }
    return static_cast<float>(x) >= static_cast<float>(screen_w) * 0.85f &&
           static_cast<float>(y) <= static_cast<float>(screen_h) * 0.15f;
}

void GestureDetector::ResetCornerState() {
    corner_candidate_active_ = false;
    corner_pointer_id_ = 0;
    corner_down_time_sec_ = 0.0;
    corner_tap_count_ = 0;
    last_corner_tap_up_time_sec_ = 0.0;
}

bool GestureDetector::OnTouch(const TouchEvent& ev,
                              int screen_w,
                              int screen_h,
                              bool /*menu_open*/) {
    if (screen_w <= 0 || screen_h <= 0 || !std::isfinite(ev.time_sec)) {
        return false;
    }

    if (ev.type == kTouchDown) {
        const int existing_idx = FindPointerIndex(ev.pointer_id);
        if (existing_idx >= 0) {
            // Duplicate DOWN for an already-active pointer: refresh position without
            // inflating active_count_ or resetting down_time_sec.
            ActivePointer& ptr = pointers_[static_cast<std::size_t>(existing_idx)];
            ptr.x = ev.x;
            ptr.y = ev.y;
            const double seq_dt = ev.time_sec - seq_start_time_sec_;
            if (seq_dt < 0.0 || seq_dt > kMultiTapMaxDurationSec) {
                seq_armed_ = false;
                seq_disarmed_ = true;
            }
            if (corner_candidate_active_ && corner_pointer_id_ == ev.pointer_id) {
                ResetCornerState();
            }
            return false;
        }

        if (active_count_ >= kMaxPointers) {
            const double seq_dt = ev.time_sec - seq_start_time_sec_;
            if (seq_dt < 0.0 || seq_dt > kMultiTapMaxDurationSec) {
                seq_armed_ = false;
                seq_disarmed_ = true;
            }
            ResetCornerState();
            return false;
        }

        if (active_count_ == 0) {
            seq_start_time_sec_ = ev.time_sec;
            seq_armed_ = false;
            seq_disarmed_ = false;
        }

        pointers_[active_count_] = ActivePointer{
            true,
            ev.pointer_id,
            ev.x,
            ev.y,
            ev.time_sec,
        };
        ++active_count_;

        const double seq_dt = ev.time_sec - seq_start_time_sec_;
        if (seq_dt < 0.0 || seq_dt > kMultiTapMaxDurationSec) {
            seq_armed_ = false;
            seq_disarmed_ = true;
        } else if (!seq_disarmed_ && static_cast<int>(active_count_) >= required_fingers_) {
            seq_armed_ = true;
        }

        if (active_count_ > 1) {
            ResetCornerState();
        } else {
            if (!IsInTopRightCorner(ev.x, ev.y, screen_w, screen_h)) {
                ResetCornerState();
            } else {
                if (corner_tap_count_ > 0) {
                    const double gap = ev.time_sec - last_corner_tap_up_time_sec_;
                    if (gap < 0.0 || gap > kCornerTapMaxGapSec) {
                        corner_tap_count_ = 0;
                    }
                }
                corner_candidate_active_ = true;
                corner_pointer_id_ = ev.pointer_id;
                corner_down_time_sec_ = ev.time_sec;
            }
        }
        return false;
    }

    if (ev.type == kTouchMove) {
        const int idx = FindPointerIndex(ev.pointer_id);
        if (idx < 0) {
            return false;
        }
        ActivePointer& ptr = pointers_[static_cast<std::size_t>(idx)];
        ptr.x = ev.x;
        ptr.y = ev.y;

        const double seq_dt = ev.time_sec - seq_start_time_sec_;
        if (seq_dt < 0.0 || seq_dt > kMultiTapMaxDurationSec) {
            seq_armed_ = false;
            seq_disarmed_ = true;
        }

        if (corner_candidate_active_) {
            const double hold_dt = ev.time_sec - corner_down_time_sec_;
            if (ev.pointer_id != corner_pointer_id_ ||
                !IsInTopRightCorner(ev.x, ev.y, screen_w, screen_h) ||
                hold_dt < 0.0 || hold_dt > kCornerTapMaxHoldSec) {
                ResetCornerState();
            }
        }
        return false;
    }

    if (ev.type == kTouchUp) {
        const int idx = FindPointerIndex(ev.pointer_id);
        if (idx < 0) {
            // Orphan UP: ignore safely.
            return false;
        }
        RemovePointerAt(static_cast<std::size_t>(idx));

        const double seq_dt = ev.time_sec - seq_start_time_sec_;
        if (seq_dt < 0.0 || seq_dt > kMultiTapMaxDurationSec) {
            seq_armed_ = false;
            seq_disarmed_ = true;
        }

        bool multi_triggered = false;
        if (active_count_ == 0) {
            multi_triggered = seq_armed_ && !seq_disarmed_;
            seq_armed_ = false;
            seq_disarmed_ = false;
            seq_start_time_sec_ = 0.0;
        }

        bool corner_triggered = false;
        if (corner_candidate_active_ && ev.pointer_id == corner_pointer_id_) {
            corner_candidate_active_ = false;
            const double hold_dt = ev.time_sec - corner_down_time_sec_;
            if (IsInTopRightCorner(ev.x, ev.y, screen_w, screen_h) &&
                hold_dt >= 0.0 && hold_dt <= kCornerTapMaxHoldSec) {
                ++corner_tap_count_;
                last_corner_tap_up_time_sec_ = ev.time_sec;
                if (corner_tap_count_ >= kCornerRequiredTaps) {
                    corner_triggered = true;
                    ResetCornerState();
                }
            } else {
                ResetCornerState();
            }
        } else if (corner_candidate_active_) {
            ResetCornerState();
        }

        if (multi_triggered) {
            ResetCornerState();
            return true;
        }
        return corner_triggered;
    }

    return false;
}

}  // namespace igfx
