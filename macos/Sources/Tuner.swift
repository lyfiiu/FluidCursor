import AppKit
import UniformTypeIdentifiers

private final class FlippedView: NSView {
    override var isFlipped: Bool { true }
}

/// 现代三页式 macOS 原生设置面板（与 Windows 版功能对齐：外观与预设 / 手感微调 / 系统与行为）
final class TunerWindowController: NSObject, NSWindowDelegate {
    private weak var core: FluidCore?
    private var window: NSWindow?
    private var draft = AppConfig()

    // Appearance controls
    private var presetButtons: [ThemePreset: NSButton] = [:]
    private var legacyPresetPopup: NSPopUpButton?
    private var cursorButtons: [CursorStyle: NSButton] = [:]
    private var trailButtons: [TrailStyle: NSButton] = [:]
    private var morphSegment: NSSegmentedControl?
    private var pointerColorWell: NSColorWell?
    private var accentColorWell: NSColorWell?
    private var glow2ColorWell: NSColorWell?
    private var glow2ClearBtn: NSButton?
    private var trailColorWell: NSColorWell?
    private var skinPathLabel: NSTextField?
    private var toggles: [String: NSButton] = [:]

    // Motion sliders
    private var valueLabels: [String: NSTextField] = [:]
    private var sliders: [String: NSSlider] = [:]

    // System controls
    private var launchAtLoginBtn: NSButton?
    private var axStatusLabel: NSTextField?

    struct SliderRow {
        let key: String
        let title: String
        let min: Double
        let max: Double
        let step: Double
        let unit: String
        let decimals: Int
        let affectsPreset: Bool
        let get: (AppConfig) -> Double
        let set: (inout AppConfig, Double) -> Void
    }

    private let motionRows: [SliderRow] = [
        SliderRow(key: "arrowSize", title: "指针大小", min: 12, max: 56, step: 1, unit: " pt", decimals: 0, affectsPreset: true,
                  get: { Double($0.arrowSize) }, set: { $0.arrowSize = Float($1.rounded()) }),
        SliderRow(key: "glowWidth", title: "光晕粗细", min: 30, max: 300, step: 10, unit: "%", decimals: 0, affectsPreset: true,
                  get: { Double($0.glowWidth * 100) }, set: { $0.glowWidth = clampf(Float(($1 / 10.0).rounded() * 0.1), 0.30, 3.00) }),
        SliderRow(key: "glowStrength", title: "柔光强度", min: 0, max: 100, step: 2, unit: "%", decimals: 0, affectsPreset: true,
                  get: { Double($0.glowStrength * 100) }, set: { $0.glowStrength = clampf(Float($1 / 100.0), 0, 1) }),
        SliderRow(key: "trailWidth", title: "拖尾粗细", min: 3, max: 32, step: 0.5, unit: " pt", decimals: 1, affectsPreset: true,
                  get: { Double($0.trailWidth) }, set: { $0.trailWidth = Float(($1 * 2).rounded() / 2) }),
        SliderRow(key: "trailDurationMs", title: "拖尾时长", min: 60, max: 600, step: 5, unit: " ms", decimals: 0, affectsPreset: true,
                  get: { Double($0.trailDurationMs) }, set: { $0.trailDurationMs = Float($1.rounded()) }),
        SliderRow(key: "trailOpacity", title: "拖尾透明度", min: 5, max: 100, step: 1, unit: "%", decimals: 0, affectsPreset: true,
                  get: { Double($0.trailOpacity * 100) }, set: { $0.trailOpacity = clampf(Float($1 / 100.0), 0.05, 1.0) }),
        SliderRow(key: "maxTrailNodes", title: "轨迹精度节点", min: 12, max: 128, step: 4, unit: "", decimals: 0, affectsPreset: true,
                  get: { Double($0.maxTrailNodes) }, set: { $0.maxTrailNodes = Int($1.rounded()) }),
        SliderRow(key: "morphStartSpeed", title: "变形起步速度", min: 40, max: 1200, step: 10, unit: " pt/s", decimals: 0, affectsPreset: true,
                  get: { Double($0.morphStartSpeed) }, set: {
                      $0.morphStartSpeed = Float($1.rounded())
                      if $0.morphFullSpeed < $0.morphStartSpeed + 120 {
                          $0.morphFullSpeed = $0.morphStartSpeed + 120
                      }
                  }),
        SliderRow(key: "morphInMs", title: "融化过渡时长", min: 15, max: 200, step: 5, unit: " ms", decimals: 0, affectsPreset: true,
                  get: { Double($0.morphInMs) }, set: { $0.morphInMs = Float($1.rounded()) }),
        SliderRow(key: "morphOutMs", title: "恢复过渡时长", min: 30, max: 300, step: 5, unit: " ms", decimals: 0, affectsPreset: true,
                  get: { Double($0.morphOutMs) }, set: { $0.morphOutMs = Float($1.rounded()) }),
        SliderRow(key: "autoHideDelaySec", title: "静止自动隐藏", min: 0, max: 30, step: 1, unit: " 秒", decimals: 0, affectsPreset: false,
                  get: { Double($0.autoHideDelaySec) }, set: { $0.autoHideDelaySec = Float($1.rounded()) }),
        SliderRow(key: "customSkinOffsetX", title: "皮肤水平偏移", min: -60, max: 60, step: 1, unit: " pt", decimals: 0, affectsPreset: false,
                  get: { Double($0.customSkinOffsetX) }, set: { $0.customSkinOffsetX = clampf(Float($1.rounded()), -60, 60) }),
        SliderRow(key: "customSkinOffsetY", title: "皮肤垂直偏移", min: -60, max: 60, step: 1, unit: " pt", decimals: 0, affectsPreset: false,
                  get: { Double($0.customSkinOffsetY) }, set: { $0.customSkinOffsetY = clampf(Float($1.rounded()), -60, 60) })
    ]

    func syncIfVisible(_ cfg: AppConfig) {
        guard window != nil else { return }
        draft = cfg
        syncControls(from: cfg)
    }

    func show(core: FluidCore) {
        self.core = core
        draft = core.config
        if let w = window {
            syncControls(from: draft)
            w.makeKeyAndOrderFront(nil)
            NSApp.activate(ignoringOtherApps: true)
            return
        }

        let winW: CGFloat = 620
        let winH: CGFloat = 610
        let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: winW, height: winH),
                         styleMask: [.titled, .closable],
                         backing: .buffered,
                         defer: false)
        let ver = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "2.8.0"
        w.title = "FluidCursor v\(ver) 设置"
        w.isReleasedWhenClosed = false
        w.delegate = self
        w.center()
        w.level = .floating
        w.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]

        let root = FlippedView(frame: NSRect(x: 0, y: 0, width: winW, height: winH))
        w.contentView = root

        let tabView = NSTabView(frame: NSRect(x: 14, y: 12, width: winW - 28, height: winH - 64))
        tabView.tabViewType = .topTabsBezelBorder

        let appearanceTab = NSTabViewItem(identifier: "appearance")
        appearanceTab.label = "外观与预设"
        appearanceTab.view = buildAppearanceTab(width: winW - 44, height: winH - 104)
        tabView.addTabViewItem(appearanceTab)

        let motionTab = NSTabViewItem(identifier: "motion")
        motionTab.label = "手感微调"
        motionTab.view = buildMotionTab(width: winW - 44, height: winH - 104)
        tabView.addTabViewItem(motionTab)

        let systemTab = NSTabViewItem(identifier: "system")
        systemTab.label = "系统与行为"
        systemTab.view = buildSystemTab(width: winW - 44, height: winH - 104)
        tabView.addTabViewItem(systemTab)

        root.addSubview(tabView)

        // Bottom persistent bar
        let barY = winH - 42
        let resetBtn = NSButton(title: "恢复默认", target: self, action: #selector(resetTapped))
        resetBtn.bezelStyle = .rounded
        resetBtn.frame = NSRect(x: 16, y: barY, width: 96, height: 28)
        root.addSubview(resetBtn)

        let cfgBtn = NSButton(title: "打开 config.json", target: self, action: #selector(openConfigTapped))
        cfgBtn.bezelStyle = .rounded
        cfgBtn.frame = NSRect(x: 120, y: barY, width: 132, height: 28)
        root.addSubview(cfgBtn)

        let updBtn = NSButton(title: "检查更新", target: self, action: #selector(checkUpdatesTapped))
        updBtn.bezelStyle = .rounded
        updBtn.frame = NSRect(x: 260, y: barY, width: 96, height: 28)
        root.addSubview(updBtn)

        let saveBtn = NSButton(title: "保存配置", target: self, action: #selector(saveTapped))
        saveBtn.bezelStyle = .rounded
        saveBtn.keyEquivalent = "\r"
        saveBtn.frame = NSRect(x: winW - 116, y: barY, width: 100, height: 28)
        root.addSubview(saveBtn)

        window = w
        syncControls(from: draft)
        w.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    private func makeSectionLabel(_ text: String, x: CGFloat, y: CGFloat, width: CGFloat) -> NSTextField {
        let lbl = NSTextField(labelWithString: text)
        lbl.font = NSFont.boldSystemFont(ofSize: 12.5)
        lbl.frame = NSRect(x: x, y: y, width: width, height: 18)
        return lbl
    }

    private func makeToggle(key: String, title: String, frame: NSRect) -> NSButton {
        let btn = NSButton(checkboxWithTitle: title, target: self, action: #selector(toggleChanged(_:)))
        btn.identifier = NSUserInterfaceItemIdentifier(key)
        btn.frame = frame
        toggles[key] = btn
        return btn
    }

    private func buildAppearanceTab(width: CGFloat, height: CGFloat) -> NSView {
        let v = FlippedView(frame: NSRect(x: 0, y: 0, width: width, height: height))
        var y: CGFloat = 10

        v.addSubview(makeSectionLabel("快捷视觉预设（修改下方参数自动切入自定义）", x: 14, y: y, width: 340))
        let legacyPop = NSPopUpButton(frame: NSRect(x: width - 196, y: y - 3, width: 182, height: 24))
        legacyPop.addItem(withTitle: "经典扩展主题…")
        for lp in ThemePreset.legacyCases {
            legacyPop.addItem(withTitle: lp.displayName)
        }
        legacyPop.target = self
        legacyPop.action = #selector(legacyPresetSelected(_:))
        v.addSubview(legacyPop)
        legacyPresetPopup = legacyPop
        y += 26

        let pCols = 3
        let pW: CGFloat = (width - 28 - 16) / 3.0
        for (idx, preset) in ThemePreset.primaryCases.enumerated() {
            let col = idx % pCols
            let row = idx / pCols
            let btn = NSButton(title: "\(preset.displayName) · \(preset.subtitle)", target: self, action: #selector(presetButtonTapped(_:)))
            btn.bezelStyle = .rounded
            btn.setButtonType(.pushOnPushOff)
            btn.identifier = NSUserInterfaceItemIdentifier(preset.rawValue)
            btn.font = NSFont.systemFont(ofSize: 11.5)
            btn.frame = NSRect(x: 14 + CGFloat(col) * (pW + 8), y: y + CGFloat(row) * 32, width: pW, height: 28)
            v.addSubview(btn)
            presetButtons[preset] = btn
        }
        y += 72

        v.addSubview(makeSectionLabel("指针样式（点击「自定义皮肤」可导入 PNG / TIFF / ICNS）", x: 14, y: y, width: width - 28))
        y += 24
        let cCols = 4
        let cW: CGFloat = (width - 28 - 24) / 4.0
        for (idx, style) in CursorStyle.allCases.enumerated() {
            let col = idx % cCols
            let row = idx / cCols
            let btn = NSButton(title: style.displayName, target: self, action: #selector(cursorStyleTapped(_:)))
            btn.bezelStyle = .rounded
            btn.setButtonType(.pushOnPushOff)
            btn.identifier = NSUserInterfaceItemIdentifier(style.rawValue)
            btn.font = NSFont.systemFont(ofSize: 11.5)
            btn.frame = NSRect(x: 14 + CGFloat(col) * (cW + 8), y: y + CGFloat(row) * 30, width: cW, height: 26)
            v.addSubview(btn)
            cursorButtons[style] = btn
        }
        y += 64

        let skinLbl = NSTextField(labelWithString: "")
        skinLbl.font = NSFont.systemFont(ofSize: 10.5)
        skinLbl.textColor = .secondaryLabelColor
        skinLbl.lineBreakMode = .byTruncatingMiddle
        skinLbl.frame = NSRect(x: 14, y: y, width: width - 28, height: 15)
        v.addSubview(skinLbl)
        skinPathLabel = skinLbl
        y += 22

        v.addSubview(makeSectionLabel("拖尾风格", x: 14, y: y, width: width - 28))
        y += 24
        let tW: CGFloat = (width - 28 - 32) / 5.0
        for (idx, style) in TrailStyle.allCases.enumerated() {
            let btn = NSButton(title: style.displayName, target: self, action: #selector(trailStyleTapped(_:)))
            btn.bezelStyle = .rounded
            btn.setButtonType(.pushOnPushOff)
            btn.identifier = NSUserInterfaceItemIdentifier(style.rawValue)
            btn.font = NSFont.systemFont(ofSize: 11)
            btn.frame = NSRect(x: 14 + CGFloat(idx) * (tW + 8), y: y, width: tW, height: 26)
            v.addSubview(btn)
            trailButtons[style] = btn
        }
        y += 38

        v.addSubview(makeSectionLabel("配色微调（主体 / 光晕 / 渐变光晕 / 拖尾）", x: 14, y: y, width: width - 28))
        y += 24
        func addColorWell(_ title: String, x: CGFloat, w: CGFloat, action: Selector) -> NSColorWell {
            let lbl = NSTextField(labelWithString: title)
            lbl.font = NSFont.systemFont(ofSize: 11.5)
            lbl.frame = NSRect(x: x, y: y + 4, width: 54, height: 18)
            v.addSubview(lbl)
            let well = NSColorWell(frame: NSRect(x: x + 54, y: y, width: w - 58, height: 24))
            well.target = self
            well.action = action
            v.addSubview(well)
            return well
        }
        let colW: CGFloat = (width - 28 - 24) / 4.0
        pointerColorWell = addColorWell("主体", x: 14, w: colW, action: #selector(pointerColorChanged(_:)))
        accentColorWell = addColorWell("光晕", x: 14 + (colW + 8), w: colW, action: #selector(accentColorChanged(_:)))
        glow2ColorWell = addColorWell("渐变", x: 14 + (colW + 8) * 2, w: colW - 22, action: #selector(glow2ColorChanged(_:)))
        let clrBtn = NSButton(title: "×", target: self, action: #selector(clearGlow2Tapped))
        clrBtn.bezelStyle = .rounded
        clrBtn.toolTip = "清除第二光晕颜色"
        clrBtn.frame = NSRect(x: 14 + (colW + 8) * 2 + colW - 20, y: y, width: 22, height: 24)
        v.addSubview(clrBtn)
        glow2ClearBtn = clrBtn
        trailColorWell = addColorWell("拖尾", x: 14 + (colW + 8) * 3, w: colW, action: #selector(trailColorChanged(_:)))
        y += 36

        v.addSubview(makeSectionLabel("变形动画与视觉特效", x: 14, y: y, width: width - 28))
        y += 24
        let seg = NSSegmentedControl(labels: ["顺势收展（保持朝向）", "弧线旋正（经典旋转）"],
                                     trackingMode: .selectOne, target: self, action: #selector(morphAnimChanged(_:)))
        seg.frame = NSRect(x: 14, y: y, width: width - 28, height: 26)
        v.addSubview(seg)
        morphSegment = seg
        y += 36

        let tgW = (width - 28) / 3.0
        v.addSubview(makeToggle(key: "speedColors", title: "速度分级配色", frame: NSRect(x: 14, y: y, width: tgW, height: 22)))
        v.addSubview(makeToggle(key: "slashEffect", title: "高速空间斩击", frame: NSRect(x: 14 + tgW, y: y, width: tgW, height: 22)))
        v.addSubview(makeToggle(key: "sparkParticles", title: "高速火花粒子", frame: NSRect(x: 14 + tgW * 2, y: y, width: tgW, height: 22)))
        y += 28
        let halfW = (width - 28) / 2.0
        v.addSubview(makeToggle(key: "realInvertCursor", title: "高对比反色描边（深浅通吃）", frame: NSRect(x: 14, y: y, width: halfW, height: 22)))
        v.addSubview(makeToggle(key: "breathingEffect", title: "静止呼吸光效", frame: NSRect(x: 14 + halfW, y: y, width: halfW, height: 22)))

        return v
    }

    private func buildMotionTab(width: CGFloat, height: CGFloat) -> NSView {
        let v = FlippedView(frame: NSRect(x: 0, y: 0, width: width, height: height))
        var y: CGFloat = 10

        for row in motionRows {
            let label = NSTextField(labelWithString: row.title)
            label.font = NSFont.systemFont(ofSize: 12)
            label.frame = NSRect(x: 14, y: y + 2, width: 112, height: 18)
            v.addSubview(label)

            let value = row.get(draft)
            let slider = NSSlider(value: value, minValue: row.min, maxValue: row.max, target: self, action: #selector(sliderChanged(_:)))
            slider.frame = NSRect(x: 132, y: y, width: width - 232, height: 22)
            slider.identifier = NSUserInterfaceItemIdentifier(row.key)
            slider.isContinuous = true
            v.addSubview(slider)
            sliders[row.key] = slider

            let vLabel = NSTextField(labelWithString: formatRow(row, value))
            vLabel.font = NSFont.monospacedDigitSystemFont(ofSize: 11.5, weight: .regular)
            vLabel.alignment = .right
            vLabel.frame = NSRect(x: width - 92, y: y + 2, width: 78, height: 18)
            v.addSubview(vLabel)
            valueLabels[row.key] = vLabel
            y += 28
        }

        y += 8
        let halfW = (width - 28) / 2.0
        v.addSubview(makeToggle(key: "enableTrail", title: "启用流光拖尾", frame: NSRect(x: 14, y: y, width: halfW, height: 22)))
        v.addSubview(makeToggle(key: "enableMorph", title: "移动变形融合（关闭则保持完整光标）", frame: NSRect(x: 14 + halfW, y: y, width: halfW, height: 22)))
        y += 28
        let thirdW = (width - 28) / 3.0
        v.addSubview(makeToggle(key: "physicsMotionBlur", title: "物理运动模糊拖尾", frame: NSRect(x: 14, y: y, width: thirdW, height: 22)))
        v.addSubview(makeToggle(key: "clickPulse", title: "点击微光波纹", frame: NSRect(x: 14 + thirdW, y: y, width: thirdW, height: 22)))
        v.addSubview(makeToggle(key: "shakeToLocate", title: "晃动放大定位", frame: NSRect(x: 14 + thirdW * 2, y: y, width: thirdW, height: 22)))

        return v
    }

    private func buildSystemTab(width: CGFloat, height: CGFloat) -> NSView {
        let v = FlippedView(frame: NSRect(x: 0, y: 0, width: width, height: height))
        var y: CGFloat = 14

        v.addSubview(makeSectionLabel("指针渲染与系统集成", x: 14, y: y, width: width - 28))
        y += 28

        v.addSubview(makeToggle(key: "hideSystemArrow", title: "隐藏原生系统光标并自绘全部形态（箭头 / 小手 / I-Beam / 缩放 / 抓手）", frame: NSRect(x: 14, y: y, width: width - 28, height: 22)))
        y += 30
        v.addSubview(makeToggle(key: "pauseInFullscreen", title: "全屏游戏/应用自动暂停（Safari / Chrome / Edge / Firefox 网页全屏除外）", frame: NSRect(x: 14, y: y, width: width - 28, height: 22)))
        y += 30
        v.addSubview(makeToggle(key: "excludeFromCapture", title: "截图与录屏时自动隐藏动态指针层（NSWindow sharingType = none）", frame: NSRect(x: 14, y: y, width: width - 28, height: 22)))
        y += 30
        v.addSubview(makeToggle(key: "enableHotkeys", title: "启用全局快捷键（⌃⌥M 暂停/恢复 · ⌃⌥S 打开设置面板）", frame: NSRect(x: 14, y: y, width: width - 28, height: 22)))
        y += 30

        let loginBtn = NSButton(checkboxWithTitle: "开机自动启动 FluidCursor（macOS 登录项）", target: self, action: #selector(launchAtLoginChanged(_:)))
        loginBtn.frame = NSRect(x: 14, y: y, width: width - 28, height: 22)
        v.addSubview(loginBtn)
        launchAtLoginBtn = loginBtn
        y += 42

        v.addSubview(makeSectionLabel("权限与维护", x: 14, y: y, width: width - 28))
        y += 26

        let axLbl = NSTextField(labelWithString: "")
        axLbl.font = NSFont.systemFont(ofSize: 12)
        axLbl.textColor = .secondaryLabelColor
        axLbl.frame = NSRect(x: 14, y: y, width: width - 28, height: 20)
        v.addSubview(axLbl)
        axStatusLabel = axLbl
        y += 28

        let axBtn = NSButton(title: "打开「隐私与安全性 → 辅助功能」", target: self, action: #selector(openAccessibilityTapped))
        axBtn.bezelStyle = .rounded
        axBtn.frame = NSRect(x: 14, y: y, width: 240, height: 28)
        v.addSubview(axBtn)

        let restoreBtn = NSButton(title: "立即恢复系统光标（应急）", target: self, action: #selector(restoreCursorTapped))
        restoreBtn.bezelStyle = .rounded
        restoreBtn.frame = NSRect(x: 266, y: y, width: 200, height: 28)
        v.addSubview(restoreBtn)
        y += 44

        let hint = NSTextField(wrappingLabelWithString: "提示：如需按前台应用名自动暂停（如全屏游戏），可在 config.json 中编辑 disabledProcesses 数组。更新检查仅在你主动点击「检查更新」时才会联网。")
        hint.font = NSFont.systemFont(ofSize: 11.5)
        hint.textColor = .secondaryLabelColor
        hint.frame = NSRect(x: 14, y: y, width: width - 28, height: 48)
        v.addSubview(hint)

        return v
    }

    private func formatRow(_ row: SliderRow, _ value: Double) -> String {
        if row.key == "autoHideDelaySec" && value < 0.5 {
            return "关闭"
        }
        if row.key == "customSkinOffsetX" || row.key == "customSkinOffsetY" {
            let iv = Int(value.rounded())
            return (iv >= 0 ? "+\(iv)" : "\(iv)") + row.unit
        }
        return String(format: "%." + String(row.decimals) + "f", value) + row.unit
    }

    private func colorFromHex(_ hex: String, fallback: NSColor) -> NSColor {
        guard let rgb = parseHexRGB(hex) else { return fallback }
        return NSColor(srgbRed: CGFloat(rgb.x), green: CGFloat(rgb.y), blue: CGFloat(rgb.z), alpha: 1.0)
    }

    private func hexFromColor(_ color: NSColor) -> String {
        guard let c = color.usingColorSpace(.sRGB) else { return "#FFFFFF" }
        return formatHexRGB(SIMD3<Float>(Float(c.redComponent), Float(c.greenComponent), Float(c.blueComponent)))
    }

    private func syncControls(from cfg: AppConfig) {
        for (p, btn) in presetButtons {
            btn.state = (cfg.preset == p) ? .on : .off
        }
        if let legacyIdx = ThemePreset.legacyCases.firstIndex(of: cfg.preset) {
            legacyPresetPopup?.selectItem(at: legacyIdx + 1)
        } else {
            legacyPresetPopup?.selectItem(at: 0)
        }
        for (cs, btn) in cursorButtons {
            btn.state = (cfg.cursorStyle == cs) ? .on : .off
        }
        for (ts, btn) in trailButtons {
            btn.state = (cfg.trailStyle == ts) ? .on : .off
        }
        morphSegment?.selectedSegment = (cfg.morphAnimation == .spin) ? 1 : 0
        skinPathLabel?.stringValue = cfg.customSkinPath.isEmpty
            ? "未选择自定义皮肤文件"
            : "当前皮肤：\(cfg.customSkinPath)"

        pointerColorWell?.color = colorFromHex(cfg.customColor, fallback: .white)
        accentColorWell?.color = colorFromHex(cfg.customAccent, fallback: .systemBlue)
        let hasG2 = !cfg.customGlowColor2.isEmpty
        glow2ColorWell?.color = hasG2 ? colorFromHex(cfg.customGlowColor2, fallback: .systemPink) : .clear
        glow2ClearBtn?.isEnabled = hasG2
        trailColorWell?.color = colorFromHex(cfg.customTrailColor, fallback: .systemTeal)

        let boolMap: [String: Bool] = [
            "speedColors": cfg.speedColors,
            "slashEffect": cfg.slashEffect,
            "sparkParticles": cfg.sparkParticles,
            "realInvertCursor": cfg.realInvertCursor,
            "breathingEffect": cfg.breathingEffect,
            "enableTrail": cfg.enableTrail,
            "enableMorph": cfg.enableMorph,
            "physicsMotionBlur": cfg.physicsMotionBlur,
            "clickPulse": cfg.clickPulse,
            "shakeToLocate": cfg.shakeToLocate,
            "hideSystemArrow": cfg.hideSystemArrow,
            "pauseInFullscreen": cfg.pauseInFullscreen,
            "excludeFromCapture": cfg.excludeFromCapture,
            "enableHotkeys": cfg.enableHotkeys
        ]
        for (k, val) in boolMap {
            toggles[k]?.state = val ? .on : .off
        }

        for row in motionRows {
            let val = row.get(cfg)
            sliders[row.key]?.doubleValue = val
            valueLabels[row.key]?.stringValue = formatRow(row, val)
        }

        launchAtLoginBtn?.state = FluidCore.isLaunchAtLoginEnabled ? .on : .off
        let trusted = MouseTap.hasAccessibility()
        axStatusLabel?.stringValue = trusted
            ? "辅助功能状态：已授权（点击微光波纹已就绪）"
            : "辅助功能状态：未授权（拖尾与变形可免权限运行；授权后可启用左键点击波纹）"
    }

    private func commit(_ cfg: AppConfig, syncPreset: Bool, save: Bool) {
        guard let core = core else { return }
        var next = cfg
        if syncPreset { next.syncPresetFromValues() }
        next.clampAll()
        draft = next
        if save {
            core.saveConfig(next)
        } else {
            core.applyLive(next)
        }
        syncControls(from: next)
    }

    @objc private func presetButtonTapped(_ sender: NSButton) {
        guard let raw = sender.identifier?.rawValue,
              let preset = ThemePreset(rawValue: raw),
              let core = core else { return }
        var next = core.config
        next.applyPreset(preset)
        commit(next, syncPreset: false, save: true)
    }

    @objc private func legacyPresetSelected(_ sender: NSPopUpButton) {
        let idx = sender.indexOfSelectedItem
        guard idx >= 1 && idx <= ThemePreset.legacyCases.count, let core = core else { return }
        var next = core.config
        next.applyPreset(ThemePreset.legacyCases[idx - 1])
        commit(next, syncPreset: false, save: true)
    }

    @objc private func cursorStyleTapped(_ sender: NSButton) {
        guard let raw = sender.identifier?.rawValue,
              let style = CursorStyle(rawValue: raw),
              let core = core else { return }
        var next = core.config
        if style == .customskin && (next.cursorStyle == .customskin || next.customSkinPath.isEmpty) {
            if let picked = pickSkinFile() {
                next.customSkinPath = picked
            } else if next.customSkinPath.isEmpty {
                syncControls(from: next)
                return
            }
        }
        next.cursorStyle = style
        commit(next, syncPreset: true, save: true)
    }

    private func pickSkinFile() -> String? {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        panel.allowedContentTypes = [.png, .tiff, .icns, .jpeg]
        panel.title = "选择自定义光标图片 (.png / .tiff / .icns)"
        if panel.runModal() == .OK, let url = panel.url {
            return url.path
        }
        return nil
    }

    @objc private func trailStyleTapped(_ sender: NSButton) {
        guard let raw = sender.identifier?.rawValue,
              let style = TrailStyle(rawValue: raw),
              let core = core else { return }
        var next = core.config
        next.trailStyle = style
        commit(next, syncPreset: true, save: true)
    }

    @objc private func morphAnimChanged(_ sender: NSSegmentedControl) {
        guard let core = core else { return }
        var next = core.config
        next.morphAnimation = (sender.selectedSegment == 1) ? .spin : .grow
        commit(next, syncPreset: true, save: true)
    }

    @objc private func pointerColorChanged(_ sender: NSColorWell) {
        guard let core = core else { return }
        var next = core.config
        next.customColor = hexFromColor(sender.color)
        next.preset = .custom
        commit(next, syncPreset: true, save: true)
    }

    @objc private func accentColorChanged(_ sender: NSColorWell) {
        guard let core = core else { return }
        var next = core.config
        next.customAccent = hexFromColor(sender.color)
        next.preset = .custom
        commit(next, syncPreset: true, save: true)
    }

    @objc private func glow2ColorChanged(_ sender: NSColorWell) {
        guard let core = core else { return }
        var next = core.config
        next.customGlowColor2 = hexFromColor(sender.color)
        next.preset = .custom
        commit(next, syncPreset: true, save: true)
    }

    @objc private func clearGlow2Tapped() {
        guard let core = core else { return }
        var next = core.config
        next.customGlowColor2 = ""
        commit(next, syncPreset: true, save: true)
    }

    @objc private func trailColorChanged(_ sender: NSColorWell) {
        guard let core = core else { return }
        var next = core.config
        next.customTrailColor = hexFromColor(sender.color)
        next.preset = .custom
        commit(next, syncPreset: true, save: true)
    }

    @objc private func toggleChanged(_ sender: NSButton) {
        guard let key = sender.identifier?.rawValue, let core = core else { return }
        let on = (sender.state == .on)
        var next = core.config
        var affectsPreset = false
        switch key {
        case "speedColors": next.speedColors = on; affectsPreset = true
        case "slashEffect": next.slashEffect = on; affectsPreset = true
        case "sparkParticles": next.sparkParticles = on; affectsPreset = true
        case "realInvertCursor": next.realInvertCursor = on; affectsPreset = true
        case "breathingEffect": next.breathingEffect = on; affectsPreset = true
        case "enableTrail": next.enableTrail = on; affectsPreset = true
        case "enableMorph": next.enableMorph = on; affectsPreset = true
        case "physicsMotionBlur": next.physicsMotionBlur = on; affectsPreset = true
        case "clickPulse": next.clickPulse = on; affectsPreset = true
        case "shakeToLocate": next.shakeToLocate = on
        case "hideSystemArrow": next.hideSystemArrow = on
        case "pauseInFullscreen": next.pauseInFullscreen = on
        case "excludeFromCapture": next.excludeFromCapture = on
        case "enableHotkeys": next.enableHotkeys = on
        default: break
        }
        commit(next, syncPreset: affectsPreset, save: true)
    }

    @objc private func sliderChanged(_ sender: NSSlider) {
        guard let key = sender.identifier?.rawValue,
              let row = motionRows.first(where: { $0.key == key }),
              let core = core else { return }
        var next = core.config
        row.set(&next, sender.doubleValue)
        if row.affectsPreset { next.syncPresetFromValues() }
        next.clampAll()
        draft = next
        valueLabels[key]?.stringValue = formatRow(row, row.get(next))
        let evType = NSApp.currentEvent?.type
        if evType == .leftMouseDragged {
            core.applyLive(next)
        } else {
            core.saveConfig(next)
        }
    }

    @objc private func launchAtLoginChanged(_ sender: NSButton) {
        let ok = FluidCore.setLaunchAtLogin(sender.state == .on)
        if !ok {
            sender.state = FluidCore.isLaunchAtLoginEnabled ? .on : .off
        }
    }

    @objc private func openAccessibilityTapped() {
        let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility")!
        NSWorkspace.shared.open(url)
    }

    @objc private func restoreCursorTapped() {
        core?.menu?.restoreCursor()
    }

    @objc private func openConfigTapped() {
        NSWorkspace.shared.open(ConfigStore.fileURL)
    }

    @objc private func checkUpdatesTapped() {
        core?.menu?.updater.select()
    }

    @objc private func saveTapped() {
        guard let core = core else { return }
        draft = core.config
        core.saveConfig(draft)
    }

    @objc private func resetTapped() {
        guard let core = core else { return }
        var fresh = AppConfig()
        fresh.hideSystemArrow = core.config.hideSystemArrow
        fresh.clampAll()
        commit(fresh, syncPreset: false, save: true)
    }

    func windowWillClose(_ notification: Notification) {
        if let core = core {
            core.saveConfig(core.config)
        }
        window = nil
    }
}
