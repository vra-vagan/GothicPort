import SwiftUI

struct SettingsView: View {
    @AppStorage("enhanced_graphics") private var enhanced = false
    @AppStorage("enhanced_controls") private var enhancedControls = false
    @AppStorage("debug_mode") private var debugMode = false

    var body: some View {
        NavigationStack {
            Form {
                Section {
                } header: {
                    PageHeader(title: "Settings")
                        .foregroundStyle(.primary)
                        .textCase(nil)
                        .padding(.top, 8)
                        .padding(.leading, -16)
                }
                Section {
                    Toggle("Enhanced graphics", isOn: $enhanced)
                } header: {
                    Text("Graphics")
                } footer: {
                    Text("Applies the next time a game starts.")
                }
                Section {
                    Toggle("Enhanced controls", isOn: $enhancedControls)
                } header: {
                    Text("Controls")
                } footer: {
                    #if targetEnvironment(macCatalyst)
                    Text("Off: the original controls, the mouse and the turn keys turn the hero and the camera stays behind him. On: the mouse turns the camera and the movement keys move the hero relative to it. Applies the next time a game starts.")
                    #else
                    Text("Off: swiping turns the hero and the camera stays behind him. On: the camera turns on its own and the stick moves the hero relative to it. Applies the next time a game starts.")
                    #endif
                }
                Section {
                    Toggle("Debug mode", isOn: $debugMode)
                } header: {
                    Text("Debug")
                } footer: {
                    Text("Adds a fly button to the game (through walls, where the camera looks) and turns all dialogues off. Applies the next time a game starts.")
                }
                Section("Help") {
                    NavigationLink {
                        HelpView()
                    } label: {
                        Label("How to add a game", systemImage: "questionmark.circle")
                    }
                    NavigationLink {
                        AboutView()
                    } label: {
                        Label("About", systemImage: "info.circle")
                    }
                }
            }
            .macSwitches()
            .macPage(width: 760)
            .launcherPage()
            .navigationTitle("Settings")
            .toolbar(.hidden, for: .navigationBar)
        }
    }
}

struct HelpView: View {
    var body: some View {
        Form {
            #if targetEnvironment(macCatalyst)
            Section("Add a game") {
                Text("Use the game folder of an installed Steam or GOG copy, copied from a Windows PC or downloaded with a Steam depot tool.")
                Text("Click the game in the Games tab and choose that folder or a ZIP archive of it.")
                Text("Only what the game needs is copied or unpacked: Data, _work/Data, the settings from System and the saves. On the same disk the copy takes no extra space.")
            }
            #else
            Section("1. Copy the game to this device") {
                Text("Use the game folder of an installed Steam or GOG copy.")
                Text("From a Mac: connect the device, select it in Finder, open the Files tab and drag the game folder onto GothicPort. From Windows: the same in iTunes or the Apple Devices app.")
                Text("Or put the folder into iCloud Drive or any other place in the Files app.")
            }
            Section("2. Add it here") {
                Text("Tap the game in the Games tab and choose that folder or a ZIP archive of it.")
                Text("Only what the game needs is copied or unpacked: Data, _work/Data, the settings from System and the saves. A folder that is already inside GothicPort is moved instead of copied.")
            }
            #endif
            Section("Supported versions") {
                Text("Gothic")
                Text("Gothic II Gold or Gothic II with the Night of the Raven add-on")
                Text("The Chronicles of Myrtana: Archolos")
            }
        }
        .macPage(width: 760)
        .launcherPage()
        .navigationTitle("How to add a game")
        .navigationBarTitleDisplayMode(.inline)
    }
}

struct AboutView: View {
    var body: some View {
        Form {
            Section {
                LabeledContent("Version", value: version)
            } footer: {
                Text("An engine for Gothic and Gothic II. The app contains no game files: you need your own copy of the game.")
            }
        }
        .macPage(width: 760)
        .launcherPage()
        .navigationTitle("About")
        .navigationBarTitleDisplayMode(.inline)
    }

    private var version: String {
        let info = Bundle.main.infoDictionary
        let short = info?["CFBundleShortVersionString"] as? String ?? ""
        let build = info?["CFBundleVersion"] as? String ?? ""
        return "\(short) (\(build))"
    }
}
