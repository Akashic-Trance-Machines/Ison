// swift-tools-version:5.9
import Foundation
import PackageDescription

// the CLAP SDK's headers (plugin/build_plugins.sh fetches the SDKs into plugin/deps)
let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().path

let package = Package(
    name: "Ison",
    platforms: [.macOS(.v14)],
    products: [
        .executable(name: "Ison", targets: ["Ison"]),
        // the CLAP plugin's binary (plugin/build_plugins.sh makes Ison.clap of it, and the VST3 and AU around it)
        .library(name: "IsonPlugin", type: .dynamic, targets: ["IsonCLAP", "IsonKit"]),
    ],
    targets: [
        // The shared DSP core (also built into the FM-1 firmware, fm1/).
        .target(
            name: "DroneDSP",
            path: "core",
            cSettings: [.unsafeFlags(["-O3", "-ffast-math"])]
        ),
        // The synth's face and model: the app's and the plugin's.
        .target(
            name: "IsonKit",
            dependencies: ["DroneDSP"],
            path: "macos"
        ),
        // The macOS app.
        .executableTarget(
            name: "Ison",
            dependencies: ["IsonKit"],
            path: "app"
        ),
        // The CLAP plugin (C), around the same engine and face.
        .target(
            name: "IsonCLAP",
            dependencies: ["DroneDSP"],
            path: "plugin/clap",
            cSettings: [.unsafeFlags(["-I", root + "/plugin/deps/clap/include", "-O2"])]
        ),
    ]
)
