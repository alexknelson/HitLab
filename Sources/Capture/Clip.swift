import Foundation
import BallTracker

/// Raw frames around one hit, with the calibration used, so tuning can be repeated offline.
public struct Clip {
    public struct Frame {
        public var cam: Int
        public var t: Double
        public var pixels: Data
        public init(cam: Int, t: Double, pixels: Data) { self.cam = cam; self.t = t; self.pixels = pixels }
    }
    public var cameras: [HLCamera]
    public var tee: [Double]
    public var frames: [Frame]

    public init(cameras: [HLCamera], tee: [Double], frames: [Frame]) {
        self.cameras = cameras; self.tee = tee; self.frames = frames
    }

    private struct Header: Codable {
        var cameras: [Data], tee: [Double], cams: [Int], times: [Double], sizes: [Int]
    }
    private static let magic = Data("HLCLIP1\n".utf8)

    public func write(to url: URL) throws {
        let header = try JSONEncoder().encode(Header(
            cameras: cameras.map { withUnsafeBytes(of: $0) { Data($0) } }, tee: tee,
            cams: frames.map(\.cam), times: frames.map(\.t), sizes: frames.map(\.pixels.count)))
        var raw = Data()
        for f in frames { raw.append(f.pixels) }
        var out = Clip.magic
        withUnsafeBytes(of: UInt32(header.count).littleEndian) { out.append(contentsOf: $0) }
        out.append(header)
        out.append(try (raw as NSData).compressed(using: .lz4) as Data)
        try out.write(to: url, options: .atomic)
    }

    public init(contentsOf url: URL) throws {
        let data = try Data(contentsOf: url)
        let start = Clip.magic.count
        guard data.count > start + 4, data.prefix(start) == Clip.magic else { throw Problem("Not a HitLab clip.") }
        let length = data[start..<start + 4].enumerated().reduce(0) { $0 + Int($1.element) << (8 * $1.offset) }
        guard data.count > start + 4 + length else { throw Problem("This clip is cut short.") }
        guard let header = try? JSONDecoder().decode(Header.self, from: data.subdata(in: start + 4..<start + 4 + length)),
              let raw = try? (data.subdata(in: start + 4 + length..<data.count) as NSData).decompressed(using: .lz4) as Data,
              header.tee.count == 3, (1...2).contains(header.cameras.count),
              header.cams.count == header.times.count, header.cams.count == header.sizes.count,
              header.sizes.allSatisfy({ $0 >= 0 }), header.sizes.reduce(0, +) == raw.count,
              header.cameras.allSatisfy({ $0.count == MemoryLayout<HLCamera>.size })
        else { throw Problem("This clip is damaged.") }
        cameras = header.cameras.map { d in d.withUnsafeBytes { $0.loadUnaligned(as: HLCamera.self) } }
        tee = header.tee
        frames = []
        var at = 0
        for i in header.cams.indices {
            let cam = header.cams[i], size = header.sizes[i]
            guard cameras.indices.contains(cam), size == Int(cameras[cam].width) * Int(cameras[cam].height)
            else { throw Problem("This clip is damaged.") }
            frames.append(Frame(cam: cam, t: header.times[i], pixels: raw.subdata(in: at..<at + size)))
            at += size
        }
    }

    /// Run the clip through a fresh engine.
    public func replay() -> (event: HLEvent, hit: HLHit) {
        var hit = HLHit()
        guard let engine = hl_engine_create(cameras, Int32(cameras.count), tee) else { return (HL_NOTHING, hit) }
        defer { hl_engine_destroy(engine) }
        for f in frames {
            let event = f.pixels.withUnsafeBytes { p in
                hl_engine_push(engine, Int32(f.cam), p.bindMemory(to: UInt8.self).baseAddress, Int32(cameras[f.cam].width), f.t, &hit)
            }
            if event != HL_NOTHING { return (event, hit) }
        }
        return (HL_NOTHING, hit)
    }

    /// A rendered hit, for trying the pipeline without cameras.
    public static func synthetic(mph: Double, launch: Double, spray: Double, cameras count: Int, seed: UInt32) -> Clip {
        final class Box { var frames: [Frame] = [] }
        let box = Box()
        var cams = [HLCamera](repeating: HLCamera(), count: 2)
        var tee = [0.0, 0, 0]
        hl_synthetic_hit(mph, launch, spray, Int32(count), seed, &cams, &tee, { context, cam, gray, w, h, t in
            Unmanaged<Box>.fromOpaque(context!).takeUnretainedValue().frames
                .append(Frame(cam: Int(cam), t: t, pixels: Data(bytes: gray!, count: Int(w * h))))
        }, Unmanaged.passUnretained(box).toOpaque())
        return Clip(cameras: Array(cams.prefix(count)), tee: tee, frames: box.frames)
    }
}
