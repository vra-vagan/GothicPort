import UIKit

final class GameHostController: UIViewController {
    var closeHandler: (() -> Void)?
    private let makeGame: () -> GameViewController
    private var game: GameViewController?

    init(makeGame: @escaping () -> GameViewController) {
        self.makeGame = makeGame
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) {
        nil
    }

    override var prefersStatusBarHidden: Bool { true }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .all }
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { .landscape }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        show(startsNewGame: false, restore: nil)
    }

    private func show(startsNewGame: Bool, restore: Data?) {
        let next = makeGame()
        next.startsNewGame = startsNewGame
        next.restoreData = restore
        next.closeHandler = { [weak self] in
            self?.closeHandler?()
        }
        next.newGameHandler = { [weak self] in
            self?.replace(restore: nil)
        }
        next.restartHandler = { [weak self] data in
            self?.replace(restore: data)
        }
        game = next
        addChild(next)
        next.view.frame = view.bounds
        next.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(next.view)
        next.didMove(toParent: self)
    }

    private func replace(restore: Data?) {
        DispatchQueue.main.async { [weak self] in
            guard let self, let old = self.game else { return }
            self.game = nil
            old.willMove(toParent: nil)
            old.view.removeFromSuperview()
            old.removeFromParent()
            DispatchQueue.main.async {
                self.show(startsNewGame: true, restore: restore)
            }
        }
    }
}
