import Foundation
import CoreGraphics
import AppKit
import Carbon.HIToolbox

extension Notification.Name {
    static let fluidTogglePause = Notification.Name("FluidCursor.togglePause")
    static let fluidOpenSettings = Notification.Name("FluidCursor.openSettings")
}

func fluidHotKeyHandler(_ next: EventHandlerCallRef?, _ event: EventRef?, _ userData: UnsafeMutableRawPointer?) -> OSStatus {
    guard let event = event else { return noErr }
    var hkID = EventHotKeyID()
    let status = GetEventParameter(
        event,
        EventParamName(kEventParamDirectObject),
        EventParamType(typeEventHotKeyID),
        nil,
        MemoryLayout<EventHotKeyID>.size,
        nil,
        &hkID)
    if status == noErr {
        let notif: Notification.Name = (hkID.id == 2) ? .fluidOpenSettings : .fluidTogglePause
        DispatchQueue.main.async {
            NotificationCenter.default.post(name: notif, object: nil)
        }
    }
    return noErr
}

func fluidMouseTapCallback(proxy: CGEventTapProxy,
                           type: CGEventType,
                           event: CGEvent,
                           refcon: UnsafeMutableRawPointer?) -> Unmanaged<CGEvent>? {
    if let refcon = refcon {
        let tap = Unmanaged<MouseTap>.fromOpaque(refcon).takeUnretainedValue()
        tap.handle(type: type, event: event)
    }
    return Unmanaged.passUnretained(event)
}

final class MouseTap {
    private var port: CFMachPort?
    private var source: CFRunLoopSource?
    private var thread: Thread?
    private var running = false
    private var toggleHotKeyRef: EventHotKeyRef?
    private var settingsHotKeyRef: EventHotKeyRef?
    private var hotKeyHandler: EventHandlerRef?
    private var hotKeysInstalled = false

    var onSample: ((Float, Float, Double) -> Void)?
    var onButton: ((Bool) -> Void)?

    var isRunning: Bool { running }

    static func hasAccessibility() -> Bool {
        return AXIsProcessTrusted()
    }

    @discardableResult
    static func requestAccessibility() -> Bool {
        let opts = [kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String: true] as CFDictionary
        return AXIsProcessTrustedWithOptions(opts)
    }

    @discardableResult
    func start() -> Bool {
        if running { return true }
        let types: [CGEventType] = [.mouseMoved, .leftMouseDragged, .rightMouseDragged, .otherMouseDragged,
                                    .leftMouseDown, .rightMouseDown, .otherMouseDown,
                                    .leftMouseUp, .rightMouseUp, .otherMouseUp]
        var mask: CGEventMask = 0
        for t in types { mask |= (1 << CGEventMask(t.rawValue)) }

        guard let p = CGEvent.tapCreate(tap: .cgSessionEventTap,
                                        place: .headInsertEventTap,
                                        options: .listenOnly,
                                        eventsOfInterest: mask,
                                        callback: fluidMouseTapCallback,
                                        userInfo: Unmanaged.passUnretained(self).toOpaque()) else {
            return false
        }
        port = p
        guard let src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, p, 0) else {
            return false
        }
        source = src
        running = true

        let th = Thread { [weak self] in
            guard let self = self, let src = self.source else { return }
            CFRunLoopAddSource(CFRunLoopGetCurrent(), src, .commonModes)
            CGEvent.tapEnable(tap: p, enable: true)
            self.loopThread = CFRunLoopGetCurrent()
            CFRunLoopRun()
        }
        th.name = "fluidcursor-input"
        th.qualityOfService = .userInteractive
        thread = th
        th.start()
        return true
    }

    private var loopThread: CFRunLoop?

    func stop() {
        unregisterHotKeys()
        if let p = port {
            CGEvent.tapEnable(tap: p, enable: false)
        }
        if let loop = loopThread {
            CFRunLoopStop(loop)
        }
        if let s = source {
            CFRunLoopRemoveSource(CFRunLoopGetCurrent(), s, .commonModes)
        }
        port = nil
        source = nil
        loopThread = nil
        running = false
    }

    func handle(type: CGEventType, event: CGEvent) {
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            if let p = port { CGEvent.tapEnable(tap: p, enable: true) }
            return
        }
        switch type {
        case .mouseMoved, .leftMouseDragged, .rightMouseDragged, .otherMouseDragged:
            let loc = event.location
            onSample?(Float(loc.x), Float(loc.y), CACurrentMediaTime())
        case .leftMouseDown, .rightMouseDown, .otherMouseDown:
            onButton?(true)
        case .leftMouseUp, .rightMouseUp, .otherMouseUp:
            onButton?(false)
        default:
            break
        }
    }

    func installHotKey() {
        setHotKeysEnabled(true)
    }

    func setHotKeysEnabled(_ enabled: Bool) {
        if enabled {
            guard !hotKeysInstalled else { return }
            if hotKeyHandler == nil {
                var spec = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
                InstallEventHandler(GetApplicationEventTarget(), fluidHotKeyHandler, 1, &spec, nil, &hotKeyHandler)
            }
            let toggleID = EventHotKeyID(signature: OSType(0x464C4355), id: 1)
            RegisterEventHotKey(UInt32(kVK_ANSI_M),
                                UInt32(controlKey | optionKey),
                                toggleID,
                                GetApplicationEventTarget(),
                                0,
                                &toggleHotKeyRef)
            let settingsID = EventHotKeyID(signature: OSType(0x464C4355), id: 2)
            RegisterEventHotKey(UInt32(kVK_ANSI_S),
                                UInt32(controlKey | optionKey),
                                settingsID,
                                GetApplicationEventTarget(),
                                0,
                                &settingsHotKeyRef)
            hotKeysInstalled = true
        } else {
            unregisterHotKeys()
        }
    }

    private func unregisterHotKeys() {
        if let ref = toggleHotKeyRef {
            UnregisterEventHotKey(ref)
            toggleHotKeyRef = nil
        }
        if let ref = settingsHotKeyRef {
            UnregisterEventHotKey(ref)
            settingsHotKeyRef = nil
        }
        hotKeysInstalled = false
    }
}
