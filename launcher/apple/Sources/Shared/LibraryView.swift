#if os(iOS)
import SwiftUI

/// The iOS library: the games in a sidebar (iPad) or a list that pushes the game page (iPhone). Games are not added through
/// a picker: they are folders the user puts into "On My iPad/iPhone › OpenMware" with the Files app (see
/// LibraryStore.syncDocuments); keys are set in each game's page.
struct LibraryView: View {
    @EnvironmentObject private var store: LibraryStore
    @Environment(\.scenePhase) private var scenePhase
    @Environment(\.horizontalSizeClass) private var sizeClass
    @State private var selection: String?
    @State private var showAbout = false

    var body: some View {
        NavigationSplitView {
            List(selection: $selection) {
                if !store.games.isEmpty {
                    Section(L("games")) {
                        ForEach(store.games) { game in
                            NavigationLink(value: game.id) { GameRow(game: game) }
                        }
                    }
                }
            }
            .overlay {
                if store.games.isEmpty && sizeClass == .compact { EmptyLibrary() }
            }
            .refreshable { store.syncDocuments() }
            .safeAreaInset(edge: .bottom, spacing: 0) {
                if !store.games.isEmpty {
                    Text(L("files_more_hint"))
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .multilineTextAlignment(.center)
                        .padding(.horizontal, 24)
                        .padding(.vertical, 10)
                        .frame(maxWidth: .infinity)
                        .background(.bar)
                }
            }
            .navigationTitle(L("library_title"))
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Menu {
                        Button { store.syncDocuments() } label: { Label(L("files_refresh"), systemImage: "arrow.clockwise") }
                        Button { openFilesApp() } label: { Label(L("files_open"), systemImage: "folder") }
                        Divider()
                        Button { showAbout = true } label: { Label(L("menu_about"), systemImage: "info.circle") }
                    } label: {
                        Image(systemName: "ellipsis.circle")
                    }
                }
            }
        } detail: {
            NavigationStack {
                if let id = selection, store.games.contains(where: { $0.id == id }) {
                    DetailView(gameID: id).id(id)
                } else if store.games.isEmpty {
                    EmptyLibrary()
                } else {
                    ContentUnavailableView(L("select_game"), systemImage: "gamecontroller")
                }
            }
        }
        .onChange(of: store.games.map(\.id), initial: true) { _, ids in
            if let id = selection, !ids.contains(id) { selection = nil } // its folder is gone
            // Side by side there is room for the game page from the start; on an iPhone the list comes first.
            if selection == nil, sizeClass == .regular { selection = ids.first }
        }
        .onChange(of: scenePhase) { _, phase in if phase == .active { store.syncDocuments() } } // back from the Files app
        .sheet(isPresented: $showAbout) { AboutView() }
        .alert(L("error_title"), isPresented: Binding(get: { store.lastError != nil }, set: { if !$0 { store.lastError = nil } })) {
            Button(L("ok"), role: .cancel) {}
        } message: {
            Text(store.lastError ?? "")
        }
    }
}

/// A row of the library: the cover, the name, and the state.
private struct GameRow: View {
    @EnvironmentObject private var store: LibraryStore
    let game: Game
    @State private var status: GameStatus = .ready

    var body: some View {
        let style = StatusStyle(status, playing: store.playing == game.id)
        HStack(spacing: 12) {
            Cover(game: game, size: 44)
            VStack(alignment: .leading, spacing: 2) {
                Text(game.name).font(.body).lineLimit(1)
                HStack(spacing: 5) {
                    Circle().fill(style.color).frame(width: 7, height: 7)
                    Text(style.text).font(.footnote).foregroundStyle(.secondary)
                }
            }
        }
        .padding(.vertical, 2)
        .task(id: game) { status = store.status(game) }
    }
}

/// Nothing found in Documents: explain where the game goes.
private struct EmptyLibrary: View {
    var body: some View {
        ContentUnavailableView {
            Label(L("empty_title"), systemImage: "gamecontroller")
        } description: {
            Text(L("files_howto"))
        } actions: {
            Button { openFilesApp() } label: { Text(L("files_open")) }
                .buttonStyle(.borderedProminent)
                .buttonBorderShape(.capsule)
        }
    }
}

/// Opens the Files app at this app's folder (On My iPad > OpenMware).
@MainActor
func openFilesApp() {
    if let url = URL(string: "shareddocuments://" + LibraryStore.documents.path) { UIApplication.shared.open(url) }
}
#endif
