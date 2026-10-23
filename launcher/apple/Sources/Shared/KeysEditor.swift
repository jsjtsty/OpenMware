import SwiftUI
import UniformTypeIdentifiers

#if os(macOS)
import AppKit
#else
import UIKit
#endif

/// The keys a game's editor starts with (an item, so that the sheet is built with this text and not with an older one).
struct KeysDraft: Identifiable {
    let id = UUID()
    let text: String
}

/// Type, paste or import the keys (it starts with the current ones); saving replaces the game's keys.txt.
struct KeysEditor: View {
    let onSave: (String) -> Void
    @Environment(\.dismiss) private var dismiss
    @EnvironmentObject private var store: LibraryStore
    @State private var text: String
    @State private var importing = false

    init(draft: KeysDraft, onSave: @escaping (String) -> Void) {
        _text = State(initialValue: draft.text)
        self.onSave = onSave
    }

    private var count: Int { Keys.parse(text).count }
    private var isEmpty: Bool { text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty }
    private var summary: String { isEmpty ? L("keys_editor_hint") : count > 0 ? L("add_keys_ok", count) : L("add_keys_invalid") }

    private func paste() {
        #if os(macOS)
        text = NSPasteboard.general.string(forType: .string) ?? ""
        #else
        text = UIPasteboard.general.string ?? ""
        #endif
    }

    private func save() {
        onSave(text)
        dismiss()
    }

    var body: some View {
        content
            .fileImporter(isPresented: $importing, allowedContentTypes: [.plainText, .data]) { result in
                if case .success(let url) = result { text = store.readText(url) }
            }
    }

    #if os(macOS)
    private var content: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(L("section_keys")).font(.headline)
            Text(summary)
                .font(.callout)
                .foregroundStyle(isEmpty || count > 0 ? Color.secondary : Color.red)
            TextEditor(text: $text)
                .font(.system(size: 12, design: .monospaced))
                .scrollContentBackground(.hidden)
                .padding(6)
                .background(Color(nsColor: .textBackgroundColor), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(.quaternary))
                .autocorrectionDisabledCompat()
            HStack {
                Button(L("keys_paste_clipboard")) { paste() }
                Button(L("keys_import_file")) { importing = true }
                Spacer()
                Button(L("cancel"), role: .cancel) { dismiss() }.keyboardShortcut(.cancelAction)
                Button(L("save")) { save() }.keyboardShortcut(.defaultAction).disabled(count == 0)
            }
        }
        .padding(20)
        .frame(width: 540, height: 360)
    }
    #else
    private var content: some View {
        NavigationStack {
            Form {
                Section {
                    TextEditor(text: $text)
                        .font(.system(.caption, design: .monospaced))
                        .frame(minHeight: 160)
                        .autocorrectionDisabledCompat()
                } footer: {
                    Text(summary)
                }
                Section {
                    Button(L("keys_paste_clipboard")) { paste() }
                    Button(L("keys_import_file")) { importing = true }
                }
            }
            .navigationTitle(L("section_keys"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button(L("cancel")) { dismiss() } }
                ToolbarItem(placement: .confirmationAction) { Button(L("save")) { save() }.disabled(count == 0) }
            }
        }
    }
    #endif
}
