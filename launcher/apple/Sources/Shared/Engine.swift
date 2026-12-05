import Foundation

#if os(iOS)
import UIKit
#endif

struct ProbeResult {
    var ok: Bool
    var archives: Int
    var message: String
}

/// The engine, reached through libmware (include/mware/mware.h). On macOS the game itself runs in the bundled
/// `openmware-player` process; on iOS there are no child processes, so the library plays in this process.
enum Engine {
    static var version: String { String(cString: mw_version()) }

    /// Opens the archives with the keys to see whether they are good, without starting the game.
    static func probe(gameDir: URL, keys: URL) -> ProbeResult {
        var r = mw_probe_result()
        let ok = mw_probe(gameDir.path, keys.path, &r) != 0
        let message = withUnsafeBytes(of: &r.message) { raw -> String in
            String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
        }
        return ProbeResult(ok: ok, archives: Int(r.archives), message: message)
    }

    #if os(macOS)
    static func launchPlayer(gameDir: URL, keys: URL, dataDir: URL, shaders: URL, log: URL,
                             onExit: @escaping @MainActor (Int32) -> Void) throws -> Process {
        guard let exe = Bundle.main.executableURL?.deletingLastPathComponent().appendingPathComponent("openmware-player") else {
            throw CocoaError(.fileNoSuchFile)
        }
        let process = Process()
        process.executableURL = exe
        process.arguments = [gameDir.path, "--keys", keys.path, "--data-dir", dataDir.path, "--shaders", shaders.path]
        if let handle = try? FileHandle(forWritingTo: log) {
            process.standardOutput = handle
            process.standardError = handle
        }
        process.terminationHandler = { finished in
            let status = finished.terminationStatus
            Task { @MainActor in onExit(status) }
        }
        try process.run()
        return process
    }
    #else
    @MainActor
    static func run(gameDir: URL, keys: URL, dataDir: URL, shaders: URL, log: URL) async -> String? {
        guard let scene = UIApplication.shared.connectedScenes
            .compactMap({ $0 as? UIWindowScene })
            .first(where: { $0.activationState == .foregroundActive && $0.windows.contains(where: \.isKeyWindow) }),
              let launcher = scene.windows.first(where: \.isKeyWindow) else {
            return L("error_game_window_unavailable")
        }

        let launcherMask = OrientationDelegate.mask
        let launcherInteraction = launcher.isUserInteractionEnabled
        launcher.isUserInteractionEnabled = false
        OrientationDelegate.setOrientation(.landscape, in: scene)
        defer {
            launcher.makeKeyAndVisible()
            OrientationDelegate.setOrientation(launcherMask, in: scene)
            launcher.isUserInteractionEnabled = launcherInteraction
        }
        guard await waitForLandscape(in: scene, window: launcher) else {
            return L("error_game_landscape")
        }
        return await start(gameDir: gameDir, keys: keys, dataDir: dataDir, shaders: shaders, log: log, scene: scene)
    }

    @MainActor
    private static func waitForLandscape(in scene: UIWindowScene, window: UIWindow) async -> Bool {
        let clock = ContinuousClock()
        let deadline = clock.now + .seconds(3)
        var settled: UIInterfaceOrientation?
        while clock.now < deadline && !Task.isCancelled {
            let orientation = scene.effectiveGeometry.interfaceOrientation
            let bounds = window.bounds
            let ready = scene.activationState == .foregroundActive && window.isKeyWindow &&
                orientation.isLandscape && bounds.width > bounds.height &&
                window.rootViewController?.transitionCoordinator == nil
            if ready && settled == orientation { return true }
            settled = ready ? orientation : nil
            try? await Task.sleep(for: .milliseconds(50))
        }
        return false
    }

    private final class SessionCompletion {
        let continuation: CheckedContinuation<String?, Never>

        init(_ continuation: CheckedContinuation<String?, Never>) {
            self.continuation = continuation
        }
    }

    @MainActor
    private static func start(gameDir: URL, keys: URL, dataDir: URL, shaders: URL, log: URL, scene: UIWindowScene) async -> String? {
        await withCheckedContinuation { continuation in
            var error = [CChar](repeating: 0, count: 512)
            let completion = Unmanaged.passRetained(SessionCompletion(continuation))
            let code = gameDir.path.withCString { game in
                keys.path.withCString { keyFile in
                    dataDir.path.withCString { data in
                        shaders.path.withCString { shaderDir in
                            var options = mw_options(game_dir: game, keys_file: keyFile, data_dir: data,
                                                     shaders_dir: shaderDir, window_title: nil)
                            return log.path.withCString { logPath in
                                mw_start_ios_with_log(&options, Unmanaged.passUnretained(scene).toOpaque(), { context, error in
                                    let state = Unmanaged<SessionCompletion>.fromOpaque(context!).takeRetainedValue()
                                    state.continuation.resume(returning: error.map { String(cString: $0) })
                                }, completion.toOpaque(), logPath, &error, error.count)
                            }
                        }
                    }
                }
            }
            if code != 0 {
                completion.release()
                let message = String(cString: error)
                continuation.resume(returning: message.isEmpty ? L("error_player_exit", Int(code)) : message)
            }
        }
    }
    #endif
}
