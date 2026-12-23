import AppKit
import AVFoundation
import Capture
import BallTracker
import WebKit

/// Serves the bundled web files, so modules load without file:// restrictions.
final class WebFiles: NSObject, WKURLSchemeHandler {
    let root: URL
    init(root: URL) { self.root = root.standardizedFileURL }

    func webView(_ webView: WKWebView, start task: WKURLSchemeTask) {
        let url = task.request.url!
        let file = root.appendingPathComponent(url.path == "/" ? "index.html" : url.path).standardizedFileURL
        let types = ["html": "text/html", "js": "text/javascript", "css": "text/css"]
        guard file.path.hasPrefix(root.path + "/"), let data = try? Data(contentsOf: file) else {
            task.didFailWithError(URLError(.fileDoesNotExist))
            return
        }
        task.didReceive(HTTPURLResponse(url: url, statusCode: 200, httpVersion: nil,
                                        headerFields: ["Content-Type": types[file.pathExtension] ?? "application/octet-stream"])!)
        task.didReceive(data)
        task.didFinish()
    }
    func webView(_ webView: WKWebView, stop task: WKURLSchemeTask) {}
}

final class App: NSObject, NSApplicationDelegate, WKScriptMessageHandlerWithReply {
    private var window: NSWindow!
    private var web: WKWebView!
    private var store: Store!
    private let rig = Rig()
    private var previewTimer: Timer?
    private var awake: NSObjectProtocol?

    func applicationDidFinishLaunching(_ note: Notification) {
        do { store = try Store(path: Rig.folder.appendingPathComponent("hitlab.sqlite").path) }
        catch {
            NSAlert(error: error).runModal()
            NSApp.terminate(nil)
            return
        }
        let config = WKWebViewConfiguration()
        config.setURLSchemeHandler(WebFiles(root: Bundle.main.resourceURL!.appendingPathComponent("web")), forURLScheme: "hitlab")
        config.userContentController.addScriptMessageHandler(self, contentWorld: .page, name: "hitlab")
        web = WKWebView(frame: .zero, configuration: config)
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1440, height: 860),
                          styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        window.title = "HitLab"
        window.minSize = NSSize(width: 900, height: 600)
        window.contentView = web
        window.collectionBehavior = .fullScreenPrimary
        window.center()
        window.setFrameAutosaveName("main")
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        web.load(URLRequest(url: URL(string: "hitlab://app/")!))

        rig.onHit = { [weak self] in self?.send(hit: $0) }
        rig.onMissed = { [weak self] in self?.js("hitlab.missed", $0) }
        rig.onMoved = { [weak self] in self?.js("hitlab.moved", NSNull()) }
        rig.onState = { [weak self] s in
            self?.js("hitlab.state", s == HL_ARMED ? "armed" : s == HL_WAITING ? "waiting" : "tracking")
        }
        // A TV scoreboard should not go to sleep between hitters.
        awake = ProcessInfo.processInfo.beginActivity(options: [.idleDisplaySleepDisabled, .userInitiated], reason: "Hitting session")
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { true }

    private func js(_ function: String, _ argument: Any) {
        guard let data = try? JSONSerialization.data(withJSONObject: argument, options: .fragmentsAllowed) else { return }
        web.evaluateJavaScript("\(function)(\(String(decoding: data, as: UTF8.self)))")
    }

    private func send(hit: HLHit) {
        js("hitlab.hit", ["exit_mph": hit.exit_mph, "launch_deg": hit.launch_deg, "spray_deg": hit.spray_deg,
                          "height_m": hit.p0.2, "quality": Int(hit.quality), "direction_measured": hit.direction_measured != 0])
    }

    // MARK: requests from the page

    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage,
                               replyHandler: @escaping (Any?, String?) -> Void) {
        guard let body = message.body as? [String: Any], let cmd = body["cmd"] as? String else { return replyHandler(nil, "Bad request") }
        if cmd == "camera.start" { return startCamera(body["id"] as? String ?? "", replyHandler) }
        do { replyHandler(try handle(cmd, body) ?? "", nil) }
        catch { replyHandler(nil, error.localizedDescription) }
    }

    private func startCamera(_ id: String, _ reply: @escaping (Any?, String?) -> Void) {
        AVCaptureDevice.requestAccess(for: .video) { allowed in
            DispatchQueue.main.async {
                guard allowed else { return reply(nil, "Camera access is off. Allow HitLab in System Settings, Privacy & Security, Camera.") }
                do { try self.rig.start(id: id); reply("Camera is on.", nil) } catch { reply(nil, error.localizedDescription) }
            }
        }
    }

    private func handle(_ cmd: String, _ body: [String: Any]) throws -> Any? {
        let slot = body["slot"] as? Int ?? 0
        switch cmd {
        case "ready":
            if let i = CommandLine.arguments.firstIndex(of: "--clip"), CommandLine.arguments.count > i + 1 {
                try replay(URL(fileURLWithPath: CommandLine.arguments[i + 1]))
            }
            return nil
        case "hitters.list": return try store.hitters()
        case "hitters.add": return try store.addHitter(name: body["name"] as? String ?? "", age: body["age"] as? String ?? "10U")
        case "hits.list": return try store.hits(hitter: body["hitter"] as? Int ?? 0)
        case "hits.save": try store.saveHit(body["hit"] as? [String: Any] ?? [:]); return nil
        case "cameras.state": return cameraState()
        case "camera.stop": rig.stop(id: body["id"] as? String ?? ""); return "Camera is off."
        case "camera.exposure": return try rig.setExposure(body["value"] as? Int ?? 10)
        case "camera.gain": return try rig.setGain(body["value"] as? Int ?? 50)
        case "lens.capture": return try rig.captureLens(slot)
        case "lens.solve": return try rig.solveLens(slot)
        case "place": return try rig.place(spacing: (body["spacing"] as? NSNumber)?.doubleValue ?? 0)
        case "tee": return try rig.findTee(slot, u: (body["u"] as? NSNumber)?.doubleValue ?? 0, v: (body["v"] as? NSNumber)?.doubleValue ?? 0)
        case "arm": try rig.arm(); return nil
        case "clips": rig.saveClips = body["on"] as? Bool ?? false; return nil
        case "preview": setPreview(body["on"] as? Bool ?? false); return nil
        case "print":
            let url = Rig.folder.appendingPathComponent("HitLab targets.pdf")
            try Targets.writePDF(to: url)
            NSWorkspace.shared.open(url)
            return "Opened the targets. Print at 100% size."
        default: throw Problem("Unknown request: \(cmd)")
        }
    }

    private func cameraState() -> [String: Any] {
        ["cameras": rig.slots.enumerated().map { i, s in
            ["slot": i, "id": s.stream.device.uniqueID, "name": s.stream.device.localizedName, "fps": s.stream.fps,
             "lens": s.lens, "placed": s.placed, "tee": s.tee, "views": s.views, "exposure_ok": s.exposureOK] as [String: Any]
        }, "devices": CameraStream.devices().map { d in
            ["id": d.uniqueID, "name": d.localizedName,
             "slot": rig.slots.firstIndex { $0.stream.device.uniqueID == d.uniqueID }.map { $0 as Any } ?? NSNull()] as [String: Any]
        }]
    }

    private func setPreview(_ on: Bool) {
        previewTimer?.invalidate()
        previewTimer = nil
        guard on else { return }
        previewTimer = Timer.scheduledTimer(withTimeInterval: 0.15, repeats: true) { [weak self] _ in
            guard let self else { return }
            for i in self.rig.slots.indices {
                guard let (pixels, w, h) = self.rig.preview(i), let provider = CGDataProvider(data: pixels as CFData),
                      let image = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 8, bytesPerRow: w,
                                          space: CGColorSpaceCreateDeviceGray(), bitmapInfo: [], provider: provider,
                                          decode: nil, shouldInterpolate: false, intent: .defaultIntent),
                      let jpeg = NSBitmapImageRep(cgImage: image).representation(using: .jpeg, properties: [.compressionFactor: 0.6])
                else { continue }
                self.js("hitlab.camera", ["type": "preview", "slot": i, "jpeg": jpeg.base64EncodedString()])
            }
        }
    }

    // MARK: clips

    @objc func openClip() {
        let panel = NSOpenPanel()
        panel.directoryURL = Rig.folder.appendingPathComponent("clips")
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do { try replay(url) } catch { NSAlert(error: error).runModal() }
    }

    @objc func showSwingLog() {
        guard FileManager.default.fileExists(atPath: SwingLog.url.path) else {
            let alert = NSAlert()
            alert.messageText = "No swings logged yet"
            alert.informativeText = "HitLab adds a line each time the ball leaves the tee while the cameras are ready."
            alert.runModal()
            return
        }
        NSWorkspace.shared.open(SwingLog.url)
    }

    private func replay(_ url: URL) throws {
        let (event, hit) = try Clip(contentsOf: url).replay()
        if event == HL_HIT { send(hit: hit) } else { js("hitlab.missed", "replayed clip") }
    }
}

let app = NSApplication.shared
let delegate = App()
app.delegate = delegate
app.setActivationPolicy(.regular)

let menu = NSMenu()
func submenu(_ title: String, _ items: [NSMenuItem]) {
    let holder = NSMenuItem()
    holder.submenu = NSMenu(title: title)
    items.forEach { holder.submenu!.addItem($0) }
    menu.addItem(holder)
}
submenu("HitLab", [NSMenuItem(title: "Quit HitLab", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")])
submenu("File", [NSMenuItem(title: "Replay Clip...", action: #selector(App.openClip), keyEquivalent: "o"),
                 NSMenuItem(title: "Show Swing Log", action: #selector(App.showSwingLog), keyEquivalent: "l")])
submenu("Edit", [NSMenuItem(title: "Cut", action: #selector(NSText.cut(_:)), keyEquivalent: "x"),
                 NSMenuItem(title: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c"),
                 NSMenuItem(title: "Paste", action: #selector(NSText.paste(_:)), keyEquivalent: "v")])
let full = NSMenuItem(title: "Full Screen", action: #selector(NSWindow.toggleFullScreen(_:)), keyEquivalent: "f")
full.keyEquivalentModifierMask = [.command, .control]
submenu("View", [full])
app.mainMenu = menu
app.run()
