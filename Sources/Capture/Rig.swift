import AVFoundation
import BallTracker

/// The cameras in use, their calibration, and the engine watching the tee.
public final class Rig {
    public final class Slot {
        public let stream: CameraStream
        public internal(set) var camera = HLCamera()
        public internal(set) var lens = false, placed = false, tee = false, exposureOK = false
        public internal(set) var teePosition = [0.0, 0, 0]
        var calibration: OpaquePointer?
        var latest = Data()
        var width = 0, height = 0
        public var views: Int { calibration.map { Int(hl_lens_views($0)) } ?? 0 }
        init(_ stream: CameraStream) { self.stream = stream }
        deinit { if let calibration { hl_lens_destroy(calibration) } }
    }

    public private(set) var slots: [Slot] = []
    public var saveClips = false
    public var onHit: ((HLHit) -> Void)?
    public var onMissed: ((String) -> Void)?
    public var onState: ((HLState) -> Void)?
    public var onMoved: (() -> Void)?

    private var engine: OpaquePointer?
    private var lastState = HL_WAITING
    private var buffer: [Clip.Frame] = []
    private let lock = NSRecursiveLock()
    private let defaults = UserDefaults.standard

    public static let folder: URL = {
        let url = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("HitLab")
        try? FileManager.default.createDirectory(at: url.appendingPathComponent("clips"), withIntermediateDirectories: true)
        return url
    }()

    public init() {}

    // MARK: cameras

    public func start(id: String) throws {
        guard slots.count < 2 else { throw Problem("Two cameras is the most HitLab can use.") }
        guard let device = CameraStream.devices().first(where: { $0.uniqueID == id }) else { throw Problem("That camera is no longer connected.") }
        disarm()
        let slot = Slot(try CameraStream(device: device))
        if let saved = defaults.data(forKey: "lens.\(id)"), saved.count == MemoryLayout<HLCamera>.size {
            slot.camera = saved.withUnsafeBytes { $0.loadUnaligned(as: HLCamera.self) }
            slot.lens = true
        }
        locked { slots.append(slot) }
        slot.stream.onFrame = { [weak self, weak slot] frame in
            guard let self, let slot else { return }
            self.receive(frame, slot)
        }
    }

    public func stop(id: String) {
        disarm()
        locked {
            slots.filter { $0.stream.device.uniqueID == id }.forEach { $0.stream.stop() }
            slots.removeAll { $0.stream.device.uniqueID == id }
        }
    }

    public func setExposure(_ tenths: Int) throws -> String {
        guard !slots.isEmpty else { throw Problem("Turn on a camera first.") }
        var notes: [String] = []
        for (i, slot) in slots.enumerated() {
            let r = slot.stream.setExposure(tenths)
            slot.exposureOK = r.ok
            notes.append("Camera \(i + 1): \(r.detail)")
        }
        return notes.joined(separator: " ")
    }

    public func setGain(_ percent: Int) throws -> String {
        guard !slots.isEmpty else { throw Problem("Turn on a camera first.") }
        return slots.enumerated().map { i, slot in "Camera \(i + 1): \(slot.stream.setGain(percent).detail)" }.joined(separator: " ")
    }

    // MARK: calibration

    public func captureLens(_ index: Int) throws -> String {
        let slot = try self.slot(index)
        let (pixels, w, h) = try snapshot(slot)
        if slot.calibration == nil { slot.calibration = hl_lens_create(Int32(w), Int32(h)) }
        let corners = pixels.withUnsafeBytes { hl_lens_add(slot.calibration, $0.bindMemory(to: UInt8.self).baseAddress, Int32(w)) }
        return corners > 0 ? "Good view, \(corners) corners found." : "Could not read the checkerboard. Hold it still, fill more of the picture, and avoid glare."
    }

    public func solveLens(_ index: Int) throws -> String {
        let slot = try self.slot(index)
        guard let calibration = slot.calibration, slot.views >= 8 else { throw Problem("Capture at least 8 good views first. 12 or more is better.") }
        var camera = HLCamera()
        let rms = hl_lens_solve(calibration, &camera)
        guard rms >= 0, rms < 1.5 else {
            hl_lens_destroy(calibration)
            slot.calibration = nil
            throw Problem("The views did not agree with each other. Make sure the board is flat, then capture a new set.")
        }
        disarm()
        slot.camera = camera
        slot.lens = true
        slot.placed = false
        slot.tee = false
        defaults.set(withUnsafeBytes(of: camera) { Data($0) }, forKey: "lens.\(slot.stream.device.uniqueID)")
        return String(format: "Lens calibrated, average error %.2f pixels. It is saved for this camera on this USB port.", rms)
    }

    public func place(spacing: Double) throws -> String {
        guard !slots.isEmpty else { throw Problem("Turn on a camera first.") }
        guard (0.4...2.5).contains(spacing) else { throw Problem("Check the distance between the markers.") }
        disarm()
        for (i, slot) in slots.enumerated() {
            guard slot.lens else { throw Problem("Calibrate the lens of camera \(i + 1) first.") }
            let (pixels, w, _) = try snapshot(slot)
            let rms = pixels.withUnsafeBytes { hl_place_camera($0.bindMemory(to: UInt8.self).baseAddress, Int32(w), spacing, &slot.camera) }
            slot.placed = rms >= 0 && rms < 2
            slot.tee = false
            if rms == -1 { throw Problem("Camera \(i + 1) cannot see marker T.") }
            if rms == -2 { throw Problem("Camera \(i + 1) cannot see marker F.") }
            if !slot.placed { throw Problem("Camera \(i + 1): the markers do not match the measured distance. Check it, and that both arrows point to center field.") }
        }
        return "Markers found. Now swap marker T for the tee."
    }

    /// u and v are fractions of the picture.
    public func findTee(_ index: Int, u: Double, v: Double) throws -> String {
        let slot = try self.slot(index)
        guard slot.placed else { throw Problem("Find the floor markers first.") }
        let (pixels, w, h) = try snapshot(slot)
        slot.camera.radius_scale = 1
        let ok = pixels.withUnsafeBytes {
            hl_find_tee($0.bindMemory(to: UInt8.self).baseAddress, Int32(w), u * Double(w), v * Double(h), &slot.camera, &slot.teePosition)
        }
        slot.tee = ok == 1
        guard slot.tee else { throw Problem("No ball there. Use a white ball, and set the tee exactly where marker T was.") }
        return String(format: "Ball found, %.0f inches off the ground.", slot.teePosition[2] / 0.0254)
    }

    // MARK: hitting

    public func arm() throws {
        guard !slots.isEmpty, slots.allSatisfy({ $0.lens && $0.placed && $0.tee }) else {
            throw Problem("Finish steps 1 to 5 for every camera first.")
        }
        let height = slots.map { $0.teePosition[2] }.reduce(0, +) / Double(slots.count)
        try locked {
            if let engine { hl_engine_destroy(engine) }
            engine = hl_engine_create(slots.map(\.camera), Int32(slots.count), [0, 0, height])
            guard engine != nil else { throw Problem("A camera cannot see the tee.") }
            buffer = []
            lastState = HL_WAITING
        }
        onState?(HL_WAITING)
    }

    public func disarm() {
        locked {
            if let engine { hl_engine_destroy(engine) }
            engine = nil
            buffer = []
        }
    }

    public func preview(_ index: Int) -> (Data, Int, Int)? {
        locked { slots.indices.contains(index) && !slots[index].latest.isEmpty
            ? (slots[index].latest, slots[index].width, slots[index].height) : nil }
    }

    private func receive(_ f: GrayFrame, _ slot: Slot) {
        var data = Data(count: f.width * f.height)
        data.withUnsafeMutableBytes { p in
            for y in 0..<f.height { memcpy(p.baseAddress! + y * f.width, f.pixels + y * f.stride, f.width) }
        }
        lock.lock(); defer { lock.unlock() }
        slot.latest = data
        slot.width = f.width
        slot.height = f.height
        guard let engine, let index = slots.firstIndex(where: { $0 === slot }),
              f.width == Int(slot.camera.width), f.height == Int(slot.camera.height) else { return }
        if saveClips {
            buffer.append(.init(cam: index, t: f.time, pixels: data))
            if buffer.count > 65 * slots.count { buffer.removeFirst() }
        }
        var hit = HLHit()
        let event = hl_engine_push(engine, Int32(index), f.pixels, Int32(f.stride), f.time, &hit)
        if event != HL_NOTHING {
            let line = SwingLog.describe(event, hit, cameras: slots.count)
            let clip = saveClip()
            SwingLog.append(clip.map { "\(line) | clip \($0)" } ?? line)
            if event == HL_HIT { DispatchQueue.main.async { self.onHit?(hit) } }
            else if event == HL_MISSED {                    // ignored swings stay quiet on screen
                let reason = withUnsafeBytes(of: hit.reason) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
                DispatchQueue.main.async { self.onMissed?(reason) }
            }
        }
        let state = hl_engine_state(engine)
        if state != lastState {
            lastState = state
            if state == HL_ARMED {
                let shift = hl_tee_shift(f.pixels, Int32(f.stride), &slot.camera, slot.teePosition)
                if shift > 5 { DispatchQueue.main.async { self.onMoved?() }; return }
            }
            DispatchQueue.main.async { self.onState?(state) }
        }
    }

    /// Returns the clip's file name when one is being saved.
    private func saveClip() -> String? {
        guard saveClips, !buffer.isEmpty else { return nil }
        let height = slots.map { $0.teePosition[2] }.reduce(0, +) / Double(slots.count)
        let clip = Clip(cameras: slots.map(\.camera), tee: [0, 0, height], frames: buffer)
        buffer = []
        let name = "\(Int(Date().timeIntervalSince1970 * 1000)).hlclip"
        DispatchQueue.global(qos: .utility).async {
            let clips = Rig.folder.appendingPathComponent("clips")
            do { try clip.write(to: clips.appendingPathComponent(name)) }
            catch { NSLog("HitLab could not save a clip: \(error.localizedDescription)") }
            // Keep the newest 20; each is 50 to 120 MB.
            let old = ((try? FileManager.default.contentsOfDirectory(atPath: clips.path)) ?? [])
                .filter { $0.hasSuffix(".hlclip") }.sorted().dropLast(20)
            for name in old { try? FileManager.default.removeItem(at: clips.appendingPathComponent(name)) }
        }
        return name
    }

    private func slot(_ i: Int) throws -> Slot {
        guard slots.indices.contains(i) else { throw Problem("That camera is not on.") }
        return slots[i]
    }

    private func snapshot(_ slot: Slot) throws -> (Data, Int, Int) {
        try locked {
            guard !slot.latest.isEmpty else { throw Problem("No picture from the camera yet.") }
            return (slot.latest, slot.width, slot.height)
        }
    }

    private func locked<T>(_ body: () throws -> T) rethrows -> T {
        lock.lock(); defer { lock.unlock() }
        return try body()
    }
}
