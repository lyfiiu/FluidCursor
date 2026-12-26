import Foundation
import AppKit
import CoreGraphics
import QuartzCore
import Darwin

typealias CursorVisibleFn = @convention(c) () -> Bool
typealias CGSConnIDFn = @convention(c) () -> UInt32
typealias CGSSetConnPropFn = @convention(c) (UInt32, UInt32, CFString, CFTypeRef) -> Int32

struct CursorHideBackend {
    var activeDisplays: () -> [CGDirectDisplayID]
    var isCursorVisible: () -> Bool?
    var enableBackgroundCursorControl: () -> Bool
    var hideDisplay: (CGDirectDisplayID) -> Void
    var showDisplay: (CGDirectDisplayID) -> Void
    var nsHide: () -> Void
    var nsUnhide: () -> Void

    static func live() -> CursorHideBackend {
        let skyLight = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_LAZY)
        let coreGraphics = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY)
        let rtldDefault = UnsafeMutableRawPointer(bitPattern: -2)
        let handles: [UnsafeMutableRawPointer?] = [skyLight, coreGraphics, rtldDefault]

        func lookup(_ name: String) -> UnsafeMutableRawPointer? {
            for h in handles {
                if let sym = dlsym(h, name) { return sym }
            }
            return nil
        }

        let visibleFn: CursorVisibleFn? = lookup("CGCursorIsVisible").map { unsafeBitCast($0, to: CursorVisibleFn.self) }
        let defaultConnFn: CGSConnIDFn? = lookup("_CGSDefaultConnection").map { unsafeBitCast($0, to: CGSConnIDFn.self) }
        let mainConnFn: CGSConnIDFn? = lookup("CGSMainConnectionID").map { unsafeBitCast($0, to: CGSConnIDFn.self) }
        let setPropFn: CGSSetConnPropFn? = lookup("CGSSetConnectionProperty").map { unsafeBitCast($0, to: CGSSetConnPropFn.self) }

        return CursorHideBackend(
            activeDisplays: {
                var count: UInt32 = 0
                CGGetActiveDisplayList(0, nil, &count)
                guard count > 0 else { return [CGMainDisplayID()] }
                var ids = [CGDirectDisplayID](repeating: 0, count: Int(count))
                var real: UInt32 = 0
                CGGetActiveDisplayList(count, &ids, &real)
                let slice = Array(ids.prefix(Int(real)))
                return slice.isEmpty ? [CGMainDisplayID()] : slice
            },
            isCursorVisible: {
                visibleFn?()
            },
            enableBackgroundCursorControl: {
                guard let setProp = setPropFn else { return false }
                var cids: [UInt32] = []
                if let cid = defaultConnFn?(), cid != 0 { cids.append(cid) }
                if let cid = mainConnFn?(), cid != 0, !cids.contains(cid) { cids.append(cid) }
                var anyOk = false
                for cid in cids {
                    if setProp(cid, cid, "SetsCursorInBackground" as CFString, kCFBooleanTrue) == 0 {
                        anyOk = true
                    }
                }
                return anyOk
            },
            hideDisplay: { CGDisplayHideCursor($0) },
            showDisplay: { CGDisplayShowCursor($0) },
            nsHide: { NSCursor.hide() },
            nsUnhide: { NSCursor.unhide() }
        )
    }
}

/// macOS 上隐藏系统光标。要点：
/// 1) 在 SkyLight/CoreGraphics 连接上声明 SetsCursorInBackground = true，使后台进程调用 CGDisplayHideCursor 生效；
/// 2) 切应用、切桌面、唤醒或悬停系统控件时 WindowServer 会重置全局光标可见性；
///    检测到光标重新出现时，先平衡归零本进程旧隐藏计数（此时光标已可见，零闪烁），重新声明 SetsCursorInBackground 后再 0->1 补藏，
///    既不会累积泄漏隐藏计数，也不会像固定上限那样过一段时间后永久失效；
/// 3) 退出、暂停或关闭隐藏时按记录计数完整恢复，并在屏幕热插拔后兜底回退主屏恢复。
final class CursorHider {
    private let backend: CursorHideBackend
    private(set) var hidden = false
    private var counts: [CGDirectDisplayID: Int] = [:]
    private var nsHid = false
    private(set) var lastVisibleAfterHide: Bool = true
    private(set) var backgroundCursorEnabled: Bool = false
    private(set) var rehideCount: Int = 0
    private var lastRehideTime: Double = -10.0
    private var lastIdlePollTime: Double = -10.0

    var rehideCooldownSec: Double = 0.08

    init(backend: CursorHideBackend = .live()) {
        self.backend = backend
        backgroundCursorEnabled = backend.enableBackgroundCursorControl()
    }

    private func unwindDisplayCounts(activeDisplays: [CGDirectDisplayID]) {
        let activeSet = Set(activeDisplays)
        let fallbackDisplay = activeDisplays.first ?? CGMainDisplayID()
        for (d, n) in counts {
            let target = activeSet.contains(d) ? d : fallbackDisplay
            var i = 0
            while i < n {
                backend.showDisplay(target)
                i += 1
            }
        }
        counts.removeAll()
    }

    private func applyFreshHide(displays: [CGDirectDisplayID]) {
        backgroundCursorEnabled = backend.enableBackgroundCursorControl() || backgroundCursorEnabled
        for d in displays {
            backend.hideDisplay(d)
            counts[d] = 1
        }
        if !nsHid {
            backend.nsHide()
            nsHid = true
        }
        hidden = true
    }

    func hide(now: Double = CACurrentMediaTime(), forceReassert: Bool = false) {
        let displays = backend.activeDisplays()
        let visibleNow = backend.isCursorVisible()
        let missingDisplay = displays.contains { (counts[$0] ?? 0) == 0 }

        if !hidden || missingDisplay {
            if hidden {
                unwindDisplayCounts(activeDisplays: displays)
                if nsHid {
                    backend.nsUnhide()
                    nsHid = false
                }
            }
            applyFreshHide(displays: displays)
            lastRehideTime = now
            lastVisibleAfterHide = backend.isCursorVisible() ?? false
            return
        }

        let reappeared = visibleNow ?? forceReassert
        if reappeared {
            if !forceReassert && (now - lastRehideTime) < rehideCooldownSec {
                lastVisibleAfterHide = visibleNow ?? true
                return
            }
            lastRehideTime = now
            unwindDisplayCounts(activeDisplays: displays)
            if nsHid {
                backend.nsUnhide()
                nsHid = false
            }
            applyFreshHide(displays: displays)
            rehideCount += 1
            lastVisibleAfterHide = backend.isCursorVisible() ?? false
        } else {
            lastVisibleAfterHide = false
        }
    }

    func keepHidden(now: Double = CACurrentMediaTime()) {
        hide(now: now, forceReassert: false)
    }

    /// 静止期间轻量轮询（~15Hz），及时捕捉未移动鼠标时的切应用/系统弹窗恢复光标。
    func pollHiddenWhileIdle(now: Double = CACurrentMediaTime()) {
        if (now - lastIdlePollTime) < 0.065 { return }
        lastIdlePollTime = now
        hide(now: now, forceReassert: false)
    }

    /// 切应用、切 Space、显示器变化或系统唤醒时立即重申隐藏。
    func reassertHidden(now: Double = CACurrentMediaTime()) {
        hide(now: now, forceReassert: true)
    }

    var isCursorVisible: Bool {
        return backend.isCursorVisible() ?? true
    }

    var pendingHideTotal: Int {
        return counts.values.reduce(0, +)
    }

    func show() {
        let displays = backend.activeDisplays()
        unwindDisplayCounts(activeDisplays: displays)
        if nsHid {
            backend.nsUnhide()
            nsHid = false
        }
        // Safety balance in case WindowServer still reports cursor hidden
        var guardSteps = 0
        let fallbackDisplay = displays.first ?? CGMainDisplayID()
        while let vis = backend.isCursorVisible(), !vis, guardSteps < 8 {
            backend.showDisplay(fallbackDisplay)
            guardSteps += 1
        }
        hidden = false
        lastVisibleAfterHide = backend.isCursorVisible() ?? true
    }
}

/// 通过 NSCursor.currentSystem 识别当前系统光标形态（Arrow / Hand / IBeam / Resize / Cross / Grab）
final class SystemCursorDetector {
    private var lastCheckTime: Double = 0
    private var cachedShape: CursorShape = .arrow
    private let knownRefs: [(CursorShape, Data)]

    init() {
        var refs: [(CursorShape, Data)] = []
        let pairs: [(CursorShape, NSCursor)] = [
            (.arrow, .arrow),
            (.hand, .pointingHand),
            (.iBeam, .iBeam),
            (.resizeH, .resizeLeftRight),
            (.resizeV, .resizeUpDown),
            (.cross, .crosshair),
            (.grab, .openHand),
            (.grabbing, .closedHand)
        ]
        for (shape, cursor) in pairs {
            if let d = cursor.image.tiffRepresentation {
                refs.append((shape, d))
            }
        }
        knownRefs = refs
    }

    func detect(now: Double) -> CursorShape {
        if now - lastCheckTime < 0.045 { return cachedShape }
        lastCheckTime = now
        guard let cur = NSCursor.currentSystem else {
            cachedShape = .arrow
            return cachedShape
        }
        if let tiff = cur.image.tiffRepresentation {
            for (shape, refData) in knownRefs where refData == tiff {
                cachedShape = shape
                return shape
            }
        }
        // Fallback heuristic by hotspot & aspect ratio for custom diagonal resize cursors
        let sz = cur.image.size
        let hot = cur.hotSpot
        if sz.width > 0 && sz.height > 0 {
            let hx = hot.x / sz.width
            let hy = hot.y / sz.height
            if hx > 0.35 && hx < 0.65 && hy > 0.35 && hy < 0.65 {
                if sz.height > sz.width * 1.4 {
                    cachedShape = .iBeam
                    return cachedShape
                }
            }
        }
        cachedShape = .arrow
        return cachedShape
    }
}
