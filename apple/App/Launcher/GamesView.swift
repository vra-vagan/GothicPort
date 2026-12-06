import SwiftUI
import UniformTypeIdentifiers

struct GamesView: View {
    let library: GameLibrary
    @State private var picking: GameKind?
    @State private var pickerTypes: [UTType] = [.folder]
    @State private var showPicker = false
    @State private var settings: GameKind?
    @State private var deleting: GameKind?
    @State private var stopping: GameKind?
    @State private var showSettings = false

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    HStack(alignment: .center) {
                        PageHeader(title: "Games")
                        Button {
                            showSettings = true
                        } label: {
                            Image(systemName: "gearshape")
                                .symbolVariant(.fill)
                                .font(.system(size: 17))
                                .foregroundStyle(Color.primary)
                                .frame(width: 44, height: 44)
                                .contentShape(.circle)
                        }
                        .buttonStyle(.plain)
                        .barBackground(in: Circle())
                        .accessibilityLabel(Text("Settings"))
                    }
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: GameIconView.cell, maximum: GameIconView.cell),
                                                 spacing: 20, alignment: .top)],
                              alignment: .leading, spacing: 20) {
                        ForEach(library.games) { game in
                            GameIconView(game: game, library: library,
                                         onAdd: { add(game.kind, from: $0) },
                                         onSettings: { settings = game.kind },
                                         onDelete: { deleting = game.kind },
                                         onStop: { stopping = game.kind })
                        }
                    }
                    .padding(.leading, (GameIconView.side - GameIconView.cell) / 2)
                }
                .padding(.horizontal, 20)
                .padding(.top, 16)
                .padding(.bottom, 24)
            }
            .launcherPage()
            .navigationTitle("Games")
            .toolbar(.hidden, for: .navigationBar)
        }
        .sheet(isPresented: $showSettings) {
            SettingsView()
        }
        .fileImporter(isPresented: $showPicker, allowedContentTypes: pickerTypes) { result in
            if case .success(let url) = result, let kind = picking {
                library.chooseVoice(kind, from: url)
            }
            picking = nil
        }
        .alert(problemTitle, isPresented: problemShown, presenting: library.problem) { _ in
            Button("OK") {}
        } message: { problem in
            Text(problemMessage(problem))
        }
        .sheet(item: $settings) { kind in
            GameSettingsView(library: library, kind: kind)
        }
        .confirmationDialog(deleteTitle, isPresented: deleteShown, titleVisibility: .visible, presenting: deleting) { kind in
            if library.hasSaves(kind) {
                Button("Delete, Keep Saves", role: .destructive) { library.delete(kind, keepSaves: true) }
                Button("Delete With Saves", role: .destructive) { library.delete(kind, keepSaves: false) }
            } else {
                Button("Delete", role: .destructive) { library.delete(kind, keepSaves: false) }
            }
            Button("Cancel", role: .cancel) {}
        } message: { kind in
            Text(library.hasSaves(kind)
                 ? LocalizedStringKey("The game files will be removed from this device. Kept saves stay in the game folder in Files.")
                 : LocalizedStringKey("The game files will be removed from this device."))
        }
        .confirmationDialog("Voice language", isPresented: voiceShown, titleVisibility: .visible,
                            presenting: library.voiceChoice) { choice in
            ForEach(choice.languages, id: \.self) { language in
                Button(Locale.current.localizedString(forLanguageCode: language)?.capitalized ?? language) {
                    library.importGame(choice.kind, from: choice.picked, voice: language)
                }
            }
            Button("Cancel", role: .cancel) { library.voiceChoice = nil }
        } message: { _ in
            Text("The game has several voice sets. Only the chosen one is imported.")
        }
        .confirmationDialog("Stop importing?", isPresented: stopShown, titleVisibility: .visible, presenting: stopping) { kind in
            Button("Stop", role: .destructive) { library.cancelImport(kind) }
            Button("Continue", role: .cancel) {}
        }
        .confirmationDialog(archiveTitle, isPresented: archiveShown, titleVisibility: .visible,
                            presenting: library.archiveToRemove) { url in
            Button("Delete Archive", role: .destructive) { library.removeArchive(url) }
            Button("Keep", role: .cancel) { library.archiveToRemove = nil }
        } message: { _ in
            Text("The game is added, the archive is no longer needed.")
        }
    }

    private func add(_ kind: GameKind, from source: ImportSource) {
        picking = kind
        pickerTypes = source == .folder ? [.folder] : [.zip]
        showPicker = true
    }

    private var voiceShown: Binding<Bool> {
        Binding(get: { library.voiceChoice != nil }, set: { if !$0 { library.voiceChoice = nil } })
    }

    private var archiveShown: Binding<Bool> {
        Binding(get: { library.archiveToRemove != nil }, set: { if !$0 { library.archiveToRemove = nil } })
    }

    private var archiveTitle: String {
        guard let url = library.archiveToRemove else { return "" }
        return String(localized: "Delete “\(url.lastPathComponent)”?")
    }

    private var problemShown: Binding<Bool> {
        Binding(get: { library.problem != nil }, set: { if !$0 { library.problem = nil } })
    }

    private var deleteShown: Binding<Bool> {
        Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } })
    }

    private var stopShown: Binding<Bool> {
        Binding(get: { stopping != nil }, set: { if !$0 { stopping = nil } })
    }

    private var deleteTitle: String {
        guard let deleting else { return "" }
        return String(localized: "Delete “\(library.entry(deleting).name)”?")
    }

    private var problemTitle: String {
        switch library.problem {
        case .noSpace: return String(localized: "Not enough space")
        case .failed: return String(localized: "Import failed")
        default: return String(localized: "Cannot add the game")
        }
    }

    private func problemMessage(_ problem: LauncherProblem) -> String {
        switch problem {
        case .notAGame:
            return String(localized: "Choose the game folder itself: it contains the Data and System folders.")
        case .notAGameArchive:
            return String(localized: "The archive has no game folder with Data and System.")
        case .badArchive:
            return String(localized: "The ZIP archive cannot be read.")
        case .wrongGame(let expected, let found):
            return String(localized: "This folder contains \(found.defaultName), not \(expected.defaultName).")
        case .withoutAddon:
            return String(localized: "Gothic II needs the Night of the Raven add-on. Choose a Gothic II Gold or Night of the Raven folder.")
        case .incomplete(let check):
            switch check {
            case .noArchives: return String(localized: "The Data folder has no game archives.")
            case .noWorld: return String(localized: "The game world was not found in the Data folder.")
            case .noAddon: return String(localized: "The Night of the Raven world was not found in the Data folder.")
            case .noScripts: return String(localized: "The game scripts were not found in _work/Data/Scripts/_compiled.")
            default: return String(localized: "The game files are incomplete.")
            }
        case .noSpace(let needed):
            let size = ByteCountFormatter.string(fromByteCount: needed, countStyle: .file)
            return String(localized: "The game needs \(size) of free space on this device.")
        case .failed(let message):
            return message
        }
    }
}

struct GameIconView: View {
    let game: GameEntry
    let library: GameLibrary
    let onAdd: (ImportSource) -> Void
    let onSettings: () -> Void
    let onDelete: () -> Void
    let onStop: () -> Void

    static let side: CGFloat = 60
    static let cell: CGFloat = 84
    static let radius: CGFloat = 13.5
    static let badge: CGFloat = 34

    @State private var menuOpen = false

    var body: some View {
        VStack(spacing: 6) {
            if game.installed || game.progress != nil {
                Button(action: tap) {
                    artwork
                }
                .buttonStyle(IconPressStyle())
                .contentShape(.contextMenuPreview, RoundedRectangle(cornerRadius: Self.radius, style: .continuous))
                .contextMenu { menu }
            } else {
                artwork
                    .overlay {
                        Image(systemName: "plus")
                            .font(.system(size: 17, weight: .semibold))
                            .foregroundStyle(.white)
                            .frame(width: Self.badge, height: Self.badge)
                            .plusBadge()
                            .opacity(menuOpen ? 0 : 1)
                            .animation(.easeOut(duration: 0.15), value: menuOpen)
                            .allowsHitTesting(false)
                    }
                    .overlay {
                        AddGameButton(title: String(localized: "Add \(game.name)"), open: $menuOpen,
                                      onFolder: { onAdd(.folder) }, onZip: { onAdd(.zip) })
                    }
            }
            Text(game.activity ?? game.name)
                .font(.caption)
                .foregroundStyle(game.installed ? .primary : .secondary)
                .lineLimit(3)
                .multilineTextAlignment(.center)
                .frame(width: Self.cell)
        }
        .frame(width: Self.cell)
    }

    private var artwork: some View {
        ZStack {
            Image(game.kind.iconName)
                .resizable()
                .scaledToFill()
                .grayscale(game.installed && game.progress == nil ? 0 : 1)
                .opacity(game.installed && game.progress == nil ? 1 : 0.55)
            if let progress = game.progress {
                ProgressRing(progress: progress)
                    .frame(width: 30, height: 30)
            }
        }
        .frame(width: Self.side, height: Self.side)
        .clipShape(RoundedRectangle(cornerRadius: Self.radius, style: .continuous))
        .overlay {
            if #available(iOS 26, *) {
                GlassRim(radius: Self.radius)
            } else {
                RoundedRectangle(cornerRadius: Self.radius, style: .continuous)
                    .strokeBorder(.primary.opacity(0.08), lineWidth: 1)
            }
        }
        .background {
            ZoomAnchor(radius: Self.radius) { library.register($0, for: game.kind) }
        }
    }

    @ViewBuilder
    private var menu: some View {
        if game.progress != nil {
            Button("Stop Importing", systemImage: "xmark.circle", role: .destructive) { library.cancelImport(game.kind) }
        } else if game.installed {
            Button("Open", systemImage: "play.fill") { library.open(game.kind) }
            Button("Settings", systemImage: "gearshape") { onSettings() }
            Button("Show in Files", systemImage: "folder") { library.showInFiles(game.kind) }
            Divider()
            Button("Delete", systemImage: "trash", role: .destructive) { onDelete() }
        }
    }

    private func tap() {
        if game.progress != nil {
            onStop()
        } else {
            library.open(game.kind)
        }
    }
}

struct IconPressStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .scaleEffect(configuration.isPressed ? 0.94 : 1)
            .animation(.spring(duration: 0.2), value: configuration.isPressed)
    }
}

struct ProgressRing: View {
    let progress: Double

    var body: some View {
        ZStack {
            Circle().stroke(.white.opacity(0.3), lineWidth: 2.5)
            Circle()
                .trim(from: 0, to: max(0.02, progress))
                .stroke(.white, style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
                .rotationEffect(.degrees(-90))
                .animation(.linear(duration: 0.2), value: progress)
        }
    }
}

struct ZoomAnchor: UIViewRepresentable {
    let radius: CGFloat
    let register: (UIView) -> Void

    func makeUIView(context: Context) -> UIView {
        let view = UIView()
        view.isUserInteractionEnabled = false
        view.layer.cornerRadius = radius
        view.layer.cornerCurve = .continuous
        register(view)
        return view
    }

    func updateUIView(_ view: UIView, context: Context) {
        register(view)
    }
}

struct PageHeader: View {
    let title: LocalizedStringKey

    var body: some View {
        Text(title)
            .font(.largeTitle.bold())
            .frame(maxWidth: .infinity, alignment: .leading)
            .accessibilityAddTraits(.isHeader)
    }
}

struct GlassRim: View {
    let radius: CGFloat

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        shape.strokeBorder(
                LinearGradient(stops: [
                    .init(color: .white.opacity(0.6), location: 0),
                    .init(color: .white.opacity(0.12), location: 0.3),
                    .init(color: .white.opacity(0.0), location: 0.55),
                    .init(color: .white.opacity(0.32), location: 1),
                ], startPoint: .topLeading, endPoint: .bottomTrailing),
                lineWidth: 0.8)
            .blendMode(.plusLighter)
        .allowsHitTesting(false)
    }
}

extension View {
    @ViewBuilder
    func plusBadge() -> some View {
        if #available(iOS 26, *) {
            glassEffect(.regular, in: Circle())
                .clipShape(Circle())
        } else {
            background(.ultraThinMaterial, in: Circle())
                .environment(\.colorScheme, .dark)
        }
    }
}

struct AddGameButton: UIViewRepresentable {
    let title: String
    @Binding var open: Bool
    let onFolder: () -> Void
    let onZip: () -> Void

    final class MenuButton: UIButton {
        var onOpen: ((Bool) -> Void)?

        override func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
                                             willDisplayMenuFor configuration: UIContextMenuConfiguration,
                                             animator: UIContextMenuInteractionAnimating?) {
            super.contextMenuInteraction(interaction, willDisplayMenuFor: configuration, animator: animator)
            onOpen?(true)
        }

        override func contextMenuInteraction(_ interaction: UIContextMenuInteraction,
                                             willEndFor configuration: UIContextMenuConfiguration,
                                             animator: UIContextMenuInteractionAnimating?) {
            super.contextMenuInteraction(interaction, willEndFor: configuration, animator: animator)
            onOpen?(false)
        }
    }

    func makeUIView(context: Context) -> MenuButton {
        let button = MenuButton(type: .custom)
        button.showsMenuAsPrimaryAction = true
        update(button)
        return button
    }

    func updateUIView(_ button: MenuButton, context: Context) {
        update(button)
    }

    private func update(_ button: MenuButton) {
        button.accessibilityLabel = title
        button.menu = UIMenu(children: [
            UIAction(title: String(localized: "Game Folder"), image: UIImage(systemName: "folder")) { _ in onFolder() },
            UIAction(title: String(localized: "ZIP Archive"), image: UIImage(systemName: "doc.zipper")) { _ in onZip() },
        ])
        let open = $open
        button.onOpen = { value in open.wrappedValue = value }
    }
}
