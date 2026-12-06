import Observation
import UniformTypeIdentifiers
import UIKit

enum LauncherProblem: Identifiable {
    case notAGame
    case notAGameArchive
    case badArchive(String)
    case wrongGame(expected: GameKind, found: GameKind)
    case withoutAddon
    case incomplete(GameDataCheck)
    case noSpace(needed: Int64)
    case failed(String)

    var id: String {
        switch self {
        case .notAGame: return "notAGame"
        case .notAGameArchive: return "notAGameArchive"
        case .badArchive(let message): return "badArchive" + message
        case .wrongGame: return "wrongGame"
        case .withoutAddon: return "withoutAddon"
        case .incomplete(let check): return "incomplete\(check.rawValue)"
        case .noSpace: return "noSpace"
        case .failed(let message): return "failed" + message
        }
    }
}

final class WeakView {
    weak var view: UIView?

    init(_ view: UIView) {
        self.view = view
    }
}

@MainActor
@Observable
final class GameEntry: Identifiable {
    let kind: GameKind
    var installed = false
    var name: String
    var startScreen: UIImage?
    var progress: Double?
    var activity: String?

    nonisolated var id: GameKind { kind }

    init(kind: GameKind) {
        self.kind = kind
        name = kind.defaultName
    }
}

struct VoiceChoice: Identifiable {
    let kind: GameKind
    let picked: URL
    let sets: [String: Set<String>]
    var id: String { kind.folderName }
    var languages: [String] { sets.keys.sorted() }
}

private struct GameInfo: Codable {
    var name: String?
}

@MainActor
@Observable
final class GameLibrary {
    nonisolated static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]

    let games: [GameEntry] = GameKind.allCases.map { GameEntry(kind: $0) }
    var problem: LauncherProblem?
    var archiveToRemove: URL?
    var voiceChoice: VoiceChoice?
    @ObservationIgnored var launch: ((GameEntry) -> Void)?
    @ObservationIgnored private var anchors: [GameKind: WeakView] = [:]
    @ObservationIgnored private var jobs: [GameKind: ImportJob] = [:]
    @ObservationIgnored private var converting: Set<GameKind> = []
    @ObservationIgnored private var startScreensLoading: Set<GameKind> = []

    var hasInstalledGame: Bool { games.contains { $0.installed } }

    init() {
        try? FileManager.default.removeItem(at: Self.staging)
        refresh()
    }

    nonisolated static var staging: URL { documents.appendingPathComponent(".importing", isDirectory: true) }

    func folder(_ kind: GameKind) -> URL {
        Self.documents.appendingPathComponent(kind.folderName, isDirectory: true)
    }

    func support(_ kind: GameKind) -> URL {
        folder(kind).appendingPathComponent(".gothicport", isDirectory: true)
    }

    func cacheFolder(_ kind: GameKind) -> URL {
        support(kind).appendingPathComponent("Cache", isDirectory: true)
    }

    func entry(_ kind: GameKind) -> GameEntry {
        games.first { $0.kind == kind } ?? games[0]
    }

    func refresh() {
        for game in games where game.progress == nil {
            let data = GameImporter.child(of: folder(game.kind), named: "Data")
            game.installed = data.map(GameImporter.isDirectory) ?? false
            game.name = storedInfo(game.kind).name ?? game.kind.defaultName
            if game.installed {
                loadStartScreen(game)
            } else {
                game.startScreen = nil
            }
        }
    }

    func register(_ view: UIView, for kind: GameKind) {
        anchors[kind] = WeakView(view)
    }

    func anchor(_ kind: GameKind) -> UIView? {
        anchors[kind]?.view
    }

    func open(_ kind: GameKind) {
        let game = entry(kind)
        guard game.installed, game.progress == nil, !converting.contains(kind) else { return }
        try? FileManager.default.createDirectory(at: cacheFolder(kind), withIntermediateDirectories: true)
        GameImporter.excludeFromBackup(support(kind))
        let path = folder(kind).path
        if GameVideoPrepare.missingCountForGame(at: path) == 0 {
            launch?(game)
            return
        }
        converting.insert(kind)
        game.progress = 0
        game.activity = String(localized: "Converting videos…")
        UIApplication.shared.isIdleTimerDisabled = true
        GameVideoPrepare.prepareGame(at: path, progress: { finished, total in
            if total > 0, game.progress != nil { game.progress = Double(finished) / Double(total) }
        }, completion: { _, _ in
            MainActor.assumeIsolated {
                self.converting.remove(kind)
                game.progress = nil
                game.activity = nil
                if self.jobs.isEmpty { UIApplication.shared.isIdleTimerDisabled = false }
                self.launch?(game)
            }
        })
    }

    private func storedInfo(_ kind: GameKind) -> GameInfo {
        let url = support(kind).appendingPathComponent("game.json")
        guard let data = try? Data(contentsOf: url), let info = try? JSONDecoder().decode(GameInfo.self, from: data) else {
            return GameInfo()
        }
        return info
    }

    func rename(_ kind: GameKind, to name: String) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        var info = storedInfo(kind)
        info.name = trimmed.isEmpty || trimmed == kind.defaultName ? nil : trimmed
        try? FileManager.default.createDirectory(at: support(kind), withIntermediateDirectories: true)
        if let data = try? JSONEncoder().encode(info) {
            try? data.write(to: support(kind).appendingPathComponent("game.json"), options: .atomic)
        }
        GameImporter.excludeFromBackup(support(kind))
        entry(kind).name = info.name ?? kind.defaultName
    }

    private func loadStartScreen(_ game: GameEntry) {
        let imageURL = support(game.kind).appendingPathComponent("startscreen.png")
        if game.startScreen != nil { return }
        if let image = UIImage(contentsOfFile: imageURL.path) {
            game.startScreen = image
            return
        }
        guard !startScreensLoading.contains(game.kind) else { return }
        startScreensLoading.insert(game.kind)
        let path = folder(game.kind).path
        let support = support(game.kind)
        let kind = game.kind
        DispatchQueue.global(qos: .userInitiated).async {
            let image = GameData.startScreenOfGame(at: path, pixels: 1024)
            if let png = image?.pngData() {
                try? FileManager.default.createDirectory(at: support, withIntermediateDirectories: true)
                try? png.write(to: imageURL, options: .atomic)
                GameImporter.excludeFromBackup(support)
            }
            DispatchQueue.main.async {
                self.startScreensLoading.remove(kind)
                let entry = self.entry(kind)
                if entry.installed { entry.startScreen = image }
            }
        }
    }

    func hasSaves(_ kind: GameKind) -> Bool {
        GameImporter.entries(of: folder(kind)).contains { entry in
            entry.name.uppercased().hasPrefix("SAVES") && GameImporter.isDirectory(entry.url)
                && !GameImporter.entries(of: entry.url).isEmpty
        }
    }

    func delete(_ kind: GameKind, keepSaves: Bool) {
        let folder = folder(kind)
        let support = support(kind)
        let game = entry(kind)
        game.installed = false
        game.startScreen = nil
        DispatchQueue.global(qos: .userInitiated).async {
            let manager = FileManager.default
            if keepSaves {
                for entry in GameImporter.entries(of: folder) where !entry.name.uppercased().hasPrefix("SAVES") {
                    try? manager.removeItem(at: entry.url)
                }
                try? manager.removeItem(at: support)
            } else {
                try? manager.removeItem(at: folder)
            }
            DispatchQueue.main.async {
                self.refresh()
            }
        }
    }

    func cancelImport(_ kind: GameKind) {
        if converting.contains(kind) {
            GameVideoPrepare.cancel()
            return
        }
        jobs[kind]?.cancel()
    }

    private nonisolated static func problem(for detected: DetectedGame, kind: GameKind) -> LauncherProblem? {
        switch detected {
        case .game(let found) where found == kind:
            return nil
        case .game(let found):
            return .wrongGame(expected: kind, found: found)
        case .gothic2WithoutAddon:
            return kind == .gothic2 ? .withoutAddon : .wrongGame(expected: kind, found: .gothic2)
        case .unknown:
            return .notAGame
        }
    }

    private nonisolated static func hasSpace(for needed: Int64) -> Bool {
        let values = try? documents.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        guard let available = values?.volumeAvailableCapacityForImportantUsage else { return true }
        return available >= needed + 200_000_000
    }

    private nonisolated static func install(_ kind: GameKind, staging: URL, into destination: URL) throws -> LauncherProblem? {
        let check = GameData.checkGame(at: staging.path, world: kind.world(in: staging), addon: kind.needsAddon)
        guard check == .complete else { return .incomplete(check) }
        try GameImporter.merge(staging, into: destination)
        for name in ["Data", "_work"] {
            if let url = GameImporter.child(of: destination, named: name) { GameImporter.excludeFromBackup(url) }
        }
        return nil
    }

    func chooseVoice(_ kind: GameKind, from picked: URL) {
        let game = entry(kind)
        guard game.progress == nil, !game.installed else { return }
        let isZip = picked.pathExtension.lowercased() == "zip"
            || ((try? picked.resourceValues(forKeys: [.contentTypeKey]))?.contentType?.conforms(to: .zip) ?? false)
        DispatchQueue.global(qos: .userInitiated).async {
            let access = picked.startAccessingSecurityScopedResource()
            var sets: [String: Set<String>] = [:]
            var coordination: NSError?
            NSFileCoordinator().coordinate(readingItemAt: picked, options: [.withoutChanges], error: &coordination) { url in
                sets = isZip ? GameImporter.voiceSets(ofZip: url) : GameImporter.voiceSets(ofFolder: url)
            }
            if access { picked.stopAccessingSecurityScopedResource() }
            DispatchQueue.main.async {
                if sets.isEmpty {
                    self.importGame(kind, from: picked, excluded: [])
                } else {
                    self.voiceChoice = VoiceChoice(kind: kind, picked: picked, sets: sets)
                }
            }
        }
    }

    func importGame(_ kind: GameKind, from picked: URL, voice: String) {
        guard let choice = voiceChoice, choice.kind == kind else { return }
        voiceChoice = nil
        let excluded = choice.sets.filter { $0.key != voice }.values.reduce(Set<String>()) { $0.union($1) }
        importGame(kind, from: picked, excluded: excluded)
    }

    func importGame(_ kind: GameKind, from picked: URL, excluded: Set<String>) {
        let game = entry(kind)
        guard game.progress == nil, !game.installed else { return }
        let access = picked.startAccessingSecurityScopedResource()
        let staging = Self.staging.appendingPathComponent(kind.folderName, isDirectory: true)
        let destination = folder(kind)
        let documents = Self.documents.resolvingSymlinksInPath().path
        let isZip = picked.pathExtension.lowercased() == "zip"
            || ((try? picked.resourceValues(forKeys: [.contentTypeKey]))?.contentType?.conforms(to: .zip) ?? false)
        let job = ImportJob()
        jobs[kind] = job
        game.progress = 0
        game.activity = String(localized: "Importing…")
        UIApplication.shared.isIdleTimerDisabled = true
        var task = UIBackgroundTaskIdentifier.invalid
        task = UIApplication.shared.beginBackgroundTask(withName: "GameImport") {
            UIApplication.shared.endBackgroundTask(task)
            task = .invalid
        }

        let finish: (LauncherProblem?, URL?) -> Void = { problem, archive in
            if access { picked.stopAccessingSecurityScopedResource() }
            DispatchQueue.main.async {
                self.jobs[kind] = nil
                if self.jobs.isEmpty { try? FileManager.default.removeItem(at: Self.staging) }
                if task != .invalid {
                    UIApplication.shared.endBackgroundTask(task)
                    task = .invalid
                }
                let done = {
                    game.progress = nil
                    game.activity = nil
                    if self.jobs.isEmpty { UIApplication.shared.isIdleTimerDisabled = false }
                    self.refresh()
                }
                if let problem {
                    self.problem = problem
                    return done()
                }
                if let archive { self.archiveToRemove = archive }
                game.progress = 0
                game.activity = String(localized: "Converting videos…")
                self.converting.insert(kind)
                GameVideoPrepare.prepareGame(at: destination.path, progress: { finished, total in
                    if total > 0, game.progress != nil { game.progress = Double(finished) / Double(total) }
                }, completion: { _, _ in
                    MainActor.assumeIsolated {
                        self.converting.remove(kind)
                        done()
                    }
                })
            }
        }
        let report: (Double) -> Void = { fraction in
            DispatchQueue.main.async {
                if game.progress != nil { game.progress = fraction }
            }
        }

        DispatchQueue.global(qos: .userInitiated).async {
            if isZip {
                var coordination: NSError?
                var result: (LauncherProblem?, URL?) = (nil, nil)
                NSFileCoordinator().coordinate(readingItemAt: picked, options: [.withoutChanges], error: &coordination) { url in
                    result = Self.importArchive(kind, from: url, staging: staging, destination: destination, job: job,
                                                excluded: excluded, progress: report)
                }
                if let coordination { return finish(.failed(coordination.localizedDescription), nil) }
                let inside = picked.resolvingSymlinksInPath().path.hasPrefix(documents + "/")
                return finish(result.0, result.0 == nil && result.1 != nil && inside ? picked : nil)
            }
            finish(Self.importFolder(kind, from: picked, staging: staging, destination: destination, documents: documents,
                                     job: job, excluded: excluded, progress: report), nil)
        }
    }

    private nonisolated static func importArchive(_ kind: GameKind, from url: URL, staging: URL, destination: URL,
                                                  job: ImportJob, excluded: Set<String>,
                                                  progress: @escaping (Double) -> Void)
        -> (LauncherProblem?, URL?) {
        let zip: GameZip
        do {
            zip = try GameZip(path: url.path)
        } catch {
            return (.badArchive(error.localizedDescription), nil)
        }
        guard let plan = GameImporter.zipPlan(zip) else { return (.notAGameArchive, nil) }
        if let problem = problem(for: plan.detected, kind: kind) { return (problem, nil) }
        let files = plan.files.filter { file in
            let upper = GameImporter.asciiUpper(file.destination)
            return !(upper.hasPrefix("DATA/") && excluded.contains(String(upper.dropFirst(5))))
        }
        let needed = files.reduce(Int64(0)) { $0 + $1.size }
        guard hasSpace(for: needed) else { return (.noSpace(needed: needed), nil) }
        let manager = FileManager.default
        try? manager.removeItem(at: staging)
        do {
            try GameImporter.extract(zip, files, to: staging, job: job, progress: progress)
            if let problem = try install(kind, staging: staging, into: destination) {
                try? manager.removeItem(at: staging)
                return (problem, nil)
            }
            return (nil, url)
        } catch ImportFailure.cancelled {
            try? manager.removeItem(at: staging)
            return (nil, nil)
        } catch {
            try? manager.removeItem(at: staging)
            return (.failed(error.localizedDescription), nil)
        }
    }

    private nonisolated static func importFolder(_ kind: GameKind, from picked: URL, staging: URL, destination: URL,
                                                 documents: String, job: ImportJob, excluded: Set<String>,
                                                 progress: @escaping (Double) -> Void) -> LauncherProblem? {
        let manager = FileManager.default
        guard let root = GameImporter.root(of: picked) else { return .notAGame }
        if let problem = problem(for: GameImporter.detect(root), kind: kind) { return problem }
        let move = root.resolvingSymlinksInPath().path.hasPrefix(documents + "/")
        let files = GameImporter.plan(root, excluded: excluded)
        let volume = { (url: URL) in
            (try? url.resourceValues(forKeys: [.volumeIdentifierKey]))?.volumeIdentifier as? NSObject
        }
        let sameVolume = volume(root).map { $0.isEqual(volume(Self.documents)) } ?? false
        if !move && !sameVolume {
            let needed = files.reduce(Int64(0)) { $0 + $1.size }
            if !hasSpace(for: needed) { return .noSpace(needed: needed) }
        }
        try? manager.removeItem(at: staging)
        let rollback = {
            if move {
                for file in files {
                    let staged = staging.appendingPathComponent(file.destination)
                    if manager.fileExists(atPath: staged.path) { try? manager.moveItem(at: staged, to: file.source) }
                }
            }
            try? manager.removeItem(at: staging)
        }
        do {
            try GameImporter.transfer(files, to: staging, move: move, job: job, progress: progress)
            if let problem = try install(kind, staging: staging, into: destination) {
                rollback()
                return problem
            }
            return nil
        } catch ImportFailure.cancelled {
            rollback()
            return nil
        } catch {
            rollback()
            return .failed(error.localizedDescription)
        }
    }

    func removeArchive(_ url: URL) {
        try? FileManager.default.removeItem(at: url)
        archiveToRemove = nil
    }

    func showInFiles(_ kind: GameKind) {
        let url = folder(kind)
        #if targetEnvironment(macCatalyst)
        UIApplication.shared.open(url)
        #else
        var components = URLComponents(url: url, resolvingAgainstBaseURL: false)
        components?.scheme = "shareddocuments"
        if let shared = components?.url { UIApplication.shared.open(shared) }
        #endif
    }
}
