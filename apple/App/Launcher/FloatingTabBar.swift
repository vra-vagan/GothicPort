import SwiftUI

struct FloatingTabBar: View {
    @Binding var tab: LauncherTab
    @Namespace private var selection
    @Environment(\.colorScheme) private var colorScheme

    private static let height: CGFloat = 44
    private static let inset: CGFloat = 4

    var body: some View {
        HStack(alignment: .center) {
            HStack(spacing: 4) {
                item(.games, title: "Games", image: "square.grid.2x2")
                item(.mods, title: "Mods", image: "puzzlepiece.extension")
            }
            .padding(Self.inset)
            .barBackground(in: Capsule())
            Spacer(minLength: 16)
            Button {
                select(.settings)
            } label: {
                Image(systemName: "gearshape")
                    .symbolVariant(.fill)
                    .font(.system(size: 17))
                    .foregroundStyle(tab == .settings ? Color.accentColor : Color.primary)
                    .frame(width: Self.height, height: Self.height)
                    .contentShape(.circle)
            }
            .buttonStyle(.plain)
            .barBackground(in: Circle())
            .accessibilityLabel(Text("Settings"))
            .accessibilityAddTraits(tab == .settings ? .isSelected : [])
        }
        .padding(.horizontal, 20)
        #if targetEnvironment(macCatalyst)
        .padding(.bottom, 20)
        #endif
    }

    private var pill: Color {
        colorScheme == .dark ? Color.black.opacity(0.65) : Color.black.opacity(0.08)
    }

    private func select(_ value: LauncherTab) {
        withAnimation(.spring(response: 0.35, dampingFraction: 0.82)) {
            tab = value
        }
    }

    private func item(_ value: LauncherTab, title: LocalizedStringKey, image: String) -> some View {
        Button {
            select(value)
        } label: {
            HStack(spacing: 8) {
                Image(systemName: image)
                    .symbolVariant(.fill)
                    .font(.system(size: 17))
                Text(title)
                    .font(.system(size: 13, weight: tab == value ? .semibold : .regular))
            }
            .foregroundStyle(tab == value ? Color.accentColor : Color.primary)
            .padding(.leading, 8)
            .padding(.trailing, 10)
            .frame(height: Self.height - 2 * Self.inset)
            .background {
                if tab == value {
                    Capsule()
                        .fill(pill)
                        .matchedGeometryEffect(id: "selection", in: selection)
                }
            }
            .contentShape(.capsule)
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(tab == value ? .isSelected : [])
    }
}

extension View {
    @ViewBuilder
    func barBackground<S: Shape>(in shape: S) -> some View {
        if #available(iOS 26, *) {
            glassEffect(.regular.interactive(), in: shape)
        } else {
            background(.ultraThinMaterial, in: shape)
                .overlay(shape.stroke(Color.primary.opacity(0.1), lineWidth: 0.5))
                .shadow(color: .black.opacity(0.15), radius: 10, y: 3)
        }
    }
}
