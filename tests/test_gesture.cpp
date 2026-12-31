#include "test_harness.hpp"
#include "core/gesture.hpp"

#include <limits>

namespace {

constexpr int kTouchUp = 0;
constexpr int kTouchDown = 1;
constexpr int kTouchMove = 2;

constexpr int kScreenW = 1920;
constexpr int kScreenH = 1080;

}  // namespace

IGFX_TEST(SingleFingerGameplayTouchesAlwaysReturnFalse) {
    igfx::GestureDetector det;

    // Single-finger tap in center gameplay area (both menu closed and open).
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 960, 540, 1.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 970, 550, 1.05}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 970, 550, 1.10}, kScreenW, kScreenH, false));

    // Many consecutive single-finger taps and drags across gameplay areas (not top-right corner).
    for (int i = 0; i < 6; ++i) {
        const double base = 2.0 + i * 0.15;
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 300 + i * 20, 400, base}, kScreenW, kScreenH, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 450, 600, base + 0.04}, kScreenW, kScreenH, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 450, 600, base + 0.08}, kScreenW, kScreenH, false));
    }

    // Long single-finger joystick drag.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 200, 800, 10.0}, kScreenW, kScreenH, false));
    for (int step = 1; step <= 10; ++step) {
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 200 + step * 10, 800 - step * 10, 10.0 + step * 0.1},
                                      kScreenW, kScreenH, false));
    }
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 300, 700, 11.2}, kScreenW, kScreenH, false));
}

IGFX_TEST(SimultaneousThreeFingerQuickTapTriggersOnceOnRelease) {
    igfx::GestureDetector det;
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 3);

    // 3 fingers down quickly within 0.6s.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 1.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 600, 500, 1.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 800, 500, 1.04}, kScreenW, kScreenH, false));

    // Slight jitter moves while held briefly.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 405, 502, 1.10}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 1, 604, 501, 1.11}, kScreenW, kScreenH, false));

    // Releases: fires exactly once when the final finger lifts.
    int triggers = 0;
    if (det.OnTouch({kTouchUp, 0, 405, 502, 1.20}, kScreenW, kScreenH, false)) {
        ++triggers;
    }
    IGFX_EXPECT_EQ(triggers, 0);
    if (det.OnTouch({kTouchUp, 1, 604, 501, 1.22}, kScreenW, kScreenH, false)) {
        ++triggers;
    }
    IGFX_EXPECT_EQ(triggers, 0);
    if (det.OnTouch({kTouchUp, 2, 800, 500, 1.25}, kScreenW, kScreenH, false)) {
        ++triggers;
    }
    IGFX_EXPECT_EQ(triggers, 1);

    // Can also toggle closed when menu_open == true.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 2.00}, kScreenW, kScreenH, true));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 600, 500, 2.01}, kScreenW, kScreenH, true));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 800, 500, 2.02}, kScreenW, kScreenH, true));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 400, 500, 2.10}, kScreenW, kScreenH, true));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 600, 500, 2.11}, kScreenW, kScreenH, true));
    IGFX_EXPECT_TRUE(det.OnTouch({kTouchUp, 2, 800, 500, 2.12}, kScreenW, kScreenH, true));
}

IGFX_TEST(SimultaneousThreeFingerHoldBeyondThresholdDoesNotTrigger) {
    igfx::GestureDetector det;

    // Press 3 fingers at t = 1.00..1.04, hold past 0.6s, release at t = 1.70..1.75.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 1.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 600, 500, 1.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 800, 500, 1.04}, kScreenW, kScreenH, false));

    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 420, 510, 1.65}, kScreenW, kScreenH, false));

    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 420, 510, 1.70}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 600, 500, 1.72}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 2, 800, 500, 1.75}, kScreenW, kScreenH, false));

    // Also verify hold without MOVE events (> 0.6s) disarms on UP.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 5.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 600, 500, 5.01}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 800, 500, 5.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 400, 500, 5.65}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 600, 500, 5.66}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 2, 800, 500, 5.67}, kScreenW, kScreenH, false));

    // Holding 1 finger for gameplay (> 0.6s) and tapping 2 other fingers does not trigger.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 200, 800, 10.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 900, 500, 11.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 1100, 500, 11.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 900, 500, 11.10}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 2, 1100, 500, 11.12}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 200, 800, 11.20}, kScreenW, kScreenH, false));
}

IGFX_TEST(ConfigurableRequiredFingersClampsAndControlsTwoFingerTap) {
    igfx::GestureDetector det;

    // Clamping check: [2, 5].
    det.SetRequiredFingers(1);
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 2);
    det.SetRequiredFingers(-10);
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 2);
    det.SetRequiredFingers(9);
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 5);
    det.SetRequiredFingers(3);
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 3);

    // 2-finger tap does NOT trigger when required_fingers == 3.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 1.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 700, 500, 1.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 400, 500, 1.12}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 700, 500, 1.14}, kScreenW, kScreenH, false));

    // Switch to 2 fingers: 2-finger quick tap triggers once on final release.
    det.SetRequiredFingers(2);
    IGFX_EXPECT_EQ(det.GetRequiredFingers(), 2);
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 400, 500, 2.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 700, 500, 2.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 400, 500, 2.12}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(det.OnTouch({kTouchUp, 1, 700, 500, 2.14}, kScreenW, kScreenH, false));
}

IGFX_TEST(TopRightCornerTripleTapTimingAndBounds) {
    igfx::GestureDetector det;
    // Top-right 15% of 1000x1000: x >= 850, y <= 150.
    constexpr int kW = 1000;
    constexpr int kH = 1000;

    // Valid triple-tap inside corner box (boundary x=850, y=150) within 0.45s gap.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 850, 150, 1.00}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 850, 150, 1.10}, kW, kH, false));

    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 1.45}, kW, kH, false));  // gap = 0.35s
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 1.55}, kW, kH, false));

    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 990, 10, 1.90}, kW, kH, false));  // gap = 0.35s
    IGFX_EXPECT_TRUE(det.OnTouch({kTouchUp, 1, 990, 10, 2.00}, kW, kH, false));

    // A 4th tap immediately after does not re-trigger (counter reset after 3rd).
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 2.15}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 2.20}, kW, kH, false));

    det.Reset();

    // Slow tap (> 0.35s hold) breaks the triple-tap sequence.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 3.00}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 3.10}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 3.20}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 3.60}, kW, kH, false));  // hold = 0.40s > 0.35s
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 3.70}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 3.80}, kW, kH, false));

    det.Reset();

    // Slow gap (> 0.45s between taps) does not trigger on 3rd tap.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 5.00}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 5.05}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 5.60}, kW, kH, false));  // gap = 0.55s > 0.45s
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 5.65}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 5.80}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 5.85}, kW, kH, false));

    det.Reset();

    // Taps just outside top-right corner (x=849 or y=151) do not trigger.
    for (int i = 0; i < 3; ++i) {
        const double t = 7.0 + i * 0.15;
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 849, 50, t}, kW, kH, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 849, 50, t + 0.05}, kW, kH, false));
    }
    for (int i = 0; i < 3; ++i) {
        const double t = 8.0 + i * 0.15;
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 151, t}, kW, kH, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 151, t + 0.05}, kW, kH, false));
    }

    // Dragging out of the corner box cancels the tap.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 9.00}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 9.05}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 9.15}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 950, 50, 9.20}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 950, 50, 9.30}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 0, 500, 500, 9.33}, kW, kH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 500, 500, 9.36}, kW, kH, false));
}

IGFX_TEST(OrphanUpDuplicateDownNegativeCoordsPointerCapAndInvalidScreenSafe) {
    igfx::GestureDetector det;

    // Orphan UP and orphan MOVE never crash or trigger.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 42, 500, 500, 0.10}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchMove, 42, 500, 500, 0.12}, kScreenW, kScreenH, false));

    // Duplicate DOWN for the same pointer_id must not inflate finger count to 3.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 500, 500, 1.00}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 505, 505, 1.02}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 510, 510, 1.04}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 510, 510, 1.10}, kScreenW, kScreenH, false));

    // Invalid screen dimensions (<= 0) do not trigger even on 3-finger or (0,0) corner coords.
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 0, 0, 2.00}, 0, 1080, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 1, 0, 0, 2.01}, 0, 1080, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 2, 0, 0, 2.02}, 0, 1080, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 0, 0, 2.05}, 0, 1080, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 1, 0, 0, 2.06}, 0, 1080, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 2, 0, 0, 2.07}, 0, 1080, false));

    for (int i = 0; i < 3; ++i) {
        const double t = 3.0 + i * 0.1;
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 0, 0, t}, 1920, -5, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 0, 0, t + 0.03}, 1920, -5, false));
    }

    // Negative coordinates never falsely match top-right corner.
    for (int i = 0; i < 3; ++i) {
        const double t = 4.0 + i * 0.1;
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 1900, -10, t}, kScreenW, kScreenH, false));
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchUp, 0, 1900, -10, t + 0.03}, kScreenW, kScreenH, false));
    }

    // Non-finite timestamp and unknown event types are safely ignored.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, 0, 500, 500, nan}, kScreenW, kScreenH, false));
    IGFX_EXPECT_TRUE(!det.OnTouch({99, 0, 500, 500, 5.0}, kScreenW, kScreenH, false));

    // Pointer cap (10): pressing 12 simultaneous pointers does not overflow and cleanly handles release.
    det.Reset();
    for (int id = 0; id < 12; ++id) {
        IGFX_EXPECT_TRUE(!det.OnTouch({kTouchDown, id, 100 + id * 20, 500, 6.00 + id * 0.01},
                                      kScreenW, kScreenH, false));
    }
    int cap_triggers = 0;
    for (int id = 0; id < 12; ++id) {
        if (det.OnTouch({kTouchUp, id, 100 + id * 20, 500, 6.20 + id * 0.01},
                        kScreenW, kScreenH, false)) {
            ++cap_triggers;
        }
    }
    IGFX_EXPECT_EQ(cap_triggers, 1);
}
