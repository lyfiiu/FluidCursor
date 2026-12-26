import AppKit
import CoreGraphics
import ServiceManagement

final class FluidCore: NSObject {
    static var shared: FluidCore?

    let store = ConfigStore()
    let engine = MotionEngine()
    let hider = CursorHider()
    let shapeDetector = SystemCursorDetector()
    let tap = MouseTap()
    var renderer: FluidRenderer?
    var overlay: OverlayController?
    var menu: StatusMenuController?
    var tuner: TunerWindowController?
    var paused = false
    var autoSuspended = false
    var frameTimer: Timer?
    var demoMode = false
    var demoRealInput = false
    var sampleCount = 0
    var maxSpeed: Float = 0
    var lastSnapshot = MotionSnapshot()
    var lastPolled = CGPoint(x: -1, y: -1)
    var lastMoveTime: Double = 0
    var lastRenderTime: Double = 0
    var lastEnvCheckTime: Double = 0
    var demoStart: Double = 0
    var tickCount = 0
    var renderCount = 0
    var lastActive = false

    private static let browserBundleIds: Set<String> = [
        "com.apple.Safari",
        "com.google.Chrome",
        "com.microsoft.edgemac",
        "org.mozilla.firefox",
        "company.thebrowser.Browser",
        "com.brave.Browser",
        "com.operasoftware.Opera",
        "com.vivaldi.Vivaldi",
        "org.chromium.Chromium"
    ]

    var config: AppConfig { store.config }
    var showArrow: Bool { config.hideSystemArrow && config.cursorStyle != .native && !paused && !autoSuspended }

    static var isLaunchAtLoginEnabled: Bool {
        return SMAppService.mainApp.status == .enabled
    }

    @discardableResult
    static func setLaunchAtLogin(_ enabled: Bool) -> Bool {
        do {
            if enabled {
                try SMAppService.mainApp.register()
            } else {
                try SMAppService.mainApp.unregister()
            }
            return true
        } catch {
            return false
        }
    }

    func start() {
        FluidCore.shared = self
        store.start { [weak self] cfg in
            guard let self = self else { return }
            self.overlay?.setExcludeFromCapture(cfg.excludeFromCapture)
            self.tap.setHotKeysEnabled(cfg.enableHotkeys)
            self.syncCursorHiding()
            self.menu?.refresh()
            self.tuner?.syncIfVisible(cfg)
            if self.paused { self.setPaused(false) }
        }
        guard let r = FluidRenderer() else {
            showFatal("Metal 初始化失败：无法创建设备或编译着色器。")
            return
        }
        renderer = r
        let ov = OverlayController(renderer: r)
        ov.setExcludeFromCapture(config.excludeFromCapture)
        overlay = ov

        let menu = StatusMenuController()
        menu.install(core: self)
        self.menu = menu

        let pt = currentCursorPoint()
        engine.reset(x: Float(pt.x), y: Float(pt.y), now: CACurrentMediaTime())
        lastPolled = pt
        demoStart = CACurrentMediaTime()

        if MouseTap.hasAccessibility() {
            tap.onButton = { [weak self] down in
                DispatchQueue.main.async { self?.engine.setButton(down: down, now: CACurrentMediaTime()) }
            }
            _ = tap.start()
        }
        tap.setHotKeysEnabled(config.enableHotkeys)

        installNotifications()
        ensureFrameTimer(1.0 / 120.0)
        writeStatus("driverStarted=true trusted=\(AXIsProcessTrusted()) bgCursor=\(hider.backgroundCursorEnabled)")
        if ProcessInfo.processInfo.arguments.contains("--debug") {
            let st = Timer.scheduledTimer(withTimeInterval: 2.0, repeats: true) { [weak self] _ in
                guard let self = self else { return }
                self.writeStatus("ticks=\(self.tickCount) renders=\(self.renderCount) idle=\(self.lastSnapshot.isIdle) active=\(self.lastActive) hidden=\(self.hider.hidden) morph=\(String(format: "%.2f", self.lastSnapshot.morph))")
            }
            RunLoop.main.add(st, forMode: .common)
        }
    }

    func installNotifications() {
        NotificationCenter.default.addObserver(self, selector: #selector(onTogglePauseNotification),
                                               name: .fluidTogglePause, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(onOpenSettingsNotification),
                                               name: .fluidOpenSettings, object: nil)
        NotificationCenter.default.addObserver(forName: NSApplication.didChangeScreenParametersNotification,
                                               object: nil, queue: .main) { [weak self] _ in
            guard let self = self else { return }
            self.overlay?.rebuildScreensIfNeeded(force: true)
            self.scheduleCursorReassert()
        }

        let wsCenter = NSWorkspace.shared.notificationCenter
        let reassertNames: [NSNotification.Name] = [
            NSWorkspace.didActivateApplicationNotification,
            NSWorkspace.activeSpaceDidChangeNotification,
            NSWorkspace.didWakeNotification
        ]
        for name in reassertNames {
            wsCenter.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                self?.scheduleCursorReassert()
            }
        }
    }

    private func syncCursorHiding() {
        if showArrow {
            hider.reassertHidden(now: CACurrentMediaTime())
        } else {
            hider.show()
        }
    }

    private func scheduleCursorReassert() {
        guard showArrow else { return }
        hider.reassertHidden(now: CACurrentMediaTime())
        // Follow-up checks catch apps that asynchronously call NSCursor.set()/unhide()
        // right after gaining focus or finishing a Space transition.
        for delay in [0.09, 0.28] {
            DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
                guard let self = self, self.showArrow else { return }
                self.hider.keepHidden(now: CACurrentMediaTime())
            }
        }
    }

    private func showFatal(_ msg: String) {
        let alert = NSAlert()
        alert.messageText = "FluidCursor 启动失败"
        alert.informativeText = msg
        alert.runModal()
        NSApp.terminate(nil)
    }

    func currentCursorPoint() -> CGPoint {
        if let e = CGEvent(source: nil) {
            return e.location
        }
        return NSEvent.mouseLocation
    }

    private func shouldAutoSuspend(now: Double) -> Bool {
        if now - lastEnvCheckTime < 0.35 { return autoSuspended }
        lastEnvCheckTime = now

        guard let front = NSWorkspace.shared.frontmostApplication else { return false }
        if front.processIdentifier == getpid() { return false }

        if !config.disabledProcesses.isEmpty {
            let name = (front.localizedName ?? "").lowercased()
            let execName = (front.executableURL?.lastPathComponent ?? "").lowercased()
            let bundle = (front.bundleIdentifier ?? "").lowercased()
            for entry in config.disabledProcesses {
                let target = entry.lowercased()
                if target == name || target == execName || target == bundle {
                    return true
                }
            }
        }

        if config.pauseInFullscreen {
            if let bid = front.bundleIdentifier, FluidCore.browserBundleIds.contains(bid) {
                return false
            }
            let pid = front.processIdentifier
            if let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] {
                for info in list {
                    guard let ownerPid = info[kCGWindowOwnerPID as String] as? pid_t, ownerPid == pid,
                          let layer = info[kCGWindowLayer as String] as? Int, layer == 0,
                          let boundsDict = info[kCGWindowBounds as String] as? [String: Any],
                          let bounds = CGRect(dictionaryRepresentation: boundsDict as CFDictionary) else { continue }
                    for screen in NSScreen.screens {
                        let sf = screen.frame
                        if bounds.width >= sf.width - 2 && bounds.height >= sf.height - 2 {
                            return true
                        }
                    }
                }
            }
        }
        return false
    }

    private func ensureFrameTimer(_ interval: Double) {
        if frameTimer != nil && abs(frameTimer!.timeInterval - interval) < 1e-9 { return }
        frameTimer?.invalidate()
        let t = Timer(timeInterval: interval, repeats: true) { [weak self] _ in
            self?.tick()
        }
        RunLoop.main.add(t, forMode: .common)
        frameTimer = t
    }

    private func tick() {
        guard !paused else { return }
        let now = CACurrentMediaTime()
        tickCount += 1

        let suspendNow = shouldAutoSuspend(now: now)
        if suspendNow != autoSuspended {
            autoSuspended = suspendNow
            if autoSuspended {
                overlay?.hideWindows()
                hider.show()
                return
            } else {
                let pt = currentCursorPoint()
                lastPolled = pt
                engine.reset(x: Float(pt.x), y: Float(pt.y), now: now)
            }
        }
        if autoSuspended { return }

        let p: CGPoint
        if demoMode && !demoRealInput {
            let t = now - demoStart
            let sz = NSScreen.screens[0].frame
            p = CGPoint(x: Double(sz.width) * 0.5 + 380.0 * sin(t * 2.6),
                        y: Double(sz.height) * 0.5 + 190.0 * sin(t * 4.1 + 1.0))
        } else {
            p = currentCursorPoint()
        }

        let dx = p.x - lastPolled.x
        let dy = p.y - lastPolled.y
        let moved = (dx * dx + dy * dy).squareRoot()
        if moved > 0.5 || demoMode {
            lastPolled = p
            lastMoveTime = now
            sampleCount += 1
            engine.pushSample(x: Float(p.x), y: Float(p.y), now: now)
        }

        let active = (now - lastMoveTime) < 0.4 || !lastSnapshot.isIdle || config.breathingEffect
        lastActive = active
        if !active && (now - lastRenderTime) < 0.2 {
            if showArrow { hider.pollHiddenWhileIdle(now: now) }
            return
        }
        renderFrame(now: now)
    }

    private func renderFrame(now: Double) {
        guard let overlay = overlay else { return }
        lastRenderTime = now
        renderCount += 1
        let detectedShape = showArrow ? shapeDetector.detect(now: now) : .arrow
        let snap = engine.step(now: now, cfg: config, showArrow: showArrow, targetShape: detectedShape)
        lastSnapshot = snap
        maxSpeed = Swift.max(maxSpeed, snap.speed)
        overlay.rebuildScreensIfNeeded()
        overlay.update(snapshot: snap, showArrow: showArrow)
        if !overlay.isPresented { overlay.showWindows() }
        overlay.render()
        if showArrow {
            hider.keepHidden(now: now)
        } else {
            hider.show()
        }
    }

    func stopFrames() {
        frameTimer?.invalidate()
        frameTimer = nil
    }

    func writeStatus(_ line: String) {
        let path = "/tmp/fluidcursor-status.log"
        if !FileManager.default.fileExists(atPath: path) {
            try? "".write(toFile: path, atomically: true, encoding: .utf8)
        }
        if let h = FileHandle(forWritingAtPath: path) {
            h.seekToEndOfFile()
            h.write((line + "\n").data(using: .utf8)!)
            h.closeFile()
        }
    }

    @objc private func onTogglePauseNotification() {
        DispatchQueue.main.async { [weak self] in self?.togglePause() }
    }

    @objc private func onOpenSettingsNotification() {
        DispatchQueue.main.async { [weak self] in self?.showTuner() }
    }

    func togglePause() { setPaused(!paused) }

    func setPaused(_ p: Bool) {
        paused = p
        if p {
            stopFrames()
            overlay?.hideWindows()
            hider.show()
        } else {
            let pt = currentCursorPoint()
            lastPolled = pt
            engine.reset(x: Float(pt.x), y: Float(pt.y), now: CACurrentMediaTime())
            lastMoveTime = CACurrentMediaTime()
            if showArrow { hider.reassertHidden(now: CACurrentMediaTime()) }
            ensureFrameTimer(1.0 / 120.0)
            renderFrame(now: CACurrentMediaTime())
        }
        menu?.refresh()
    }

    func saveConfig(_ c: AppConfig) {
        store.save(c)
        overlay?.setExcludeFromCapture(c.excludeFromCapture)
        tap.setHotKeysEnabled(c.enableHotkeys)
        syncCursorHiding()
        menu?.refresh()
    }

    func applyLive(_ c: AppConfig) {
        store.setLive(c)
        overlay?.setExcludeFromCapture(c.excludeFromCapture)
        tap.setHotKeysEnabled(c.enableHotkeys)
        syncCursorHiding()
        if paused { setPaused(false) }
    }

    func showTuner() {
        if tuner == nil { tuner = TunerWindowController() }
        tuner?.show(core: self)
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    var demoMode = false
    var demoRealInput = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        let core = FluidCore()
        core.demoMode = demoMode
        core.demoRealInput = demoRealInput
        core.start()
        if ProcessInfo.processInfo.arguments.contains("--show-tuner") {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { core.showTuner() }
        }
    }

    func applicationWillTerminate(_ notification: Notification) {
        FluidCore.shared?.hider.show()
        FluidCore.shared?.tap.stop()
        FluidCore.shared?.menu?.updater.finish()
    }
}
