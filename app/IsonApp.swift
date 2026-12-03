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
        let args = CommandLine.arguments
        if args.contains("--probe-fm1") { isonProbeFM1() }
        if let i = args.firstIndex(of: "--install-fm1") {
            isonProbeFM1(install: i + 1 < args.count && !args[i + 1].hasPrefix("-") ? args[i + 1] : "")
        }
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
