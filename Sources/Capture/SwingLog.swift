import BallTracker
import Foundation

/// One line of text per swing: what happened and why. No pictures and no names.
public enum SwingLog {
    public static let url = Rig.folder.appendingPathComponent("swings.log")

    public static func describe(_ event: HLEvent, _ hit: HLHit, cameras: Int) -> String {
        let reason = withUnsafeBytes(of: hit.reason) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        let what: String
        switch event {
        case HL_HIT:
            what = String(format: "COUNTED  %.1f mph, launch %.1f, spray %.1f, carry %.0f ft, %.2f px", hit.exit_mph,
                          hit.launch_deg, hit.spray_deg, hit.carry_ft, hit.rms_px)
        case HL_MISSED: what = "MISSED   \(reason)"
        case HL_IGNORED: what = "IGNORED  \(reason)"
        default: return "NOTHING  the ball never left the tee"
        }
        let seen = [hit.seen.0, hit.seen.1].prefix(cameras).map(String.init).joined(separator: "+")
        let contrast = [hit.contrast.0, hit.contrast.1].prefix(cameras).map { String(format: "%.0f", $0) }.joined(separator: "+")
        return "\(what) | frames seen \(seen), tee contrast \(contrast)"
    }

    static func append(_ line: String) {
        let stamp = ISO8601DateFormatter.string(from: Date(), timeZone: .current, formatOptions: [.withInternetDateTime])
        let data = Data("\(stamp)  \(line)\n".utf8)
        do {
            if !FileManager.default.fileExists(atPath: url.path) { try Data().write(to: url) }
            let file = try FileHandle(forWritingTo: url)
            defer { try? file.close() }
            try file.seekToEnd()
            try file.write(contentsOf: data)
        } catch { NSLog("HitLab could not write the swing log: \(error.localizedDescription)") }
    }
}
