import Foundation
import SwiftUI
import ZIPFoundation

#if os(macOS)
import AppKit
#else
import UIKit
#endif

struct Access {
    let url: URL
    let stop: () -> Void
}

@MainActor
final class LibraryStore: ObservableObject {
    @Published private(set) var games: [Game] = []
    /// Id of the game that is running, if any.
    @Published private(set) var playing: String?
    @Published var lastError: String?

    private let root: URL
    private var index: URL { root.appendingPathComponent("library.json") }
    #if os(macOS)
    private var player: Process?
    private static let bookmarkCreate: URL.BookmarkCreationOptions = [.withSecurityScope]
    private static let bookmarkResolve: URL.BookmarkResolutionOptions = [.withSecurityScope]
    #else
    private static let bookmarkCreate: URL.BookmarkCreationOptions = []
    private static let bookmarkResolve: URL.BookmarkResolutionOptions = []
    #endif

    init() {
        let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        root = support.appendingPathComponent("OpenMware", isDirectory: true)
        try? FileManager.default.createDirectory(at: root.appendingPathComponent("Games"), withIntermediateDirectories: true)
        load()
        #if os(iOS)
        syncDocuments()
        #endif
    }

    /// The app's Documents folder; on iOS the Files app shows it as "On My iPad/iPhone › OpenMware".
    nonisolated static var documents: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }

    #if os(iOS)
    /// iOS library: every folder in Documents that holds script.npk is a game. The system folder picker cannot be relied on
    /// (with some re-signing tools it never hands the folder to the app), so games are put there with the Files app instead.
    /// A folder keeps its game id (derived from its name), so saves and play time come back when it is put there again;
    /// a folder that is gone drops out of the list, its saves stay in Application Support.
    func syncDocuments() {
        let fm = FileManager.default
        let readme = Self.documents.appendingPathComponent(L("files_readme_name"))
        if !fm.fileExists(atPath: readme.path) { try? L("files_readme_body").write(to: readme, atomically: true, encoding: .utf8) }
        let items = (try? fm.contentsOfDirectory(at: Self.documents, includingPropertiesForKeys: [.isDirectoryKey], options: [.skipsHiddenFiles])) ?? []
        var present = Set<String>()
        var changed = false
        for dir in items where (try? dir.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true {
            guard fm.fileExists(atPath: dir.appendingPathComponent("script.npk").path) else { continue }
            let name = dir.lastPathComponent
            present.insert(name)
            if games.contains(where: { $0.storage == .documents(folder: name) }) { continue }
            var h: UInt64 = 14695981039346656037 // FNV-1a: the same folder name gives the same id
            for b in name.utf8 { h = (h ^ UInt64(b)) &* 1099511628211 }
            let id = "doc-" + String(h, radix: 16)
            var game = Game(id: id, name: name, addedAt: Date(), lastPlayedAt: nil, playSeconds: 0, storage: .documents(folder: name))
            if let old = loadKept(id) { game = old } // put back after it had been taken out
            try? fm.createDirectory(at: dataURL(game), withIntermediateDirectories: true)
            if Keys.count(in: keysURL(game)) == 0 { // keys.txt inside the game folder, or one for all games next to the folders
                for url in [dir.appendingPathComponent("keys.txt"), Self.documents.appendingPathComponent("keys.txt")] {
                    if let text = try? String(contentsOf: url, encoding: .utf8), setKeys(game, text: text) > 0 { break }
                }
            }
            games.append(game)
            changed = true
        }
        let before = games.count
        games.removeAll { game in
            guard case .documents(let name) = game.storage, !present.contains(name) else { return false }
            keep(game)
            return true
        }
        if changed || games.count != before { save() }
    }

    /// A game whose Documents folder went away: its entry (name, play time) is kept next to its saves.
    private func keep(_ game: Game) {
        if let data = try? JSONEncoder().encode(game) { try? data.write(to: folder(game).appendingPathComponent("game.json"), options: .atomic) }
    }

    private func loadKept(_ id: String) -> Game? {
        let url = root.appendingPathComponent("Games/\(id)/game.json")
        guard let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONDecoder().decode(Game.self, from: data)
    }
    #endif

    // MARK: Paths

    func folder(_ game: Game) -> URL { root.appendingPathComponent("Games/\(game.id)", isDirectory: true) }
    func keysURL(_ game: Game) -> URL { folder(game).appendingPathComponent("keys.txt") }
    func dataURL(_ game: Game) -> URL { folder(game).appendingPathComponent("data", isDirectory: true) }
    private func copiedURL(_ game: Game) -> URL { folder(game).appendingPathComponent("game", isDirectory: true) }

    func logURL(_ game: Game) -> URL { folder(game).appendingPathComponent("last-run.log") }

    func lastRunLog(_ game: Game) -> String {
        guard let file = try? FileHandle(forReadingFrom: logURL(game)) else { return "" }
        defer { try? file.close() }
        do {
            let end = try file.seekToEnd()
            let count = min(end, 65_536)
            try file.seek(toOffset: end - count)
            return String(decoding: try file.read(upToCount: Int(count)) ?? Data(), as: UTF8.self)
        } catch { return "" }
    }

    private func appendRunError(_ message: String, to log: URL) {
        guard let file = try? FileHandle(forWritingTo: log) else { return }
        defer { try? file.close() }
        _ = try? file.seekToEnd()
        try? file.write(contentsOf: Data(("[launcher] " + message + "\n").utf8))
    }

    /// The folder with the game's .npk files. Linked games need their security scope opened; call `stop` when done.
    func openGameFolder(_ game: Game) -> Access? {
        switch game.storage {
        case .copied:
            return Access(url: copiedURL(game), stop: {})
        case .documents(let name):
            return Access(url: Self.documents.appendingPathComponent(name, isDirectory: true), stop: {})
        case .linked(let bookmark):
            var stale = false
            guard let url = try? URL(resolvingBookmarkData: bookmark, options: Self.bookmarkResolve, relativeTo: nil, bookmarkDataIsStale: &stale) else { return nil }
            let opened = url.startAccessingSecurityScopedResource()
            if stale, let fresh = try? url.bookmarkData(options: Self.bookmarkCreate, includingResourceValuesForKeys: nil, relativeTo: nil),
               let i = games.firstIndex(where: { $0.id == game.id }) {
                games[i].storage = .linked(bookmark: fresh)
                save()
            }
            return Access(url: url, stop: { if opened { url.stopAccessingSecurityScopedResource() } })
        }
    }

    func status(_ game: Game) -> GameStatus {
        guard let access = openGameFolder(game) else { return .incomplete }
        defer { access.stop() }
        let script = access.url.appendingPathComponent("script.npk")
        if !FileManager.default.fileExists(atPath: script.path) { return .incomplete }
        return Keys.count(in: keysURL(game)) == 0 ? .keysMissing : .ready
    }

    func gameBytes(_ game: Game) -> (count: Int, bytes: Int64) {
        guard let access = openGameFolder(game) else { return (0, 0) }
        defer { access.stop() }
        let files = Self.archives(in: access.url)
        return (files.count, files.reduce(0) { $0 + Self.size($1) })
    }

    func saveBytes(_ game: Game) -> Int64 {
        let e = FileManager.default.enumerator(at: dataURL(game), includingPropertiesForKeys: [.fileSizeKey])
        var total: Int64 = 0
        while let url = e?.nextObject() as? URL { total += Self.size(url) }
        return total
    }

    func keyCount(_ game: Game) -> Int { Keys.count(in: keysURL(game)) }

    // MARK: Index

    private func load() {
        guard let data = try? Data(contentsOf: index), let list = try? JSONDecoder().decode([Game].self, from: data) else { return }
        games = list.filter { FileManager.default.fileExists(atPath: folder($0).path) }
    }

    private func save() {
        if let data = try? JSONEncoder().encode(games) { try? data.write(to: index, options: .atomic) }
    }

    private func update(_ id: String, _ change: (inout Game) -> Void) {
        guard let i = games.firstIndex(where: { $0.id == id }) else { return }
        change(&games[i])
        save()
    }

    // MARK: Adding

    nonisolated static func archives(in dir: URL) -> [URL] {
        let items = (try? FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.isRegularFileKey, .fileSizeKey])) ?? []
        return items.filter { $0.pathExtension.lowercased() == "npk" }.sorted { $0.lastPathComponent < $1.lastPathComponent }
    }

    nonisolated static func size(_ url: URL) -> Int64 {
        Int64((try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0)
    }

    /// Looks into a folder from the picker. The folder's security scope is opened only while listing.
    func scan(_ url: URL) -> FolderScan {
        let opened = url.startAccessingSecurityScopedResource()
        defer { if opened { url.stopAccessingSecurityScopedResource() } }
        let files = Self.archives(in: url)
        return FolderScan(url: url, displayName: url.lastPathComponent, archives: files, totalBytes: files.reduce(0) { $0 + Self.size($1) })
    }

    func freeBytes() -> Int64 {
        let values = try? root.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        return values?.volumeAvailableCapacityForImportantUsage ?? Int64.max
    }

    /// Adds a game. With `copy`, the archives are copied into the app (`progress` reports bytes); otherwise the folder is linked.
    func add(_ scan: FolderScan, name: String, keysText: String, copy: Bool, progress: @escaping @Sendable (Int64) -> Void) async throws -> Game {
        let id = String(UUID().uuidString.prefix(8)).lowercased()
        var game = Game(id: id, name: name.isEmpty ? scan.displayName : name, addedAt: Date(), lastPlayedAt: nil, playSeconds: 0, storage: .copied)
        let dir = folder(game)
        let fm = FileManager.default
        try fm.createDirectory(at: dataURL(game), withIntermediateDirectories: true)
        do {
            if copy {
                let target = copiedURL(game)
                try fm.createDirectory(at: target, withIntermediateDirectories: true)
                let files = scan.archives
                let source = scan.url
                try await Task.detached {
                    let opened = source.startAccessingSecurityScopedResource()
                    defer { if opened { source.stopAccessingSecurityScopedResource() } }
                    var done: Int64 = 0
                    for file in files {
                        try Task.checkCancellation()
                        done = try Self.copyFile(file, to: target.appendingPathComponent(file.lastPathComponent), done: done, progress: progress)
                    }
                }.value
                game.storage = .copied
            } else {
                let opened = scan.url.startAccessingSecurityScopedResource()
                defer { if opened { scan.url.stopAccessingSecurityScopedResource() } }
                let bookmark = try scan.url.bookmarkData(options: Self.bookmarkCreate, includingResourceValuesForKeys: nil, relativeTo: nil)
                game.storage = .linked(bookmark: bookmark)
            }
            let keys = Keys.parse(keysText)
            if !keys.isEmpty { try (keys.joined(separator: "\n") + "\n").write(to: keysURL(game), atomically: true, encoding: .utf8) }
        } catch {
            try? fm.removeItem(at: dir)
            throw error
        }
        games.append(game)
        save()
        return game
    }

    nonisolated private static func copyFile(_ from: URL, to: URL, done: Int64, progress: @Sendable (Int64) -> Void) throws -> Int64 {
        let fm = FileManager.default
        try? fm.removeItem(at: to)
        fm.createFile(atPath: to.path, contents: nil)
        let input = try FileHandle(forReadingFrom: from)
        let output = try FileHandle(forWritingTo: to)
        defer { try? input.close(); try? output.close() }
        var total = done
        while true {
            try Task.checkCancellation()
            guard let chunk = try input.read(upToCount: 8 << 20), !chunk.isEmpty else { break }
            try output.write(contentsOf: chunk)
            total += Int64(chunk.count)
            progress(total)
        }
        return total
    }

    func readText(_ url: URL) -> String {
        let opened = url.startAccessingSecurityScopedResource()
        defer { if opened { url.stopAccessingSecurityScopedResource() } }
        return (try? String(contentsOf: url, encoding: .utf8)) ?? ""
    }

    // MARK: Editing

    func rename(_ game: Game, to name: String) {
        let trimmed = name.trimmingCharacters(in: .whitespaces)
        if !trimmed.isEmpty { update(game.id) { $0.name = trimmed } }
    }

    @discardableResult
    func setKeys(_ game: Game, text: String) -> Int {
        let keys = Keys.parse(text)
        if !keys.isEmpty { try? (keys.joined(separator: "\n") + "\n").write(to: keysURL(game), atomically: true, encoding: .utf8) }
        objectWillChange.send()
        return keys.count
    }

    func remove(_ game: Game) {
        try? FileManager.default.removeItem(at: folder(game))
        games.removeAll { $0.id == game.id }
        save()
    }

    func clearSaves(_ game: Game) {
        try? FileManager.default.removeItem(at: dataURL(game))
        try? FileManager.default.createDirectory(at: dataURL(game), withIntermediateDirectories: true)
        objectWillChange.send()
    }

    /// A zip of the save folder in the temporary directory (for sharing / saving).
    func exportSaves(_ game: Game) -> URL? {
        let fm = FileManager.default
        let safe = game.name.components(separatedBy: CharacterSet.alphanumerics.inverted).filter { !$0.isEmpty }.joined(separator: "_")
        let dest = fm.temporaryDirectory.appendingPathComponent("\(safe.isEmpty ? "game" : safe)-save.zip")
        try? fm.removeItem(at: dest)
        let base = dataURL(game)
        let basePath = base.standardizedFileURL.path
        let prefix = basePath.hasSuffix("/") ? basePath : basePath + "/"
        guard let archive = try? Archive(url: dest, accessMode: .create) else { return nil }
        guard let enumerator = fm.enumerator(at: base, includingPropertiesForKeys: [.isRegularFileKey]) else { return nil }
        for case let fileURL as URL in enumerator {
            if fileURL.lastPathComponent == ".DS_Store" { continue }
            guard (try? fileURL.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile) == true else { continue }
            let full = fileURL.standardizedFileURL.path
            guard full.hasPrefix(prefix) else { continue }
            let rel = String(full.dropFirst(prefix.count))
            try? archive.addEntry(with: rel, fileURL: fileURL, compressionMethod: .deflate)
        }
        return dest
    }

    /// Replaces the game's save folder with the contents of a ZIP archive.
    /// Accepts archives rooted at `data/` (e.g. `data/save/...`) or directly inside it (`save/...`).
    func importSaves(_ game: Game, from zipURL: URL) throws -> Int {
        let fm = FileManager.default
        let accessed = zipURL.startAccessingSecurityScopedResource()
        defer { if accessed { zipURL.stopAccessingSecurityScopedResource() } }

        let staging = fm.temporaryDirectory.appendingPathComponent("import-saves-\(UUID().uuidString)", isDirectory: true)
        try fm.createDirectory(at: staging, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: staging) }

        let stagingPath = staging.standardizedFileURL.path
        let stagingRoot = stagingPath.hasSuffix("/") ? stagingPath : stagingPath + "/"

        let archive = try Archive(url: zipURL, accessMode: .read)
        var count = 0
        for entry in archive where entry.type == .file {
            var raw = entry.path.replacingOccurrences(of: "\\", with: "/")
            while raw.hasPrefix("/") { raw.removeFirst() }
            if raw.isEmpty || raw.hasPrefix("__MACOSX/") || raw == ".DS_Store" || raw.hasSuffix("/.DS_Store") { continue }
            let normalized = raw.hasPrefix("data/") ? String(raw.dropFirst("data/".count)) : raw
            if normalized.isEmpty { continue }
            let target = staging.appendingPathComponent(normalized).standardizedFileURL
            guard target.path.hasPrefix(stagingRoot) else {
                throw CocoaError(.fileReadCorruptFile, userInfo: [NSLocalizedDescriptionKey: "Unsafe archive path: \(entry.path)"])
            }
            try fm.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
            _ = try archive.extract(entry, to: target)
            count += 1
        }
        guard count > 0 else {
            throw CocoaError(.fileReadCorruptFile, userInfo: [NSLocalizedDescriptionKey: "Archive contains no save files"])
        }

        let dest = dataURL(game)
        try? fm.removeItem(at: dest)
        try fm.createDirectory(at: dest.deletingLastPathComponent(), withIntermediateDirectories: true)
        try fm.moveItem(at: staging, to: dest)
        objectWillChange.send()
        return count
    }

    // MARK: Playing

    private func markPlayStarted(_ game: Game) { update(game.id) { $0.lastPlayedAt = Date() } }
    private func addPlayTime(_ id: String, _ seconds: Double) { update(id) { $0.playSeconds += seconds } }

    private var shadersURL: URL { (Bundle.main.resourceURL ?? Bundle.main.bundleURL).appendingPathComponent("shaders", isDirectory: true) }

    func stop() {
        #if os(macOS)
        player?.terminate()
        #endif
    }

    #if os(macOS)
    /// Lets the player process take the keyboard focus (it is not known to the system until it has connected).
    private static func handFocus(to pid: pid_t) {
        guard pid > 0, let app = NSRunningApplication(processIdentifier: pid) else { return }
        if #available(macOS 14.0, *) {
            NSApp.yieldActivation(to: app)
            _ = app.activate(from: NSRunningApplication.current, options: [])
        } else {
            _ = app.activate(options: [.activateIgnoringOtherApps])
        }
    }

    /// Calls `found` once the process has a window on screen, or `gone` when `timeout` seconds pass without one.
    private static func whenWindowAppears(of pid: pid_t, timeout: TimeInterval, found: @escaping () -> Void) {
        let deadline = Date().addingTimeInterval(timeout)
        func poll() {
            let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] ?? []
            if windows.contains(where: { ($0[kCGWindowOwnerPID as String] as? pid_t) == pid && ($0[kCGWindowLayer as String] as? Int) == 0 }) {
                found()
            } else if Date() < deadline {
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.1) { poll() }
            }
        }
        poll()
    }
    #endif

    func play(_ game: Game) {
        guard playing == nil else { return }
        guard let access = openGameFolder(game) else {
            lastError = L("error_folder_unavailable")
            return
        }
        playing = game.id
        markPlayStarted(game)
        let started = Date()
        let keys = keysURL(game), data = dataURL(game), shaders = shadersURL
        let log = logURL(game)
        try? Data().write(to: log, options: .atomic)
        #if os(macOS)
        do {
            player = try Engine.launchPlayer(gameDir: access.url, keys: keys, dataDir: data, shaders: shaders, log: log) { [weak self] status in
                access.stop()
                guard let self else { return }
                self.player = nil
                self.playing = nil
                self.addPlayTime(game.id, Date().timeIntervalSince(started))
                NSApp.unhide(nil)
                NSApp.activate(ignoringOtherApps: true)
                if status != 0 && status != 15 { // 15: stopped from the launcher
                    self.lastError = L("error_player_exit", Int(status)) + "\n" + String(self.lastRunLog(game).suffix(400))
                }
            }
            // The launcher steps aside while the game runs and comes back when it ends (above). macOS only lets a process
            // started from here take the keyboard focus when this app hands it over, and hiding this app makes the system
            // pick another one to activate. So the activation is yielded to the player once its window is on screen (loading
            // the game can take seconds), and again after this app has hidden. A game that fails at once never gets a
            // window, so the launcher stays.
            let pid = player?.processIdentifier ?? 0
            Self.whenWindowAppears(of: pid, timeout: 30) { [weak self] in
                guard self?.playing == game.id else { return }
                Self.handFocus(to: pid)
                NSApp.hide(nil)
                for delay in [0.1, 0.4] {
                    DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
                        if self?.playing == game.id { Self.handFocus(to: pid) }
                    }
                }
            }
        } catch {
            access.stop()
            playing = nil
            appendRunError(error.localizedDescription, to: log)
            lastError = error.localizedDescription
        }
        #else
        Task { @MainActor [weak self] in
            let error = await Engine.run(gameDir: access.url, keys: keys, dataDir: data, shaders: shaders, log: log)
            access.stop()
            guard let self else { return }
            self.playing = nil
            self.addPlayTime(game.id, Date().timeIntervalSince(started))
            if let error {
                self.appendRunError(error, to: log)
                self.lastError = error
            }
        }
        #endif
    }
}
