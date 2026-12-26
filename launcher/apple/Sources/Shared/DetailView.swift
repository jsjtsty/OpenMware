import SwiftUI
import UniformTypeIdentifiers

#if os(macOS)
import AppKit
#else
import UIKit
#endif

/// One game, as a grouped form: a header with the cover and the Play button (an App Store product page on iOS, a System Settings
/// pane on macOS), then the keys, the saves and the game's files.
struct DetailView: View {
    @EnvironmentObject private var store: LibraryStore
    let gameID: String

    @State private var refresh = 0
    @State private var showRename = false
    @State private var showLastRunLog = false
    @State private var newName = ""
    @State private var confirmClear = false
    @State private var confirmImport = false
    @State private var pendingImportURL: URL?
    @State private var saveMessage: String?
    @State private var confirmRemove = false
    @State private var keysDraft: KeysDraft?
    @State private var verifying = false
    @State private var verifyMessage: String?

    private var game: Game? { store.games.first { $0.id == gameID } }

    var body: some View {
        if let game {
            content(game)
        } else {
            ContentUnavailableView(L("select_game"), systemImage: "questionmark.folder") // removed
        }
    }

    private func content(_ game: Game) -> some View {
        let status = store.status(game)
        let (archiveCount, gameBytes) = store.gameBytes(game)
        let saveBytes = store.saveBytes(game)
        let keyCount = store.keyCount(game)
        let _ = refresh
        return Form {
            Section {
                Header(game: game, status: status, archives: archiveCount, saveBytes: saveBytes)
                    .listRowInsets(EdgeInsets(top: 4, leading: 4, bottom: 8, trailing: 4))
                    .listRowBackground(Color.clear)
            }

            if let hint = statusHint(status) {
                Section {
                    Label { Text(hint).font(.callout) } icon: {
                        Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(status == .incomplete ? .red : .orange)
                    }
                }
            }

            Section {
                LabeledContent(L("detail_keys"), value: keyCount > 0 ? L("add_keys_ok", keyCount) : L("add_keys_invalid"))
                #if os(iOS)
                Button(L("detail_keys_edit")) { openKeysEditor(game) }
                Button { verify(game) } label: {
                    HStack {
                        Text(L("detail_verify"))
                        if verifying { Spacer(); ProgressView().controlSize(.small) }
                    }
                }
                .disabled(verifying || status == .incomplete)
                #else
                HStack {
                    Button(L("detail_keys_edit")) { openKeysEditor(game) }
                    Button(L("detail_verify")) { verify(game) }.disabled(verifying || status == .incomplete)
                    if verifying { ProgressView().controlSize(.small) }
                }
                #endif
                if let verifyMessage {
                    Text(verifyMessage).font(.callout).foregroundStyle(.secondary)
                }
            } header: { Text(L("section_keys")) }

            Section(L("section_saves")) {
                LabeledContent(L("detail_save_size"), value: saveBytes > 0 ? formatBytes(saveBytes) : L("detail_no_saves"))
                #if os(iOS)
                Button(L("detail_import_saves")) { pickSaveZip(game, hasExisting: saveBytes > 0) }
                Button(L("detail_export_saves")) { exportSaves(game) }.disabled(saveBytes == 0)
                Button(L("detail_clear_saves"), role: .destructive) { confirmClear = true }.disabled(saveBytes == 0)
                #else
                HStack {
                    Button(L("detail_import_saves")) { pickSaveZip(game, hasExisting: saveBytes > 0) }
                    Button(L("detail_export_saves")) { exportSaves(game) }.disabled(saveBytes == 0)
                    Spacer()
                    Button(L("detail_clear_saves"), role: .destructive) { confirmClear = true }.disabled(saveBytes == 0)
                }
                #endif
                if let saveMessage {
                    Text(saveMessage).font(.callout).foregroundStyle(.secondary)
                }
            }

            Section {
                LabeledContent(L("detail_size"), value: formatBytes(gameBytes))
                LabeledContent(L("detail_archives"), value: "\(archiveCount)")
                #if os(iOS)
                Button(L("detail_rename")) { newName = game.name; showRename = true }
                if game.storage.documentsFolder == nil {
                    Button(L("detail_remove"), role: .destructive) { confirmRemove = true }
                }
                #else
                HStack {
                    Button(L("detail_reveal")) { NSWorkspace.shared.activateFileViewerSelecting([store.folder(game)]) }
                    Button(L("detail_rename")) { newName = game.name; showRename = true }
                    Spacer()
                    Button(L("detail_remove"), role: .destructive) { confirmRemove = true }
                }
                #endif
            } header: { Text(L("section_game")) } footer: {
                if let folder = game.storage.documentsFolder { Text(L("files_remove_hint", folder)) }
            }
        }
        .groupedFormStyle()
        .navigationTitle(game.name)
        #if os(iOS)
        .navigationBarTitleDisplayMode(.inline)
        #endif
        .sheet(isPresented: $showLastRunLog) { LastRunLogSheet(log: store.lastRunLog(game)) }
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Menu {
                    Button { showLastRunLog = true } label: { Label(L("view_last_run_log"), systemImage: "terminal") }
                    Button { newName = game.name; showRename = true } label: { Label(L("detail_rename"), systemImage: "pencil") }
                } label: {
                    Image(systemName: "ellipsis.circle")
                }
            }
        }
        .sheet(item: $keysDraft) { draft in
            KeysEditor(draft: draft) { text in
                let n = store.setKeys(game, text: text)
                verifyMessage = L("add_keys_ok", n)
                refresh += 1
            }
        }
        .alert(L("detail_rename"), isPresented: $showRename) {
            TextField(L("add_name_label"), text: $newName)
            Button(L("save")) { store.rename(game, to: newName) }
            Button(L("cancel"), role: .cancel) {}
        }
        .confirmationDialog(L("confirm_import_saves", game.name), isPresented: $confirmImport, titleVisibility: .visible) {
            Button(L("detail_import_saves"), role: .destructive) {
                if let url = pendingImportURL {
                    pendingImportURL = nil
                    runImport(game, url: url)
                }
            }
        }
        .confirmationDialog(L("confirm_clear_saves", game.name), isPresented: $confirmClear, titleVisibility: .visible) {
            Button(L("detail_clear_saves"), role: .destructive) { store.clearSaves(game); refresh += 1 }
        }
        .confirmationDialog(L("confirm_remove", game.name), isPresented: $confirmRemove, titleVisibility: .visible) {
            Button(L("detail_remove"), role: .destructive) { store.remove(game) }
        }
    }

    private func statusHint(_ status: GameStatus) -> String? {
        switch status {
        case .keysMissing: return L("cannot_play_keys")
        case .incomplete: return L("cannot_play_incomplete")
        case .ready: return nil
        }
    }

    private func openKeysEditor(_ game: Game) {
        keysDraft = KeysDraft(text: store.readText(store.keysURL(game)).trimmingCharacters(in: .whitespacesAndNewlines))
    }

    /// Opens the archives with the keys in a background task and reports the result.
    private func verify(_ game: Game) {
        verifying = true
        verifyMessage = nil
        guard let access = store.openGameFolder(game) else {
            verifying = false
            verifyMessage = L("error_folder_unavailable")
            return
        }
        let keys = store.keysURL(game)
        Task.detached {
            let result = Engine.probe(gameDir: access.url, keys: keys)
            access.stop()
            await MainActor.run {
                verifying = false
                verifyMessage = result.ok ? L("verify_ok", result.archives) : L("verify_failed", result.message)
            }
        }
    }

    private func pickSaveZip(_ game: Game, hasExisting: Bool) {
        let handlePick: (URL) -> Void = { url in
            if hasExisting {
                pendingImportURL = url
                confirmImport = true
            } else {
                runImport(game, url: url)
            }
        }
        #if os(macOS)
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.zip]
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        if panel.runModal() == .OK, let url = panel.url {
            handlePick(url)
        }
        #else
        DocumentPicker.present(types: [.zip], onPick: handlePick)
        #endif
    }

    private func runImport(_ game: Game, url: URL) {
        do {
            let count = try store.importSaves(game, from: url)
            saveMessage = L("detail_import_saves_ok", count)
            refresh += 1
        } catch {
            saveMessage = L("detail_import_saves_failed", error.localizedDescription)
        }
    }

    private func exportSaves(_ game: Game) {
        guard let zip = store.exportSaves(game) else { return }
        #if os(macOS)
        let panel = NSSavePanel()
        panel.nameFieldStringValue = zip.lastPathComponent
        panel.allowedContentTypes = [.zip]
        if panel.runModal() == .OK, let dest = panel.url {
            try? FileManager.default.removeItem(at: dest)
            try? FileManager.default.copyItem(at: zip, to: dest)
        }
        #else
        let controller = UIActivityViewController(activityItems: [zip], applicationActivities: nil)
        let scene = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }.first
        if let top = scene?.windows.first(where: \.isKeyWindow)?.rootViewController {
            var presenter = top
            while let next = presenter.presentedViewController { presenter = next }
            controller.popoverPresentationController?.sourceView = presenter.view
            presenter.present(controller, animated: true)
        }
        #endif
    }
}

/// The top of the game page: cover, name, state and Play; below it the numbers.
private struct Header: View {
    @EnvironmentObject private var store: LibraryStore
    #if os(iOS)
    @Environment(\.horizontalSizeClass) private var sizeClass
    #endif
    let game: Game
    let status: GameStatus
    let archives: Int
    let saveBytes: Int64

    private var lastPlayed: String { game.lastPlayedAt?.formatted(date: .abbreviated, time: .omitted) ?? L("never_played") }
    private var playTime: String { game.playSeconds > 0 ? formatDuration(game.playSeconds) : L("never_played") }

    #if os(macOS)
    var body: some View {
        let playing = store.playing == game.id
        VStack(alignment: .leading, spacing: 16) {
            HStack(alignment: .center, spacing: 20) {
                Cover(game: game, size: 104)
                    .shadow(color: .black.opacity(0.25), radius: 10, y: 4)
                VStack(alignment: .leading, spacing: 8) {
                    Text(game.name).font(.system(size: 26, weight: .bold)).lineLimit(2)
                    HStack(spacing: 8) {
                        StatusBadge(status: status)
                        if let played = game.lastPlayedAt {
                            Text(L("last_played", played.formatted(date: .abbreviated, time: .shortened)))
                                .font(.callout).foregroundStyle(.secondary)
                        }
                    }
                    HStack(spacing: 10) {
                        if playing {
                            Button(L("stop")) { store.stop() }
                                .controlSize(.large)
                                .keyboardShortcut(".", modifiers: .command)
                        } else {
                            Button { store.play(game) } label: {
                                Label(L("play"), systemImage: "play.fill").frame(minWidth: 110)
                            }
                            .buttonStyle(.borderedProminent)
                            .controlSize(.large)
                            .keyboardShortcut(.defaultAction)
                            .disabled(status != .ready || store.playing != nil)
                        }
                    }
                    .padding(.top, 2)
                }
                Spacer(minLength: 0)
            }
            HStack(spacing: 28) {
                Stat(title: L("detail_play_time"), value: playTime)
                Stat(title: L("detail_archives"), value: "\(archives)")
                Stat(title: L("section_saves"), value: saveBytes > 0 ? formatBytes(saveBytes) : L("detail_no_saves"))
            }
        }
        .padding(.vertical, 6)
    }
    #else
    var body: some View {
        let playing = store.playing == game.id
        let cover: CGFloat = sizeClass == .regular ? 128 : 104
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .top, spacing: 16) {
                Cover(game: game, size: cover)
                    .overlay(RoundedRectangle(cornerRadius: cover * 0.22, style: .continuous).strokeBorder(.quaternary, lineWidth: 0.5))
                VStack(alignment: .leading, spacing: 4) {
                    Text(game.name).font(.title2.weight(.bold)).lineLimit(2)
                    Text(StatusStyle(status, playing: playing).text).font(.subheadline)
                        .foregroundStyle(StatusStyle(status, playing: playing).color)
                    Spacer(minLength: 10)
                    Button { store.play(game) } label: {
                        HStack(spacing: 6) {
                            if playing { ProgressView() }
                            Text(playing ? L("playing") : L("play")).fontWeight(.semibold)
                        }
                        .padding(.horizontal, 10)
                    }
                    .buttonStyle(.borderedProminent)
                    .buttonBorderShape(.capsule)
                    .disabled(status != .ready || store.playing != nil)
                }
                .frame(minHeight: cover, alignment: .topLeading)
                Spacer(minLength: 0)
            }

            Divider()

            HStack(spacing: 0) {
                Fact(title: L("detail_play_time"), value: playTime)
                Divider().frame(height: 30)
                Fact(title: L("detail_last_played"), value: lastPlayed)
                Divider().frame(height: 30)
                Fact(title: L("detail_archives"), value: "\(archives)")
            }
        }
    }
    #endif
}


private struct LastRunLogSheet: View {
    let log: String
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                Text(log.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty ? L("no_last_run_log") : log)
                    .font(.system(.caption, design: .monospaced))
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding()
                    .textSelection(.enabled)
            }
            .navigationTitle(L("last_run_log"))
            .toolbar {
                if !log.isEmpty {
                    ToolbarItem(placement: .cancellationAction) {
                        Button(L("copy_log")) {
                            #if os(macOS)
                            NSPasteboard.general.clearContents()
                            NSPasteboard.general.setString(log, forType: .string)
                            #else
                            UIPasteboard.general.string = log
                            #endif
                        }
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(L("log_done")) { dismiss() }
                }
            }
        }
        #if os(macOS)
        .frame(minWidth: 560, minHeight: 380)
        #endif
    }
}
