// swift-tools-version:6.0
import PackageDescription

// OpenCV comes from Homebrew: brew install opencv
let opencv = "/opt/homebrew/opt/opencv"

let package = Package(
    name: "HitLab",
    platforms: [.macOS(.v14)],
    targets: [
        .target(name: "BallTracker",
                cxxSettings: [.unsafeFlags(["-O3", "-I\(opencv)/include/opencv5"])],
                linkerSettings: [
                    .unsafeFlags(["-L\(opencv)/lib"]),
                    .linkedLibrary("opencv_core"), .linkedLibrary("opencv_calib"), .linkedLibrary("opencv_geometry"),
                    .linkedLibrary("opencv_imgproc"), .linkedLibrary("opencv_objdetect"),
                ]),
        .target(name: "UVC", linkerSettings: [.linkedFramework("IOKit"), .linkedFramework("CoreFoundation")]),
        .target(name: "Capture", dependencies: ["BallTracker", "UVC"]),
        .executableTarget(name: "HitLabApp", dependencies: ["Capture", "BallTracker"],
                          linkerSettings: [.linkedLibrary("sqlite3")]),
        .executableTarget(name: "hitlab-cli", dependencies: ["Capture", "BallTracker"]),
    ],
    swiftLanguageModes: [.v5],
    cxxLanguageStandard: .cxx17
)
