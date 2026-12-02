// swift-tools-version:5.9
import PackageDescription

let package = Package(
    name: "DroneSynth",
    platforms: [.macOS(.v14)],
    targets: [
        .target(
            name: "DroneDSP",
            path: "Sources/DroneDSP",
            cSettings: [.unsafeFlags(["-O3", "-ffast-math"])]
        ),
        .executableTarget(
            name: "DroneSynth",
            dependencies: ["DroneDSP"],
            path: "Sources/DroneSynth"
        ),
    ]
)
