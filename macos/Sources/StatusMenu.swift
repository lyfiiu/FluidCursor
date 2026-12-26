import AppKit

final class StatusMenuController: NSObject {
    private var statusItem: NSStatusItem?
    weak var core: FluidCore?
    let updater = MacUpdater()
    private weak var updateItem: NSMenuItem?

    private func showState(_ state: MacUpdater.State) {
        updateItem?.title = state.title
        updateItem?.action = state.enabled ? #selector(updateSelected) : nil
        updateItem?.isEnabled = state.enabled
    }

    @objc private func updateSelected() { updater.select() }

    func install(core: FluidCore) {
        self.core = core
        let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        if let button = item.button {
            if let img = NSImage(systemSymbolName: "cursorarrow.motionlines", accessibilityDescription: "FluidCursor") {
                button.image = img
            } else {
                button.title = "△"
            }
        }
        let menu = NSMenu()
        menu.delegate = self
        item.menu = menu
        item.isVisible = true
        statusItem = item
        updater.onChange = { [weak self] state in self?.showState(state) }
        if ProcessInfo.processInfo.arguments.contains("--debug") {
            DispatchQueue.main.asyncAfter(deadline: .now() + 2) {
                let ok = item.button != nil
                let frame = item.button?.window?.frame ?? .zero
                print("statusItem button=\(ok) visible=\(item.isVisible) frame=\(frame)\n", to: &statusLogStream)
            }
        }
    }

    func refresh() {
        guard let core = core, let item = statusItem, let menu = item.menu else { return }
        menu.removeAllItems()

        let status = core.paused ? "⏸ 已暂停" : (core.autoSuspended ? "⏸ 全屏/黑名单自动暂停中" : "✓ 运行中")
        let s = NSMenuItem(title: status, action: nil, keyEquivalent: "")
        s.isEnabled = false
        menu.addItem(s)
        menu.addItem(.separator())

        let settingsItem = NSMenuItem(title: "打开设置面板…", action: #selector(openTuner), keyEquivalent: "s")
        settingsItem.keyEquivalentModifierMask = [.control, .option]
        settingsItem.target = self
        menu.addItem(settingsItem)

        let pause = NSMenuItem(title: core.paused ? "恢复动态特效" : "暂停动态特效",
                               action: #selector(togglePause), keyEquivalent: "m")
        pause.keyEquivalentModifierMask = [.control, .option]
        pause.target = self
        menu.addItem(pause)

        menu.addItem(.separator())

        // Visual presets submenu (Windows 6 + Legacy macOS themes)
        let themeItem = NSMenuItem(title: "快捷预设", action: nil, keyEquivalent: "")
        let themeMenu = NSMenu()
        for p in ThemePreset.primaryCases {
            let mi = NSMenuItem(title: "\(p.displayName)（\(p.subtitle)）", action: #selector(setPreset(_:)), keyEquivalent: "")
            mi.target = self
            mi.representedObject = p.rawValue
            mi.state = core.config.preset == p ? .on : .off
            themeMenu.addItem(mi)
        }
        themeMenu.addItem(.separator())
        for p in ThemePreset.legacyCases {
            let mi = NSMenuItem(title: p.displayName, action: #selector(setPreset(_:)), keyEquivalent: "")
            mi.target = self
            mi.representedObject = p.rawValue
            mi.state = core.config.preset == p ? .on : .off
            themeMenu.addItem(mi)
        }
        themeItem.submenu = themeMenu
        menu.addItem(themeItem)

        // Cursor style submenu
        let curItem = NSMenuItem(title: "指针样式", action: nil, keyEquivalent: "")
        let curMenu = NSMenu()
        for cs in CursorStyle.allCases {
            let mi = NSMenuItem(title: cs.displayName, action: #selector(setCursorStyle(_:)), keyEquivalent: "")
            mi.target = self
            mi.representedObject = cs.rawValue
            mi.state = core.config.cursorStyle == cs ? .on : .off
            curMenu.addItem(mi)
        }
        curItem.submenu = curMenu
        menu.addItem(curItem)

        // Trail style submenu
        let trItem = NSMenuItem(title: "拖尾风格", action: nil, keyEquivalent: "")
        let trMenu = NSMenu()
        for ts in TrailStyle.allCases {
            let mi = NSMenuItem(title: ts.displayName, action: #selector(setTrailStyle(_:)), keyEquivalent: "")
            mi.target = self
            mi.representedObject = ts.rawValue
            mi.state = core.config.trailStyle == ts ? .on : .off
            trMenu.addItem(mi)
        }
        trItem.submenu = trMenu
        menu.addItem(trItem)

        // Morph animation submenu
        let morphItem = NSMenuItem(title: "变形动画", action: nil, keyEquivalent: "")
        let morphMenu = NSMenu()
        for ma in MorphAnimStyle.allCases {
            let mi = NSMenuItem(title: ma.displayName, action: #selector(setMorphAnim(_:)), keyEquivalent: "")
            mi.target = self
            mi.representedObject = ma.rawValue
            mi.state = core.config.morphAnimation == ma ? .on : .off
            morphMenu.addItem(mi)
        }
        morphItem.submenu = morphMenu
        menu.addItem(morphItem)

        menu.addItem(.separator())

        let hide = NSMenuItem(title: "隐藏系统箭头（自绘全部形态）",
                              action: #selector(toggleHideArrow), keyEquivalent: "")
        hide.target = self
        hide.state = core.config.hideSystemArrow ? .on : .off
        menu.addItem(hide)

        let trailEn = NSMenuItem(title: "启用流光拖尾", action: #selector(toggleEnableTrail), keyEquivalent: "")
        trailEn.target = self
        trailEn.state = core.config.enableTrail ? .on : .off
        menu.addItem(trailEn)

        let morphEn = NSMenuItem(title: "移动变形融合", action: #selector(toggleEnableMorph), keyEquivalent: "")
        morphEn.target = self
        morphEn.state = core.config.enableMorph ? .on : .off
        menu.addItem(morphEn)

        let exclCap = NSMenuItem(title: "截图/录屏隐藏指针", action: #selector(toggleExcludeCapture), keyEquivalent: "")
        exclCap.target = self
        exclCap.state = core.config.excludeFromCapture ? .on : .off
        menu.addItem(exclCap)

        menu.addItem(.separator())

        let cfgItem = NSMenuItem(title: "打开配置文件 (config.json)",
                                 action: #selector(openConfig), keyEquivalent: "")
        cfgItem.target = self
        menu.addItem(cfgItem)

        let update = NSMenuItem(title: "", action: nil, keyEquivalent: "")
        update.target = self
        menu.addItem(update)
        updateItem = update
        showState(updater.state)

        let cursorItem = NSMenuItem(title: "恢复系统光标（应急）",
                                    action: #selector(restoreCursor), keyEquivalent: "")
        cursorItem.target = self
        menu.addItem(cursorItem)

        menu.addItem(.separator())
        let quit = NSMenuItem(title: "退出 FluidCursor", action: #selector(quit), keyEquivalent: "q")
        quit.target = self
        menu.addItem(quit)
    }

    @objc func togglePause() { core?.togglePause() }

    @objc func setPreset(_ sender: NSMenuItem) {
        guard let raw = sender.representedObject as? String,
              let p = ThemePreset(rawValue: raw), let core = core else { return }
        var c = core.config
        c.applyPreset(p)
        core.saveConfig(c)
    }

    @objc func setCursorStyle(_ sender: NSMenuItem) {
        guard let raw = sender.representedObject as? String,
              let s = CursorStyle(rawValue: raw), let core = core else { return }
        var c = core.config
        c.cursorStyle = s
        c.syncPresetFromValues()
        core.saveConfig(c)
        if s == .customskin && c.customSkinPath.isEmpty {
            core.showTuner()
        }
    }

    @objc func setTrailStyle(_ sender: NSMenuItem) {
        guard let raw = sender.representedObject as? String,
              let s = TrailStyle(rawValue: raw), let core = core else { return }
        var c = core.config
        c.trailStyle = s
        c.syncPresetFromValues()
        core.saveConfig(c)
    }

    @objc func setMorphAnim(_ sender: NSMenuItem) {
        guard let raw = sender.representedObject as? String,
              let m = MorphAnimStyle(rawValue: raw), let core = core else { return }
        var c = core.config
        c.morphAnimation = m
        c.syncPresetFromValues()
        core.saveConfig(c)
    }

    @objc func toggleHideArrow() {
        guard let core = core else { return }
        var c = core.config
        c.hideSystemArrow.toggle()
        core.saveConfig(c)
    }

    @objc func toggleEnableTrail() {
        guard let core = core else { return }
        var c = core.config
        c.enableTrail.toggle()
        c.syncPresetFromValues()
        core.saveConfig(c)
    }

    @objc func toggleEnableMorph() {
        guard let core = core else { return }
        var c = core.config
        c.enableMorph.toggle()
        c.syncPresetFromValues()
        core.saveConfig(c)
    }

    @objc func toggleExcludeCapture() {
        guard let core = core else { return }
        var c = core.config
        c.excludeFromCapture.toggle()
        core.saveConfig(c)
    }

    @objc func openTuner() {
        core?.showTuner()
    }

    @objc func openConfig() {
        NSWorkspace.shared.open(ConfigStore.fileURL)
    }

    @objc func restoreCursor() {
        guard let core = core else { return }
        if core.config.hideSystemArrow {
            var c = core.config
            c.hideSystemArrow = false
            core.saveConfig(c)
        }
        core.setPaused(true)
        core.hider.show()
    }

    @objc func openAccessibility() {
        let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility")!
        NSWorkspace.shared.open(url)
    }

    @objc func quit() {
        NSApp.terminate(nil)
    }
}

extension StatusMenuController: NSMenuDelegate {
    func menuWillOpen(_ menu: NSMenu) { refresh() }
}
