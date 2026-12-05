import Foundation

enum GameKind: String, CaseIterable, Identifiable {
    case gothic1
    case gothic2
    case archolos

    var id: String { rawValue }

    var folderName: String {
        switch self {
        case .gothic1: return "Gothic1"
        case .gothic2: return "Gothic2"
        case .archolos: return "Archolos"
        }
    }

    var defaultName: String {
        switch self {
        case .gothic1: return String(localized: "Gothic")
        case .gothic2: return String(localized: "Gothic II")
        case .archolos: return String(localized: "The Chronicles of Myrtana: Archolos")
        }
    }

    var world: String? {
        switch self {
        case .gothic1: return "WORLD.ZEN"
        case .gothic2: return "NEWWORLD.ZEN"
        case .archolos: return nil
        }
    }

    var modIni: String? { self == .archolos ? "TheChroniclesOfMyrtana.ini" : nil }

    func world(in folder: URL) -> String? {
        guard let ini = modIni,
              let system = GameImporter.child(of: folder, named: "System"),
              let file = GameImporter.child(of: system, named: ini),
              let text = try? String(contentsOf: file, encoding: .isoLatin1) else { return world }
        var settings = false
        for raw in text.split(whereSeparator: \.isNewline) {
            let line = raw.trimmingCharacters(in: .whitespaces)
            if line.hasPrefix("[") {
                settings = line.uppercased() == "[SETTINGS]"
            } else if settings, let equals = line.firstIndex(of: "="),
                      line[..<equals].trimmingCharacters(in: .whitespaces).uppercased() == "WORLD" {
                let value = line[line.index(after: equals)...].trimmingCharacters(in: .whitespaces)
                if !value.isEmpty { return value }
            }
        }
        return world
    }

    var needsAddon: Bool { self == .gothic2 }

    var iconName: String {
        switch self {
        case .gothic1: return "GameIconGothic1"
        case .gothic2: return "GameIconGothic2"
        case .archolos: return "GameIconArcholos"
        }
    }
}
