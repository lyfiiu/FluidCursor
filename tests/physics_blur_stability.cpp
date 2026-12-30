// Regression for #92: physics motion blur caused stuttering trail length and
// flickering spark glints.
//
// Two assertions on a realistic 60Hz-frame / 125Hz-mouse swipe at the user's
// trailDurationMs=600 and a speed well past the spark threshold:
//  1. The physics spark population settles into the same stable band as the
//     classic mode (the old code used a short shutter lifetime, so glints
//     were born and expired within a few frames and the count flickered).
//  2. The physics streak length changes per frame by no more than the classic
//     streak, so the ribbon does not stutter.
//  3. After a flick the pointer stops, the streak fades out over the configured
//     trail duration instead of collapsing within a few frames (the old length
//     cap was driven by the now-zero speed and truncated the whole tail).
#include "../src/motion_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

struct Series {
    std::vector<float> sparks;
    std::vector<float> lens;
    std::vector<float> speed;
};

Series Run(bool physics) {
    fc::AppConfig cfg{};
    cfg.physicsMotionBlur = physics;
    cfg.trailDurationMs = 600.0f;
    cfg.trailWidth = 32.0f;
    cfg.trailOpacity = 0.56f;
    cfg.morphStartSpeed = 200.0f;
    cfg.morphFullSpeed = 1050.0f;
    cfg.maxTrailNodes = 80;
    cfg.sparkParticles = true;
    cfg.trailStyle = fc::TrailStyle::Fluid;

    const float dpi = 1.25f;
    fc::MotionEngine eng;
    double t = 0.0;
    eng.Reset(0.0f, 0.0f, t, dpi);
    for (int i = 0; i < 6; ++i) { t += 1.0 / 60.0; eng.Step(t, dpi, cfg, true); }
    const double tStart = t;

    Series out;
    double mouseT = t;
    double x = 0.0;
    // Speed above morphFullSpeed so the spark heat ramp is fully active, with
    // realistic jitter so the length is never a constant.
    for (int f = 0; f < 90; ++f) {
        t += 1.0 / 60.0;
        while (mouseT + 1e-9 < t) {
            mouseT += 1.0 / 125.0;
            const double tt = mouseT - tStart;
            const double s = std::min(1.0, tt / 0.2);
            double eased = s * s * (3 - 2 * s);
            const double speed = 1600.0 * eased * (1.0 + 0.18 * std::sin(tt * 31.0));
            x += speed * dpi * (1.0 / 125.0);
            eng.PushSample(static_cast<float>(x), 0.0f, mouseT);
        }
        auto snap = eng.Step(t, dpi, cfg, true);
        out.sparks.push_back(static_cast<float>(snap.sparks.size()));
        out.speed.push_back(snap.speedDip);
        float len = 0.0f;
        if (snap.trail.size() >= 2) {
            len = std::hypot(snap.trail.front().x - snap.trail.back().x,
                             snap.trail.front().y - snap.trail.back().y);
        }
        out.lens.push_back(len);
    }
    return out;
}

float MeanAbsDelta(const std::vector<float>& v) {
    if (v.size() < 2) return 0.0f;
    float sum = 0.0f;
    for (size_t i = 1; i < v.size(); ++i) sum += std::abs(v[i] - v[i - 1]);
    return sum / (v.size() - 1);
}

bool TestPhysicsSparksStable() {
    const Series ph = Run(true);
    const Series cl = Run(false);
    // Steady-state band only (skip the build-up ramp: first ~20 frames).
    float phMin = 1e9f, phMax = -1e9f;
    float clMin = 1e9f, clMax = -1e9f;
    float phMean = 0.0f, clMean = 0.0f;
    for (size_t i = 20; i < ph.sparks.size(); ++i) {
        phMin = std::min(phMin, ph.sparks[i]);
        phMax = std::max(phMax, ph.sparks[i]);
        phMean += ph.sparks[i];
    }
    for (size_t i = 20; i < cl.sparks.size(); ++i) {
        clMin = std::min(clMin, cl.sparks[i]);
        clMax = std::max(clMax, cl.sparks[i]);
        clMean += cl.sparks[i];
    }
    const size_t cnt = ph.sparks.size() - 20;
    phMean /= cnt;
    clMean /= cnt;
    std::printf("physics sparks in steady state: min=%.0f max=%.0f mean=%.1f; classic: min=%.0f max=%.0f mean=%.1f\n",
                phMin, phMax, phMean, clMin, clMax, clMean);
    // Old code: physics lifetime clamped to <=0.16s while classic used 0.6s, so
    // physics kept ~4x fewer live glints. Both the mean and the span must agree.
    if (std::abs(phMean - clMean) > std::max(2.0f, 0.25f * clMean) ||
        phMax - phMin > std::max(3.0f, (clMax - clMin) + 2.0f)) {
        std::printf("FAIL physics spark flicker: physics mean=%.1f span=%.0f vs classic mean=%.1f span=%.0f\n",
                    phMean, phMax - phMin, clMean, clMax - clMin);
        return false;
    }
    std::printf("PASS physics spark population matches classic (mean %.1f vs %.1f, span %.0f)\n",
                phMean, clMean, phMax - phMin);
    return true;
}

bool TestPhysicsLengthNotStuttering() {
    const Series ph = Run(true);
    const Series cl = Run(false);
    const float phDelta = MeanAbsDelta(ph.lens);
    const float clDelta = MeanAbsDelta(cl.lens);
    std::printf("physics length mean|delta|=%.2f  classic=%.2f\n", phDelta, clDelta);
    if (phDelta > clDelta * 1.10f + 1.0f) {
        std::printf("FAIL physics streak stutter: %.2f vs classic %.2f\n", phDelta, clDelta);
        return false;
    }
    std::printf("PASS physics streak length changes as smoothly as classic (%.2f <= %.2f)\n",
                phDelta, clDelta);
    return true;
}

bool TestPhysicsFlickThenStopFadesGradually() {
    fc::AppConfig cfg{};
    cfg.physicsMotionBlur = true;
    cfg.trailDurationMs = 600.0f;
    cfg.trailWidth = 32.0f;
    cfg.trailOpacity = 0.56f;
    cfg.morphStartSpeed = 200.0f;
    cfg.morphFullSpeed = 1050.0f;
    cfg.maxTrailNodes = 80;
    cfg.sparkParticles = false;

    const float dpi = 1.25f;
    fc::MotionEngine eng;
    double t = 0.0;
    eng.Reset(0.0f, 0.0f, t, dpi);
    for (int i = 0; i < 20; ++i) { t += 1.0 / 60.0; eng.Step(t, dpi, cfg, true); }

    // Fast flick for 3 frames, then the pointer stops dead.
    float x = 0.0f;
    for (int f = 0; f < 3; ++f) {
        t += 1.0 / 60.0;
        x += 200.0f * dpi;
        eng.PushSample(x, 0.0f, t);
        eng.Step(t, dpi, cfg, true);
    }
    const int firstStopFrame = 0;
    int fpsUntilGone = 0;
    float extentAtStop = 0.0f;
    for (int f = 0; f < 60; ++f) {
        t += 1.0 / 60.0;
        auto s = eng.Step(t, dpi, cfg, true);
        if (s.trail.size() >= 2) {
            const float e = std::hypot(s.trail.front().x - s.trail.back().x,
                                       s.trail.front().y - s.trail.back().y);
            if (f == firstStopFrame) extentAtStop = e;
            ++fpsUntilGone;
        }
    }
    // 0.6s @60Hz ≈ 36 frames. A physics mode that truncated on the now-zero
    // speed collapsed in ~4-6 frames.
    if (extentAtStop < 100.0f || fpsUntilGone < 18) {
        std::printf("FAIL flick-then-stop: extentAtStop=%.1f framesUntilGone=%d (expected >=18 at 600ms)\n",
                    extentAtStop, fpsUntilGone);
        return false;
    }
    std::printf("PASS flick-then-stop fades over the trail duration (%d frames, extent %.0f)\n",
                fpsUntilGone, extentAtStop);
    return true;
}

bool TestPhysicsLowSpeedVisibilityStable() {
    fc::AppConfig cfg{};
    cfg.physicsMotionBlur = true;
    cfg.trailDurationMs = 145.0f;
    cfg.trailWidth = 16.0f;
    cfg.trailOpacity = 0.46f;
    cfg.morphStartSpeed = 260.0f;
    cfg.morphFullSpeed = 1050.0f;
    cfg.maxTrailNodes = 48;
    cfg.sparkParticles = false;
    cfg.trailStyle = fc::TrailStyle::Fluid;

    const float dpi = 1.25f;
    const float speedDip = 320.0f; // In the physics-only visible band (272..460 DIP/s)
    fc::MotionEngine eng;
    double t = 0.0;
    eng.Reset(0.0f, 0.0f, t, dpi);
    double lastSample = 0.0;
    std::vector<float> frontAlpha;
    for (int f = 0; f < 150; ++f) {
        t += 1.0 / 60.0;
        while (lastSample + 1.0 / 125.0 <= t + 1e-9) {
            lastSample += 1.0 / 125.0;
            eng.PushSample(static_cast<float>(speedDip * dpi * lastSample), 0.0f, lastSample);
        }
        auto snap = eng.Step(t, dpi, cfg, true);
        frontAlpha.push_back(snap.trail.empty() ? 0.0f : snap.trail.front().alpha);
    }
    int visible = 0;
    float sum = 0.0f, maxRel = 0.0f;
    for (size_t i = 60; i < frontAlpha.size(); ++i) {
        const float a = frontAlpha[i], b = frontAlpha[i - 1];
        if (a > 0.003f && b > 0.003f) {
            const float rel = std::abs(a - b) / std::max(a, b);
            sum += rel;
            maxRel = std::max(maxRel, rel);
            ++visible;
        }
    }
    if (visible < 40) {
        std::printf("FAIL physics low-speed visibility: only %d visible frames\n", visible);
        return false;
    }
    const float meanRel = sum / static_cast<float>(visible);
    if (meanRel > 0.08f || maxRel > 0.4f) {
        std::printf("FAIL physics low-speed visibility flicker: meanRel=%.3f maxRel=%.3f over %d frames\n",
                    meanRel, maxRel, visible);
        return false;
    }
    std::printf("PASS physics low-speed visibility stable (meanRel=%.3f maxRel=%.3f over %d frames)\n",
                meanRel, maxRel, visible);
    return true;
}

} // namespace

int main() {
    bool ok = true;
    ok &= TestPhysicsSparksStable();
    ok &= TestPhysicsLengthNotStuttering();
    ok &= TestPhysicsFlickThenStopFadesGradually();
    ok &= TestPhysicsLowSpeedVisibilityStable();
    if (!ok) std::printf("physics blur stability FAILED\n");
    return ok ? 0 : 1;
}
