import Foundation
import CryptoKit
import Darwin

struct UpdateFailure: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

struct MacRelease: Decodable {
    struct Asset: Decodable {
        let name: String
        let size: Int
        let digest: String?
    }
    let tag_name: String
    let draft: Bool
    let prerelease: Bool
    let assets: [Asset]

    static let archive = "FluidCursor-macos-universal.zip"
    static func newer(_ tag: String, than local: String) -> Bool {
        func parts(_ value: String) -> [Int]? {
            let fields = value.split(separator: ".", omittingEmptySubsequences: false)
            guard fields.count == 3, fields.allSatisfy({ !$0.isEmpty && $0.allSatisfy { $0.isASCII && $0.isNumber } })
                else { return nil }
            let numbers = fields.compactMap { Int($0) }
            return numbers.count == 3 ? numbers : nil
        }
        guard tag.first == "v", let next = parts(String(tag.dropFirst())), let current = parts(local)
            else { return false }
        return current.lexicographicallyPrecedes(next)
    }

    static func verified(_ data: Data, digest: String) -> Bool {
        let hex = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
        return "sha256:" + hex == digest.lowercased()
    }
}

final class UpdatePackage {
    private let directory: URL
    private let candidate: URL
    private let destination: URL
    private let version: String
    private let originalID: UInt64
    private var preserveBackup = false

    private static func directoryID(_ url: URL) throws -> UInt64 {
        let attrs = try FileManager.default.attributesOfItem(atPath: url.path)
        guard attrs[.type] as? FileAttributeType == .typeDirectory,
              let inode = attrs[.systemFileNumber] as? NSNumber else {
            throw UpdateFailure("应用目录不可用。")
        }
        return inode.uint64Value
    }
    private let fm = FileManager.default

    private static func run(_ executable: String, _ args: [String]) throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: executable)
        process.arguments = args
        try process.run()
        process.waitUntilExit()
        guard process.terminationStatus == 0 else { throw UpdateFailure("解包或签名验证失败。") }
    }

    init(data: Data, digest: String, version: String, destination: URL) throws {
        guard MacRelease.verified(data, digest: digest) else { throw UpdateFailure("更新包 SHA-256 校验失败。") }
        self.version = version
        self.destination = destination
        originalID = try Self.directoryID(destination)
        let parent = destination.deletingLastPathComponent()
        directory = parent.appendingPathComponent(".FluidCursor-update-" + UUID().uuidString, isDirectory: true)
        candidate = directory.appendingPathComponent("FluidCursor.app", isDirectory: true)
        guard destination.pathExtension == "app", fm.isWritableFile(atPath: parent.path),
              !destination.path.contains("/AppTranslocation/") else {
            throw UpdateFailure("请将 FluidCursor 移至可写的应用程序目录后重试。")
        }
        try fm.createDirectory(at: directory, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        do {
            let zip = directory.appendingPathComponent("release.zip")
            try data.write(to: zip)
            try Self.run("/usr/bin/ditto", ["-x", "-k", zip.path, directory.path])
            try fm.removeItem(at: zip)
            try validate()
        } catch {
            try? fm.removeItem(at: directory)
            throw error
        }
    }

    deinit {
        if !preserveBackup { try? fm.removeItem(at: directory) }
    }

    private func validate() throws {
        let plist = candidate.appendingPathComponent("Contents/Info.plist")
        let binary = candidate.appendingPathComponent("Contents/MacOS/FluidCursor")
        guard let files = fm.enumerator(at: directory, includingPropertiesForKeys: [.isSymbolicLinkKey])
            else { throw UpdateFailure("无法读取更新包。") }
        for case let url as URL in files {
            if try url.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink == true {
                throw UpdateFailure("更新包包含不支持的符号链接。")
            }
        }
        let info = try PropertyListSerialization.propertyList(from: Data(contentsOf: plist), format: nil)
        guard let dict = info as? [String: Any],
              dict["CFBundleIdentifier"] as? String == "com.aiman.fluidcursor",
              dict["CFBundleShortVersionString"] as? String == version,
              dict["CFBundleExecutable"] as? String == "FluidCursor",
              fm.isExecutableFile(atPath: binary.path) else {
            throw UpdateFailure("应用标识或版本不匹配。")
        }
        if let minimum = dict["LSMinimumSystemVersion"] as? String {
            let v = ProcessInfo.processInfo.operatingSystemVersion
            let current = "\(v.majorVersion).\(v.minorVersion).\(v.patchVersion)"
            guard current.compare(minimum, options: .numeric) != .orderedAscending else {
                throw UpdateFailure("新版要求 macOS \(minimum) 或更高版本。")
            }
        }
        try Self.run("/usr/bin/codesign", ["--verify", "--strict", "--all-architectures", candidate.path])
    }

    private func swap() throws {
        guard renamex_np(destination.path, candidate.path, UInt32(RENAME_SWAP)) == 0 else {
            throw NSError(domain: NSPOSIXErrorDomain, code: Int(errno))
        }
    }

    // The running process keeps its mapped executable. Swap only when quitting.
    func install(config: URL) throws {
        try validate()
        guard try Self.directoryID(destination) == originalID else {
            throw UpdateFailure("应用已被其他程序替换，请重新启动。")
        }
        let source = candidate.appendingPathComponent("Contents/Resources/config.json")
        let template = fm.fileExists(atPath: source.path) ? try Data(contentsOf: source) : nil
        let original = fm.fileExists(atPath: config.path) ? try Data(contentsOf: config) : nil
        let rulesURL = candidate.appendingPathComponent("Contents/Resources/config-migrations.json")
        let rules = fm.fileExists(atPath: rulesURL.path)
            ? try JSONDecoder().decode(UpdateConfig.Rules.self, from: Data(contentsOf: rulesURL)) : nil
        let merged = try UpdateConfig.merge(original, template: template,
            renamed: rules?.renamed ?? [:], retired: rules?.retired ?? [])
        if merged != nil, let bytes = original {
            try bytes.write(to: config.appendingPathExtension(UUID().uuidString + ".bak"), options: .withoutOverwriting)
        }
        try swap()
        preserveBackup = true
        do {
            if let bytes = merged { try bytes.write(to: config, options: .atomic) }
        } catch {
            try swap()
            preserveBackup = false
            throw error
        }
    }
}
