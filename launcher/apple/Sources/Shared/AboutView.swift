import SwiftUI

struct AboutView: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            List {
                Section {
                    VStack(spacing: 8) {
                        Text("OpenMware").font(.title2.weight(.bold))
                        Text(L("about_version", Engine.version)).font(.subheadline).foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 8)
                    .listRowBackground(Color.clear)
                }
                Section {
                    Text(L("about_body")).font(.footnote)
                }
                Section(L("about_licenses")) {
                    Text(L("about_licenses_body")).font(.footnote)
                    Text(L("about_ffmpeg")).font(.footnote).foregroundStyle(.secondary)
                }
            }
            .navigationTitle(L("about_title"))
            #if os(iOS)
            .navigationBarTitleDisplayMode(.inline)
            #endif
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { Button(L("close")) { dismiss() } }
            }
        }
        #if os(macOS)
        .frame(width: 460, height: 420)
        #endif
    }
}
