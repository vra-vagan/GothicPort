import UIKit

final class SceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?

    func scene(
        _ scene: UIScene,
        willConnectTo session: UISceneSession,
        options connectionOptions: UIScene.ConnectionOptions
    ) {
        guard let windowScene = scene as? UIWindowScene else { return }
        let window = UIWindow(windowScene: windowScene)
        if ProcessInfo.processInfo.environment.keys.contains(where: { $0.hasPrefix("GP_") }) {
            window.rootViewController = makeGame()
        } else {
            window.rootViewController = LauncherController()
        }
        window.makeKeyAndVisible()
        self.window = window
    }

    private func makeGame() -> GameViewController {
        let controller = GameViewController(gameDirectory: GameLocator.gothic2Directory().path)
        controller.newGameHandler = { [weak self] in
            DispatchQueue.main.async {
                self?.window?.rootViewController = self?.makeGame()
            }
        }
        controller.restartHandler = { [weak self] data in
            DispatchQueue.main.async {
                guard let next = self?.makeGame() else { return }
                next.restoreData = data
                next.startsNewGame = true
                self?.window?.rootViewController = next
            }
        }
        return controller
    }
}
