import SwiftUI
import UIKit

final class LauncherController: UIHostingController<LauncherView> {
    private let library: GameLibrary

    init() {
        let library = GameLibrary()
        self.library = library
        super.init(rootView: LauncherView(library: library))
        library.launch = { [weak self] game in
            self?.launchGame(game)
        }
    }

    required init?(coder: NSCoder) {
        nil
    }

    override var supportedInterfaceOrientations: UIInterfaceOrientationMask {
        traitCollection.userInterfaceIdiom == .pad ? .all : .allButUpsideDown
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        library.refresh()
    }

    private func launchGame(_ game: GameEntry) {
        guard presentedViewController == nil else { return }
        let kind = game.kind
        let controller = GameHostController { [library] in
            let next = GameViewController(gameDirectory: library.folder(kind).path, world: kind.world(in: library.folder(kind)),
                                                     cacheDirectory: library.cacheFolder(kind).path)
            next.loadingImage = game.startScreen ?? UIImage(named: kind.iconName)
            return next
        }
        controller.modalPresentationStyle = .fullScreen
        let options = UIViewController.Transition.ZoomOptions()
        options.interactiveDismissShouldBegin = { _ in false }
        controller.preferredTransition = .zoom(options: options) { [weak self] _ in
            self?.library.anchor(kind)
        }
        controller.closeHandler = { [weak controller] in
            controller?.dismiss(animated: true)
        }
        present(controller, animated: true)
    }
}
