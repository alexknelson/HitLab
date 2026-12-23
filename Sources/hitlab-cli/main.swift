import AVFoundation
import Capture
import Foundation
import BallTracker

let args = Array(CommandLine.arguments.dropFirst())

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data((message + "\n").utf8))
    exit(1)
}
func number(_ i: Int, _ fallback: Double) -> Double { args.count > i ? Double(args[i]) ?? fallback : fallback }

func selftest(hits: Int) {
    var passed = true
    func check(_ ok: Bool, _ text: String) { print(ok ? "PASS" : "FAIL", text); passed = passed && ok }
    for cameras in [2, 1] {
        for spray in cameras == 2 ? [35.0] : [10.0, 35.0] {
            var config = HLTestConfig(hits: Int32(hits), cameras: Int32(cameras), min_mph: 30, max_mph: 90, max_spray_deg: spray, seed: 7)
            var r = HLTestResult()
            hl_selftest(&config, &r)
            let text = String(format: "%d camera(s), spray to %.0f: %.1f%% within 1.5 mph and 1.5 deg; 95th percentile error %.2f mph, %.2f deg launch, %.2f deg spray; %d missed, %d unnoticed, %.1f%% badly wrong",
                              cameras, spray, r.within_target * 100, r.speed_p95, r.launch_p95, r.spray_p95, r.missed, r.silent, r.reported_bad * 100)
            check(r.within_target >= 0.95 && r.reported_bad < 0.005, text)
        }
        let trials = 120
        let wrong = hl_false_trigger_test(Int32(trials), Int32(cameras), 3)
        check(wrong == 0, "\(cameras) camera(s): \(wrong) false hits in \(trials) practice swings, tee bumps and ball removals")
    }
    var lens = 0.0, angle = 0.0, position = 0.0
    let ok = hl_calibration_test(&lens, &angle, &position)
    check(ok == 1, String(format: "calibration: lens %.2f%%, angle %.2f deg, position %.0f mm", lens, angle, position))
    exit(passed ? 0 : 1)
}

/// Go/no-go test for one camera on this Mac.
func probe(seconds: Double) {
    let devices = CameraStream.devices()
    guard !devices.isEmpty else { fail("No USB camera found.") }
    let semaphore = DispatchSemaphore(value: 0)
    var allowed = false
    AVCaptureDevice.requestAccess(for: .video) { allowed = $0; semaphore.signal() }
    semaphore.wait()
    guard allowed else { fail("Camera access is off. Allow the app you ran this from (such as Terminal) in System Settings > Privacy & Security > Camera.") }
    var allPassed = true
    for device in devices {
        print("\n\(device.localizedName)")
        guard let stream = try? CameraStream(device: device) else { print("  FAIL could not open"); allPassed = false; continue }
        print("  mode: \(stream.formatDescription)")
        let lock = NSLock()
        var times: [Double] = [], levels: [Double] = []
        stream.onFrame = { f in
            var sum = 0, n = 0
            for y in Swift.stride(from: 0, to: f.height, by: 16) {
                for x in Swift.stride(from: 0, to: f.width, by: 16) { sum += Int(f.pixels[y * f.stride + x]); n += 1 }
            }
            lock.lock(); times.append(f.time); levels.append(Double(sum) / Double(max(1, n))); lock.unlock()
        }
        func measure(_ s: Double) -> (times: [Double], level: Double) {
            lock.lock(); times = []; levels = []; lock.unlock()
            Thread.sleep(forTimeInterval: s)
            lock.lock(); defer { lock.unlock() }
            let tail = levels.suffix(60)
            return (times, tail.reduce(0, +) / Double(max(1, tail.count)))
        }
        // Compare a long and a short exposure: the picture must actually change.
        let long = stream.setExposure(80)
        let bright = measure(2).level
        let short = stream.setExposure(10)
        print("  exposure: \(short.detail)")
        _ = measure(1)
        let run = measure(seconds)
        let gaps = zip(run.times.dropFirst(), run.times).map { ($0 - $1) * 1000 }.sorted()
        guard gaps.count > 10 else { print("  FAIL no frames arrived"); allPassed = false; stream.stop(); continue }
        let fps = 1000 * Double(gaps.count) / gaps.reduce(0, +)
        let p = { (q: Double) in gaps[min(gaps.count - 1, Int(q * Double(gaps.count)))] }
        print(String(format: "  frame rate: %.1f fps over %.0f s; gaps %.2f / %.2f / %.2f ms (1%% / median / 99%%); %d dropped",
                     fps, seconds, p(0.01), p(0.5), p(0.99), stream.dropped))
        print(String(format: "  brightness: %.0f at 8 ms, %.0f at 1 ms", bright, run.level))
        let fast = fps >= 95, exposed = long.ok && short.ok && run.level < bright * 0.6
        print("  \(fast ? "PASS" : "FAIL") frame rate (needs 95)")
        print("  \(exposed ? "PASS" : "FAIL") 1 ms exposure takes effect")
        print("  Now check by eye, in the app, that a ball is clearly visible under your lights.")
        allPassed = allPassed && fast && exposed
        stream.setAutoExposure()
        stream.stop()
    }
    exit(allPassed ? 0 : 1)
}

switch args.first {
case "selftest": selftest(hits: Int(number(1, 1000)))
case "probe": probe(seconds: number(1, 60))
case "targets":
    let url = URL(fileURLWithPath: args.count > 1 ? args[1] : "targets.pdf")
    do { try Targets.writePDF(to: url); print("Wrote \(url.path)") } catch { fail(error.localizedDescription) }
case "sample":
    guard args.count > 1 else { fail("usage: hitlab-cli sample out.hlclip [mph] [launch] [spray] [cameras]") }
    let clip = Clip.synthetic(mph: number(2, 65), launch: number(3, 22), spray: number(4, -8), cameras: min(2, max(1, Int(number(5, 1)))), seed: 42)
    do { try clip.write(to: URL(fileURLWithPath: args[1])) } catch { fail(error.localizedDescription) }
case "replay":
    guard args.count > 1 else { fail("usage: hitlab-cli replay clip.hlclip ...") }
    for path in args.dropFirst() {
        do {
            let (event, hit) = try Clip(contentsOf: URL(fileURLWithPath: path)).replay()
            let name = URL(fileURLWithPath: path).lastPathComponent
            let reason = withUnsafeBytes(of: hit.reason) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
            if event == HL_HIT {
                print(String(format: "%@: %.1f mph, launch %.1f, spray %.1f, carry %.0f ft, %d sightings, %.2f px", name,
                             hit.exit_mph, hit.launch_deg, hit.spray_deg, hit.carry_ft, hit.used, hit.rms_px))
            } else { print("\(name): \(event == HL_MISSED ? "missed, \(reason)" : "no hit")") }
        } catch { fail("\(path): \(error.localizedDescription)") }
    }
case "flight":
    var carry = 0.0, total = 0.0, hang = 0.0
    hl_flight(number(1, 100), number(2, 28), number(3, 0), 0.75, nil, 0, &carry, &total, &hang)
    print("{\"carry\":\(carry),\"total\":\(total),\"hang\":\(hang)}")
default:
    print("""
    usage: hitlab-cli <command>
      probe [seconds]      test a connected camera: frame rate and 1 ms exposure
      selftest [hits]      accuracy on rendered hits
      targets [file.pdf]   printable calibration targets
      replay clip...       run saved clips through the engine again
      sample out [mph] [launch] [spray] [cameras]   make a rendered clip
    """)
}
