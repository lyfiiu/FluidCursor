import Foundation
import simd

enum ThemePreset: String, CaseIterable, Codable {
    // Windows v2.2+ primary presets (also selectable in Settings UI)
    case skydive, mist, fluid, obsidian, invert, custom
    // Legacy macOS themes preserved for full backwards compatibility
    case pure, neon, aurora, ember, cyber, prism, nebula

    static let primaryCases: [ThemePreset] = [.skydive, .mist, .fluid, .obsidian, .invert, .custom]
    static let legacyCases: [ThemePreset] = [.pure, .neon, .aurora, .ember, .cyber, .prism, .nebula]

    var displayName: String {
        switch self {
        case .skydive: return "冰蓝流光"
        case .mist: return "极简雾银"
        case .fluid: return "霓虹流体"
        case .obsidian: return "墨曜高反差"
        case .invert: return "黑白自适应"
        case .custom: return "自定义配置"
        case .pure: return "极轻幽影 (经典)"
        case .neon: return "霓虹品红 (赛博)"
        case .aurora: return "极光青蓝 (流动)"
        case .ember: return "熔金余烬 (暖)"
        case .cyber: return "赛博青洋红 (硬科技)"
        case .prism: return "棱镜彩虹 (渐变)"
        case .nebula: return "星云紫粉 (梦幻)"
        }
    }

    var subtitle: String {
        switch self {
        case .skydive: return "全特效流光"
        case .mist: return "素净彗星"
        case .fluid: return "折纸飞机虹彩"
        case .obsidian: return "浅色办公"
        case .invert: return "深浅通吃"
        case .custom: return "手动配置"
        default: return "经典主题"
        }
    }
}

enum CursorStyle: String, CaseIterable, Codable {
    case skydive, classic, osu, dot, paperplane, lightning, native, customskin

    var shaderIndex: Int {
        switch self {
        case .skydive: return 0
        case .classic: return 1
        case .osu: return 2
        case .dot: return 3
        case .paperplane: return 4
        case .lightning: return 5
        case .native: return 6
        case .customskin: return 7
        }
    }

    var displayName: String {
        switch self {
        case .skydive: return "Skydive 圆角"
        case .classic: return "经典带柄箭头"
        case .osu: return "osu! 圆环准星"
        case .dot: return "极简悬浮光点"
        case .paperplane: return "折纸飞机"
        case .lightning: return "锐利闪电"
        case .native: return "原生系统指针"
        case .customskin: return "自定义皮肤"
        }
    }
}

enum TrailStyle: String, CaseIterable, Codable {
    case comet, neon, beads, minimal, fluid

    var shaderIndex: Int {
        switch self {
        case .comet: return 0
        case .neon: return 1
        case .beads: return 2
        case .minimal: return 3
        case .fluid: return 4
        }
    }

    var displayName: String {
        switch self {
        case .comet: return "液态彗星流光"
        case .neon: return "霓虹辉光丝带"
        case .beads: return "osu! 光点尾迹"
        case .minimal: return "极细轻盈丝线"
        case .fluid: return "流体虹彩涡流"
        }
    }
}

enum MorphAnimStyle: String, CaseIterable, Codable {
    case grow, spin

    var shaderIndex: Int { self == .spin ? 1 : 0 }

    var displayName: String {
        switch self {
        case .grow: return "顺势收展（保持朝向）"
        case .spin: return "弧线旋正（经典旋转）"
        }
    }
}

enum CursorShape: Int, CaseIterable {
    case arrow = 0
    case hand = 1
    case iBeam = 2
    case resizeH = 3
    case resizeV = 4
    case resizeNWSE = 5
    case resizeNESW = 6
    case cross = 7
    case grab = 8
    case grabbing = 9
}

struct ThemeColors {
    var arrowFill: SIMD4<Float> = SIMD4<Float>(1, 1, 1, 1)
    var arrowRim: SIMD4<Float> = SIMD4<Float>(0, 0, 0, 0)
    var arrowShadow: SIMD4<Float> = SIMD4<Float>(0, 0, 0, 0)
    var trailCore: SIMD4<Float> = SIMD4<Float>(1, 1, 1, 1)
    var trailEdge: SIMD4<Float> = SIMD4<Float>(0, 0, 0, 0)
    /// 拖尾末端颜色：从 trailCore 渐变到 trailCoreEnd（沿长度）
    var trailCoreEnd: SIMD4<Float> = SIMD4<Float>(1, 1, 1, 1)
    var trailEdgeEnd: SIMD4<Float> = SIMD4<Float>(0, 0, 0, 0)
    /// 第二光晕渐变颜色（w = 1 时生效）
    var glowColor2: SIMD4<Float> = SIMD4<Float>(0, 0, 0, 0)
    /// 发光强度 0=普通 1=强发光（加宽外晕）
    var glowMode: Float = 0
    /// 速度分级配色：越快越往这个「白热色」上混合
    var trailHot: SIMD4<Float> = SIMD4<Float>(1, 1, 1, 1)
    /// 主题级拖尾粗细系数（1 = 跟随全局 trailWidth）
    var trailWidthScale: Float = 1.0
    var trailAlphaScale: Float = 1.0
    var glowBoost: Float = 0.0
}

func clampf(_ v: Float, _ lo: Float, _ hi: Float) -> Float {
    return Swift.min(Swift.max(v, lo), hi)
}

func parseHexRGB(_ raw: String) -> SIMD3<Float>? {
    var s = raw.trimmingCharacters(in: .whitespacesAndNewlines)
    if s.hasPrefix("#") { s.removeFirst() }
    if s.count == 3 {
        let chars = Array(s)
        guard let r = Int(String(chars[0]), radix: 16),
              let g = Int(String(chars[1]), radix: 16),
              let b = Int(String(chars[2]), radix: 16) else { return nil }
        return SIMD3<Float>(Float(r * 17) / 255.0, Float(g * 17) / 255.0, Float(b * 17) / 255.0)
    }
    guard s.count == 6 || s.count == 8 else { return nil }
    let hex6 = String(s.prefix(6))
    guard let val = UInt32(hex6, radix: 16) else { return nil }
    let r = Float((val >> 16) & 0xFF) / 255.0
    let g = Float((val >> 8) & 0xFF) / 255.0
    let b = Float(val & 0xFF) / 255.0
    return SIMD3<Float>(r, g, b)
}

func formatHexRGB(_ rgb: SIMD3<Float>) -> String {
    let r = Int(clampf(rgb.x, 0, 1) * 255.0 + 0.5)
    let g = Int(clampf(rgb.y, 0, 1) * 255.0 + 0.5)
    let b = Int(clampf(rgb.z, 0, 1) * 255.0 + 0.5)
    return String(format: "#%02X%02X%02X", r, g, b)
}

private func sameHexColor(_ a: String, _ b: String) -> Bool {
    let ta = a.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
    let tb = b.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
    if ta.isEmpty && tb.isEmpty { return true }
    guard let ca = parseHexRGB(ta), let cb = parseHexRGB(tb) else { return ta == tb }
    return abs(ca.x - cb.x) < 0.015 && abs(ca.y - cb.y) < 0.015 && abs(ca.z - cb.z) < 0.015
}

private func jsonEscape(_ raw: String) -> String {
    var out = ""
    out.reserveCapacity(raw.count + 4)
    for ch in raw {
        switch ch {
        case "\\": out += "\\\\"
        case "\"": out += "\\\""
        case "\n": out += "\\n"
        case "\r": out += "\\r"
        case "\t": out += "\\t"
        default: out.append(ch)
        }
    }
    return out
}

struct AppConfig: Codable {
    // Aligned with Windows default style (Adaptive B/W invert + Skydive + minimal + spin)
    var preset: ThemePreset = .invert
    var cursorStyle: CursorStyle = .skydive
    var trailStyle: TrailStyle = .minimal
    var morphAnimation: MorphAnimStyle = .spin

    var arrowSize: Float = 22.0
    var trailWidth: Float = 16.0
    var trailDurationMs: Float = 145.0
    var trailOpacity: Float = 0.46
    var arrowOpacity: Float = 0.94
    var morphStartSpeed: Float = 260.0
    var morphFullSpeed: Float = 1050.0
    var morphInMs: Float = 70.0
    var morphOutMs: Float = 125.0

    var hideSystemArrow: Bool = true
    var enableTrail: Bool = true
    var enableMorph: Bool = true
    var realInvertCursor: Bool = true
    var breathingEffect: Bool = false
    var pauseInFullscreen: Bool = true
    var clickPulse: Bool = true
    var physicsMotionBlur: Bool = false
    var shakeToLocate: Bool = false
    var excludeFromCapture: Bool = false
    var enableHotkeys: Bool = true

    var glowStrength: Float = 0.14
    var glowWidth: Float = 1.0
    var edgeSharpness: Float = 0.5
    var speedColors: Bool = false
    var speedTint: Float = 0.8
    var slashEffect: Bool = false
    var slashAmount: Float = 1.0
    var sparkParticles: Bool = false
    var particleAmount: Float = 0.7
    var autoHideDelaySec: Float = 0.0
    var maxTrailNodes: Int = 48
    var disabledProcesses: [String] = []

    var customColor: String = "#1E222B"
    var customAccent: String = "#FFFFFF"
    var customGlowColor2: String = ""
    var customTrailColor: String = "#3D4454"
    var customSkinPath: String = ""
    var customSkinOffsetX: Float = 0.0
    var customSkinOffsetY: Float = 0.0

    var effectiveSpeedTint: Float { speedColors ? speedTint : 0.0 }
    var effectiveSlashAmount: Float { slashEffect ? slashAmount : 0.0 }
    var effectiveParticleAmount: Float { sparkParticles ? particleAmount : 0.0 }

    static func template(for preset: ThemePreset) -> AppConfig {
        var t = AppConfig()
        t.preset = preset
        switch preset {
        case .mist:
            t.cursorStyle = .skydive
            t.trailStyle = .comet
            t.morphAnimation = .grow
            t.realInvertCursor = false
            t.breathingEffect = false
            t.speedColors = false
            t.slashEffect = false
            t.sparkParticles = false
            t.physicsMotionBlur = false
            t.clickPulse = true
            t.arrowSize = 22.0
            t.trailWidth = 10.5
            t.trailDurationMs = 175.0
            t.trailOpacity = 0.42
            t.glowStrength = 0.16
            t.glowWidth = 1.0
            t.morphStartSpeed = 240.0
            t.morphInMs = 75.0
            t.morphOutMs = 135.0
            t.maxTrailNodes = 48
            t.customColor = "#E3E8F2"
            t.customAccent = "#4B5568"
            t.customGlowColor2 = ""
            t.customTrailColor = "#A8B2C2"
        case .skydive:
            t.cursorStyle = .skydive
            t.trailStyle = .comet
            t.morphAnimation = .grow
            t.realInvertCursor = false
            t.breathingEffect = false
            t.speedColors = true
            t.slashEffect = true
            t.sparkParticles = true
            t.physicsMotionBlur = false
            t.clickPulse = true
            t.arrowSize = 22.0
            t.trailWidth = 11.0
            t.trailDurationMs = 185.0
            t.trailOpacity = 0.48
            t.glowStrength = 0.42
            t.glowWidth = 1.0
            t.morphStartSpeed = 220.0
            t.morphInMs = 70.0
            t.morphOutMs = 115.0
            t.maxTrailNodes = 64
            t.customColor = "#F2FAFF"
            t.customAccent = "#47A3FA"
            t.customGlowColor2 = ""
            t.customTrailColor = "#B8E3FF"
        case .fluid:
            t.cursorStyle = .paperplane
            t.trailStyle = .fluid
            t.morphAnimation = .spin
            t.realInvertCursor = false
            t.breathingEffect = false
            t.speedColors = true
            t.slashEffect = true
            t.sparkParticles = true
            t.physicsMotionBlur = false
            t.clickPulse = true
            t.arrowSize = 24.0
            t.trailWidth = 13.0
            t.trailDurationMs = 210.0
            t.trailOpacity = 0.56
            t.glowStrength = 0.50
            t.glowWidth = 1.0
            t.morphStartSpeed = 200.0
            t.morphInMs = 65.0
            t.morphOutMs = 145.0
            t.maxTrailNodes = 80
            t.customColor = "#F5F3FF"
            t.customAccent = "#7C5CFF"
            t.customGlowColor2 = ""
            t.customTrailColor = "#67E8F9"
        case .obsidian:
            t.cursorStyle = .classic
            t.trailStyle = .minimal
            t.morphAnimation = .grow
            t.realInvertCursor = false
            t.breathingEffect = false
            t.speedColors = false
            t.slashEffect = false
            t.sparkParticles = false
            t.physicsMotionBlur = false
            t.clickPulse = true
            t.arrowSize = 22.0
            t.trailWidth = 8.0
            t.trailDurationMs = 145.0
            t.trailOpacity = 0.46
            t.glowStrength = 0.14
            t.glowWidth = 1.0
            t.morphStartSpeed = 260.0
            t.morphInMs = 70.0
            t.morphOutMs = 125.0
            t.maxTrailNodes = 48
            t.customColor = "#1E222B"
            t.customAccent = "#FFFFFF"
            t.customGlowColor2 = ""
            t.customTrailColor = "#3D4454"
        case .invert:
            t.cursorStyle = .skydive
            t.trailStyle = .minimal
            t.morphAnimation = .spin
            t.realInvertCursor = true
            t.breathingEffect = false
            t.speedColors = false
            t.slashEffect = false
            t.sparkParticles = false
            t.physicsMotionBlur = false
            t.clickPulse = true
            t.arrowSize = 22.0
            t.trailWidth = 16.0
            t.trailDurationMs = 145.0
            t.trailOpacity = 0.46
            t.glowStrength = 0.14
            t.glowWidth = 1.0
            t.morphStartSpeed = 260.0
            t.morphInMs = 70.0
            t.morphOutMs = 125.0
            t.maxTrailNodes = 48
            t.customColor = "#1E222B"
            t.customAccent = "#FFFFFF"
            t.customGlowColor2 = ""
            t.customTrailColor = "#3D4454"
        default:
            break
        }
        return t
    }

    mutating func applyPreset(_ p: ThemePreset) {
        if p == .custom {
            preset = .custom
            return
        }
        if ThemePreset.legacyCases.contains(p) {
            preset = p
            return
        }
        let ref = AppConfig.template(for: p)
        preset = p
        cursorStyle = ref.cursorStyle
        trailStyle = ref.trailStyle
        morphAnimation = ref.morphAnimation
        enableTrail = ref.enableTrail
        enableMorph = ref.enableMorph
        realInvertCursor = ref.realInvertCursor
        breathingEffect = ref.breathingEffect
        speedColors = ref.speedColors
        slashEffect = ref.slashEffect
        sparkParticles = ref.sparkParticles
        physicsMotionBlur = ref.physicsMotionBlur
        clickPulse = ref.clickPulse
        arrowSize = ref.arrowSize
        trailWidth = ref.trailWidth
        trailDurationMs = ref.trailDurationMs
        trailOpacity = ref.trailOpacity
        glowStrength = ref.glowStrength
        glowWidth = ref.glowWidth
        morphStartSpeed = ref.morphStartSpeed
        morphInMs = ref.morphInMs
        morphOutMs = ref.morphOutMs
        maxTrailNodes = ref.maxTrailNodes
        customColor = ref.customColor
        customAccent = ref.customAccent
        customGlowColor2 = ref.customGlowColor2
        customTrailColor = ref.customTrailColor
    }

    func detectMatchingPreset() -> ThemePreset {
        if ThemePreset.legacyCases.contains(preset) {
            return preset
        }
        for candidate in [ThemePreset.skydive, .mist, .fluid, .obsidian, .invert] {
            let ref = AppConfig.template(for: candidate)
            if cursorStyle == ref.cursorStyle &&
               trailStyle == ref.trailStyle &&
               morphAnimation == ref.morphAnimation &&
               enableTrail == ref.enableTrail &&
               enableMorph == ref.enableMorph &&
               realInvertCursor == ref.realInvertCursor &&
               breathingEffect == ref.breathingEffect &&
               speedColors == ref.speedColors &&
               slashEffect == ref.slashEffect &&
               sparkParticles == ref.sparkParticles &&
               physicsMotionBlur == ref.physicsMotionBlur &&
               clickPulse == ref.clickPulse &&
               abs(arrowSize - ref.arrowSize) <= 0.4 &&
               abs(glowWidth - ref.glowWidth) <= 0.04 &&
               abs(trailWidth - ref.trailWidth) <= 0.55 &&
               abs(trailDurationMs - ref.trailDurationMs) <= 3.0 &&
               abs(trailOpacity - ref.trailOpacity) <= 0.015 &&
               abs(morphStartSpeed - ref.morphStartSpeed) <= 6.0 &&
               abs(morphInMs - ref.morphInMs) <= 3.0 &&
               abs(morphOutMs - ref.morphOutMs) <= 3.0 &&
               maxTrailNodes == ref.maxTrailNodes &&
               sameHexColor(customColor, ref.customColor) &&
               sameHexColor(customAccent, ref.customAccent) &&
               sameHexColor(customGlowColor2, ref.customGlowColor2) &&
               sameHexColor(customTrailColor, ref.customTrailColor) {
                return candidate
            }
        }
        return .custom
    }

    mutating func syncPresetFromValues() {
        if ThemePreset.legacyCases.contains(preset) { return }
        preset = detectMatchingPreset()
    }

    func theme() -> ThemeColors {
        var t = ThemeColors()
        switch preset {
        case .mist:
            t.arrowFill = SIMD4<Float>(0.89, 0.91, 0.95, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.20, 0.23, 0.30, 0.56)
            t.arrowShadow = SIMD4<Float>(0.04, 0.05, 0.08, 0.32)
            t.trailCore = SIMD4<Float>(0.66, 0.70, 0.76, 1.0)
            t.trailCoreEnd = t.trailCore
            t.trailEdge = SIMD4<Float>(0.16, 0.19, 0.25, 0.22)
            t.trailEdgeEnd = t.trailEdge
            t.trailAlphaScale = 1.0
            t.trailHot = SIMD4<Float>(1.00, 1.00, 1.00, 1.0)
            t.trailWidthScale = 1.00
            t.glowBoost = glowStrength
        case .skydive:
            t.arrowFill = SIMD4<Float>(0.95, 0.98, 1.00, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.28, 0.64, 0.98, 0.82)
            t.arrowShadow = SIMD4<Float>(0.18, 0.56, 0.98, 0.42)
            t.trailCore = SIMD4<Float>(0.72, 0.89, 1.00, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.42, 0.76, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(0.22, 0.62, 1.00, 0.48)
            t.trailEdgeEnd = SIMD4<Float>(0.18, 0.52, 0.98, 0.48)
            t.trailAlphaScale = 1.25
            t.trailHot = SIMD4<Float>(0.88, 0.97, 1.00, 1.0)
            t.trailWidthScale = 1.00
            t.glowBoost = Swift.max(glowStrength, 0.42)
        case .fluid:
            t.arrowFill = SIMD4<Float>(0.96, 0.95, 1.00, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.49, 0.36, 1.00, 0.86)
            t.arrowShadow = SIMD4<Float>(0.38, 0.24, 0.92, 0.44)
            t.trailCore = SIMD4<Float>(0.40, 0.91, 0.98, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.58, 0.36, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(0.49, 0.36, 1.00, 0.56)
            t.trailEdgeEnd = SIMD4<Float>(0.25, 0.88, 0.98, 0.56)
            t.trailAlphaScale = 1.25
            t.trailHot = SIMD4<Float>(0.94, 0.97, 1.00, 1.0)
            t.trailWidthScale = 1.00
            t.glowBoost = Swift.max(glowStrength, 0.48)
            t.glowMode = 0.85
        case .obsidian:
            t.arrowFill = SIMD4<Float>(0.12, 0.13, 0.17, Swift.min(1.0, arrowOpacity + 0.05))
            t.arrowRim = SIMD4<Float>(0.99, 0.99, 1.00, 0.97)
            t.arrowShadow = SIMD4<Float>(0.02, 0.03, 0.06, 0.36)
            t.trailCore = SIMD4<Float>(0.24, 0.27, 0.34, 1.0)
            t.trailCoreEnd = t.trailCore
            t.trailEdge = SIMD4<Float>(0.94, 0.96, 1.00, 0.42)
            t.trailEdgeEnd = t.trailEdge
            t.trailAlphaScale = 1.15
            t.trailHot = SIMD4<Float>(1.00, 1.00, 1.00, 1.0)
            t.trailWidthScale = 0.95
            t.glowBoost = glowStrength * 0.6
        case .invert:
            t.arrowFill = SIMD4<Float>(0.18, 0.21, 0.27, Swift.min(0.86, arrowOpacity))
            t.arrowRim = SIMD4<Float>(1.00, 1.00, 1.00, 0.98)
            t.arrowShadow = SIMD4<Float>(0.02, 0.02, 0.04, 0.56)
            t.trailCore = SIMD4<Float>(0.92, 0.95, 1.00, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.78, 0.84, 0.94, 1.0)
            t.trailEdge = SIMD4<Float>(0.08, 0.10, 0.15, 0.62)
            t.trailEdgeEnd = t.trailEdge
            t.trailAlphaScale = 1.12
            t.trailHot = SIMD4<Float>(1.00, 1.00, 1.00, 1.0)
            t.trailWidthScale = 1.00
            t.glowBoost = Swift.max(glowStrength, 0.30)
        case .custom:
            let cRGB = parseHexRGB(customColor) ?? SIMD3<Float>(0.89, 0.91, 0.95)
            let aRGB = parseHexRGB(customAccent) ?? SIMD3<Float>(0.28, 0.64, 0.98)
            let tRGB = parseHexRGB(customTrailColor) ?? (cRGB * 0.65 + aRGB * 0.35)
            let fillLuma = 0.2126 * cRGB.x + 0.7152 * cRGB.y + 0.0722 * cRGB.z
            let accentLuma = 0.2126 * aRGB.x + 0.7152 * aRGB.y + 0.0722 * aRGB.z
            let trailLuma = 0.2126 * tRGB.x + 0.7152 * tRGB.y + 0.0722 * tRGB.z

            if fillLuma < 0.30 && accentLuma > 0.88 && trailLuma > 0.75 {
                t.arrowFill = SIMD4<Float>(cRGB, Swift.min(0.86, arrowOpacity))
                t.arrowRim = SIMD4<Float>(aRGB, 0.98)
                t.arrowShadow = SIMD4<Float>(0.02, 0.02, 0.04, 0.56)
                t.trailCore = SIMD4<Float>(tRGB, 1.0)
                t.trailCoreEnd = t.trailCore
                t.trailEdge = SIMD4<Float>(0.08, 0.10, 0.15, 0.62)
                t.trailEdgeEnd = t.trailEdge
                t.trailAlphaScale = 1.12
                t.glowBoost = Swift.max(glowStrength, 0.28)
            } else if fillLuma < 0.25 && accentLuma > 0.85 {
                t.arrowFill = SIMD4<Float>(cRGB, Swift.min(1.0, arrowOpacity + 0.05))
                t.arrowRim = SIMD4<Float>(aRGB, 0.97)
                t.arrowShadow = SIMD4<Float>(0.02, 0.03, 0.06, 0.36)
                t.trailCore = SIMD4<Float>(tRGB, 1.0)
                t.trailCoreEnd = t.trailCore
                t.trailEdge = SIMD4<Float>(aRGB, 0.42)
                t.trailEdgeEnd = t.trailEdge
                t.trailAlphaScale = 1.15
                t.glowBoost = glowStrength * 0.65
            } else if fillLuma > 0.75 && accentLuma < 0.45 {
                t.arrowFill = SIMD4<Float>(cRGB, arrowOpacity)
                t.arrowRim = SIMD4<Float>(aRGB, 0.58)
                t.arrowShadow = SIMD4<Float>(0.04, 0.05, 0.08, 0.32)
                t.trailCore = SIMD4<Float>(tRGB, 1.0)
                t.trailCoreEnd = t.trailCore
                t.trailEdge = SIMD4<Float>(aRGB * 0.6, 0.24)
                t.trailEdgeEnd = t.trailEdge
                t.trailAlphaScale = 1.0
                t.glowBoost = glowStrength
            } else {
                var rimRGB = aRGB
                var rimA: Float = 0.82
                if fillLuma < 0.25 {
                    rimRGB = SIMD3<Float>(Swift.max(aRGB.x, 0.85), Swift.max(aRGB.y, 0.85), Swift.max(aRGB.z, 0.85))
                    rimA = 0.88
                }
                t.arrowFill = SIMD4<Float>(cRGB, arrowOpacity)
                t.arrowRim = SIMD4<Float>(rimRGB, rimA)
                t.arrowShadow = SIMD4<Float>(aRGB * 0.45, 0.38)
                t.trailCore = SIMD4<Float>(tRGB, 1.0)
                t.trailCoreEnd = SIMD4<Float>(aRGB * 0.55 + tRGB * 0.45, 1.0)
                t.trailEdge = SIMD4<Float>(aRGB, 0.48)
                t.trailEdgeEnd = t.trailEdge
                t.trailAlphaScale = 1.20
                t.glowBoost = Swift.max(glowStrength, 0.32)
            }
            t.trailHot = SIMD4<Float>(1.00, 1.00, 1.00, 1.0)
            t.trailWidthScale = 1.00
        case .pure:
            t.arrowFill = SIMD4<Float>(0.82, 0.84, 0.88, Swift.min(arrowOpacity, 0.82))
            t.arrowRim = SIMD4<Float>(0.98, 0.99, 1.00, 0.28)
            t.arrowShadow = SIMD4<Float>(0.02, 0.03, 0.05, 0.22)
            t.trailCore = SIMD4<Float>(0.76, 0.79, 0.84, 1.0)
            t.trailCoreEnd = t.trailCore
            t.trailEdge = SIMD4<Float>(0.08, 0.10, 0.14, 0.10)
            t.trailEdgeEnd = t.trailEdge
            t.trailAlphaScale = 0.62
            t.trailHot = SIMD4<Float>(0.96, 0.98, 1.00, 1.0)
            t.trailWidthScale = 0.92
            t.glowBoost = glowStrength * 0.45
        case .neon:
            t.arrowFill = SIMD4<Float>(1.0, 0.55, 0.92, arrowOpacity)
            t.arrowRim = SIMD4<Float>(1.0, 0.30, 0.75, 0.85)
            t.arrowShadow = SIMD4<Float>(0.85, 0.10, 0.55, 0.40)
            t.trailCore = SIMD4<Float>(1.00, 0.35, 0.80, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.50, 0.30, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(1.00, 0.45, 0.90, 0.55)
            t.trailEdgeEnd = SIMD4<Float>(0.55, 0.40, 1.00, 0.55)
            t.trailAlphaScale = 1.35
            t.trailHot = SIMD4<Float>(1.00, 0.82, 1.00, 1.0)
            t.trailWidthScale = 0.72
            t.glowBoost = Swift.max(glowStrength, 0.55)
            t.glowMode = 1.0
        case .aurora:
            t.arrowFill = SIMD4<Float>(0.85, 1.0, 0.97, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.30, 0.95, 0.80, 0.80)
            t.arrowShadow = SIMD4<Float>(0.15, 0.85, 0.70, 0.36)
            t.trailCore = SIMD4<Float>(0.40, 1.00, 0.82, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.35, 0.55, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(0.30, 0.95, 0.85, 0.50)
            t.trailEdgeEnd = SIMD4<Float>(0.40, 0.60, 1.00, 0.50)
            t.trailAlphaScale = 1.25
            t.trailHot = SIMD4<Float>(0.82, 1.00, 0.97, 1.0)
            t.trailWidthScale = 0.84
            t.glowBoost = Swift.max(glowStrength, 0.45)
            t.glowMode = 1.0
        case .ember:
            t.arrowFill = SIMD4<Float>(1.0, 0.92, 0.80, arrowOpacity)
            t.arrowRim = SIMD4<Float>(1.0, 0.62, 0.28, 0.85)
            t.arrowShadow = SIMD4<Float>(1.0, 0.40, 0.10, 0.35)
            t.trailCore = SIMD4<Float>(1.00, 0.82, 0.40, 1.0)
            t.trailCoreEnd = SIMD4<Float>(1.00, 0.28, 0.08, 1.0)
            t.trailEdge = SIMD4<Float>(1.00, 0.55, 0.15, 0.48)
            t.trailEdgeEnd = SIMD4<Float>(0.85, 0.18, 0.05, 0.48)
            t.trailAlphaScale = 1.20
            t.trailHot = SIMD4<Float>(1.00, 0.96, 0.78, 1.0)
            t.trailWidthScale = 0.86
            t.glowBoost = Swift.max(glowStrength, 0.42)
            t.glowMode = 1.0
        case .cyber:
            t.arrowFill = SIMD4<Float>(0.90, 1.0, 1.0, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.15, 1.00, 1.00, 0.90)
            t.arrowShadow = SIMD4<Float>(0.10, 0.95, 1.00, 0.40)
            t.trailCore = SIMD4<Float>(0.25, 1.00, 1.00, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.95, 0.25, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(0.20, 1.00, 1.00, 0.58)
            t.trailEdgeEnd = SIMD4<Float>(1.00, 0.30, 0.95, 0.58)
            t.trailAlphaScale = 1.30
            t.trailHot = SIMD4<Float>(0.88, 1.00, 1.00, 1.0)
            t.trailWidthScale = 0.72
            t.glowBoost = Swift.max(glowStrength, 0.60)
            t.glowMode = 1.0
        case .prism:
            t.arrowFill = SIMD4<Float>(1.0, 0.97, 0.92, arrowOpacity)
            t.arrowRim = SIMD4<Float>(1.0, 0.55, 0.35, 0.80)
            t.arrowShadow = SIMD4<Float>(0.60, 0.30, 1.00, 0.40)
            t.trailCore = SIMD4<Float>(1.00, 0.35, 0.35, 1.0)
            t.trailCoreEnd = SIMD4<Float>(0.30, 0.85, 1.00, 1.0)
            t.trailEdge = SIMD4<Float>(1.00, 0.55, 0.30, 0.50)
            t.trailEdgeEnd = SIMD4<Float>(0.40, 0.75, 1.00, 0.50)
            t.trailAlphaScale = 1.28
            t.trailHot = SIMD4<Float>(1.00, 0.99, 0.95, 1.0)
            t.trailWidthScale = 0.78
            t.glowBoost = Swift.max(glowStrength, 0.50)
            t.glowMode = 1.0
        case .nebula:
            t.arrowFill = SIMD4<Float>(0.95, 0.90, 1.0, arrowOpacity)
            t.arrowRim = SIMD4<Float>(0.70, 0.40, 1.00, 0.85)
            t.arrowShadow = SIMD4<Float>(0.55, 0.25, 0.95, 0.40)
            t.trailCore = SIMD4<Float>(0.70, 0.42, 1.00, 1.0)
            t.trailCoreEnd = SIMD4<Float>(1.00, 0.48, 0.78, 1.0)
            t.trailEdge = SIMD4<Float>(0.65, 0.40, 1.00, 0.50)
            t.trailEdgeEnd = SIMD4<Float>(1.00, 0.50, 0.80, 0.50)
            t.trailAlphaScale = 1.20
            t.trailHot = SIMD4<Float>(1.00, 0.90, 1.00, 1.0)
            t.trailWidthScale = 0.84
            t.glowBoost = Swift.max(glowStrength, 0.50)
            t.glowMode = 1.0
        }

        // Apply TrailStyle modifiers matching Windows ResolveTheme()
        switch trailStyle {
        case .neon:
            t.glowBoost = clampf(t.glowBoost + 0.55, 0.55, 1.0)
            t.trailAlphaScale = Swift.min(t.trailAlphaScale * 1.18, 1.6)
            t.trailEdge.w = Swift.max(t.trailEdge.w, 0.58)
            t.trailEdgeEnd.w = Swift.max(t.trailEdgeEnd.w, 0.58)
            t.trailWidthScale *= 1.08
            t.glowMode = Swift.max(t.glowMode, 0.85)
        case .fluid:
            t.glowBoost = clampf(t.glowBoost + 0.50, 0.52, 1.0)
            t.trailAlphaScale = Swift.min(t.trailAlphaScale * 1.22, 1.65)
            t.trailEdge.w = Swift.max(t.trailEdge.w, 0.54)
            t.trailEdgeEnd.w = Swift.max(t.trailEdgeEnd.w, 0.54)
            t.trailWidthScale *= 1.12
            t.glowMode = Swift.max(t.glowMode, 0.90)
        case .beads:
            t.trailWidthScale *= 0.92
        case .minimal:
            t.glowBoost *= 0.45
            t.trailAlphaScale *= 0.85
            t.trailWidthScale *= 0.62
        case .comet:
            break
        }

        if let g2 = parseHexRGB(customGlowColor2) {
            t.glowColor2 = SIMD4<Float>(g2, 1.0)
        } else {
            t.glowColor2 = SIMD4<Float>(0, 0, 0, 0)
        }

        return t
    }

    mutating func clampAll() {
        arrowSize = clampf(arrowSize, 12, 56)
        trailWidth = clampf(trailWidth, 3, 32)
        trailDurationMs = clampf(trailDurationMs, 60, 600)
        trailOpacity = clampf(trailOpacity, 0.05, 1.0)
        arrowOpacity = clampf(arrowOpacity, 0.2, 1.0)
        morphStartSpeed = clampf(morphStartSpeed, 40, 1200)
        morphFullSpeed = clampf(morphFullSpeed, morphStartSpeed + 120, 4000)
        morphInMs = clampf(morphInMs, 15, 300)
        morphOutMs = clampf(morphOutMs, 30, 500)
        glowStrength = clampf(glowStrength, 0.0, 1.0)
        glowWidth = clampf(glowWidth, 0.30, 3.00)
        edgeSharpness = clampf(edgeSharpness, 0.35, 1.2)
        speedTint = clampf(speedTint, 0.0, 1.5)
        slashAmount = clampf(slashAmount, 0.0, 1.5)
        particleAmount = clampf(particleAmount, 0.0, 2.0)
        autoHideDelaySec = clampf(autoHideDelaySec, 0.0, 300.0)
        maxTrailNodes = Swift.min(Swift.max(maxTrailNodes, 12), 128)
        customSkinOffsetX = clampf(customSkinOffsetX, -60.0, 60.0)
        customSkinOffsetY = clampf(customSkinOffsetY, -60.0, 60.0)
    }

    static func jsonString(_ c: AppConfig) -> String {
        let procs = c.disabledProcesses.map { "\"" + jsonEscape($0) + "\"" }.joined(separator: ", ")
        var s = "{\n"
        s += "  \"preset\": \"" + c.preset.rawValue + "\",\n"
        s += "  \"cursorStyle\": \"" + c.cursorStyle.rawValue + "\",\n"
        s += "  \"trailStyle\": \"" + c.trailStyle.rawValue + "\",\n"
        s += "  \"morphAnimation\": \"" + c.morphAnimation.rawValue + "\",\n"
        s += "  \"arrowSize\": " + String(format: "%.2f", c.arrowSize) + ",\n"
        s += "  \"trailWidth\": " + String(format: "%.2f", c.trailWidth) + ",\n"
        s += "  \"trailDurationMs\": " + String(format: "%.2f", c.trailDurationMs) + ",\n"
        s += "  \"trailOpacity\": " + String(format: "%.2f", c.trailOpacity) + ",\n"
        s += "  \"arrowOpacity\": " + String(format: "%.2f", c.arrowOpacity) + ",\n"
        s += "  \"morphStartSpeed\": " + String(format: "%.2f", c.morphStartSpeed) + ",\n"
        s += "  \"morphFullSpeed\": " + String(format: "%.2f", c.morphFullSpeed) + ",\n"
        s += "  \"morphInMs\": " + String(format: "%.2f", c.morphInMs) + ",\n"
        s += "  \"morphOutMs\": " + String(format: "%.2f", c.morphOutMs) + ",\n"
        s += "  \"hideSystemArrow\": " + (c.hideSystemArrow ? "true" : "false") + ",\n"
        s += "  \"enableTrail\": " + (c.enableTrail ? "true" : "false") + ",\n"
        s += "  \"enableMorph\": " + (c.enableMorph ? "true" : "false") + ",\n"
        s += "  \"realInvertCursor\": " + (c.realInvertCursor ? "true" : "false") + ",\n"
        s += "  \"breathingEffect\": " + (c.breathingEffect ? "true" : "false") + ",\n"
        s += "  \"pauseInFullscreen\": " + (c.pauseInFullscreen ? "true" : "false") + ",\n"
        s += "  \"clickPulse\": " + (c.clickPulse ? "true" : "false") + ",\n"
        s += "  \"physicsMotionBlur\": " + (c.physicsMotionBlur ? "true" : "false") + ",\n"
        s += "  \"shakeToLocate\": " + (c.shakeToLocate ? "true" : "false") + ",\n"
        s += "  \"excludeFromCapture\": " + (c.excludeFromCapture ? "true" : "false") + ",\n"
        s += "  \"enableHotkeys\": " + (c.enableHotkeys ? "true" : "false") + ",\n"
        s += "  \"glowStrength\": " + String(format: "%.2f", c.glowStrength) + ",\n"
        s += "  \"glowWidth\": " + String(format: "%.2f", c.glowWidth) + ",\n"
        s += "  \"edgeSharpness\": " + String(format: "%.2f", c.edgeSharpness) + ",\n"
        s += "  \"speedColors\": " + (c.speedColors ? "true" : "false") + ",\n"
        s += "  \"speedTint\": " + String(format: "%.2f", c.speedTint) + ",\n"
        s += "  \"slashEffect\": " + (c.slashEffect ? "true" : "false") + ",\n"
        s += "  \"slashAmount\": " + String(format: "%.2f", c.slashAmount) + ",\n"
        s += "  \"sparkParticles\": " + (c.sparkParticles ? "true" : "false") + ",\n"
        s += "  \"particleAmount\": " + String(format: "%.2f", c.particleAmount) + ",\n"
        s += "  \"autoHideDelaySec\": " + String(format: "%.2f", c.autoHideDelaySec) + ",\n"
        s += "  \"maxTrailNodes\": " + String(c.maxTrailNodes) + ",\n"
        s += "  \"disabledProcesses\": [" + procs + "],\n"
        s += "  \"customColor\": \"" + jsonEscape(c.customColor) + "\",\n"
        s += "  \"customAccent\": \"" + jsonEscape(c.customAccent) + "\",\n"
        s += "  \"customGlowColor2\": \"" + jsonEscape(c.customGlowColor2) + "\",\n"
        s += "  \"customTrailColor\": \"" + jsonEscape(c.customTrailColor) + "\",\n"
        s += "  \"customSkinPath\": \"" + jsonEscape(c.customSkinPath) + "\",\n"
        s += "  \"customSkinOffsetX\": " + String(format: "%.2f", c.customSkinOffsetX) + ",\n"
        s += "  \"customSkinOffsetY\": " + String(format: "%.2f", c.customSkinOffsetY) + "\n"
        s += "}\n"
        return s
    }
}

final class ConfigStore {
    /// 仅测试用：指向临时目录，避免验证 watcher 时动到真实配置
    static var supportDirOverride: URL?
    static var supportDir: URL {
        if let o = supportDirOverride { return o }
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Library/Application Support")
        return base.appendingPathComponent("FluidCursor", isDirectory: true)
    }
    static var fileURL: URL { supportDir.appendingPathComponent("config.json") }

    private(set) var config = AppConfig()
    private var source: DispatchSourceFileSystemObject?
    private var fileSource: DispatchSourceFileSystemObject?
    private var onChange: ((AppConfig) -> Void)?

    func start(onChange: @escaping (AppConfig) -> Void) {
        self.onChange = onChange
        let fm = FileManager.default
        try? fm.createDirectory(at: ConfigStore.supportDir, withIntermediateDirectories: true)
        if !fm.fileExists(atPath: ConfigStore.fileURL.path) {
            writeTemplate()
        }
        config = load()
        watchDirectory()
        watchFile()
    }

    private func reloadAndNotify() {
        let reloaded = load()
        self.config = reloaded
        self.onChange?(reloaded)
    }

    private func writeTemplate() {
        try? AppConfig.jsonString(AppConfig()).write(to: ConfigStore.fileURL, atomically: true, encoding: .utf8)
    }

    func load() -> AppConfig {
        let c = AppConfig()
        guard let data = try? Data(contentsOf: ConfigStore.fileURL),
              let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            return c
        }
        return Self.decode(obj)
    }

    static func decode(_ obj: [String: Any]) -> AppConfig {
        var c = AppConfig()
        if let p = obj["preset"] as? String, let preset = ThemePreset(rawValue: p.lowercased()) {
            c.preset = preset
        }
        if let s = obj["cursorStyle"] as? String, let cs = CursorStyle(rawValue: s.lowercased()) {
            c.cursorStyle = cs
        }
        if let s = obj["trailStyle"] as? String, let ts = TrailStyle(rawValue: s.lowercased()) {
            c.trailStyle = ts
        }
        if let s = obj["morphAnimation"] as? String, let ma = MorphAnimStyle(rawValue: s.lowercased()) {
            c.morphAnimation = ma
        }
        func f(_ key: String, _ fallback: Float) -> Float {
            if let n = obj[key] as? NSNumber, CFGetTypeID(n) != CFBooleanGetTypeID() { return n.floatValue }
            if let s = obj[key] as? String, let v = Float(s) { return v }
            return fallback
        }
        func i(_ key: String, _ fallback: Int) -> Int {
            if let n = obj[key] as? NSNumber, CFGetTypeID(n) != CFBooleanGetTypeID() { return Int(n.doubleValue.rounded()) }
            if let s = obj[key] as? String, let v = Int(s) { return v }
            return fallback
        }
        func b(_ key: String, _ fallback: Bool) -> Bool {
            if let n = obj[key] as? NSNumber, CFGetTypeID(n) == CFBooleanGetTypeID() { return n.boolValue }
            if let v = obj[key] as? Bool { return v }
            return fallback
        }
        func str(_ key: String, _ fallback: String) -> String {
            return (obj[key] as? String) ?? fallback
        }

        c.arrowSize = f("arrowSize", c.arrowSize)
        c.trailWidth = f("trailWidth", c.trailWidth)
        c.trailDurationMs = f("trailDurationMs", c.trailDurationMs)
        c.trailOpacity = f("trailOpacity", c.trailOpacity)
        c.arrowOpacity = f("arrowOpacity", c.arrowOpacity)
        c.morphStartSpeed = f("morphStartSpeed", c.morphStartSpeed)
        c.morphFullSpeed = f("morphFullSpeed", c.morphFullSpeed)
        c.morphInMs = f("morphInMs", c.morphInMs)
        c.morphOutMs = f("morphOutMs", c.morphOutMs)

        c.hideSystemArrow = b("hideSystemArrow", c.hideSystemArrow)
        c.enableTrail = b("enableTrail", c.enableTrail)
        c.enableMorph = b("enableMorph", c.enableMorph)
        c.realInvertCursor = b("realInvertCursor", c.preset == .invert)
        c.breathingEffect = b("breathingEffect", c.breathingEffect)
        c.pauseInFullscreen = b("pauseInFullscreen", c.pauseInFullscreen)
        c.clickPulse = b("clickPulse", c.clickPulse)
        c.physicsMotionBlur = b("physicsMotionBlur", c.physicsMotionBlur)
        c.shakeToLocate = b("shakeToLocate", c.shakeToLocate)
        c.excludeFromCapture = b("excludeFromCapture", c.excludeFromCapture)
        c.enableHotkeys = b("enableHotkeys", c.enableHotkeys)

        c.glowStrength = f("glowStrength", c.glowStrength)
        c.glowWidth = f("glowWidth", c.glowWidth)
        c.edgeSharpness = f("edgeSharpness", c.edgeSharpness)
        c.speedColors = b("speedColors", c.speedColors)
        c.speedTint = f("speedTint", c.speedTint)
        c.slashEffect = b("slashEffect", c.slashEffect)
        c.slashAmount = f("slashAmount", c.slashAmount)
        c.sparkParticles = b("sparkParticles", c.sparkParticles)
        c.particleAmount = f("particleAmount", c.particleAmount)
        c.autoHideDelaySec = f("autoHideDelaySec", c.autoHideDelaySec)
        c.maxTrailNodes = i("maxTrailNodes", c.maxTrailNodes)
        if let arr = obj["disabledProcesses"] as? [String] {
            c.disabledProcesses = arr.map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }.filter { !$0.isEmpty }
        }
        c.customColor = str("customColor", c.customColor)
        c.customAccent = str("customAccent", c.customAccent)
        c.customGlowColor2 = str("customGlowColor2", c.customGlowColor2)
        c.customTrailColor = str("customTrailColor", c.customTrailColor)
        c.customSkinPath = str("customSkinPath", c.customSkinPath)
        c.customSkinOffsetX = f("customSkinOffsetX", c.customSkinOffsetX)
        c.customSkinOffsetY = f("customSkinOffsetY", c.customSkinOffsetY)
        c.clampAll()
        return c
    }

    func setLive(_ c: AppConfig) {
        var copy = c
        copy.clampAll()
        config = copy
    }

    func save(_ c: AppConfig) {
        var copy = c
        copy.clampAll()
        config = copy
        try? AppConfig.jsonString(copy).write(to: ConfigStore.fileURL, atomically: true, encoding: .utf8)
    }

    private func watchDirectory() {
        let dir = ConfigStore.supportDir
        let fd = open(dir.path, O_EVTONLY)
        guard fd >= 0 else { return }
        let src = DispatchSource.makeFileSystemObjectSource(fileDescriptor: fd, eventMask: [.write], queue: .main)
        src.setEventHandler { [weak self] in
            self?.reloadAndNotify()
        }
        src.setCancelHandler { close(fd) }
        src.resume()
        source = src
    }

    private func watchFile() {
        if fileSource != nil {
            fileSource?.cancel()
            fileSource = nil
        }
        let path = ConfigStore.fileURL.path
        let fd = open(path, O_EVTONLY)
        guard fd >= 0 else { return }
        let src = DispatchSource.makeFileSystemObjectSource(fileDescriptor: fd,
                                                             eventMask: [.write, .extend, .delete, .rename, .link],
                                                             queue: .main)
        src.setEventHandler { [weak self] in
            guard let self = self else { return }
            let events = src.data
            let replaced = !events.intersection([.delete, .rename, .link]).isEmpty
            self.reloadAndNotify()
            if replaced {
                self.watchFile()
            }
        }
        src.setCancelHandler { close(fd) }
        src.resume()
        fileSource = src
    }

    deinit {
        source?.cancel()
        fileSource?.cancel()
    }
}
