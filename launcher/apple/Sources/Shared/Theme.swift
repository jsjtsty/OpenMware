import SwiftUI

/// A generated cover (the engine ships no artwork): a rounded square with a gradient from the game's hue and its first letter.
struct Cover: View {
    let game: Game
    var size: CGFloat = 56

    var body: some View {
        let hue = game.coverHue
        RoundedRectangle(cornerRadius: size * 0.22, style: .continuous)
            .fill(LinearGradient(colors: [Color(hue: hue, saturation: 0.55, brightness: 0.85),
                                          Color(hue: hue, saturation: 0.75, brightness: 0.55)],
                                 startPoint: .topLeading, endPoint: .bottomTrailing))
            .frame(width: size, height: size)
            .overlay(Text(String(game.name.trimmingCharacters(in: .whitespaces).prefix(1)).uppercased())
                .font(.system(size: size * 0.46, weight: .bold, design: .rounded))
                .foregroundStyle(.white))
    }
}

extension GameStatus {
    var label: String {
        switch self {
        case .ready: return L("status_ready")
        case .keysMissing: return L("status_keys_missing")
        case .incomplete: return L("status_incomplete")
        }
    }

    var color: Color {
        switch self {
        case .ready: return .green
        case .keysMissing: return .orange
        case .incomplete: return .red
        }
    }
}

/// The state of a game as a word and a system color (the running game shows in the accent color).
struct StatusStyle {
    let text: String
    let color: Color

    init(_ status: GameStatus, playing: Bool = false) {
        if playing { (text, color) = (L("playing"), .accentColor) } else { (text, color) = (status.label, status.color) }
    }
}

struct StatusBadge: View {
    let status: GameStatus

    var body: some View {
        Text(status.label)
            .font(.caption.weight(.semibold))
            .padding(.horizontal, 8).padding(.vertical, 3)
            .background(status.color.opacity(0.18), in: Capsule())
            .foregroundStyle(status.color)
    }
}

/// One number of the strip under the iOS game header (like the App Store's ratings / age / size).
struct Fact: View {
    let title: String
    let value: String

    var body: some View {
        VStack(spacing: 4) {
            Text(title).font(.caption2.weight(.semibold)).foregroundStyle(.secondary).textCase(.uppercase).lineLimit(1)
            Text(value).font(.headline).foregroundStyle(.secondary).lineLimit(1).minimumScaleFactor(0.7)
        }
        .frame(maxWidth: .infinity)
        .accessibilityElement(children: .combine)
    }
}

/// A number with its caption (macOS game header).
struct Stat: View {
    let title: String
    let value: String

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title).font(.caption).foregroundStyle(.secondary)
            Text(value).font(.system(.body, design: .rounded).weight(.semibold))
        }
    }
}

extension View {
    /// The platform's standard grouped-list look for the detail and form screens.
    @ViewBuilder func groupedFormStyle() -> some View {
        #if os(macOS)
        self.formStyle(.grouped)
        #else
        self
        #endif
    }
}
