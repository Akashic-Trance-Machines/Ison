import AppKit
import IsonKit
import SwiftUI

final class AppDelegate: NSObject, NSApplicationDelegate {
    var model: SynthModel?

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationWillTerminate(_ notification: Notification) { model?.save() }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.regular)
        NSApp.activate(ignoringOtherApps: true)
    }
}

@main
struct IsonApp: App {
    init() {
        if CommandLine.arguments.contains("--probe-fm1") { isonProbeFM1() }
    }

    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var model = SynthModel()

    var body: some Scene {
        Window("Ison", id: "main") {
            ContentView()
                .environmentObject(model)
                .preferredColorScheme(.dark)
                .onAppear { delegate.model = model }
                .onReceive(NotificationCenter.default.publisher(for: NSApplication.didResignActiveNotification)) { _ in
                    model.save()
                }
        }
        .windowResizability(.contentSize)
        .commands {
            CommandGroup(replacing: .newItem) {}
        }
    }
}
