import AppKit

final class MacUpdater {
    enum State {
        case idle, checking, downloading, ready
        var title: String {
            switch self {
            case .idle: return "检查更新"
            case .checking: return "正在检查更新…"
            case .downloading: return "正在下载更新…"
            case .ready: return "更新并重启"
            }
        }
        var enabled: Bool { self == .idle || self == .ready }
    }

    private(set) var state = State.idle { didSet { onChange?(state) } }
    var onChange: ((State) -> Void)?
    private var pending: UpdatePackage?
    private let app = Bundle.main.bundleURL
    private let local = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String

    func select() {
        if state == .ready { restart() }
        else if state == .idle { check() }
    }

    private static func fetch(_ url: URL, limit: Int) async throws -> Data {
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 90)
        request.setValue("FluidCursor-macOS", forHTTPHeaderField: "User-Agent")
        let (file, response) = try await URLSession.shared.download(for: request)
        defer { try? FileManager.default.removeItem(at: file) }
        guard let http = response as? HTTPURLResponse, http.statusCode == 200, http.url?.scheme == "https",
              let size = try file.resourceValues(forKeys: [.fileSizeKey]).fileSize, size <= limit else {
            throw UpdateFailure("GitHub 请求失败或更新包过大。")
        }
        return try Data(contentsOf: file)
    }

    private func check() {
        guard state == .idle, let local = local else { return }
        state = .checking
        Task { @MainActor in
            defer {
                if self.pending == nil { self.state = .idle }
            }
            do {
                let api = URL(string: "https://api.github.com/repos/lyfiiu/FluidCursor/releases/latest")!
                let metadata = try await Self.fetch(api, limit: 2 << 20)
                let release = try JSONDecoder().decode(MacRelease.self, from: metadata)
                let tag = release.tag_name
                guard !release.draft, !release.prerelease, MacRelease.newer(tag, than: local) else {
                    self.alert("已是最新版本（v\(local)）。")
                    return
                }
                guard let asset = release.assets.first(where: { $0.name == MacRelease.archive }),
                      let digest = asset.digest, asset.size > 0, asset.size <= 64 << 20,
                      let url = URL(string: "https://github.com/lyfiiu/FluidCursor/releases/download/\(tag)/\(MacRelease.archive)")
                    else { throw UpdateFailure("未找到可校验的 macOS 通用更新包。") }
                self.state = .downloading
                let data = try await Self.fetch(url, limit: asset.size)
                let destination = self.app
                self.pending = try await Task.detached(priority: .utility) {
                    try UpdatePackage(data: data, digest: digest, version: String(tag.dropFirst()), destination: destination)
                }.value
                self.state = .ready
                self.alert("已下载并校验 FluidCursor \(tag)，请在菜单栏点击「更新并重启」完成升级。")
            } catch {
                self.report(error)
                self.alert("检查或下载更新失败。\n" + error.localizedDescription)
            }
        }
    }

    private func alert(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "FluidCursor"
        alert.informativeText = message
        alert.runModal()
    }

    private func report(_ error: Error) {
        NSLog("FluidCursor update: %@", error.localizedDescription)
    }

    private func restart() {
        guard let package = pending else { return }
        do {
            try package.install(config: ConfigStore.fileURL)
            pending = nil
        } catch {
            report(error)
            alert("更新未完成。\n" + error.localizedDescription)
            return
        }
        // Wait for AppKit to finish cleanup. Pass the path as an argument, never as shell code.
        let helper = Process()
        helper.executableURL = URL(fileURLWithPath: "/bin/sh")
        helper.arguments = ["-c", #"while kill -0 "$1" 2>/dev/null; do sleep 0.2; done; exec /usr/bin/open "$2""#,
                            "FluidCursor", String(getpid()), app.path]
        do { try helper.run() }
        catch { alert("更新已安装，请在退出后手动打开 FluidCursor。") }
        NSApp.terminate(nil)
    }

    func finish() {
        pending = nil
    }
}
