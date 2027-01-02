// Regression test for issue #110: "pointer animation stuck on a frame" with the
// hardware pointer enabled.
//
// The custom hardware cursor slots are baked once (one still HCURSOR per shape), while
// the native Wait / AppStarting busy animations advance with MotionSnapshot::timeSec.
// CursorGuard must therefore hand only those two animated shapes to the live SDF overlay
// and keep every static shape (and every hidden/occluded busy cursor) on the hardware slot.
//
// Build from a VS x64 developer prompt after `build.ps1` (generates build\gpu_tiles_cs.h):
//   cl.exe /nologo /std:c++23preview /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE ^
//     /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ ^
//     /Febuild\tests\hardware_animated_cursor.exe tests\hardware_animated_cursor.cpp ^
//     src\config.cpp src\motion_engine.cpp src\sdf_rasterizer.cpp src\gpu_tiles.cpp user32.lib
// The test is headless: it never installs SetSystemCursor/SPI_SETCURSORS state, never
// creates a window and never moves the real pointer, so it is safe on CI and a locked
// or non-interactive desktop.

#include "../src/config.h"
#include "../src/cursor_guard.h"
#include "../src/cursor_visibility.h"
#include "../src/motion_engine.h"
#include "../src/sdf_rasterizer.h"

#include <Windows.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void CheckImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(cond) CheckImpl(static_cast<bool>(cond), #cond, __FILE__, __LINE__)

using fc::CursorShape;
using fc::CursorStyle;
using fc::IsAnimatedCursorShape;
using fc::ShouldDeferHardwareCursorToOverlay;

// 1. Only the two genuinely animated system glyphs may be deferred to the overlay.
void TestAnimatedShapeClassification() {
    constexpr CursorShape kAll[] = {
        CursorShape::Arrow, CursorShape::Hand, CursorShape::IBeam, CursorShape::ResizeH,
        CursorShape::ResizeV, CursorShape::ResizeNWSE, CursorShape::ResizeNESW,
        CursorShape::Cross, CursorShape::MoveAll, CursorShape::AppStarting, CursorShape::Wait,
        CursorShape::No, CursorShape::Help, CursorShape::UpArrow, CursorShape::Pin,
        CursorShape::Person, CursorShape::Grab, CursorShape::Grabbing, CursorShape::PanAll,
        CursorShape::PanV, CursorShape::PanH, CursorShape::PanN, CursorShape::PanNE,
        CursorShape::PanE, CursorShape::PanSE, CursorShape::PanS, CursorShape::PanSW,
        CursorShape::PanW, CursorShape::PanNW, CursorShape::ZoomIn, CursorShape::ZoomOut,
        CursorShape::Cell, CursorShape::ColResize, CursorShape::RowResize,
        CursorShape::VertText, CursorShape::Copy, CursorShape::Alias, CursorShape::RightArrow
    };
    for (CursorShape s : kAll) {
        const bool expected = (s == CursorShape::AppStarting || s == CursorShape::Wait);
        CHECK(IsAnimatedCursorShape(s) == expected);
    }
    // The hardware slot table only covers the 16 standard shapes; animated shapes must
    // never leak into the static set that keeps using the baked hardware slots.
    CHECK(IsAnimatedCursorShape(CursorShape::AppStarting));
    CHECK(IsAnimatedCursorShape(CursorShape::Wait));
    CHECK(!IsAnimatedCursorShape(CursorShape::Arrow));
    CHECK(!IsAnimatedCursorShape(CursorShape::Help));
    CHECK(!IsAnimatedCursorShape(CursorShape::Person));
}

// 2. Truth table of the guard's deferral decision. The fix must be strictly additive:
//    every invisible, hidden, handle-less or occluded case keeps today's behaviour
//    (hardware slot / native cursor), and only a truly visible animated shape is deferred.
void TestDeferDecisionTruthTable() {
    constexpr bool values[] = { false, true };
    for (bool infoOk : values) {
        for (bool showing : values) {
            for (bool handle : values) {
                for (bool occluded : values) {
                    for (bool animated : values) {
                        const bool expected = infoOk && showing && handle && !occluded && animated;
                        const bool actual = ShouldDeferHardwareCursorToOverlay(
                            infoOk, showing, handle, occluded, animated);
                        if (actual != expected) {
                            std::fprintf(stderr,
                                "FAIL ShouldDeferHardwareCursorToOverlay(%d,%d,%d,%d,%d)=%d expected %d\n",
                                infoOk ? 1 : 0, showing ? 1 : 0, handle ? 1 : 0,
                                occluded ? 1 : 0, animated ? 1 : 0,
                                actual ? 1 : 0, expected ? 1 : 0);
                            ++gFailures;
                        }
                        CHECK(actual == expected);
                    }
                }
            }
        }
    }

    // The exact production scenario of #110: hardware pointer fully armed, app shows a
    // visible, unoccluded Wait spinner -> defer to the live SDF overlay.
    CHECK(ShouldDeferHardwareCursorToOverlay(true, true, true, false, true));
    // AppStarting (arrow + spinning arc, as seen in the report) is deferred too.
    CHECK(IsAnimatedCursorShape(CursorShape::AppStarting));
    CHECK(ShouldDeferHardwareCursorToOverlay(true, true, true, false,
                                             IsAnimatedCursorShape(CursorShape::AppStarting)));
    // A static shape must NEVER be deferred: hardware mode keeps its 0 ms pointer.
    CHECK(!ShouldDeferHardwareCursorToOverlay(true, true, true, false,
                                              IsAnimatedCursorShape(CursorShape::Arrow)));
    CHECK(!ShouldDeferHardwareCursorToOverlay(true, true, true, false,
                                              IsAnimatedCursorShape(CursorShape::Hand)));
    // An occluded (taskbar / Start / elevated window) or hidden busy cursor keeps the
    // hardware slot so the pointer never flashes the native cursor or vanishes.
    CHECK(!ShouldDeferHardwareCursorToOverlay(true, true, true, true, true));
    CHECK(!ShouldDeferHardwareCursorToOverlay(true, false, true, false, true));
    CHECK(!ShouldDeferHardwareCursorToOverlay(true, true, false, false, true));
    CHECK(!ShouldDeferHardwareCursorToOverlay(false, true, true, false, true));
    // cursorInfoOk already implies the guard returned early; keeping the extra guard here
    // documents that no path may defer without a live desktop.
    CHECK(!ShouldDeferHardwareCursorToOverlay(false, true, true, false, true));
}

// 3. The live software path really does animate: the same Wait/AppStarting snapshot
//    rendered at different clock values must differ. This proves the deferral target
//    (the SDF overlay) is what un-freezes the spinner, i.e. the bug is not in the rasterizer.
void TestOverlayAnimatesBusyCursor() {
    fc::SdfRasterizer rast;
    fc::AppConfig cfg{};
    cfg.cursorStyle = CursorStyle::Osu; // matches the reporter's "osu" pointer
    cfg.preset = fc::ThemePreset::Skydive;
    cfg.breathingEffect = false;
    cfg.slashEffect = false;
    cfg.sparkParticles = false;
    cfg.realInvertCursor = false;

    auto renderAt = [&](int shape, float timeSec) {
        fc::MotionSnapshot snap{};
        snap.dpiScale = 1.0f;
        snap.headX = 64.0f;
        snap.headY = 64.0f;
        snap.morph = 0.0f;
        snap.clickScale = 1.0f;
        snap.masterOpacity = 1.0f;
        snap.arrowAngle = fc::MotionEngine::kRestAngleRad;
        snap.prevShape = shape;
        snap.currShape = shape;
        snap.shapeBlend = 1.0f;
        snap.timeSec = timeSec;
        std::vector<uint8_t> buf(128u * 128u * 4u, 0u);
        fc::RasterTarget rt{};
        rt.bgra = buf.data();
        rt.width = 128;
        rt.height = 128;
        rt.strideBytes = 128 * 4;
        rt.clearBeforeDraw = true;
        rast.RenderToBuffer(rt, snap, cfg, true);
        return buf;
    };

    auto meanAbsDiff = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        double sum = 0.0;
        for (size_t i = 0; i < a.size(); ++i) {
            sum += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
        }
        return sum / static_cast<double>(a.size());
    };

    // Wait: full luminous spinner ring, translucent arc advances with the clock.
    {
        const auto a = renderAt(static_cast<int>(CursorShape::Wait), 0.65f);
        const auto b = renderAt(static_cast<int>(CursorShape::Wait), 1.05f);
        const double d = meanAbsDiff(a, b);
        std::printf("[PASS] Wait overlay frames differ over time: meanAbsDiff=%.4f\n", d);
        CHECK(d > 0.05);
    }
    // AppStarting: arrow + spinning arc badge; same expectation.
    {
        const auto a = renderAt(static_cast<int>(CursorShape::AppStarting), 0.65f);
        const auto b = renderAt(static_cast<int>(CursorShape::AppStarting), 1.05f);
        const double d = meanAbsDiff(a, b);
        std::printf("[PASS] AppStarting overlay frames differ over time: meanAbsDiff=%.4f\n", d);
        CHECK(d > 0.05);
    }
    // Sanity: a static Arrow must be identical at both clocks (no spurious repaint from
    // the fix, i.e. only truly animated shapes depend on timeSec).
    {
        const auto a = renderAt(static_cast<int>(CursorShape::Arrow), 0.65f);
        const auto b = renderAt(static_cast<int>(CursorShape::Arrow), 1.05f);
        const double d = meanAbsDiff(a, b);
        std::printf("[PASS] Static Arrow overlay frames identical: meanAbsDiff=%.4f\n", d);
        CHECK(d == 0.0);
    }
}

// 4. MotionEngine keeps reporting a busy animation as non-idle (so the render loop keeps
//    presenting the overlay frames that the deferral relies on) and never freezes its clock.
void TestMotionEngineBusyCursorNotIdle() {
    fc::MotionEngine engine;
    fc::AppConfig cfg{};
    cfg.cursorStyle = CursorStyle::Osu;
    cfg.breathingEffect = false;
    cfg.enableTrail = false;
    cfg.enableMorph = false;
    cfg.autoHideDelaySec = 0.0f;
    cfg.clickPulse = false;

    fc::MotionSnapshot snap{};
    snap.trail.reserve(fc::MotionEngine::kMaxShaderTrailPoints);
    snap.sparks.reserve(fc::MotionEngine::kMaxSparks);
    const double t0 = 100.123;
    engine.Reset(64.0f, 64.0f, t0, 1.0f, CursorShape::Wait);
    engine.StepInto(t0, 1.0f, cfg, true, CursorShape::Wait, snap);
    CHECK(snap.currShape == static_cast<int>(CursorShape::Wait));
    const float timeA = snap.timeSec;

    double t = t0;
    for (int i = 1; i <= 8; ++i) {
        t += 0.008;
        engine.StepInto(t, 1.0f, cfg, true, CursorShape::Wait, snap);
        CHECK(!snap.isIdle); // animated busy shape must keep the presenter awake
    }
    CHECK(snap.timeSec > timeA);       // clock advances every frame
    CHECK(snap.prevShape == snap.currShape); // no accidental shape-blend from hardware swap
}

} // namespace

int main() {
    TestAnimatedShapeClassification();
    TestDeferDecisionTruthTable();
    TestOverlayAnimatesBusyCursor();
    TestMotionEngineBusyCursorNotIdle();

    if (gFailures > 0) {
        std::fprintf(stderr, "hardware_animated_cursor tests FAILED with %d error(s)\n", gFailures);
        return 1;
    }
    std::printf("ALL hardware_animated_cursor tests PASSED (0 failures)\n");
    return 0;
}
