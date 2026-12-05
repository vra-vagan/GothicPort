import SwiftUI

enum LauncherTab: Hashable {
    case games
    case mods
    case settings
}

struct LauncherView: View {
    let library: GameLibrary
    @State private var tab: LauncherTab = .games
    @Environment(\.scenePhase) private var scenePhase

    var body: some View {
        tabs()
            .safeAreaInset(edge: .bottom, spacing: 0) {
                FloatingTabBar(tab: $tab)
            }
        .environment(library)
        .onChange(of: scenePhase) { _, phase in
            if phase == .active { library.refresh() }
        }
    }

    private func tabs() -> some View {
        TabView(selection: $tab) {
            Tab("Games", systemImage: "square.grid.2x2", value: LauncherTab.games) {
                GamesView(library: library)
                    .toolbar(.hidden, for: .tabBar)
            }
            Tab("Mods", systemImage: "puzzlepiece.extension", value: LauncherTab.mods) {
                ModsView()
                    .toolbar(.hidden, for: .tabBar)
            }
            Tab("Settings", systemImage: "gearshape", value: LauncherTab.settings) {
                SettingsView()
                    .toolbar(.hidden, for: .tabBar)
            }
        }
    }
}

struct ModsView: View {
    var body: some View {
        NavigationStack {
            VStack(alignment: .leading, spacing: 0) {
                PageHeader(title: "Mods")
                    .padding(.horizontal, 20)
                    .padding(.top, 16)
                ContentUnavailableView {
                    Label("Mods are coming", systemImage: "puzzlepiece.extension")
                } description: {
                    Text("Here you will download, enable and remove mods for each game.")
                }
                .macCentered()
            }
            .macPage()
            .launcherPage()
            .navigationTitle("Mods")
            .toolbar(.hidden, for: .navigationBar)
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
