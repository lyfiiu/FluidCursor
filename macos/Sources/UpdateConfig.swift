import Foundation
import CoreFoundation

enum UpdateConfig {
    typealias Object = [String: Any]
    struct Rules: Decodable {
        let renamed: [String: String]
        let retired: Set<String>
    }

    static func object(_ data: Data) throws -> Object {
        guard let obj = try JSONSerialization.jsonObject(with: data) as? Object else {
            throw CocoaError(.fileReadCorruptFile)
        }
        return obj
    }

    // Only explicit migrations may remove a key. In particular, hideSystemArrow
    // is a live Mac preference even though the Windows implementation retired it.
    static func merge(_ original: Data?, template: Data?, renamed: [String: String] = [:],
                      retired: Set<String> = []) throws -> Data? {
        let native = try object(JSONEncoder().encode(AppConfig()))
        let defaults = try template.map(object) ?? native
        guard !defaults.isEmpty else { throw CocoaError(.fileReadCorruptFile) }
        var result = try original.map(object) ?? [:]
        var changed = original == nil
        // Ambiguous rules must not silently discard user choices.
        guard Set(renamed.values).count == renamed.count,
              Set(renamed.keys).isDisjoint(with: renamed.values),
              retired.isDisjoint(with: defaults.keys),
              renamed.values.allSatisfy({ defaults[$0] != nil }) else {
            throw CocoaError(.fileReadCorruptFile)
        }
        for (old, new) in renamed {
            if let value = result.removeValue(forKey: old) {
                if result[new] == nil { result[new] = value }
                changed = true
            }
        }
        for key in retired where result.removeValue(forKey: key) != nil { changed = true }
        func boolean(_ n: NSNumber) -> Bool { CFGetTypeID(n) == CFBooleanGetTypeID() }
        for (key, fallback) in defaults {
            let value = result[key]
            var valid = value != nil && !(value is NSNull)
            if let number = fallback as? NSNumber {
                if let n = value as? NSNumber {
                    valid = boolean(number) == boolean(n) && n.floatValue.isFinite
                } else if !boolean(number), let text = value as? String, let n = Float(text), n.isFinite {
                    result[key] = n
                    changed = true
                    continue
                } else { valid = false }
            } else if let text = fallback as? String {
                valid = value is String
                if let s = value as? String {
                    switch key {
                    case "preset":
                        valid = ThemePreset(rawValue: s.lowercased()) != nil || s == text
                    case "cursorStyle":
                        valid = CursorStyle(rawValue: s.lowercased()) != nil || s == text
                    case "trailStyle":
                        valid = TrailStyle(rawValue: s.lowercased()) != nil || s == text
                    case "morphAnimation":
                        valid = MorphAnimStyle(rawValue: s.lowercased()) != nil || s == text
                    default:
                        break
                    }
                }
            } else if fallback is [String] {
                valid = (value as? [String]) != nil
            }
            if !valid { result[key] = fallback; changed = true }
        }
        // Share the application's range and cross-field rules without rounding
        // legal user numbers through the two-decimal settings panel formatter.
        let clamped = try object(JSONEncoder().encode(ConfigStore.decode(result)))
        for (key, fixed) in clamped where defaults[key] != nil {
            guard let n = fixed as? NSNumber, !boolean(n),
                  let before = result[key] as? NSNumber, n.floatValue != before.floatValue else { continue }
            result[key] = fixed
            changed = true
        }
        if !changed { return nil }
        return try JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys])
    }
}
