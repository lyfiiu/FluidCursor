// Regression for the animation clock wrap (r3-slice-03-logic-03, Windows, and the
// same 10000 s wrap on macOS).
//
// snap.timeSec used to be fmod(nowSec, 10000.0). 10000 s is not a whole number of
// cycles for any of the consumer frequencies (1.65, 2.4, 2.5, 2.6, 2.8, 5.0, 5.4,
// 7.5), so the frame that wrapped jumped: sin(timeSec*2.4) fell from -0.98 to 0,
// the rainbow cursor and the Fluid trail shifted phase, and the Wait spinner
// angle snapped. This checks the period is now phase-aligned for every consumer
// and that the real MotionEngine clock stays continuous across the wrap.
#include "../src/motion_engine.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace {

bool Near(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

// sin/cos of f*timeSec, the shape every consumer uses (see sdf_rasterizer.cpp,
// shaders.h, motion_engine.cpp and macos/Sources/ShaderSource.swift).
bool TestEveryConsumerFrequencyIsPhaseAligned() {
    const double period = fc::MotionEngine::kAnimationClockPeriodSec;
    bool ok = true;
    for (const double f : {1.65, 2.4, 2.5, 2.6, 2.8, 5.0, 5.4, 7.5}) {
        const double cycles = period * f / (2.0 * 3.14159265358979323846);
        const double nearest = std::round(cycles);
        if (!Near(cycles, nearest, 1e-9)) {
            std::printf("FAIL wrap: frequency %.2f gets %.9f cycles per period (not integral)\n", f, cycles);
            ok = false;
        }
        // The frame before and the frame after the wrap must be in phase, so
        // sin(f*t) differs only by the time step, never by a jump.
        const double before = std::sin(f * (period - 0.001));
        const double after = std::sin(f * 0.001);
        if (std::fabs(before - after) > 0.02) {
            std::printf("FAIL wrap: frequency %.2f jumps %.4f across the wrap\n", f, std::fabs(before - after));
            ok = false;
        }
    }
    if (ok) std::printf("PASS wrap: period %.6f s is integral cycles for all 8 consumer frequencies\n", period);
    return ok;
}

// Drive the real engine across the wrap and compare the breathing pulse
// (sin(timeSec*2.4)) on the two frames around it with the old 10000 s clock.
bool TestEngineClockContinuousAcrossWrap() {
    fc::AppConfig cfg{};
    cfg.breathingEffect = true;
    cfg.enableTrail = false;
    cfg.enableMorph = false;

    const double period = fc::MotionEngine::kAnimationClockPeriodSec;
    fc::MotionEngine engine;
    const double t0 = period - 1.0 / 60.0;
    engine.Reset(100.0f, 100.0f, t0, 1.0f);
    auto before = engine.Step(t0, 1.0f, cfg, true);
    auto after = engine.Step(t0 + 1.0 / 60.0, 1.0f, cfg, true);

    // The old clock would report ~10000-1/60 -> ~0.0167 here: a phase jump.
    const double expectedBefore = std::fmod(t0, period);
    const double expectedAfter = std::fmod(t0 + 1.0 / 60.0, period);
    if (!Near(before.timeSec, expectedBefore, 1e-3) || !Near(after.timeSec, expectedAfter, 1e-3)) {
        std::printf("FAIL wrap: engine timeSec before=%.5f after=%.5f (expected %.5f, %.5f)\n",
                    before.timeSec, after.timeSec, expectedBefore, expectedAfter);
        return false;
    }
    if (!(after.timeSec < before.timeSec)) {
        std::printf("FAIL wrap: engine did not wrap at the aligned period\n");
        return false;
    }
    // Breathing scale is 1 + 0.036 * (0.5 + 0.5*sin(timeSec*2.4)); at the wrap
    // the two frames must differ by only the normal per-frame step
    // (d/dt of the wave is 1.2*cos, so one 60 Hz frame moves it by up to 0.02).
    const double waveBefore = 0.5 + 0.5 * std::sin(before.timeSec * 2.4);
    const double waveAfter = 0.5 + 0.5 * std::sin(after.timeSec * 2.4);
    if (std::fabs(waveBefore - waveAfter) > 0.03) {
        std::printf("FAIL wrap: breathing wave jumps %.4f -> %.4f across the wrap\n", waveBefore, waveAfter);
        return false;
    }
    // Contrast: the old clock wrapped at 10000 s, so at that moment the same
    // breathing term jumped. (At t0 ~= 125.6 s the old clock does not wrap yet.)
    const double oldBefore = std::sin(std::fmod(10000.0 - 1.0 / 60.0, 10000.0) * 2.4);
    const double oldAfter = std::sin(std::fmod(10000.0, 10000.0) * 2.4);
    if (std::fabs(oldBefore - oldAfter) < 0.5) {
        std::printf("FAIL wrap: negative control did not jump (old clock is not being compared)\n");
        return false;
    }
    std::printf("PASS wrap: engine clock continuous across the wrap (breathing %.4f -> %.4f; old clock would jump %.3f)\n",
                waveBefore, waveAfter, std::fabs(oldBefore - oldAfter));
    return true;
}

// Custom skins wrap on their own total duration, so they must not use the
// wrapped shader clock: skinTimeSec keeps counting past the shader wrap.
bool TestSkinClockDoesNotWrapWithShader() {
    fc::AppConfig cfg{};
    cfg.breathingEffect = false;
    cfg.enableTrail = false;
    cfg.enableMorph = false;

    const double period = fc::MotionEngine::kAnimationClockPeriodSec;
    fc::MotionEngine engine;
    const double t = period * 3.0 + 1.234;
    engine.Reset(50.0f, 50.0f, t, 1.0f);
    auto snap = engine.Step(t, 1.0f, cfg, true);
    if (!Near(snap.skinTimeSec, t, 1e-6)) {
        std::printf("FAIL wrap: skinTimeSec=%.6f did not keep wall time %.6f\n", snap.skinTimeSec, t);
        return false;
    }
    if (!(snap.timeSec < period)) {
        std::printf("FAIL wrap: shader timeSec=%.6f is outside the period\n", snap.timeSec);
        return false;
    }
    std::printf("PASS wrap: skin clock stays unwrapped (skinTimeSec=%.3f, shader timeSec=%.3f)\n",
                snap.skinTimeSec, snap.timeSec);
    return true;
}

} // namespace

int main() {
    bool ok = true;
    ok &= TestEveryConsumerFrequencyIsPhaseAligned();
    ok &= TestEngineClockContinuousAcrossWrap();
    ok &= TestSkinClockDoesNotWrapWithShader();
    std::printf(ok ? "animation clock wrap: all checks passed\n" : "animation clock wrap: FAILED\n");
    return ok ? 0 : 1;
}
