import SwiftUI

struct LauncherBackground: View {
    @Environment(\.colorScheme) private var colorScheme

    private struct Orb {
        let hue: Double
        let dark: (saturation: Double, brightness: Double)
        let light: (saturation: Double, brightness: Double)
        let size: CGFloat
        let center: CGPoint
        let radius: CGPoint
        let phase: Double
    }

    private static let hue = 0.63

    private static let orbs: [Orb] = [
        Orb(hue: hue - 0.04, dark: (0.7, 0.42), light: (0.38, 0.97), size: 1.1, center: CGPoint(x: 0.25, y: 0.3),
            radius: CGPoint(x: 0.22, y: 0.2), phase: 0),
        Orb(hue: hue + 0.05, dark: (0.65, 0.36), light: (0.32, 0.95), size: 1.0, center: CGPoint(x: 0.75, y: 0.7),
            radius: CGPoint(x: 0.2, y: 0.22), phase: 2.1),
        Orb(hue: hue, dark: (0.8, 0.12), light: (0.45, 0.82), size: 0.9, center: CGPoint(x: 0.6, y: 0.25),
            radius: CGPoint(x: 0.25, y: 0.15), phase: 4.0),
        Orb(hue: hue + 0.02, dark: (0.5, 0.5), light: (0.22, 1.0), size: 0.7, center: CGPoint(x: 0.35, y: 0.75),
            radius: CGPoint(x: 0.18, y: 0.2), phase: 1.0),
    ]

    var body: some View {
        GeometryReader { proxy in
            ZStack {
                base
                ZStack {
                    ForEach(Self.orbs.indices, id: \.self) { index in
                        orb(Self.orbs[index], size: proxy.size)
                    }
                }
                .blur(radius: 100)
            }
        }
        .ignoresSafeArea()
    }

    private func orb(_ orb: Orb, size: CGSize) -> some View {
        let tone = colorScheme == .dark ? orb.dark : orb.light
        let angle = orb.phase
        let diameter = size.height * orb.size
        return Circle()
            .fill(Color(hue: orb.hue, saturation: tone.saturation, brightness: tone.brightness))
            .opacity(0.85)
            .frame(width: diameter, height: diameter)
            .position(x: size.width * (orb.center.x + orb.radius.x * cos(angle)),
                      y: size.height * (orb.center.y + orb.radius.y * sin(angle)))
    }

    private var base: some View {
        let dark = colorScheme == .dark
        let tones: [(Double, Double, Double)] = dark
            ? [(-0.03, 0.65, 0.26), (0.02, 0.6, 0.18), (0.05, 0.7, 0.24),
               (0.0, 0.7, 0.14), (-0.02, 0.55, 0.3), (0.04, 0.75, 0.12),
               (0.03, 0.6, 0.2), (-0.04, 0.7, 0.1), (0.0, 0.6, 0.22)]
            : [(-0.03, 0.2, 1.0), (0.02, 0.3, 0.95), (0.05, 0.25, 0.98),
               (0.0, 0.35, 0.9), (-0.02, 0.15, 1.0), (0.04, 0.4, 0.88),
               (0.03, 0.25, 0.96), (-0.04, 0.38, 0.86), (0.0, 0.22, 0.97)]
        return MeshGradient(width: 3, height: 3,
                            points: [[0, 0], [0.5, 0], [1, 0], [0, 0.5], [0.4, 0.55], [1, 0.5], [0, 1], [0.55, 1], [1, 1]],
                            colors: tones.map { Color(hue: Self.hue + $0.0, saturation: $0.1, brightness: $0.2) })
    }
}

extension View {
    @ViewBuilder
    func macPage(width: CGFloat = .infinity) -> some View {
        #if targetEnvironment(macCatalyst)
        frame(maxWidth: width)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        #else
        self
        #endif
    }

    @ViewBuilder
    func macCentered() -> some View {
        #if targetEnvironment(macCatalyst)
        frame(maxWidth: .infinity, maxHeight: .infinity)
        #else
        self
        #endif
    }

    @ViewBuilder
    func macSwitches() -> some View {
        #if targetEnvironment(macCatalyst)
        toggleStyle(.switch)
        #else
        self
        #endif
    }

    func launcherPage() -> some View {
        scrollContentBackground(.hidden)
            .background {
                LauncherBackground()
            }
    }
}
