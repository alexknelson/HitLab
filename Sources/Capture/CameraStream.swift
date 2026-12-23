import AVFoundation
import UVC

/// One 8-bit grayscale frame. The pointer is only valid during the callback.
public struct GrayFrame {
    public let pixels: UnsafePointer<UInt8>
    public let stride: Int, width: Int, height: Int
    public let time: Double
}

public struct ExposureResult {
    public let ok: Bool
    public let detail: String
}

/// A USB camera running at its fastest 720p mode, stamped on the host clock.
public final class CameraStream: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    public let device: AVCaptureDevice
    public private(set) var formatDescription = ""
    public private(set) var dropped = 0
    public var onFrame: ((GrayFrame) -> Void)?

    private let session = AVCaptureSession()
    private let queue: DispatchQueue
    private var times: [Double] = []
    private let lock = NSLock()

    public static func devices() -> [AVCaptureDevice] {
        AVCaptureDevice.DiscoverySession(deviceTypes: [.external], mediaType: .video, position: .unspecified).devices
    }

    public init(device: AVCaptureDevice) throws {
        self.device = device
        queue = DispatchQueue(label: "camera.\(device.uniqueID)", qos: .userInteractive)
        super.init()

        let input = try AVCaptureDeviceInput(device: device)
        let output = AVCaptureVideoDataOutput()
        output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarFullRange]
        output.alwaysDiscardsLateVideoFrames = false
        output.setSampleBufferDelegate(self, queue: queue)
        session.beginConfiguration()
        guard session.canAddInput(input), session.canAddOutput(output) else {
            throw Problem("This camera cannot be opened. Is another app using it?")
        }
        session.addInput(input)
        session.addOutput(output)
        session.commitConfiguration()

        // Fastest mode at 1280 wide; otherwise the fastest there is.
        func fps(_ f: AVCaptureDevice.Format) -> Double { f.videoSupportedFrameRateRanges.map(\.maxFrameRate).max() ?? 0 }
        func size(_ f: AVCaptureDevice.Format) -> CMVideoDimensions { CMVideoFormatDescriptionGetDimensions(f.formatDescription) }
        let wide = device.formats.filter { size($0).width == 1280 }
        guard let best = (wide.isEmpty ? device.formats : wide).max(by: { fps($0) < fps($1) }),
              let range = best.videoSupportedFrameRateRanges.max(by: { $0.maxFrameRate < $1.maxFrameRate })
        else { throw Problem("This camera reports no video modes.") }
        try device.lockForConfiguration()
        device.activeFormat = best
        device.activeVideoMinFrameDuration = range.minFrameDuration
        device.activeVideoMaxFrameDuration = range.minFrameDuration
        // Keep the lock until the session runs, or the session may reset the format.
        session.startRunning()
        device.unlockForConfiguration()
        let code = CMFormatDescriptionGetMediaSubType(best.formatDescription)
        let name = String([24, 16, 8, 0].map { Character(UnicodeScalar(UInt8((code >> $0) & 0xFF))) })
        formatDescription = "\(size(best).width)x\(size(best).height) \(name) at up to \(Int(range.maxFrameRate.rounded())) fps"
    }

    public func stop() {
        onFrame = nil
        session.stopRunning()
    }

    /// Frames per second over the last second.
    public var fps: Double {
        lock.lock(); defer { lock.unlock() }
        guard let first = times.first, let last = times.last, last > first else { return 0 }
        return Double(times.count - 1) / (last - first)
    }

    /// Exposure in units of 0.1 ms. 10 = 1 ms.
    public func setExposure(_ tenths: Int) -> ExposureResult {
        guard let id = usbLocation else {
            return ExposureResult(ok: false, detail: "This camera has no USB address, so its exposure cannot be set.")
        }
        let r = uvc_set_exposure(id, UInt32(tenths))
        if r.found == 0 { return ExposureResult(ok: false, detail: "This camera has no standard USB exposure control.") }
        if r.kern_return != 0 {
            return ExposureResult(ok: false, detail: String(format: "macOS refused the exposure command (0x%08x).", UInt32(bitPattern: r.kern_return)))
        }
        let ms = Double(r.applied) / 10
        return ExposureResult(ok: r.applied == UInt32(tenths),
                              detail: "Exposure is \(ms) ms (camera allows \(Double(r.minimum) / 10) to \(Double(r.maximum) / 10) ms).")
    }

    /// percent of the camera's gain range; -1 restores its default.
    public func setGain(_ percent: Int) -> ExposureResult {
        guard let id = usbLocation else {
            return ExposureResult(ok: false, detail: "This camera has no USB address, so its gain cannot be set.")
        }
        let r = uvc_set_gain(id, Int32(percent))
        if r.found == 0 { return ExposureResult(ok: false, detail: "This camera has no standard USB gain control.") }
        if r.kern_return != 0 {
            return ExposureResult(ok: false, detail: String(format: "The camera refused the gain command (0x%08x).", UInt32(bitPattern: r.kern_return)))
        }
        return ExposureResult(ok: r.applied == r.requested, detail: "Gain is \(r.applied) (camera allows \(r.minimum) to \(r.maximum)).")
    }

    public func setAutoExposure() { if let id = usbLocation { _ = uvc_set_auto_exposure(id) } }

    /// USB cameras have a unique ID of 0x<location><vendor><product>.
    private var usbLocation: UInt32? {
        let hex = device.uniqueID.lowercased().replacingOccurrences(of: "0x", with: "")
        return UInt64(hex, radix: 16).map { UInt32($0 >> 32) }.flatMap { $0 == 0 ? nil : $0 }
    }

    public func captureOutput(_ output: AVCaptureOutput, didOutput sample: CMSampleBuffer, from connection: AVCaptureConnection) {
        guard let buffer = CMSampleBufferGetImageBuffer(sample) else { return }
        var stamp = CMSampleBufferGetPresentationTimeStamp(sample)
        if let clock = session.synchronizationClock {
            stamp = CMSyncConvertTime(stamp, from: clock, to: CMClockGetHostTimeClock())
        }
        let t = stamp.seconds
        lock.lock()
        times.append(t)
        while let first = times.first, t - first > 1 { times.removeFirst() }
        lock.unlock()

        CVPixelBufferLockBaseAddress(buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddressOfPlane(buffer, 0) else { return }
        onFrame?(GrayFrame(pixels: UnsafePointer(base.assumingMemoryBound(to: UInt8.self)),
                           stride: CVPixelBufferGetBytesPerRowOfPlane(buffer, 0),
                           width: CVPixelBufferGetWidthOfPlane(buffer, 0),
                           height: CVPixelBufferGetHeightOfPlane(buffer, 0), time: t))
    }

    public func captureOutput(_ output: AVCaptureOutput, didDrop sample: CMSampleBuffer, from connection: AVCaptureConnection) {
        dropped += 1
    }
}

public struct Problem: LocalizedError {
    public let errorDescription: String?
    public init(_ text: String) { errorDescription = text }
}
