import Foundation

enum ImportSource {
    case folder
    case zip
}

enum DetectedGame: Equatable {
    case game(GameKind)
    case gothic2WithoutAddon
    case unknown
}

struct ZipFile {
    let index: Int
    let destination: String
    let size: Int64
    let packed: Int64
}

struct ImportFile {
    let source: URL
    let destination: String
    let size: Int64
}

enum ImportFailure: Error {
    case cancelled
    case failed(String)
}

final class ImportJob: @unchecked Sendable {
    private let lock = NSLock()
    private var cancelledFlag = false

    var cancelled: Bool {
        lock.lock()
        defer { lock.unlock() }
        return cancelledFlag
    }

    func cancel() {
        lock.lock()
        cancelledFlag = true
        lock.unlock()
    }
}

enum GameImporter {
    static func realName(_ name: String) -> String {
        if name.hasPrefix("."), name.hasSuffix(".icloud"), name.count > 8 {
            return String(name.dropFirst().dropLast(7))
        }
        return name
    }

    static func entries(of directory: URL) -> [(name: String, url: URL)] {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: directory.path)) ?? []
        return names.compactMap { name in
            let real = realName(name)
            if real.hasPrefix(".") { return nil }
            return (real, directory.appendingPathComponent(real))
        }
    }

    static func child(of directory: URL, named name: String) -> URL? {
        let wanted = name.uppercased()
        return entries(of: directory).first { $0.name.uppercased() == wanted }?.url
    }

    static func isDirectory(_ url: URL) -> Bool {
        var directory: ObjCBool = false
        return FileManager.default.fileExists(atPath: url.path, isDirectory: &directory) && directory.boolValue
    }

    static func root(of picked: URL) -> URL? {
        func looksLikeGame(_ url: URL) -> Bool {
            guard let data = child(of: url, named: "Data") else { return false }
            return isDirectory(data) && child(of: url, named: "System") != nil
        }
        if looksLikeGame(picked) { return picked }
        let candidates = entries(of: picked).map(\.url).filter { isDirectory($0) && looksLikeGame($0) }
        return candidates.count == 1 ? candidates[0] : nil
    }

    static func detect(_ root: URL) -> DetectedGame {
        let system = child(of: root, named: "System").map { entries(of: $0).map { $0.name.uppercased() } } ?? []
        let data = child(of: root, named: "Data").map { entries(of: $0).map { $0.name.uppercased() } } ?? []
        return detect(system: system, data: data)
    }

    static func detect(system: [String], data: [String]) -> DetectedGame {
        if data.contains(where: { $0.hasPrefix("KM_") && $0.hasSuffix(".MOD") }) { return .game(.archolos) }
        let addon = data.contains("WORLDS_ADDON.VDF")
        if system.contains("GOTHIC2.EXE") || addon {
            return addon ? .game(.gothic2) : .gothic2WithoutAddon
        }
        if system.contains("GOTHIC.EXE") { return .game(.gothic1) }
        return .unknown
    }

    static func asciiUpper(_ text: String) -> String {
        String(decoding: text.utf8.map { $0 >= 0x61 && $0 <= 0x7a ? $0 - 0x20 : $0 }, as: UTF8.self)
    }

    static func zipPlan(_ zip: GameZip) -> (detected: DetectedGame, files: [ZipFile])? {
        var names: [(index: Int, name: String, upper: String)] = []
        for index in 0..<zip.count where !zip.isDirectory(at: index) {
            let name = zip.name(at: index)
            let upper = asciiUpper(name)
            let last = upper.split(separator: "/").last.map(String.init) ?? ""
            if upper.hasPrefix("/") || upper.hasPrefix("__MACOSX/") || upper.contains("../") || last.hasPrefix("._") { continue }
            names.append((index, name, upper))
        }
        var roots = Set<String>()
        for item in names {
            var search = item.upper.startIndex
            while let range = item.upper.range(of: "DATA/", range: search..<item.upper.endIndex) {
                if range.lowerBound == item.upper.startIndex || item.upper[item.upper.index(before: range.lowerBound)] == "/" {
                    roots.insert(String(item.upper[..<range.lowerBound]))
                }
                search = range.upperBound
            }
        }
        let candidates = roots.filter { root in names.contains { $0.upper.hasPrefix(root + "SYSTEM/") } }
        guard let root = candidates.min(by: { $0.utf8.count < $1.utf8.count }) else { return nil }
        func top(_ folder: String) -> [String] {
            names.compactMap { item in
                guard item.upper.hasPrefix(root + folder) else { return nil }
                let rest = String(item.upper.dropFirst(root.count + folder.count))
                return rest.contains("/") ? nil : rest
            }
        }
        let detected = detect(system: top("SYSTEM/"), data: top("DATA/"))
        var files: [ZipFile] = []
        for item in names where item.upper.hasPrefix(root) {
            let upperRest = String(item.upper.dropFirst(root.count))
            let wanted = upperRest.hasPrefix("DATA/") || upperRest.hasPrefix("_WORK/DATA/")
                || (upperRest.hasPrefix("SYSTEM/") && upperRest.hasSuffix(".INI") && !upperRest.dropFirst(7).contains("/"))
                || (upperRest.hasPrefix("SAVES") && upperRest.contains("/"))
            guard wanted else { continue }
            let rest = String(decoding: item.name.utf8.dropFirst(root.utf8.count), as: UTF8.self)
            files.append(ZipFile(index: item.index, destination: rest, size: zip.size(at: item.index),
                                 packed: zip.compressedSize(at: item.index)))
        }
        return (detected, files)
    }

    static func extract(_ zip: GameZip, _ files: [ZipFile], to staging: URL, job: ImportJob,
                        progress: @escaping (Double) -> Void) throws {
        let manager = FileManager.default
        let total = max(1, files.reduce(Int64(0)) { $0 + max($1.packed, 1) })
        var done: Int64 = 0
        var reported: Int64 = 0
        for file in files {
            if job.cancelled { throw ImportFailure.cancelled }
            let target = staging.appendingPathComponent(file.destination)
            try manager.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
            let start = done
            do {
                try zip.extract(file.index, to: target.path) { bytes in
                    done += bytes
                    if done - reported > 4_000_000 {
                        reported = done
                        progress(Double(done) / Double(total))
                    }
                    return !job.cancelled
                }
            } catch {
                if job.cancelled { throw ImportFailure.cancelled }
                throw error
            }
            done = start + max(file.packed, 1)
        }
        progress(1)
    }

    static func unusedArchives(_ root: URL, excluded: Set<String>) -> Set<String> {
        Set(GameData.unusedArchivesOfGame(at: root.path, excluding: Array(excluded))
            .map { asciiUpper(URL(fileURLWithPath: $0).lastPathComponent) })
    }

    static let voiceCodes: [(suffix: String, language: String)] = [
        ("ENG", "en"), ("PL", "pl"), ("RU", "ru"), ("EN", "en"), ("DE", "de"), ("CZ", "cs"), ("CS", "cs"),
        ("FR", "fr"), ("IT", "it"), ("ES", "es"),
    ]

    static func voiceSets(_ dataNames: [String]) -> [String: Set<String>] {
        var sets: [String: Set<String>] = [:]
        for name in dataNames {
            let upper = asciiUpper(name)
            guard upper.hasSuffix(".MOD") || upper.hasSuffix(".VDF") else { continue }
            let stem = String(upper.dropLast(4))
            guard stem.contains("SPEECH") else { continue }
            for code in voiceCodes where stem.hasSuffix(code.suffix) {
                let before = stem.dropLast(code.suffix.count)
                guard let last = before.last, last.isNumber || last == "_" || before.hasSuffix("SPEECH") else { continue }
                sets[code.language, default: []].insert(upper)
                break
            }
        }
        return sets.count > 1 ? sets : [:]
    }

    static func voiceSets(ofFolder picked: URL) -> [String: Set<String>] {
        guard let root = root(of: picked), let data = child(of: root, named: "Data") else { return [:] }
        return voiceSets(entries(of: data).filter { !isDirectory($0.url) }.map(\.name))
    }

    static func voiceSets(ofZip url: URL) -> [String: Set<String>] {
        guard let zip = try? GameZip(path: url.path), let plan = zipPlan(zip) else { return [:] }
        let names = plan.files.compactMap { file -> String? in
            let upper = asciiUpper(file.destination)
            guard upper.hasPrefix("DATA/") else { return nil }
            let rest = String(file.destination.dropFirst(5))
            return rest.contains("/") ? nil : rest
        }
        return voiceSets(names)
    }

    static func plan(_ root: URL, excluded: Set<String>) -> [ImportFile] {
        var files: [ImportFile] = []
        if let data = child(of: root, named: "Data") {
            let skipped = unusedArchives(root, excluded: excluded).union(excluded)
            files += tree(data, prefix: "Data").filter { file in
                let name = file.destination.dropFirst(5)
                return name.contains("/") || !skipped.contains(asciiUpper(String(name)))
            }
        }
        if let work = child(of: root, named: "_work"), let data = child(of: work, named: "Data") {
            files += tree(data, prefix: "_work/Data")
        }
        if let system = child(of: root, named: "System") {
            for entry in entries(of: system) where entry.name.uppercased().hasSuffix(".INI") && !isDirectory(entry.url) {
                files.append(ImportFile(source: entry.url, destination: "System/" + entry.name, size: size(of: entry.url)))
            }
        }
        for entry in entries(of: root) where entry.name.uppercased().hasPrefix("SAVES") && isDirectory(entry.url) {
            files += tree(entry.url, prefix: entry.name)
        }
        return files
    }

    static func size(of url: URL) -> Int64 {
        let attributes = try? FileManager.default.attributesOfItem(atPath: url.path)
        return (attributes?[.size] as? NSNumber)?.int64Value ?? 0
    }

    static func tree(_ base: URL, prefix: String) -> [ImportFile] {
        var files: [ImportFile] = []
        var pending: [(URL, String)] = [(base, prefix)]
        while let next = pending.popLast() {
            let (directory, path) = next
            for entry in entries(of: directory) {
                let destination = path + "/" + entry.name
                if isDirectory(entry.url) {
                    pending.append((entry.url, destination))
                } else {
                    files.append(ImportFile(source: entry.url, destination: destination, size: size(of: entry.url)))
                }
            }
        }
        return files
    }

    static func transfer(_ files: [ImportFile], to staging: URL, move: Bool, job: ImportJob,
                         progress: @escaping (Double) -> Void) throws {
        let manager = FileManager.default
        let total = max(1, files.reduce(Int64(0)) { $0 + max($1.size, 1) })
        var done: Int64 = 0
        let coordinator = NSFileCoordinator()
        for file in files {
            if job.cancelled { throw ImportFailure.cancelled }
            let target = staging.appendingPathComponent(file.destination)
            try manager.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
            if manager.fileExists(atPath: target.path) { try manager.removeItem(at: target) }
            if move {
                try manager.moveItem(at: file.source, to: target)
            } else {
                var coordination: NSError?
                var copyError: Error?
                coordinator.coordinate(readingItemAt: file.source, options: [.withoutChanges], error: &coordination) { url in
                    do {
                        try manager.copyItem(at: url, to: target)
                    } catch {
                        copyError = error
                    }
                }
                if let error = coordination ?? copyError { throw error }
            }
            done += max(file.size, 1)
            progress(Double(done) / Double(total))
        }
    }

    static func merge(_ source: URL, into destination: URL) throws {
        let manager = FileManager.default
        try manager.createDirectory(at: destination, withIntermediateDirectories: true)
        let existing = entries(of: destination)
        for entry in entries(of: source) {
            let match = existing.first { $0.name.uppercased() == entry.name.uppercased() }?.url
            let target = match ?? destination.appendingPathComponent(entry.name)
            if !manager.fileExists(atPath: target.path) {
                try manager.moveItem(at: entry.url, to: target)
            } else if isDirectory(entry.url) && isDirectory(target) {
                try merge(entry.url, into: target)
            }
        }
        try? manager.removeItem(at: source)
    }

    static func excludeFromBackup(_ url: URL) {
        guard FileManager.default.fileExists(atPath: url.path) else { return }
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        var target = url
        try? target.setResourceValues(values)
    }
}
