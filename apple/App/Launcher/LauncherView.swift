import SwiftUI

struct LauncherView: View {
    let library: GameLibrary
    @Environment(\.scenePhase) private var scenePhase

    var body: some View {
        GamesView(library: library)
            .environment(library)
            .onChange(of: scenePhase) { _, phase in
                if phase == .active { library.refresh() }
            }
    }
}

struct GameSettingsView: View {
    let library: GameLibrary
    let kind: GameKind
    @State private var name: String
    @Environment(\.dismiss) private var dismiss

    init(library: GameLibrary, kind: GameKind) {
        self.library = library
        self.kind = kind
        _name = State(initialValue: library.entry(kind).name)
    }

    var body: some View {
        NavigationStack {
            Form {
                Section("Name") {
                    TextField(kind.defaultName, text: $name)
                        .submitLabel(.done)
                        .onSubmit(save)
                }
                Section("Game") {
                    LabeledContent("Version", value: version)
                    LabeledContent("Folder", value: "GothicPort › \(kind.folderName)")
                    Button("Show in Files") { library.showInFiles(kind) }
                }
            }
            .navigationTitle("Game Settings")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done", action: save)
                }
            }
        }
    }

    private var version: String {
        switch kind {
        case .gothic1: return String(localized: "Gothic")
        case .gothic2: return String(localized: "Gothic II: Night of the Raven")
        case .archolos: return String(localized: "The Chronicles of Myrtana: Archolos")
        }
    }

    private func save() {
        library.rename(kind, to: name)
        dismiss()
    }
}
