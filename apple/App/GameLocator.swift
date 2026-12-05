import Foundation

enum GameLocator {
    static func gothic2Directory() -> URL {
        if let override = ProcessInfo.processInfo.environment["GP_GAME_DIR"], !override.isEmpty {
            return URL(fileURLWithPath: override, isDirectory: true)
        }
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        return documents.appendingPathComponent("Gothic2", isDirectory: true)
    }
}
