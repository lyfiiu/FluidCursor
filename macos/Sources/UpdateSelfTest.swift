import Foundation
import CryptoKit

// Invoked by the macOS release workflow against the actual packaged ZIP.
// Do not start AppKit, request permissions, or use the user's Application Support.
enum UpdateSelfTest {
    static func run(_ archive: String) -> Int32 {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("FluidCursor-test-" + UUID().uuidString)
        func check(_ ok: Bool, _ name: String) throws {
            guard ok else { throw UpdateFailure(name) }
            print("PASS \(name)")
        }
        do {
            try fm.createDirectory(at: root, withIntermediateDirectories: false)
            defer { try? fm.removeItem(at: root) }
            try check(MacRelease.newer("v2.10.0", than: "2.9.0") &&
                      !MacRelease.newer("v2.9.0", than: "2.9.0") &&
                      !MacRelease.newer("v3.0.0-rc1", than: "2.9.0"), "stable versions")
            try check(!MacUpdater.State.checking.enabled && !MacUpdater.State.downloading.enabled &&
                      MacUpdater.State.ready.enabled && MacUpdater.State.idle.enabled, "menu states")
            let config = root.appendingPathComponent("config.json")
            let original = Data(#"{"preset":"nebula","arrowSize":21.12345,"hideSystemArrow":true,"morphStartSpeed":1100,"morphFullSpeed":200,"trailWidth":500,"speedTint":false,"extra":"中文"}"#.utf8)
            let fresh = try UpdateConfig.merge(nil, template: nil)
            try check(fresh != nil, "missing config")
            let migrated = try UpdateConfig.merge(Data(#"{"old":17,"removed":true}"#.utf8),
                template: nil, renamed: ["old": "arrowSize"], retired: ["removed"])
            let values = try UpdateConfig.object(migrated ?? Data())
            try check(values["arrowSize"] as? Int == 17 && values["old"] == nil && values["removed"] == nil, "explicit migrations")

            let data = try Data(contentsOf: URL(fileURLWithPath: archive))
            let hash = "sha256:" + SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
            try check(!MacRelease.verified(data, digest: "sha256:bad"), "digest mismatch")
            let app = root.appendingPathComponent("FluidCursor.app", isDirectory: true)
            try fm.createDirectory(at: app, withIntermediateDirectories: false)
            let marker = app.appendingPathComponent("old")
            try Data().write(to: marker)
            let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as! String
            let package = try UpdatePackage(data: data, digest: hash, version: version, destination: app)
            let broken = Data("{bad".utf8)
            try broken.write(to: config)
            do {
                try package.install(config: config)
                throw UpdateFailure("invalid config accepted")
            } catch let failure as UpdateFailure { throw failure }
            catch { }
            let afterFailure = try Data(contentsOf: config)
            try check(afterFailure == broken && fm.fileExists(atPath: marker.path), "invalid JSON blocks installation")
            try original.write(to: config)
            try package.install(config: config)
            try check(fm.isExecutableFile(atPath: app.appendingPathComponent("Contents/MacOS/FluidCursor").path) &&
                      !fm.fileExists(atPath: marker.path), "atomic app swap")
            let updated = try Data(contentsOf: config)
            let obj = try UpdateConfig.object(updated)
            try check(obj["preset"] as? String == "nebula" && obj["extra"] as? String == "中文" &&
                      obj["hideSystemArrow"] as? Bool == true && obj["arrowSize"] as? Double == 21.12345,
                      "preserve legal values")
            try check(obj["trailWidth"] as? Int == 32 && obj["morphFullSpeed"] as? Int == 1220 &&
                      obj["speedTint"] as? Double == 0.8, "repair invalid values")
            let second = try UpdateConfig.merge(updated, template: nil)
            try check(second == nil, "no rewrite when unchanged")
            return 0
        } catch {
            print("FAIL \(error.localizedDescription)")
            return 1
        }
    }
}
