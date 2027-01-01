#pragma once

#include "config.h"
#include "cursor_guard.h"
#include <deque>
#include <random>
#include <vector>
#include <cstdint>

namespace fc {

struct TrailNode {
    float x = 0.0f;       // Virtual screen physical pixel X
    float y = 0.0f;       // Virtual screen physical pixel Y
    float radius = 0.0f;  // Physical pixel radius at this node
    float alpha = 0.0f;   // Normalized intensity [0..1]
};

struct SparkStreak {
    float x, y;       // Center in virtual-screen pixels
    float dx, dy;     // Half-length along the current velocity
    float radius, alpha;
};

struct MotionSnapshot {
    // Current smoothed head position in virtual screen physical pixels
    float headX = 0.0f;
    float headY = 0.0f;
    float dpiScale = 1.0f;
    // Shader/breathing animation clock. Wraps at MotionEngine::kAnimationClockPeriodSec,
    // which is a whole number of cycles for every consumer frequency, so the wrap
    // frame keeps its phase instead of jumping.
    float timeSec = 0.0f;
    // Frame-animated custom skins wrap on their own total duration, so they need
    // a clock that never wraps (the shader clock wraps every ~125.7 s).
    double skinTimeSec = 0.0;

    // Velocity morph state: 0 = crisp cursor shape, 1 = fully melted into fluid trail
    float morph = 0.0f;
    float arrowAngle = -2.02458f; // Radians; rest angle ~ -116 deg (upper-left)
    float speedDip = 0.0f;        // Smoothed speed in DIPs/sec
    float slash = 0.0f;           // High-speed blade intensity [0..1]
    float clickScale = 1.0f;      // Combined click spring + subtle shape-switch breath scale
    float clickPulse = 0.0f;      // 0..1 expanding click ripple progress (0 = none)
    float clickX = 0.0f;
    float clickY = 0.0f;

    // Cross-shape & cross-style (e.g. CapsLock A <-> pointer) smooth SDF transition
    int prevShape = 0;            // CursorShape integer ID
    int currShape = 0;            // CursorShape integer ID
    int prevCursorStyle = -1;     // Previous CursorStyle ID during style morph (-1 = same as cfg.cursorStyle)
    float shapeBlend = 1.0f;      // Eased blend factor [0..1]: 0 = prevShape/prevStyle, 1 = currShape/currStyle
    float curveSpin = 0.0f;       // Signed CW(+)/CCW(-) flourish during bloom recovery [-1..1]
    float masterOpacity = 1.0f;   // Smooth auto-hide fade factor [0..1]

    // Resampled smooth centripetal Catmull-Rom ribbon nodes (index 0 = head, back = tail)
    std::vector<TrailNode> trail;
    std::vector<SparkStreak> sparks;

    // Axis-aligned bounding box covering cursor + trail + glow (used for monitor culling & scissor)
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;

    // Tight trail-only AABB (allows Pixel Shader to skip trail loop completely for non-trail pixels)
    float trailMinX = 0.0f;
    float trailMinY = 0.0f;
    float trailMaxX = 0.0f;
    float trailMaxY = 0.0f;

    // Tightest 4-corner quad (OBB along trail axis or AABB, whichever has smaller shaded pixel area)
    // Order: [0]=(minU,minV), [1]=(maxU,minV), [2]=(minU,maxV), [3]=(maxU,maxV) for TRIANGLESTRIP
    float quadCorners[4][2]{};

    // If autoHideDelaySec > 0 and waiting to fade out, seconds remaining until auto-hide starts (-1 if N/A)
    double nextAutoHideWakeSec = -1.0;

    // True when motion, velocity morph, shape transition, directional settle, trail, fade & clicks have settled
    bool isIdle = true;
};

class MotionEngine {
public:
    static constexpr size_t kMaxShaderTrailPoints = 128;
    static constexpr size_t kMaxSparks = 32;
    // Standard upper-left pointer orientation (-116 deg in screen Y-down coords)
    static constexpr float kRestAngleRad = -2.0245819f;
    // Period of the shader animation clock (snap.timeSec). 40*pi seconds is the
    // smallest period that is an integer number of 2*pi cycles for all consumer
    // frequencies (1.65, 2.4, 2.5, 2.6, 2.8, 5.0, 5.4, 7.5), so wrapping keeps
    // the phase continuous for the breathing scale, Wait/AppStarting spinners,
    // the Fluid/iridescent trail and the rainbow cursor.
    static constexpr double kAnimationClockPeriodSec = 40.0 * 3.14159265358979323846;

    MotionEngine();

    void Reset(float x, float y, double nowSec, float dpiScale, CursorShape shape = CursorShape::Arrow);

    // Record high-frequency pointer sample (physical pixels, QPC seconds)
    void PushSample(float x, float y, double nowSec);

    // Notify mouse button down/up for subtle tactile feedback
    void OnMouseButton(bool down, float x, float y, double nowSec);

    // Advance physics, velocity/displacement morph, CW/CCW recovery, auto-hide fade, and cross-shape morphing
    // Zero-allocation hot path: reuses outSnap's existing trail/sparks vector capacity across frames.
    void StepInto(
        double nowSec,
        float dpiScale,
        const AppConfig& cfg,
        bool showCursorShape,
        CursorShape targetShape,
        MotionSnapshot& outSnap);

    MotionSnapshot Step(
        double nowSec,
        float dpiScale,
        const AppConfig& cfg,
        bool showCursorShape,
        CursorShape targetShape = CursorShape::Arrow);

private:
    struct RawSample {
        float x;
        float y;
        double t;
    };

    struct ControlPoint {
        float x;
        float y;
        double t;
    };

    struct ActivePt {
        float x;
        float y;
        float u;
    };

    static float SmoothStep(float edge0, float edge1, float x);
    static float WrapAngleDelta(float target, float current);
    static float LerpAngle(float a, float b, float t);

    void BuildSmoothTrail(
        double nowSec,
        float dt,
        float dpiScale,
        const AppConfig& cfg,
        float trailVisibility,
        float maxTrailLenPx,
        float frameDispPx,
        std::vector<TrailNode>& outTrail) const;

    std::deque<RawSample> speedWindow_;
    std::deque<ControlPoint> pathPoints_;
    mutable std::vector<ActivePt> trailPtsBuf_;
    mutable std::vector<ActivePt> trailDenseBuf_;
    mutable std::vector<float> trailCumLenBuf_;

    struct Spark {
        float x, y, vx, vy; // Initial position and velocity in physical pixels
        float dx, dy;       // Tangent-aligned half-length, independent of sideways drift
        double birth;
        float lifetime, radius, brightness;
    };
    void UpdateSparks(double nowSec, float dt, const AppConfig& cfg, MotionSnapshot& snap);
    std::minstd_rand sparkRng_{2026};
    std::vector<Spark> sparks_;
    float emissionCarry_ = 0.0f;
    float nextEmission_ = 1.0f;

    bool initialized_ = false;
    double lastStepSec_ = 0.0;
    double lastMoveSec_ = 0.0;
    double lastActivitySec_ = 0.0;
    bool lastStepIdle_ = false; // Previous StepInto reported a settled idle snapshot.

    float headX_ = 0.0f;
    float headY_ = 0.0f;
    float prevFrameX_ = 0.0f;
    float prevFrameY_ = 0.0f;

    float smoothSpeedDip_ = 0.0f;
    float smoothFrameDispDip_ = 0.0f;
    float morph_ = 0.0f;
    float trailVis_ = 0.0f;
    double trailReleaseStartSec_ = -1.0;
    float trailReleaseFrom_ = 0.0f;

    float moveDirX_ = -0.43837f;
    float moveDirY_ = -0.89879f;
    float moveAngle_ = kRestAngleRad;
    float renderAngle_ = kRestAngleRad;

    // CW (+) / CCW (-) curvature tracking for winding-aware bloom recovery
    float curveSpinSmooth_ = 0.0f;
    float latchedSpin_ = 0.0f;
    float recoverySpinPulse_ = 0.0f;
    bool wasMorphedHigh_ = false;

    // Smooth auto-hide fade state [0..1]
    float idleFade_ = 1.0f;

    // macOS-style shake-to-locate detector state
    struct ShakeReversal {
        double t;
        float distDip;
    };
    std::deque<ShakeReversal> shakeReversals_;
    int shakeDirX_ = 0;
    int shakeDirY_ = 0;
    float shakeRunDipX_ = 0.0f;
    float shakeRunDipY_ = 0.0f;
    double shakeBoostUntilSec_ = -10.0;
    double lastShakePulseSec_ = -10.0;
    float shakeScale_ = 1.0f;
    float shakeScaleVel_ = 0.0f;

    // Cross-shape & cross-style smooth morph state (covers both shape switches & CapsLock 'A' transitions)
    CursorShape prevShape_ = CursorShape::Arrow;
    CursorShape currShape_ = CursorShape::Arrow;
    CursorStyle prevStyle_ = CursorStyle::Skydive;
    CursorStyle currStyle_ = CursorStyle::Skydive;
    bool hasCurrStyle_ = false;
    float shapeBlendRaw_ = 1.0f;

    bool buttonDown_ = false;
    float clickScale_ = 1.0f;
    float clickScaleVel_ = 0.0f;
    double clickPulseStartSec_ = -10.0;
    float clickPulseX_ = 0.0f;
    float clickPulseY_ = 0.0f;
};

} // namespace fc
