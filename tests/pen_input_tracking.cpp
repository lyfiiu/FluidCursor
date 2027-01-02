#include "../src/pen_tracker.h"

#include <cstdio>

namespace {
int gFailures = 0;
void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++gFailures;
    }
}
} // namespace

int main() {
    // 1. Tracked pen tablet (updates GetCursorPos on pen HID packets -> pushes samples, never falls back)
    {
        fc::PenInputTracker tr;
        auto r0 = tr.OnPenHidReport({ 100, 100 }, 1, 1000);
        Check(!r0.fallbackActive, "first pen packet should not immediately fallback");
        auto r1 = tr.OnPenHidReport({ 110, 105 }, 2, 1008);
        Check(r1.pushSample && r1.wake && !r1.fallbackActive, "moving cursor with pen pushes sample");
        auto r2 = tr.OnPenHidReport({ 125, 112 }, 3, 1016);
        Check(r2.pushSample && r2.wake && !r2.fallbackActive && tr.IsSessionTracked(),
              "second distinct pen move marks session tracked");
        // Holding tracked pen still with jittering pressure/tilt bytes must NOT false-trigger fallback
        for (int i = 0; i < 20; ++i) {
            auto hold = tr.OnPenHidReport({ 125, 112 }, 100 + static_cast<uint64_t>(i), 1024 + static_cast<ULONGLONG>(i * 10));
            Check(!hold.fallbackActive, "resting tracked pen must not trigger untracked fallback");
        }
    }

    // 2. Untracked Windows Ink pen (changing HID reports while GetCursorPos stays frozen -> graceful fallback)
    {
        fc::PenInputTracker tr;
        const POINT frozen{ 500, 400 };
        auto r0 = tr.OnPenHidReport(frozen, 10, 2000);
        Check(!r0.fallbackActive, "single frozen packet waits for evidence");
        auto r1 = tr.OnPenHidReport(frozen, 11, 2010);
        auto r2 = tr.OnPenHidReport(frozen, 12, 2020);
        auto r3 = tr.OnPenHidReport(frozen, 13, 2030);
        Check(!r1.fallbackActive && !r2.fallbackActive && !r3.fallbackActive, "requires >= 40ms window + 4 changing packets");
        auto r4 = tr.OnPenHidReport(frozen, 14, 2055);
        Check(r4.fallbackActive && r4.wake && !r4.pushSample, "untracked pen triggers immediate fallback + wake");
        Check(tr.IsFallbackActive(2500), "fallback stays active during 800ms hold");
        Check(!tr.IsFallbackActive(2900), "fallback expires cleanly after 800ms of pen lift");

        // Re-arm and confirm pen-synthesized mouse click (MI_WP_SIGNATURE) does NOT cancel fallback
        auto r5 = tr.OnPenHidReport(frozen, 15, 2500);
        Check(r5.fallbackActive && tr.IsFallbackActive(3000), "continued pen reports extend fallback");
        Check(!tr.OnMouseEvent(0xFF515701u, 10, 10, 0, 2600), "MI_WP_SIGNATURE mouse event ignored as pen-synthesized");
        Check(tr.IsFallbackActive(3000), "pen-synthesized mouse event preserves fallback");

        // Real physical mouse movement cancels fallback instantaneously
        Check(tr.OnMouseEvent(0u, 3, -1, 0, 2650), "real physical mouse movement recognized");
        Check(!tr.IsFallbackActive(2650), "real physical mouse cancels fallback immediately");
    }

    // 3. Untracked pen that later starts updating GetCursorPos recovers seamlessly
    {
        fc::PenInputTracker tr;
        const POINT frozen{ 300, 300 };
        tr.OnPenHidReport(frozen, 1, 5000);
        tr.OnPenHidReport(frozen, 2, 5015);
        tr.OnPenHidReport(frozen, 3, 5030);
        tr.OnPenHidReport(frozen, 4, 5045);
        auto trig = tr.OnPenHidReport(frozen, 5, 5060);
        Check(trig.fallbackActive, "entered fallback while cursor frozen");
        tr.OnPenHidReport({ 310, 305 }, 6, 5070);
        auto rec = tr.OnPenHidReport({ 320, 310 }, 7, 5080);
        Check(rec.pushSample && !rec.fallbackActive && tr.IsSessionTracked(),
              "pen tracking resumes cleanly once GetCursorPos starts updating");
    }

    if (gFailures == 0) {
        std::puts("PASS: pen_input_tracking (all checks passed)");
        return 0;
    }
    return 1;
}
