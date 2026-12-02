// swift-tools-version:5.9
import PackageDescription

let package = Package(
    name: "DroneSynth",
    platforms: [.macOS(.v14)],
    targets: [
        // The shared DSP core (also built into the FM-1 firmware, fm1/).
        .target(
            name: "DroneDSP",
            path: "core",
            cSettings: [.unsafeFlags(["-O3", "-ffast-math"])]
        ),
        .executableTarget(
            name: "DroneSynth",
            dependencies: ["DroneDSP"],
            path: "macos"
        ),
    ]
)
