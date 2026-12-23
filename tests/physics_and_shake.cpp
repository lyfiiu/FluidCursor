#include "../src/motion_engine.h"

#include <cmath>
#include <cstdio>

namespace {

bool TestPhysicsMotionBlurAtHz(double hz) {
    fc::AppConfig cfg{};
    cfg.physicsMotionBlur = true;
    cfg.trailDurationMs = 175.0f;
    cfg.morphStartSpeed = 240.0f;
    cfg.morphFullSpeed = 1050.0f;

    fc::MotionEngine engine;
    const float dpi = 1.5f;
    double t = 1.0;
    float x = 200.0f;
    const float y = 300.0f;
    engine.Reset(x, y, t, dpi);

    const double dt = 1.0 / hz;
    const float speedPxPerSec = 1400.0f * dpi; // Brisk swipe
    size_t nonEmptyFrames = 0;
    float maxStreakPx = 0.0f;

    // Simulate 0.25s swipe with occasional missed polling ticks (realistic high-Hz mouse)
    const int steps = static_cast<int>(0.25 * hz);
    for (int i = 0; i < steps; ++i) {
        t += dt;
        // Skip every 3rd tick on >120Hz to simulate realistic sub-refresh polling cadence
        if (hz < 120.0 || (i % 3) != 2) {
            x += speedPxPerSec * static_cast<float>(dt * (hz >= 120.0 ? 1.5 : 1.0));
            engine.PushSample(x, y, t);
        }
        auto snap = engine.Step(t, dpi, cfg, true);
        if (snap.trail.size() >= 2) {
            ++nonEmptyFrames;
            float len = std::hypot(
                snap.trail.front().x - snap.trail.back().x,
                snap.trail.front().y - snap.trail.back().y);
            if (len > maxStreakPx) maxStreakPx = len;
        }
    }

    if (nonEmptyFrames < static_cast<size_t>(steps / 2) || maxStreakPx < 30.0f * dpi) {
        std::printf("FAIL physicsMotionBlur @ %.0fHz: nonEmpty=%zu/%d maxStreak=%.1fpx\n",
                    hz, nonEmptyFrames, steps, maxStreakPx);
        return false;
    }

    // Now stop and verify trail contracts cleanly to empty within 0.35s
    fc::MotionSnapshot finalSnap{};
    for (int i = 0; i < static_cast<int>(0.40 * hz); ++i) {
        t += dt;
        finalSnap = engine.Step(t, dpi, cfg, true);
    }
    if (!finalSnap.trail.empty() || finalSnap.morph > 0.05f) {
        std::printf("FAIL physicsMotionBlur stop @ %.0fHz: trail=%zu morph=%.3f\n",
                    hz, finalSnap.trail.size(), finalSnap.morph);
        return false;
    }

    std::printf("PASS physicsMotionBlur @ %.0fHz: nonEmpty=%zu/%d maxStreak=%.1fpx\n",
                hz, nonEmptyFrames, steps, maxStreakPx);
    return true;
}

bool TestFixedArrow(bool physics, float direction) {
    fc::AppConfig cfg{};
    cfg.physicsMotionBlur = physics;
    fc::MotionEngine engine;
    engine.Reset(540.0f, 400.0f, 0.0, 1.0f);
    const float restAngle = engine.Step(0.0, 1.0f, cfg, true).arrowAngle;

    // 以 120 Hz 沿圆周快速移动半秒，再急停，逐帧检查收拢和恢复。
    fc::MotionSnapshot snap;
    bool recovering = false;
    for (int frame = 1; frame <= 204; ++frame) {
        const double t = frame / 120.0;
        if (frame <= 60) {
            const float phase = direction * frame * (6.2831853f / 60.0f);
            engine.PushSample(400.0f + 140.0f * std::cos(phase), 400.0f + 140.0f * std::sin(phase), t);
        }
        snap = engine.Step(t, 1.0f, cfg, true);
        if (std::abs(snap.arrowAngle - restAngle) > 1e-5f) {
            std::printf("箭头发生旋转：物理模式=%d，方向=%.0f，帧=%d，角度=%.4f\n",
                        physics, direction, frame, snap.arrowAngle);
            return false;
        }
        // 回到圆周最右侧时，顺、逆时针的拖尾方向应当相反。
        if (frame == 60 && (snap.morph < 0.95f || snap.trail.size() < 2 ||
                            direction * (snap.headY - snap.trail[1].y) <= 0.0f)) {
            std::puts("高速移动未充分形变，或拖尾未跟随运动方向");
            return false;
        }
        if (frame > 60 && snap.morph > 0.1f && snap.morph < 0.9f) recovering = true;
    }
    if (!recovering || snap.morph != 0.0f || !snap.isIdle) {
        std::puts("停下后未平滑恢复并进入空闲状态");
        return false;
    }
    return true;
}

bool TestShakeToLocate() {
    fc::AppConfig cfg{};
    cfg.shakeToLocate = true;

    fc::MotionEngine engine;
    const float dpi = 1.0f;
    double t = 1.0;
    engine.Reset(500.0f, 500.0f, t, dpi);

    float peakScale = 1.0f;
    // Rapid left-right shake: 6 reversals over ~0.36s
    const double dt = 1.0 / 120.0;
    for (int i = 0; i < 48; ++i) {
        t += dt;
        float x = 500.0f + std::sin(static_cast<float>(i) * 0.65f) * 140.0f;
        engine.PushSample(x, 500.0f, t);
        auto snap = engine.Step(t, dpi, cfg, true);
        if (snap.clickScale > peakScale) peakScale = snap.clickScale;
    }
    if (peakScale < 1.8f) {
        std::printf("FAIL shakeToLocate: peakScale=%.2f (expected >= 1.8)\n", peakScale);
        return false;
    }

    // Hold still for 2.2s and confirm smooth return to 1.0 and idle
    fc::MotionSnapshot restSnap{};
    for (int i = 0; i < 280; ++i) {
        t += dt;
        restSnap = engine.Step(t, dpi, cfg, true);
    }
    if (std::abs(restSnap.clickScale - 1.0f) > 0.02f || !restSnap.isIdle) {
        std::printf("FAIL shakeToLocate recovery: scale=%.3f isIdle=%d\n",
                    restSnap.clickScale, restSnap.isIdle ? 1 : 0);
        return false;
    }

    std::printf("PASS shakeToLocate: peakScale=%.2fx -> recovered to %.2fx (idle)\n",
                peakScale, restSnap.clickScale);
    return true;
}

} // namespace

int main() {
    bool ok = true;
    ok &= TestPhysicsMotionBlurAtHz(60.0);
    ok &= TestPhysicsMotionBlurAtHz(144.0);
    ok &= TestPhysicsMotionBlurAtHz(160.0);
    ok &= TestPhysicsMotionBlurAtHz(240.0);
    for (bool physics : {false, true}) {
        ok &= TestFixedArrow(physics, 1.0f);
        ok &= TestFixedArrow(physics, -1.0f);
    }
    ok &= TestShakeToLocate();
    return ok ? 0 : 1;
}
