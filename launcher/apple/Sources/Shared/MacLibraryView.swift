#if os(macOS)
import SwiftUI

/// The macOS window: the games in a sidebar, the selected one on the right (iOS keeps its own LibraryView).
struct MacLibraryView: View {
    @EnvironmentObject private var store: LibraryStore
    @State private var selection: String?
    @State private var showAdd = false
    @State private var showAbout = false

    var body: some View {
        NavigationSplitView {
            List(selection: $selection) {
                Section(L("games")) {
                    ForEach(store.games) { game in
                        SidebarRow(game: game).tag(game.id)
                    }
                }
            }
            .listStyle(.sidebar)
            .navigationSplitViewColumnWidth(min: 210, ideal: 240, max: 320)
            .overlay {
                if store.games.isEmpty {
                    Text(L("empty_title")).font(.callout).foregroundStyle(.secondary)
                }
            }
            .safeAreaInset(edge: .bottom, spacing: 0) {
                Button { showAdd = true } label: {
                    Label(L("add_game"), systemImage: "plus.circle")
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                .buttonStyle(.plain)
                .foregroundStyle(.secondary)
                .padding(.horizontal, 14).padding(.vertical, 10)
            }
        } detail: {
            if let id = selection, store.games.contains(where: { $0.id == id }) {
                DetailView(gameID: id)
                    .id(id)
            } else if store.games.isEmpty {
                EmptyLibrary { showAdd = true }
            } else {
                ContentUnavailableView(L("select_game"), systemImage: "gamecontroller")
            }
        }
        .navigationTitle(L("library_title"))
        .onChange(of: store.games.map(\.id), initial: true) { _, ids in
            if selection == nil || !ids.contains(selection ?? "") { selection = ids.first }
        }
        .toolbar {
            ToolbarItemGroup {
                Button { showAdd = true } label: { Label(L("add_game"), systemImage: "plus") }
                    .help(L("add_game"))
                Button { showAbout = true } label: { Label(L("menu_about"), systemImage: "info.circle") }
                    .help(L("menu_about"))
            }
        }
        .sheet(isPresented: $showAdd) {
            AddGameView { id in selection = id }
                .frame(minWidth: 480, minHeight: 560)
        }
        .sheet(isPresented: $showAbout) { AboutView() }
        .alert(L("error_title"), isPresented: Binding(get: { store.lastError != nil }, set: { if !$0 { store.lastError = nil } })) {
            Button(L("ok"), role: .cancel) {}
        } message: {
            Text(store.lastError ?? "")
        }
    }
}

private struct SidebarRow: View {
    @EnvironmentObject private var store: LibraryStore
    let game: Game

    var body: some View {
        let style = StatusStyle(store.status(game), playing: store.playing == game.id)
        HStack(spacing: 10) {
            Cover(game: game, size: 30)
            VStack(alignment: .leading, spacing: 1) {
                Text(game.name).lineLimit(1)
                HStack(spacing: 5) {
                    Circle().fill(style.color).frame(width: 6, height: 6)
                    Text(style.text).font(.caption).foregroundStyle(.secondary)
                }
            }
        }
        .padding(.vertical, 2)
    }
}

/// Nothing added yet: explain what the engine needs.
private struct EmptyLibrary: View {
    let onAdd: () -> Void

    var body: some View {
        VStack(spacing: 14) {
            Image(systemName: "gamecontroller").font(.system(size: 52, weight: .light)).foregroundStyle(.secondary)
            Text(L("empty_title")).font(.title2.weight(.semibold))
            Text(L("empty_body")).multilineTextAlignment(.center).foregroundStyle(.secondary).frame(maxWidth: 420)
            Button(action: onAdd) { Label(L("add_game"), systemImage: "plus") }
                .buttonStyle(.borderedProminent).controlSize(.large)
                .padding(.top, 4)
        }
        .padding(32)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}
#endif
