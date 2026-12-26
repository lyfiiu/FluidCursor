import Foundation
import Metal
import AppKit
import simd

enum FluidSelfTest {
    static func run() -> Int32 {
        var failures = 0
        func check(_ ok: Bool, _ name: String, _ detail: String) {
            print((ok ? "PASS  " : "FAIL  ") + name + "  " + detail)
            if !ok { failures += 1 }
        }

        let cfg = AppConfig()
        let engine = MotionEngine()
        engine.reset(x: 200, y: 200, now: 0)

        let idle0 = engine.step(now: 0.05, cfg: cfg, showArrow: true)
        check(idle0.isIdle, "静止初始态", "isIdle=\(idle0.isIdle) morph=\(idle0.morph) trail=\(idle0.trail.count)")
        check(idle0.morph == 0, "静止无变形", "morph=\(idle0.morph)")
        check(idle0.trail.isEmpty, "静止无拖尾", "trail=\(idle0.trail.count)")

        var t = 0.0
        var x: Float = 200
        var y: Float = 200
        var peakMorph: Float = 0
        var peakTrail = 0
        for i in 0..<180 {
            t += 1.0 / 240.0
            x += 14
            y += Float(sin(Double(i) / 18.0)) * 2.5
            engine.pushSample(x: x, y: y, now: t)
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            peakMorph = Swift.max(peakMorph, s.morph)
            peakTrail = Swift.max(peakTrail, s.trail.count)
        }
        check(peakMorph > 0.6, "高速甩动进入变形", "peakMorph=\(String(format: "%.3f", peakMorph)) speed=\(Int(cfg.morphStartSpeed))-\(Int(cfg.morphFullSpeed))")
        check(peakTrail >= 4, "高速时有拖尾节点", "peakTrail=\(peakTrail)")

        var settled: MotionSnapshot? = nil
        let stopX = x
        let stopY = y
        _ = stopX
        _ = stopY
        for i in 0..<240 {
            t += 1.0 / 240.0
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            if i == 239 { settled = s }
        }
        let s2 = settled!
        check(s2.isIdle, "停下后回到静止", "isIdle=\(s2.isIdle) morph=\(String(format: "%.4f", s2.morph)) trail=\(s2.trail.count)")
        check(s2.trail.isEmpty, "拖尾完全消散", "trail=\(s2.trail.count)")
        check(abs(s2.morph) < 0.002, "morph 归零", "morph=\(String(format: "%.4f", s2.morph))")

        // 拖尾参数生效性：更长的 trailDurationMs 应在同样静止时间窗内保留更多节点
        var longCfg = cfg
        longCfg.trailDurationMs = 400
        let e2 = MotionEngine()
        e2.reset(x: 100, y: 300, now: 0)
        var tt = 0.0
        var xx: Float = 100
        for _ in 0..<120 {
            tt += 1.0 / 240.0
            xx += 16
            e2.pushSample(x: xx, y: 300, now: tt)
            _ = e2.step(now: tt, cfg: longCfg, showArrow: true)
        }
        // 立刻停下 80ms 后，长拖尾参数下应仍有节点
        for _ in 0..<19 { tt += 1.0 / 240.0; _ = e2.step(now: tt, cfg: longCfg, showArrow: true) }
        let tailSnap = e2.step(now: tt, cfg: longCfg, showArrow: true)
        check(tailSnap.trail.count > 0, "trailDurationMs=400 保留拖尾", "trail=\(tailSnap.trail.count)")

        // 粒子火花：高速时生成，停下后清理干净
        var sparkCfg = cfg
        sparkCfg.sparkParticles = true
        let e4 = MotionEngine()
        e4.reset(x: 100, y: 300, now: 0)
        var t4 = 0.0
        var x4: Float = 100
        var maxSparks = 0
        for _ in 0..<120 {
            t4 += 1.0 / 240.0
            x4 += 15
            e4.pushSample(x: x4, y: 300, now: t4)
            let s = e4.step(now: t4, cfg: sparkCfg, showArrow: true)
            maxSparks = Swift.max(maxSparks, s.particles.count)
        }
        check(maxSparks > 0, "高速生成火花粒子", "maxParticles=\(maxSparks)")
        for _ in 0..<200 { t4 += 1.0 / 240.0; _ = e4.step(now: t4, cfg: sparkCfg, showArrow: true) }
        let afterSparks = e4.step(now: t4, cfg: sparkCfg, showArrow: true)
        check(afterSparks.particles.isEmpty, "粒子寿命到点清空", "particles=\(afterSparks.particles.count) idle=\(afterSparks.isIdle)")

        // particleAmount=0 时完全不生成粒子
        var noParticleCfg = sparkCfg
        noParticleCfg.particleAmount = 0
        let e5 = MotionEngine()
        e5.reset(x: 100, y: 400, now: 0)
        var t5 = 0.0
        var x5: Float = 100
        var sparksOff = 0
        for _ in 0..<120 {
            t5 += 1.0 / 240.0
            x5 += 15
            e5.pushSample(x: x5, y: 400, now: t5)
            sparksOff = Swift.max(sparksOff, e5.step(now: t5, cfg: noParticleCfg, showArrow: true).particles.count)
        }
        check(sparksOff == 0, "particleAmount=0 关闭粒子", "particles=\(sparksOff)")

        // 急停闪光：高速甩动后骤然停住应触发一次闪光，并自动结束
        var flashCfg = cfg
        flashCfg.slashEffect = true
        let e3 = MotionEngine()
        e3.reset(x: 100, y: 100, now: 0)
        var t3 = 0.0
        var x3: Float = 100
        for _ in 0..<120 {
            t3 += 1.0 / 240.0
            x3 += 16
            e3.pushSample(x: x3, y: 100, now: t3)
            _ = e3.step(now: t3, cfg: flashCfg, showArrow: true)
        }
        var flashSeen: Float = 0
        for _ in 0..<80 {
            t3 += 1.0 / 240.0
            let s = e3.step(now: t3, cfg: flashCfg, showArrow: true)
            flashSeen = Swift.max(flashSeen, s.flash)
        }
        check(flashSeen > 0, "急停闪光触发", "maxFlash=\(String(format: "%.2f", flashSeen))")
        for _ in 0..<160 { t3 += 1.0 / 240.0; _ = e3.step(now: t3, cfg: flashCfg, showArrow: true) }
        let afterFlash = e3.step(now: t3, cfg: flashCfg, showArrow: true)
        check(afterFlash.flash == 0, "闪光自动结束", "flash=\(afterFlash.flash) idle=\(afterFlash.isIdle)")

        // 独立开关：关闭拖尾 / 关闭变形
        var noTrailCfg = cfg
        noTrailCfg.enableTrail = false
        let eNoTrail = MotionEngine()
        eNoTrail.reset(x: 100, y: 100, now: 0)
        var tNT = 0.0
        var maxNT = 0
        for i in 0..<90 {
            tNT += 1.0 / 240.0
            eNoTrail.pushSample(x: 100 + Float(i) * 15, y: 100, now: tNT)
            maxNT = Swift.max(maxNT, eNoTrail.step(now: tNT, cfg: noTrailCfg, showArrow: true).trail.count)
        }
        check(maxNT == 0, "enableTrail=false 无拖尾", "maxTrail=\(maxNT)")

        var noMorphCfg = cfg
        noMorphCfg.enableMorph = false
        let eNoMorph = MotionEngine()
        eNoMorph.reset(x: 100, y: 100, now: 0)
        var tNM = 0.0
        var peakNM: Float = 0
        for i in 0..<90 {
            tNM += 1.0 / 240.0
            eNoMorph.pushSample(x: 100 + Float(i) * 15, y: 100, now: tNM)
            peakNM = Swift.max(peakNM, eNoMorph.step(now: tNM, cfg: noMorphCfg, showArrow: true).morph)
        }
        check(peakNM == 0, "enableMorph=false 保持形态", "peakMorph=\(peakNM)")

        // 物理运动模糊拖尾
        var physCfg = cfg
        physCfg.physicsMotionBlur = true
        let ePhys = MotionEngine()
        ePhys.reset(x: 100, y: 100, now: 0)
        var tP = 0.0
        var peakPhysTrail = 0
        for i in 0..<90 {
            tP += 1.0 / 240.0
            ePhys.pushSample(x: 100 + Float(i) * 18, y: 100, now: tP)
            peakPhysTrail = Swift.max(peakPhysTrail, ePhys.step(now: tP, cfg: physCfg, showArrow: true).trail.count)
        }
        check(peakPhysTrail >= 4, "physicsMotionBlur 生成物理拖尾", "peakTrail=\(peakPhysTrail)")

        // 晃动放大定位
        var shakeCfg = cfg
        shakeCfg.shakeToLocate = true
        let eShake = MotionEngine()
        eShake.reset(x: 500, y: 500, now: 0)
        var tSh = 0.0
        var peakScale: Float = 1.0
        for cycle in 0..<8 {
            let dir: Float = (cycle % 2 == 0) ? 1.0 : -1.0
            for step in 1...6 {
                tSh += 1.0 / 120.0
                eShake.pushSample(x: 500 + dir * Float(step) * 20.0, y: 500, now: tSh)
                peakScale = Swift.max(peakScale, eShake.step(now: tSh, cfg: shakeCfg, showArrow: true).clickScale)
            }
        }
        check(peakScale > 1.4, "shakeToLocate 晃动放大", "peakScale=\(String(format: "%.2f", peakScale))")

        // 静止自动隐藏
        var hideCfg = cfg
        hideCfg.autoHideDelaySec = 0.5
        let eHide = MotionEngine()
        eHide.reset(x: 300, y: 300, now: 0)
        var tH = 0.0
        var minOpacity: Float = 1.0
        for _ in 0..<240 {
            tH += 1.0 / 60.0
            minOpacity = Swift.min(minOpacity, eHide.step(now: tH, cfg: hideCfg, showArrow: true).masterOpacity)
        }
        check(minOpacity < 0.05, "autoHideDelaySec 静止渐隐", "minOpacity=\(String(format: "%.3f", minOpacity))")

        // 默认样式与 Windows 保持一致 (#64)
        let defCfg = AppConfig()
        check(defCfg.preset == .invert && defCfg.cursorStyle == .skydive &&
              defCfg.trailStyle == .minimal && defCfg.morphAnimation == .spin &&
              defCfg.realInvertCursor && defCfg.hideSystemArrow &&
              defCfg.detectMatchingPreset() == .invert,
              "默认样式与 Windows 对齐 (#64)",
              "preset=\(defCfg.preset) style=\(defCfg.cursorStyle)/\(defCfg.trailStyle)/\(defCfg.morphAnimation) hide=\(defCfg.hideSystemArrow)")

        // 系统光标长期反复重现补藏测试 (#63)：模拟 150 次切应用重置，验证不会在 32 次后停止补藏且 hide 计数始终平衡
        do {
            var fakeDisplays: [CGDirectDisplayID] = [101, 102]
            var fakeVisible = true
            var fakeHideCalls = 0
            var fakeShowCalls = 0
            var fakeNsBalance = 0
            var fakeBgAssertCalls = 0
            let fakeBackend = CursorHideBackend(
                activeDisplays: { fakeDisplays },
                isCursorVisible: { fakeVisible },
                enableBackgroundCursorControl: {
                    fakeBgAssertCalls += 1
                    return true
                },
                hideDisplay: { _ in
                    fakeHideCalls += 1
                    fakeVisible = false
                },
                showDisplay: { _ in
                    fakeShowCalls += 1
                    fakeVisible = true
                },
                nsHide: { fakeNsBalance += 1 },
                nsUnhide: { fakeNsBalance -= 1 }
            )
            let testHider = CursorHider(backend: fakeBackend)
            testHider.hide(now: 1.0)
            check(!fakeVisible && testHider.pendingHideTotal == 2 && fakeNsBalance == 1,
                  "初始双屏隐藏平衡 (#63)",
                  "visible=\(fakeVisible) pending=\(testHider.pendingHideTotal) ns=\(fakeNsBalance)")

            var simTime = 1.0
            for _ in 0..<150 {
                // 模拟 WindowServer 切应用把原生光标重新显示出来
                fakeVisible = true
                simTime += 0.20
                testHider.keepHidden(now: simTime)
            }
            check(!fakeVisible && testHider.rehideCount == 150 && testHider.pendingHideTotal == 2 &&
                  fakeNsBalance == 1 && fakeBgAssertCalls >= 151,
                  "150 次系统光标重现后持续稳定补藏 (#63)",
                  "visible=\(fakeVisible) rehide=\(testHider.rehideCount) pending=\(testHider.pendingHideTotal) ns=\(fakeNsBalance)")

            // 模拟拔掉副屏后恢复系统光标，计数依然完全归零
            fakeDisplays = [101]
            testHider.show()
            check(fakeVisible && testHider.pendingHideTotal == 0 && fakeNsBalance == 0 &&
                  fakeHideCalls == fakeShowCalls,
                  "拔屏后恢复系统光标完全平衡 (#63)",
                  "visible=\(fakeVisible) hides=\(fakeHideCalls) shows=\(fakeShowCalls) ns=\(fakeNsBalance)")
        }

        // 预设联动与光晕渐变解析
        var presetCfg = AppConfig()
        presetCfg.applyPreset(.fluid)
        check(presetCfg.cursorStyle == .paperplane && presetCfg.trailStyle == .fluid, "applyPreset(.fluid) 同步样式", "\(presetCfg.cursorStyle)/\(presetCfg.trailStyle)")
        presetCfg.glowWidth = 2.0
        presetCfg.customGlowColor2 = "#F472B6"
        presetCfg.syncPresetFromValues()
        let resolvedTheme = presetCfg.theme()
        check(presetCfg.preset == .custom && resolvedTheme.glowColor2.w > 0.5, "自定义光晕宽与渐变切入 custom", "preset=\(presetCfg.preset) glow2A=\(resolvedTheme.glowColor2.w)")

        print(failures == 0 ? "ALL PASS" : "FAILURES: \(failures)")
        return failures == 0 ? 0 : 1
    }
}

enum FluidPreview {
    /// 渲染全部主题的对照表：2 行 x 5 列，每格一套主题的拖尾特写
    static func runThemes(outputPath: String) -> Int32 {
        guard let renderer = FluidRenderer() else {
            print("themes: renderer init failed")
            return 1
        }
        var cfg = AppConfig()
        let engine = MotionEngine()
        engine.reset(x: 200, y: 200, now: 0)
        var t = 0.0
        var x: Float = 200
        var y: Float = 200
        var speed: Float = 0
        var best = MotionSnapshot()
        for i in 0..<480 {
            t += 1.0 / 240.0
            speed = Swift.min(2600, speed + 40)
            x += speed * (1.0 / 240.0)
            y = 200 + sin(Float(i) / 22.0) * 34
            engine.pushSample(x: x, y: y, now: t)
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            if s.trail.count >= best.trail.count { best = s }
        }

        let presets = ThemePreset.allCases
        let cols = 5
        let rows = (presets.count + cols - 1) / cols
        let cellW = 560
        let cellH = 260
        let scale: CGFloat = 2.0
        let pxW = cellW * Int(scale)
        let pxH = cellH * Int(scale)
        let bgDark = MTLClearColor(red: 0.07, green: 0.08, blue: 0.10, alpha: 1.0)
        var big = [UInt8](repeating: 0, count: pxW * cols * pxH * rows * 4)

        for (idx, preset) in presets.enumerated() {
            let row = idx / cols
            let col = idx % cols
            cfg.preset = preset
            let theme = cfg.theme()
            let origin = CGPoint(x: Double(best.headX) - Double(cellW) * 0.8,
                                 y: Double(best.headY) - Double(cellH) * 0.5)
            guard let px = renderCell(renderer: renderer,
                                      config: cfg,
                                      theme: theme,
                                      snapshot: best,
                                      sizePx: (pxW, pxH),
                                      scale: scale,
                                      origin: origin,
                                      bg: bgDark) else {
                print("themes: cell render failed at " + preset.rawValue)
                return 1
            }
            for line in 0..<pxH {
                let dstRow = row * pxH + line
                let srcOff = line * pxW * 4
                let dstOff = (dstRow * pxW * cols + col * pxW) * 4
                big.replaceSubrange(dstOff..<(dstOff + pxW * 4), with: px[srcOff..<(srcOff + pxW * 4)])
            }
        }

        let totalW = pxW * cols
        let totalH = pxH * rows
        guard let cg = makeCGImage(bytes: big, width: totalW, height: totalH) else {
            print("themes: cgimage failed")
            return 1
        }
        let rep = NSBitmapImageRep(cgImage: cg)
        guard let data = rep.representation(using: .png, properties: [:]) else {
            print("themes: png encode failed")
            return 1
        }
        do {
            try data.write(to: URL(fileURLWithPath: outputPath))
        } catch {
            print("themes: write failed")
            return 1
        }
        print("themes written: " + outputPath + "  " + String(totalW) + "x" + String(totalH) + "  presets=" + String(presets.count))
        return 0
    }

    /// 急停闪光四帧对照
    static func runFlash(outputPath: String) -> Int32 {
        guard let renderer = FluidRenderer() else {
            print("flash: renderer init failed")
            return 1
        }
        var cfg = AppConfig()
        cfg.preset = .neon
        cfg.slashAmount = 1.0
        let engine = MotionEngine()
        engine.reset(x: 200, y: 200, now: 0)
        var t = 0.0
        var x: Float = 200
        var speed: Float = 0
        var best = MotionSnapshot()
        for i in 0..<300 {
            t += 1.0 / 240.0
            speed = Swift.min(2400, speed + 45)
            x += speed * (1.0 / 240.0)
            engine.pushSample(x: x, y: 200, now: t)
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            if s.speed > best.speed { best = s }
        }
        let progresses: [Float] = [0.08, 0.3, 0.55, 0.85]
        let cellW = 520
        let cellH = 240
        let scale: CGFloat = 2.0
        let pxW = cellW * Int(scale)
        let pxH = cellH * Int(scale)
        let bgDark = MTLClearColor(red: 0.07, green: 0.08, blue: 0.10, alpha: 1.0)
        var big = [UInt8](repeating: 0, count: pxW * progresses.count * pxH * 4)
        let theme = cfg.theme()
        for (col, p) in progresses.enumerated() {
            var snap = best
            snap.flash = p
            let origin = CGPoint(x: Double(snap.headX) - Double(cellW) * 0.5,
                                 y: Double(snap.headY) - Double(cellH) * 0.5)
            guard let px = renderCell(renderer: renderer,
                                      config: cfg,
                                      theme: theme,
                                      snapshot: snap,
                                      sizePx: (pxW, pxH),
                                      scale: scale,
                                      origin: origin,
                                      bg: bgDark) else {
                print("flash: cell failed")
                return 1
            }
            for line in 0..<pxH {
                let dstRow = line
                let srcOff = line * pxW * 4
                let dstOff = (dstRow * pxW * progresses.count + col * pxW) * 4
                big.replaceSubrange(dstOff..<(dstOff + pxW * 4), with: px[srcOff..<(srcOff + pxW * 4)])
            }
        }
        let totalW = pxW * progresses.count
        let totalH = pxH
        guard let cg = makeCGImage(bytes: big, width: totalW, height: totalH) else { return 1 }
        let rep = NSBitmapImageRep(cgImage: cg)
        guard let data = rep.representation(using: .png, properties: [:]) else { return 1 }
        do { try data.write(to: URL(fileURLWithPath: outputPath)) } catch { return 1 }
        print("flash written: " + outputPath + "  " + String(totalW) + "x" + String(totalH))
        return 0
    }

    /// 速度分级配色对照：每个主题一行，4 档速度（静止 → 全速白热）
    static func runHeat(outputPath: String) -> Int32 {
        guard let renderer = FluidRenderer() else {
            print("heat: renderer init failed")
            return 1
        }
        var cfg = AppConfig()
        cfg.speedTint = 1.0
        let engine = MotionEngine()
        engine.reset(x: 200, y: 200, now: 0)
        var t = 0.0
        var x: Float = 200
        var y: Float = 200
        var speed: Float = 0
        var best = MotionSnapshot()
        for i in 0..<480 {
            t += 1.0 / 240.0
            speed = Swift.min(2600, speed + 40)
            x += speed * (1.0 / 240.0)
            y = 200 + sin(Float(i) / 22.0) * 34
            engine.pushSample(x: x, y: y, now: t)
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            if s.trail.count >= best.trail.count { best = s }
        }

        let themes: [ThemePreset] = [.neon, .cyber, .aurora, .ember]
        let levels: [Float] = [0.0, 0.35, 0.7, 1.25]
        let cellW = 520
        let cellH = 220
        let scale: CGFloat = 2.0
        let pxW = cellW * Int(scale)
        let pxH = cellH * Int(scale)
        let bgDark = MTLClearColor(red: 0.07, green: 0.08, blue: 0.10, alpha: 1.0)
        var big = [UInt8](repeating: 0, count: pxW * levels.count * pxH * themes.count * 4)

        for (row, preset) in themes.enumerated() {
            cfg.preset = preset
            let theme = cfg.theme()
            for (col, level) in levels.enumerated() {
                var snap = best
                snap.speed = level * cfg.morphFullSpeed * 1.6
                let origin = CGPoint(x: Double(snap.headX) - Double(cellW) * 0.82,
                                     y: Double(snap.headY) - Double(cellH) * 0.5)
                guard let px = renderCell(renderer: renderer,
                                          config: cfg,
                                          theme: theme,
                                          snapshot: snap,
                                          sizePx: (pxW, pxH),
                                          scale: scale,
                                          origin: origin,
                                          bg: bgDark) else {
                    print("heat: cell failed")
                    return 1
                }
                for line in 0..<pxH {
                    let dstRow = row * pxH + line
                    let srcOff = line * pxW * 4
                    let dstOff = (dstRow * pxW * levels.count + col * pxW) * 4
                    big.replaceSubrange(dstOff..<(dstOff + pxW * 4), with: px[srcOff..<(srcOff + pxW * 4)])
                }
            }
        }

        let totalW = pxW * levels.count
        let totalH = pxH * themes.count
        guard let cg = makeCGImage(bytes: big, width: totalW, height: totalH) else {
            print("heat: cgimage failed")
            return 1
        }
        let rep = NSBitmapImageRep(cgImage: cg)
        guard let data = rep.representation(using: .png, properties: [:]) else {
            print("heat: png encode failed")
            return 1
        }
        do { try data.write(to: URL(fileURLWithPath: outputPath)) } catch {
            print("heat: write failed")
            return 1
        }
        print("heat written: " + outputPath + "  " + String(totalW) + "x" + String(totalH))
        return 0
    }

    static func run(outputPath: String) -> Int32 {
        guard let renderer = FluidRenderer() else {
            print("preview: renderer init failed :: " + FluidRenderer.diagnose())
            return 1
        }
        let cfg = AppConfig()
        let engine = MotionEngine()
        engine.reset(x: 200, y: 200, now: 0)

        var t = 0.0
        var x: Float = 200
        var y: Float = 200
        var speed: Float = 0
        var shots: [MotionSnapshot] = []
        for i in 0..<720 {
            t += 1.0 / 240.0
            speed = Swift.min(2600, speed + 30)
            x += speed * (1.0 / 240.0)
            y = 200 + sin(Float(i) / 26.0) * 26
            engine.pushSample(x: x, y: y, now: t)
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            if i % 4 == 0 { shots.append(s) }
        }
        for _ in 0..<90 {
            t += 1.0 / 240.0
            let s = engine.step(now: t, cfg: cfg, showArrow: true)
            shots.append(s)
        }
        guard !shots.isEmpty else { print("preview: no frames"); return 1 }

        let targets: [Float] = [0.02, 0.42, 0.78, 1.0]
        var chosen: [MotionSnapshot] = []
        var used = Set<Int>()
        for target in targets {
            var best = -1
            var bestDiff = Float.greatestFiniteMagnitude
            for (idx, s) in shots.enumerated() {
                if used.contains(idx) { continue }
                let d = abs(s.morph - target)
                if d < bestDiff { bestDiff = d; best = idx }
            }
            if best >= 0 {
                used.insert(best)
                chosen.append(shots[best])
            }
        }
        while chosen.count < 4 { chosen.append(shots[shots.count - 1]) }

        let cellW = 640
        let cellH = 300
        let scale: CGFloat = 2.0
        let pxW = cellW * Int(scale)
        let pxH = cellH * Int(scale)
        let cols = 4
        let rows = 2

        let bgDark = MTLClearColor(red: 0.09, green: 0.10, blue: 0.13, alpha: 1.0)
        let bgLight = MTLClearColor(red: 0.95, green: 0.96, blue: 0.97, alpha: 1.0)
        var big = [UInt8](repeating: 0, count: pxW * cols * pxH * rows * 4)

        let rowBGs: [MTLClearColor] = [bgDark, bgLight]
        let rowPresets: [ThemePreset] = [.mist, .obsidian]

        for row in 0..<rows {
            var rowCfg = cfg
            rowCfg.preset = rowPresets[row]
            let theme = rowCfg.theme()
            for col in 0..<cols {
                let snap = chosen[col]
                let origin = CGPoint(x: Double(snap.headX) - Double(cellW) * 0.78,
                                     y: Double(snap.headY) - Double(cellH) * 0.5)
                guard let px = renderCell(renderer: renderer,
                                          config: rowCfg,
                                          theme: theme,
                                          snapshot: snap,
                                          sizePx: (pxW, pxH),
                                          scale: scale,
                                          origin: origin,
                                          bg: rowBGs[row]) else {
                    print("preview: cell render failed");
                    return 1
                }
                for line in 0..<pxH {
                    let dstRow = row * pxH + line
                    let srcOff = line * pxW * 4
                    let dstOff = (dstRow * pxW * cols + col * pxW) * 4
                    big.replaceSubrange(dstOff..<(dstOff + pxW * 4), with: px[srcOff..<(srcOff + pxW * 4)])
                }
            }
        }

        let totalW = pxW * cols
        let totalH = pxH * rows
        guard let cg = makeCGImage(bytes: big, width: totalW, height: totalH) else {
            print("preview: cgimage failed")
            return 1
        }
        let rep = NSBitmapImageRep(cgImage: cg)
        guard let data = rep.representation(using: .png, properties: [:]) else {
            print("preview: png encode failed")
            return 1
        }
        do {
            try data.write(to: URL(fileURLWithPath: outputPath))
        } catch {
            print("preview: write failed \(error)")
            return 1
        }
        print("preview written: \(outputPath)  \(totalW)x\(totalH)")
        return 0
    }

    static func renderCell(renderer: FluidRenderer,
                           config: AppConfig,
                           theme: ThemeColors,
                           snapshot: MotionSnapshot,
                           sizePx: (Int, Int),
                           scale: CGFloat,
                           origin: CGPoint,
                           bg: MTLClearColor) -> [UInt8]? {
        let desc = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm,
                                                            width: sizePx.0,
                                                            height: sizePx.1,
                                                            mipmapped: false)
        desc.usage = [.renderTarget, .shaderRead]
        desc.storageMode = .shared
        guard let tex = renderer.device.makeTexture(descriptor: desc) else { return nil }
        let u = renderer.uniforms(snapshot: snapshot,
                                  config: config,
                                  theme: theme,
                                  originGlobal: origin,
                                  drawableSize: CGSize(width: sizePx.0, height: sizePx.1),
                                  scale: scale,
                                  showArrow: true)
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = tex
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].storeAction = .store
        pass.colorAttachments[0].clearColor = bg
        guard let cmd = renderer.draw(into: pass, drawable: nil, uniforms: u) else { return nil }
        cmd.waitUntilCompleted()
        if let err = cmd.error { print("preview: cmd error \(err)"); return nil }
        var out = [UInt8](repeating: 0, count: sizePx.0 * sizePx.1 * 4)
        out.withUnsafeMutableBytes { raw in
            if let base = raw.baseAddress {
                tex.getBytes(base,
                             bytesPerRow: sizePx.0 * 4,
                             from: MTLRegionMake2D(0, 0, sizePx.0, sizePx.1),
                             mipmapLevel: 0)
            }
        }
        return out
    }

    static func makeCGImage(bytes: [UInt8], width: Int, height: Int) -> CGImage? {
        let data = Data(bytes)
        guard let provider = CGDataProvider(data: data as CFData) else { return nil }
        let info = CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue
                                | CGBitmapInfo.byteOrder32Little.rawValue)
        return CGImage(width: width,
                       height: height,
                       bitsPerComponent: 8,
                       bitsPerPixel: 32,
                       bytesPerRow: width * 4,
                       space: CGColorSpaceCreateDeviceRGB(),
                       bitmapInfo: info,
                       provider: provider,
                       decode: nil,
                       shouldInterpolate: false,
                       intent: .defaultIntent)
    }
}
