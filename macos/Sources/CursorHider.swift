import Foundation
import AppKit
import CoreGraphics
import Darwin

typealias CursorVisibleFn = @convention(c) () -> Bool
typealias CGSHideCursorFn = @convention(c) (CGDirectDisplayID, Bool) -> Int32
typealias CGSDefaultConnFn = @convention(c) () -> UInt32
typealias CGSSetConnPropFn = @convention(c) (UInt32, UInt32, CFString, CFTypeRef) -> Int32

/// macOS 上隐藏系统光标。要点：
/// 1) 声明 SkyLight 连接属性 SetsCursorInBackground = true，使后台进程调用 CGDisplayHideCursor 真正生效；
/// 2) CGDisplayHideCursor 必须对每一块活动屏调用，只调主屏在副屏上无效；
/// 3) 前台应用刷新光标时可能重新显示光标，每帧仅在探针检测到恢复可见时补藏一次并封顶计数，避免 show() 失败。
final class CursorHider {
    private(set) var hidden = false
    private var counts: [CGDirectDisplayID: Int] = [:]
    private var nsHid = false
    private var cgsHide: CGSHideCursorFn?
    private(set) var lastVisibleAfterHide: Bool = true
    private let visibleFn: CursorVisibleFn?
    private(set) var backgroundCursorEnabled: Bool = false

    init() {
        let h = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_NOW)
        if let s = dlsym(h, "CGCursorIsVisible") {
            visibleFn = unsafeBitCast(s, to: CursorVisibleFn.self)
        } else {
            visibleFn = nil
        }
        if let s = dlsym(h, "CGSHideCursor") {
            cgsHide = unsafeBitCast(s, to: CGSHideCursorFn.self)
        }
        enableBackgroundCursorControl(handle: h)
    }

    private func enableBackgroundCursorControl(handle: UnsafeMutableRawPointer?) {
        let connSym = dlsym(handle, "_CGSDefaultConnection") ?? dlsym(handle, "CGSMainConnectionID")
        let propSym = dlsym(handle, "CGSSetConnectionProperty")
        guard let cSym = connSym, let pSym = propSym else { return }
        let getConn = unsafeBitCast(cSym, to: CGSDefaultConnFn.self)
        let setProp = unsafeBitCast(pSym, to: CGSSetConnPropFn.self)
        let cid = getConn()
        if cid != 0 {
            let err = setProp(cid, cid, "SetsCursorInBackground" as CFString, kCFBooleanTrue)
            backgroundCursorEnabled = (err == 0)
        }
    }

    private func activeDisplays() -> [CGDirectDisplayID] {
        var count: UInt32 = 0
        CGGetActiveDisplayList(0, nil, &count)
        guard count > 0 else { return [CGMainDisplayID()] }
        var ids = [CGDirectDisplayID](repeating: 0, count: Int(count))
        var real: UInt32 = 0
        CGGetActiveDisplayList(count, &ids, &real)
        return Array(ids.prefix(Int(real)))
    }

    static let maxPending = 32

    func hide() {
        let visibleAgain = visibleFn?() ?? false
        for d in activeDisplays() {
            let pending = counts[d] ?? 0
            if pending == 0 || (visibleAgain && pending < CursorHider.maxPending) {
                CGDisplayHideCursor(d)
                counts[d] = pending + 1
            }
            if let fn = cgsHide {
                _ = fn(d, true)
            }
        }
        if !nsHid {
            NSCursor.hide()
            nsHid = true
        }
        hidden = true
    }

    func keepHidden() {
        hide()
        if let v = visibleFn {
            lastVisibleAfterHide = v()
        }
    }

    var isCursorVisible: Bool {
        return visibleFn?() ?? true
    }

    var pendingHideTotal: Int {
        return counts.values.reduce(0, +)
    }

    func show() {
        for d in activeDisplays() {
            if let fn = cgsHide {
                _ = fn(d, false)
            }
            let n = Swift.max(0, counts[d] ?? 0)
            var i = 0
            while i < n {
                CGDisplayShowCursor(d)
                i += 1
            }
        }
        counts.removeAll()
        if nsHid {
            NSCursor.unhide()
            nsHid = false
        }
        hidden = false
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
