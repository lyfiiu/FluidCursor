import Foundation
import CoreGraphics

let kRestAngleRad: Float = -2.0245819

struct TrailNode {
    var x: Float = 0
    var y: Float = 0
    var radius: Float = 0
    var alpha: Float = 0
}

struct MotionSnapshot {
    var headX: Float = 0
    var headY: Float = 0
    var morph: Float = 0
    var arrowAngle: Float = kRestAngleRad
    var speed: Float = 0
    var trailVis: Float = 0
    var clickScale: Float = 1
    var clickPulse: Float = 0
    var clickX: Float = 0
    var clickY: Float = 0
    var prevShape: Int = 0
    var currShape: Int = 0
    var shapeBlend: Float = 1
    var curveSpin: Float = 0
    var masterOpacity: Float = 1
    var breathWave: Float = 0
    var timeSec: Float = 0
    /// 急停闪光进度（0 = 无，0..1 = 正在闪）
    var flash: Float = 0
    /// 火花粒子（x, y, 半径, 生命归一化）
    var particles: [TrailNode] = []
    var trail: [TrailNode] = []
    var isIdle: Bool = true
}

final class MotionEngine {
    private struct Pt {
        var x: Float
        var y: Float
        var t: Double
    }

    private struct ShakeEvent {
        var t: Double
        var dist: Float
    }

    private var speedWindow: [Pt] = []
    private var pathPoints: [Pt] = []
    private var headX: Float = 0
    private var headY: Float = 0
    private var prevFrameX: Float = 0
    private var prevFrameY: Float = 0
    private var lastStepSec: Double = 0
    private var lastMoveSec: Double = -1
    private var smoothSpeed: Float = 0
    private var smoothPhysLen: Float = 0   // Low-passed physical trail length (DIPs) for anti-stuttering
    private var morph: Float = 0
    private var trailVis: Float = 0
    private var renderAngle: Float = kRestAngleRad
    private var moveAngle: Float = kRestAngleRad
    private var moveDirX: Float = 0
    private var moveDirY: Float = 0
    private var curveSpinSmooth: Float = 0
    private var latchedSpin: Float = 0
    private var recoverySpinPulse: Float = 0

    // Click spring + expanding ripple
    private var clickScale: Float = 1
    private var clickScaleVel: Float = 0
    private var buttonDown: Bool = false
    private var clickPulseStartSec: Double = -10.0
    private var clickPulseX: Float = 0
    private var clickPulseY: Float = 0

    // Multi-shape smooth cross-fade
    private var prevShape: CursorShape = .arrow
    private var currShape: CursorShape = .arrow
    private var shapeBlendRaw: Float = 1.0

    // Shake-to-locate
    private var shakeReversals: [ShakeEvent] = []
    private var shakeDirX: Int = 0
    private var shakeDirY: Int = 0
    private var shakeRunX: Float = 0
    private var shakeRunY: Float = 0
    private var shakeBoostUntilSec: Double = -10.0
    private var shakeScale: Float = 1.0

    // Idle auto-hide
    private var idleFade: Float = 1.0

    private var initialized: Bool = false
    private var flashStartSec: Double = -1
    private var recentPeak: Float = 0

    private struct Spark {
        var x: Float
        var y: Float
        var vx: Float
        var vy: Float
        var life: Float
        var maxLife: Float
        var size: Float
    }
    private var sparks: [Spark] = []
    private static let kMaxSparks = 48
    private static let kFlashDuration: Double = 0.26
    private let lock = NSLock()

    private static func smoothStep(_ e0: Float, _ e1: Float, _ x: Float) -> Float {
        if e1 <= e0 { return x >= e1 ? 1 : 0 }
        let t = clampf((x - e0) / (e1 - e0), 0, 1)
        return t * t * (3 - 2 * t)
    }

    private static func wrapDelta(_ target: Float, _ current: Float) -> Float {
        var d = (target - current + Float.pi).truncatingRemainder(dividingBy: Float.pi * 2)
        if d < 0 { d += Float.pi * 2 }
        return d - Float.pi
    }

    private static func lerpAngle(_ a: Float, _ b: Float, _ t: Float) -> Float {
        return a + wrapDelta(b, a) * clampf(t, 0, 1)
    }

    func reset(x: Float, y: Float, now: Double, shape: CursorShape = .arrow) {
        lock.lock()
        defer { lock.unlock() }
        speedWindow.removeAll()
        pathPoints.removeAll()
        headX = x
        headY = y
        prevFrameX = x
        prevFrameY = y
        lastStepSec = now
        lastMoveSec = now - 1
        smoothSpeed = 0
        morph = 0
        trailVis = 0
        smoothPhysLen = 0
        renderAngle = kRestAngleRad
        moveAngle = kRestAngleRad
        curveSpinSmooth = 0
        latchedSpin = 0
        recoverySpinPulse = 0
        clickScale = 1
        clickScaleVel = 0
        clickPulseStartSec = -10.0
        prevShape = shape
        currShape = shape
        shapeBlendRaw = 1.0
        shakeReversals.removeAll()
        shakeDirX = 0
        shakeDirY = 0
        shakeRunX = 0
        shakeRunY = 0
        shakeBoostUntilSec = -10.0
        shakeScale = 1.0
        idleFade = 1.0
        recentPeak = 0
        flashStartSec = -1
        sparks.removeAll()
        pathPoints.append(Pt(x: x, y: y, t: now))
        speedWindow.append(Pt(x: x, y: y, t: now))
        initialized = true
    }

    func pushSample(x: Float, y: Float, now: Double) {
        lock.lock()
        defer { lock.unlock() }
        if !initialized {
            speedWindow.removeAll()
            pathPoints.removeAll()
            headX = x; headY = y; prevFrameX = x; prevFrameY = y
            lastStepSec = now; lastMoveSec = now - 1
            smoothSpeed = 0; morph = 0; trailVis = 0
            renderAngle = kRestAngleRad; moveAngle = kRestAngleRad
            clickScale = 1; clickScaleVel = 0
            idleFade = 1.0
            pathPoints.append(Pt(x: x, y: y, t: now))
            speedWindow.append(Pt(x: x, y: y, t: now))
            initialized = true
            return
        }

        let dx = x - headX
        let dy = y - headY
        if dx * dx + dy * dy > 0.25 {
            headX = x
            headY = y
            lastMoveSec = now
            speedWindow.append(Pt(x: x, y: y, t: now))
            if pathPoints.isEmpty {
                pathPoints.append(Pt(x: x, y: y, t: now))
            } else {
                let back = pathPoints[pathPoints.count - 1]
                let pdx = x - back.x
                let pdy = y - back.y
                let pdist = (pdx * pdx + pdy * pdy).squareRoot()
                if pdist >= 1.5 {
                    pathPoints.append(Pt(x: x, y: y, t: now))
                } else {
                    pathPoints[pathPoints.count - 1] = Pt(x: x, y: y, t: now)
                }
            }
        }

        while speedWindow.count > 96 { speedWindow.removeFirst() }
        while pathPoints.count > 220 { pathPoints.removeFirst() }
    }

    private func spawnSparks(cfg: AppConfig, speed: Float, dt: Float) {
        let amt = cfg.effectiveParticleAmount
        guard cfg.enableTrail, amt > 0.01, speed > cfg.morphStartSpeed * 1.3 else { return }
        let norm = Swift.min(speed / Swift.max(cfg.morphFullSpeed, 1), 2.0)
        let expected = norm * amt * Float(dt) * 320.0
        var n = Int(expected)
        if Float.random(in: 0..<1) < (expected - Float(n)) { n += 1 }
        n = Swift.min(n, 5)
        for _ in 0..<n {
            let ang = moveAngle + Float.pi + Float.random(in: -0.85...0.85)
            let spd = Float.random(in: 35...130) * (0.6 + norm * 0.5)
            let life = Float.random(in: 0.24...0.55)
            sparks.append(Spark(x: headX + Float.random(in: -2.5...2.5),
                                y: headY + Float.random(in: -2.5...2.5),
                                vx: cos(ang) * spd,
                                vy: sin(ang) * spd,
                                life: life,
                                maxLife: life,
                                size: Float.random(in: 0.8...2.1)))
        }
        if sparks.count > MotionEngine.kMaxSparks {
            sparks.removeFirst(sparks.count - MotionEngine.kMaxSparks)
        }
    }

    private func updateSparks(dt: Float) {
        guard !sparks.isEmpty else { return }
        var alive: [Spark] = []
        alive.reserveCapacity(sparks.count)
        let drag = exp(-dt / 0.22)
        for var s in sparks {
            s.life -= dt
            if s.life <= 0 { continue }
            s.x += s.vx * dt
            s.y += s.vy * dt
            s.vx *= drag
            s.vy *= drag
            alive.append(s)
        }
        sparks = alive
    }

    func setButton(down: Bool, now: Double? = nil) {
        lock.lock()
        let wasDown = buttonDown
        buttonDown = down
        if down && !wasDown {
            let t = now ?? lastStepSec
            clickPulseStartSec = t
            clickPulseX = headX
            clickPulseY = headY
            lastMoveSec = Swift.max(lastMoveSec, t)
        }
        lock.unlock()
    }

    var isInitialized: Bool {
        lock.lock()
        defer { lock.unlock() }
        return initialized
    }

    func headPosition() -> CGPoint {
        lock.lock()
        defer { lock.unlock() }
        return CGPoint(x: CGFloat(headX), y: CGFloat(headY))
    }

    func step(now: Double, cfg: AppConfig, showArrow: Bool, targetShape: CursorShape = .arrow) -> MotionSnapshot {
        lock.lock()
        defer { lock.unlock() }
        var snap = MotionSnapshot()
        snap.timeSec = Float(now.truncatingRemainder(dividingBy: 10000.0))
        guard initialized else { return snap }

        let starting = morph == 0 && lastMoveSec > lastStepSec
        let maxDt: Double = starting ? (1.0 / 60.0) : 0.05
        let dt = clampf(Float(Swift.min(Swift.max(now - lastStepSec, 0.0005), maxDt)), 0.0005, 0.05)
        lastStepSec = now

        // Multi-shape smooth 145ms liquid transition
        if targetShape != currShape {
            if targetShape == prevShape && shapeBlendRaw < 0.999 {
                prevShape = currShape
                currShape = targetShape
                shapeBlendRaw = 1.0 - shapeBlendRaw
            } else {
                prevShape = currShape
                currShape = targetShape
                shapeBlendRaw = 0.0
            }
        }
        if shapeBlendRaw < 1.0 {
            shapeBlendRaw = Swift.min(1.0, shapeBlendRaw + dt / 0.145)
        }
        let shapeEased = shapeBlendRaw * shapeBlendRaw * (3.0 - 2.0 * shapeBlendRaw)

        // Frame displacement & shake-to-locate
        let frameDx = headX - prevFrameX
        let frameDy = headY - prevFrameY
        let frameDisp = (frameDx * frameDx + frameDy * frameDy).squareRoot()

        if cfg.shakeToLocate {
            let recentClick = buttonDown || ((now - clickPulseStartSec) < 0.26)
            let kStrokeMin: Float = 44.0
            let kShakeWindow: Double = 0.42
            var addedReversal = false
            if !recentClick {
                func updateAxis(_ delta: Float, _ dir: inout Int, _ run: inout Float) {
                    if abs(delta) < 1.5 { return }
                    let s = delta > 0 ? 1 : -1
                    if dir == 0 {
                        dir = s
                        run = abs(delta)
                    } else if s == dir {
                        run += abs(delta)
                    } else {
                        if run >= kStrokeMin {
                            shakeReversals.append(ShakeEvent(t: now, dist: run))
                            addedReversal = true
                        }
                        dir = s
                        run = abs(delta)
                    }
                }
                updateAxis(frameDx, &shakeDirX, &shakeRunX)
                updateAxis(frameDy, &shakeDirY, &shakeRunY)
            }
            while let first = shakeReversals.first, (now - first.t) > kShakeWindow {
                shakeReversals.removeFirst()
            }
            if addedReversal && shakeReversals.count >= 5 {
                let totalDist = shakeReversals.reduce(Float(0)) { $0 + $1.dist }
                if totalDist >= 460.0 {
                    shakeBoostUntilSec = now + 0.90
                }
            }
            let shakeActive = now < shakeBoostUntilSec
            let targetShake: Float = shakeActive ? 2.45 : 1.0
            let shakeTau: Float = shakeActive ? 0.065 : 0.135
            shakeScale += (targetShake - shakeScale) * (1.0 - exp(-dt / shakeTau))
            if abs(shakeScale - targetShake) < 0.004 { shakeScale = targetShake }
        } else {
            shakeReversals.removeAll()
            shakeDirX = 0; shakeDirY = 0; shakeRunX = 0; shakeRunY = 0
            shakeBoostUntilSec = -10.0
            shakeScale = 1.0
        }

        let speedWindowSec = 0.036
        while speedWindow.count > 2 && (now - speedWindow[0].t) > speedWindowSec {
            speedWindow.removeFirst()
        }
        let keepTrailSec = Double(cfg.trailDurationMs) * 0.001 + 0.06
        while pathPoints.count > 2 && (now - pathPoints[0].t) > keepTrailSec {
            pathPoints.removeFirst()
        }

        var arcLen: Float = 0
        var netDx: Float = 0
        var netDy: Float = 0
        if speedWindow.count >= 2 {
            for i in 1..<speedWindow.count {
                let dx = speedWindow[i].x - speedWindow[i - 1].x
                let dy = speedWindow[i].y - speedWindow[i - 1].y
                arcLen += (dx * dx + dy * dy).squareRoot()
            }
            netDx = speedWindow[speedWindow.count - 1].x - speedWindow[0].x
            netDy = speedWindow[speedWindow.count - 1].y - speedWindow[0].y
        }

        let idleSec = Swift.max(0.0, now - lastMoveSec)
        var windowSpan: Float = 0.024
        if speedWindow.count >= 2 {
            windowSpan = clampf(Float(now - speedWindow[0].t), 0.016, Float(speedWindowSec))
        }

        var instSpeed = arcLen / Swift.max(windowSpan, 0.0001)
        if idleSec > 0.012 {
            instSpeed *= exp(-Float(idleSec - 0.012) / 0.018)
        }

        let speedTau: Float = instSpeed > smoothSpeed ? 0.018 : 0.042
        smoothSpeed += (instSpeed - smoothSpeed) * (1 - exp(-dt / speedTau))
        if smoothSpeed < 1 { smoothSpeed = 0 }

        // 急停闪光
        recentPeak = Swift.max(smoothSpeed, recentPeak * exp(-dt / 0.25))
        if cfg.enableTrail
            && cfg.effectiveSlashAmount > 0.01
            && recentPeak > cfg.morphFullSpeed * 1.15
            && smoothSpeed < recentPeak * 0.45
            && (now - flashStartSec) > MotionEngine.kFlashDuration * 1.2 {
            flashStartSec = now
            recentPeak = 0
        }

        let netDist = (netDx * netDx + netDy * netDy).squareRoot()
        let minTrackSpeed = cfg.physicsMotionBlur ? 120.0 : (cfg.morphStartSpeed * 0.55)
        if netDist > 3.8 && smoothSpeed > minTrackSpeed {
            let prevMoveAng = moveAngle
            let dirX = netDx / netDist
            let dirY = netDy / netDist
            let dirBlend = 1 - exp(-dt / 0.020)
            moveDirX += (dirX - moveDirX) * dirBlend
            moveDirY += (dirY - moveDirY) * dirBlend
            let len = (moveDirX * moveDirX + moveDirY * moveDirY).squareRoot()
            if len > 1e-4 {
                moveDirX /= len
                moveDirY /= len
                moveAngle = atan2(moveDirY, moveDirX)
                let dAng = MotionEngine.wrapDelta(moveAngle, prevMoveAng)
                let angVel = clampf(dAng / Swift.max(dt, 0.005), -16.0, 16.0)
                let normSpin = clampf(angVel / 6.5, -1.0, 1.0)
                curveSpinSmooth += (normSpin - curveSpinSmooth) * (1 - exp(-dt / 0.045))
            }
        } else {
            curveSpinSmooth *= exp(-dt / 0.08)
        }

        // Velocity-driven OR Physical Shutter Motion Blur
        let prevMorph = morph
        let targetMorph: Float
        var maxPhysTrailLen: Float = -1.0
        if cfg.physicsMotionBlur {
            let shutterMult = clampf(cfg.trailDurationMs / 175.0, 0.35, 3.5)
            let trailLenSec = clampf(cfg.trailDurationMs * 0.001, 0.060, 0.600)
            let startSpd = Swift.max(80.0, cfg.morphStartSpeed * 0.72)
            let fullSpd = Swift.max(startSpd + 320.0, cfg.morphFullSpeed * 0.85)
            targetMorph = MotionEngine.smoothStep(startSpd, fullSpd, smoothSpeed)
            let physLen = Swift.max(smoothSpeed * trailLenSec, frameDisp * (2.6 * shutterMult))
            // Low-pass the length cap: the raw frame displacement term spikes on
            // irregular input cadence and makes the streak stutter frame to frame (#92).
            if smoothPhysLen <= 0 {
                smoothPhysLen = physLen
            } else {
                let lenAlpha = 1 - exp(-dt / 0.022)
                smoothPhysLen += (physLen - smoothPhysLen) * lenAlpha
            }
            maxPhysTrailLen = smoothPhysLen
        } else {
            targetMorph = MotionEngine.smoothStep(cfg.morphStartSpeed, cfg.morphFullSpeed, smoothSpeed)
        }

        let morphTau = targetMorph > morph ? (cfg.morphInMs * 0.001) : (cfg.morphOutMs * 0.001)
        morph += (targetMorph - morph) * (1 - exp(-dt / Swift.max(morphTau, 0.005)))
        if morph < 0.0015 && targetMorph == 0 { morph = 0 }
        if morph > 0.9985 && targetMorph == 1 { morph = 1 }

        if morph > 0.22 && abs(curveSpinSmooth) > 0.08 {
            latchedSpin = latchedSpin * 0.72 + curveSpinSmooth * 0.28
        }
        if prevMorph > 0.25 && morph < prevMorph {
            recoverySpinPulse = Swift.max(recoverySpinPulse, abs(latchedSpin) * 0.65)
        }
        recoverySpinPulse *= exp(-dt / 0.14)
        if morph < 0.02 { latchedSpin *= exp(-dt / 0.09) }

        let trailTarget = cfg.enableTrail ? MotionEngine.smoothStep(0.06, 0.42, morph) : 0.0
        let trailTau = trailTarget > trailVis ? Float(0.022) : Swift.min(Float(0.055), cfg.morphOutMs * 0.00055)
        trailVis += (trailTarget - trailVis) * (1 - exp(-dt / Swift.max(trailTau, 0.008)))
        if morph <= 0.02 && targetMorph == 0 {
            trailVis *= exp(-dt / 0.015)
        }
        if trailVis < 0.003 && trailTarget == 0 {
            trailVis = 0
            if pathPoints.count > 1 {
                let latest = pathPoints[pathPoints.count - 1]
                pathPoints.removeAll()
                pathPoints.append(latest)
            }
        }

        // Grow mode keeps resting arrow angle; Spin mode aligns with motion and arcs back
        let useSpin = cfg.enableMorph && (cfg.morphAnimation == .spin)
        if useSpin {
            let orientBlend = MotionEngine.smoothStep(0.02, 0.36, morph)
            let desiredAngle = MotionEngine.lerpAngle(kRestAngleRad, moveAngle, orientBlend)
            let angleTau: Float = morph > 0.05 ? 0.018 : 0.042
            renderAngle = MotionEngine.lerpAngle(renderAngle, desiredAngle, 1 - exp(-dt / angleTau))
        } else {
            renderAngle = MotionEngine.lerpAngle(renderAngle, kRestAngleRad, 1 - exp(-dt / 0.035))
        }

        // Idle auto-hide
        var fadeSettled = true
        if cfg.autoHideDelaySec > 0.01 {
            let targetFade: Float = (idleSec >= Double(cfg.autoHideDelaySec) && !buttonDown) ? 0.0 : 1.0
            let fadeTau: Float = targetFade < idleFade ? 0.18 : 0.055
            idleFade += (targetFade - idleFade) * (1 - exp(-dt / fadeTau))
            if abs(idleFade - targetFade) < 0.004 {
                idleFade = targetFade
            } else {
                fadeSettled = false
            }
        } else {
            idleFade = 1.0
        }

        // Click tactile spring + ripple
        let targetClickScale: Float = (cfg.clickPulse && buttonDown) ? 0.87 : 1.0
        let kSpring: Float = 420
        let kDamp: Float = 32
        var remDt = dt
        while remDt > 0 {
            let stepDt = Swift.min(remDt, 0.008)
            let force = (targetClickScale - clickScale) * kSpring - clickScaleVel * kDamp
            clickScaleVel += force * stepDt
            clickScale += clickScaleVel * stepDt
            remDt -= stepDt
        }
        clickScale = clampf(clickScale, 0.5, 1.5)
        if abs(clickScale - 1) < 0.001 && abs(clickScaleVel) < 0.005 && !buttonDown {
            clickScale = 1
            clickScaleVel = 0
        }

        var clickPulse: Float = 0.0
        if cfg.clickPulse {
            let pulseAge = now - clickPulseStartSec
            if pulseAge >= 0 && pulseAge < 0.24 {
                clickPulse = Float(pulseAge / 0.24)
            }
        }

        spawnSparks(cfg: cfg, speed: smoothSpeed, dt: dt)
        updateSparks(dt: dt)

        if cfg.enableTrail {
            snap.trail = buildTrail(now: now, cfg: cfg, trailVisibility: trailVis, maxPhysLen: maxPhysTrailLen)
        }
        prevFrameX = headX
        prevFrameY = headY

        let breathWave: Float = (cfg.breathingEffect && morph < 0.08 && idleFade > 0.01)
            ? (0.5 + 0.5 * sin(snap.timeSec * 2.4)) * (1.0 - MotionEngine.smoothStep(0.0, 0.08, morph))
            : 0.0
        let breathScale: Float = 1.0 + 0.036 * breathWave

        snap.headX = headX
        snap.headY = headY
        snap.morph = cfg.enableMorph ? morph : 0.0
        snap.arrowAngle = useSpin ? renderAngle : kRestAngleRad
        snap.speed = smoothSpeed
        snap.trailVis = trailVis
        snap.clickScale = clickScale * breathScale * shakeScale
        snap.clickPulse = clickPulse
        snap.clickX = clickPulseX
        snap.clickY = clickPulseY
        snap.prevShape = prevShape.rawValue
        snap.currShape = currShape.rawValue
        snap.shapeBlend = shapeEased
        snap.curveSpin = useSpin ? clampf(latchedSpin * sin(morph * Float.pi) + recoverySpinPulse * 0.5, -1, 1) : 0.0
        snap.masterOpacity = MotionEngine.smoothStep(0.0, 1.0, idleFade)
        snap.breathWave = breathWave
        if !sparks.isEmpty {
            snap.particles = sparks.map {
                TrailNode(x: $0.x, y: $0.y, radius: $0.size, alpha: clampf($0.life / Swift.max($0.maxLife, 0.001), 0, 1))
            }
        }
        if flashStartSec > 0 {
            let age = now - flashStartSec
            if age >= 0 && age < MotionEngine.kFlashDuration {
                snap.flash = Float(age / MotionEngine.kFlashDuration)
            }
        }

        let angleSettled = abs(MotionEngine.wrapDelta(kRestAngleRad, renderAngle)) < 0.004
        let clickDone = clickScale == 1 && clickPulse == 0 && !buttonDown
        let shakeSettled = abs(shakeScale - 1.0) < 0.004 && now >= shakeBoostUntilSec
        let breathActive = cfg.breathingEffect && snap.masterOpacity > 0.01
        snap.isIdle = !breathActive
            && idleSec > 0.08
            && morph == 0
            && trailVis == 0
            && snap.trail.isEmpty
            && snap.flash == 0
            && snap.particles.isEmpty
            && shapeBlendRaw >= 1.0
            && fadeSettled
            && shakeSettled
            && (!showArrow || angleSettled)
            && clickDone
        return snap
    }

    private func buildTrail(now: Double, cfg: AppConfig, trailVisibility: Float, maxPhysLen: Float) -> [TrailNode] {
        if trailVisibility <= 0.004 || pathPoints.count < 2 { return [] }

        let durationSec = Double(cfg.trailDurationMs) * 0.001
        let headRadius = cfg.trailWidth * 0.5

        var pts: [TrailNode] = []
        pts.append(TrailNode(x: headX, y: headY, radius: 0, alpha: 1))

        var i = pathPoints.count - 1
        var accRawDist: Float = 0
        while i >= 0 {
            let p = pathPoints[i]
            let age = now - p.t
            if age <= durationSec {
                let last = pts[pts.count - 1]
                let dx = p.x - last.x
                let dy = p.y - last.y
                let d = (dx * dx + dy * dy).squareRoot()
                if d >= 1.5 {
                    if maxPhysLen > 0 && accRawDist + d > maxPhysLen {
                        let rem = Swift.max(0, maxPhysLen - accRawDist)
                        let frac = rem / Swift.max(d, 1e-4)
                        pts.append(TrailNode(x: last.x + dx * frac, y: last.y + dy * frac, radius: 0, alpha: 0))
                        break
                    }
                    accRawDist += d
                    let u = maxPhysLen > 0
                        ? clampf(1.0 - accRawDist / Swift.max(maxPhysLen, 1.0), 0, 1)
                        : clampf(1 - Float(age / durationSec), 0, 1)
                    pts.append(TrailNode(x: p.x, y: p.y, radius: 0, alpha: u))
                }
            }
            i -= 1
        }
        if pts.count < 2 { return [] }

        var totalLen: Float = 0
        for k in 1..<pts.count {
            let dx = pts[k].x - pts[k - 1].x
            let dy = pts[k].y - pts[k - 1].y
            totalLen += (dx * dx + dy * dy).squareRoot()
        }
        if totalLen < 3 { return [] }

        // Centripetal Catmull-Rom spline (zero overshoot on sharp direction reversals)
        var dense: [TrailNode] = []
        dense.append(pts[0])
        let n = pts.count
        var seg = 0
        while seg + 1 < n {
            let p0 = seg == 0 ? pts[0] : pts[seg - 1]
            let p1 = pts[seg]
            let p2 = pts[seg + 1]
            let p3 = (seg + 2 < n) ? pts[seg + 2] : pts[n - 1]
            let segLen = ((p2.x - p1.x) * (p2.x - p1.x) + (p2.y - p1.y) * (p2.y - p1.y)).squareRoot()
            let subs = Swift.max(1, Swift.min(8, Int((segLen / 5.5).rounded(.up))))
            for s in 1...subs {
                let t = Float(s) / Float(subs)
                let t2 = t * t
                let t3 = t2 * t
                let x = 0.5 * ((2 * p1.x) + (-p0.x + p2.x) * t
                               + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2
                               + (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3)
                let y = 0.5 * ((2 * p1.y) + (-p0.y + p2.y) * t
                               + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2
                               + (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3)
                let u = p1.alpha + (p2.alpha - p1.alpha) * t
                dense.append(TrailNode(x: x, y: y, radius: 0, alpha: u))
            }
            seg += 1
        }

        var cumLen = [Float](repeating: 0, count: dense.count)
        var acc: Float = 0
        for k in 1..<dense.count {
            let dx = dense[k].x - dense[k - 1].x
            let dy = dense[k].y - dense[k - 1].y
            acc += (dx * dx + dy * dy).squareRoot()
            cumLen[k] = acc
        }
        let splineLen = acc
        if splineLen < 2.5 { return [] }

        let maxNodes = Swift.min(Swift.max(cfg.maxTrailNodes, 12), 128)
        let targetCount = Swift.max(6, Swift.min(maxNodes, Int((splineLen / 6.5).rounded(.up)) + 2))
        var out: [TrailNode] = []
        out.reserveCapacity(targetCount)
        var cursor = 0
        for k in 0..<targetCount {
            let frac = targetCount > 1 ? Float(k) / Float(targetCount - 1) : 0
            let targetDist = frac * splineLen
            while cursor + 1 < dense.count && cumLen[cursor + 1] < targetDist { cursor += 1 }
            let segStart = cumLen[cursor]
            let segEnd = (cursor + 1 < dense.count) ? cumLen[cursor + 1] : segStart
            let localT = (segEnd > segStart + 1e-4) ? (targetDist - segStart) / (segEnd - segStart) : 0
            let a = dense[cursor]
            let b = (cursor + 1 < dense.count) ? dense[cursor + 1] : a
            let px = a.x + (b.x - a.x) * localT
            let py = a.y + (b.y - a.y) * localT
            let timeU = a.alpha + (b.alpha - a.alpha) * localT
            let spatialU = 1 - frac
            let combinedU = Swift.min(timeU, spatialU)
            var radius = headRadius * pow(combinedU, 1.18)
            var alpha = trailVisibility * pow(combinedU, 1.25)
            if k == 0 {
                radius = headRadius
                alpha = trailVisibility
            }
            out.append(TrailNode(x: px, y: py, radius: radius, alpha: alpha))
        }
        return out
    }
}
