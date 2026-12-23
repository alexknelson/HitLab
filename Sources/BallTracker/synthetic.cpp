// Rendered hits with known answers: blur, noise, dropped frames, unsynchronised cameras,
// a swinging bat, and imperfect calibration.
#include "common.hpp"
#include <atomic>
#include <random>
#include <thread>

using namespace hl;

namespace {

constexpr int W = 1280, H = 720;
constexpr double kFps = 100, kExposure = 0.001;
const double kTee[3] = {0, 0, 0.75};

std::vector<HLCamera> rig(int count) {
    const double look[3] = {0.9, 0, 0.9};
    const double left[3] = {0.8, -2.4, 1.8}, right[3] = {0.9, 2.4, 1.8};
    std::vector<HLCamera> cams{hl_camera_look_at(left, look, 70, W, H)};
    if (count == 2) cams.push_back(hl_camera_look_at(right, look, 70, W, H));
    return cams;
}

struct Scene {
    std::vector<uint8_t> plate[4];    // background with different noise

    explicit Scene(unsigned seed) {
        std::mt19937 rng(seed);
        std::normal_distribution<float> noise(0, 3);
        std::uniform_int_distribution<int> px(0, W - 1), py(0, H - 1), shade(25, 110);
        std::vector<float> base(W * H);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) base[y * W + x] = 45 + 30.0f * y / H;
        for (int i = 0; i < 40; i++) {   // clutter: poles, boxes, netting posts
            int x0 = px(rng), y0 = py(rng), w = 4 + px(rng) % 90, h = 4 + py(rng) % 120, s = shade(rng);
            for (int y = y0; y < std::min(H, y0 + h); y++)
                for (int x = x0; x < std::min(W, x0 + w); x++) base[y * W + x] = s;
        }
        for (auto &p : plate) {
            p.resize(W * H);
            for (int i = 0; i < W * H; i++) p[i] = (uint8_t)std::clamp(base[i] + noise(rng), 0.f, 255.f);
        }
    }
};

/// Stroke from a to b with round ends: a blurred ball or a bat.
void capsule(uint8_t *img, double au, double av, double bu, double bv, double r, double level) {
    double du = bu - au, dv = bv - av, len2 = du * du + dv * dv;
    int x0 = std::max(0, (int)(std::min(au, bu) - r - 2)), x1 = std::min(W - 1, (int)(std::max(au, bu) + r + 2));
    int y0 = std::max(0, (int)(std::min(av, bv) - r - 2)), y1 = std::min(H - 1, (int)(std::max(av, bv) + r + 2));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            double t = len2 > 0 ? std::clamp(((x - au) * du + (y - av) * dv) / len2, 0.0, 1.0) : 0;
            double d = std::hypot(x - au - t * du, y - av - t * dv);
            double cover = std::clamp(r + 0.5 - d, 0.0, 1.0);
            if (cover > 0) img[y * W + x] = (uint8_t)(img[y * W + x] * (1 - cover) + level * cover);
        }
}

void draw_ball(uint8_t *img, const HLCamera &c, const Vec3 &a, const Vec3 &b) {
    double wa[3] = {a.x, a.y, a.z}, wb[3] = {b.x, b.y, b.z}, au, av, bu, bv, za, zb;
    if (!hl_project(&c, wa, &au, &av, &za) || !hl_project(&c, wb, &bu, &bv, &zb)) return;
    capsule(img, au, av, bu, bv, c.fx * kBallRadius / ((za + zb) / 2), 215);
}

void draw_bat(uint8_t *img, const HLCamera &c, double angle) {
    Vec3 hands{-0.35, 0.35, 0.95};
    Vec3 tip = hands + Vec3{std::cos(angle), -std::sin(angle), -0.15} * 0.75;
    double wa[3] = {hands.x, hands.y, hands.z}, wb[3] = {tip.x, tip.y, tip.z}, au, av, bu, bv, z;
    if (hl_project(&c, wa, &au, &av, &z) && hl_project(&c, wb, &bu, &bv, &z))
        capsule(img, au, av, bu, bv, c.fx * 0.03 / z, 170);
}

/// The camera the engine believes in: a little different from the real one.
HLCamera perturb(const HLCamera &c, std::mt19937 &rng) {
    std::normal_distribution<double> n(0, 1);
    HLCamera p = c;
    double a = n(rng) * 0.003, b = n(rng) * 0.003, g = n(rng) * 0.003; // ~0.2 degrees
    double D[9] = {1, -g, b, g, 1, -a, -b, a, 1};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            p.R[i * 3 + j] = D[i * 3] * c.R[j] + D[i * 3 + 1] * c.R[3 + j] + D[i * 3 + 2] * c.R[6 + j];
        p.t[i] = D[i * 3] * c.t[0] + D[i * 3 + 1] * c.t[1] + D[i * 3 + 2] * c.t[2] + n(rng) * 0.005;
    }
    p.fx *= 1 + n(rng) * 0.003;
    p.fy = p.fx;
    return p;
}

enum Kind { kHit, kSwingOnly, kBump, kRemoval };

struct Truth { double mph, launch, spray; };

/// Run one scenario through a fresh engine.
HLEvent run(Kind kind, const Truth &truth, const Scene &scene, int count, std::mt19937 &rng, HLHit &hit,
              HLCamera *out_cams = nullptr, HLFrameSink sink = nullptr, void *context = nullptr) {
    std::uniform_real_distribution<double> uni(0, 1);
    auto real = rig(count);
    std::vector<HLCamera> believed;
    for (auto &c : real) believed.push_back(perturb(c, rng));
    HLEngine *engine = hl_engine_create(believed.data(), count, kTee);
    if (!engine) return HL_NOTHING;
    if (out_cams) std::copy(believed.begin(), believed.end(), out_cams);

    double phase[2] = {uni(rng) / kFps, uni(rng) / kFps};
    double clock_skew[2] = {0, (uni(rng) - 0.5) * 0.004};  // timestamp error of camera 2
    double contact = 0.6 + uni(rng) * 0.01;
    double speed = truth.mph / kMphPerMs, la = truth.launch * kPi / 180, sp = truth.spray * kPi / 180;
    Vec3 p0{kTee[0], kTee[1], kTee[2]};
    Vec3 v{speed * std::cos(la) * std::cos(sp), -speed * std::cos(la) * std::sin(sp), speed * std::sin(la)};

    auto ball_at = [&](double t) -> Vec3 {
        if (kind == kHit) return short_flight(p0, v, t - contact);
        if (kind == kBump && t > contact) {          // rolls off the tee and drops
            double dt = t - contact;
            return p0 + Vec3{0.35 * dt, 0.1 * dt, -0.5 * kGravity * dt * dt};
        }
        if (kind == kRemoval && t > contact) {       // lifted away by hand
            double dt = t - contact;
            return p0 + Vec3{-0.4 * dt, 0.5 * dt, 0.9 * dt};
        }
        return p0;
    };

    std::vector<uint8_t> img(W * H);
    HLEvent event = HL_NOTHING;
    for (int i = 0; i < 100 && (sink || event == HL_NOTHING); i++) {
        for (int c = 0; c < count; c++) {
            double t = phase[c] + i / kFps;
            if (i > 40 && uni(rng) < 0.02) continue;            // dropped frame
            img = scene.plate[(i + c) % 4];
            Vec3 a = ball_at(t - kExposure / 2), b = ball_at(t + kExposure / 2);
            draw_ball(img.data(), real[c], a, b);
            if ((kind == kHit || kind == kSwingOnly) && std::fabs(t - contact) < 0.12) {
                double angle = (t - contact) * 18 - 0.35;       // bat passes just behind the ball
                draw_bat(img.data(), real[c], angle);
            }
            if (sink) { sink(context, c, img.data(), W, H, t + clock_skew[c]); continue; }
            HLEvent got = hl_engine_push(engine, c, img.data(), W, t + clock_skew[c], &hit);
            if (got != HL_NOTHING) event = got;
        }
    }
    hl_engine_destroy(engine);
    return event;
}

double percentile(std::vector<double> &v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, (size_t)(p * v.size()))];
}

template <class F> void parallel(int n, F body) {
    std::atomic<int> next{0};
    std::vector<std::thread> threads;
    for (unsigned k = 0; k < std::max(1u, std::thread::hardware_concurrency()); k++)
        threads.emplace_back([&] { for (int i; (i = next++) < n;) body(i); });
    for (auto &t : threads) t.join();
}

} // namespace

extern "C" void hl_selftest(const HLTestConfig *cfg, HLTestResult *out) {
    Scene scene(cfg->seed);
    struct One { HLEvent event; double speed, launch, spray; };
    std::vector<One> results(cfg->hits);
    parallel(cfg->hits, [&](int i) {
        std::mt19937 rng(cfg->seed * 7919 + i);
        std::uniform_real_distribution<double> uni(0, 1);
        Truth t{cfg->min_mph + uni(rng) * (cfg->max_mph - cfg->min_mph),
                -10 + uni(rng) * 45,
                (uni(rng) * 2 - 1) * cfg->max_spray_deg};
        HLHit hit{};
        HLEvent e = run(kHit, t, scene, cfg->cameras, rng, hit);
        results[i] = {e, std::fabs(hit.exit_mph - t.mph), std::fabs(hit.launch_deg - t.launch),
                      std::fabs(hit.spray_deg - t.spray)};
    });
    *out = HLTestResult{};
    out->hits = cfg->hits;
    std::vector<double> s, l, d;
    int ok = 0, bad = 0;
    for (auto &r : results) {
        if (r.event == HL_MISSED) out->missed++;
        else if (r.event == HL_NOTHING || r.event == HL_IGNORED) out->silent++;
        else {
            out->detected++;
            s.push_back(r.speed); l.push_back(r.launch); d.push_back(r.spray);
            if (r.speed <= 1.5 && r.launch <= 1.5) ok++;
            if (r.speed > 5 || r.launch > 5) bad++;
        }
    }
    out->speed_p50 = percentile(s, 0.5); out->speed_p95 = percentile(s, 0.95);
    out->launch_p50 = percentile(l, 0.5); out->launch_p95 = percentile(l, 0.95);
    out->spray_p50 = percentile(d, 0.5); out->spray_p95 = percentile(d, 0.95);
    out->within_target = cfg->hits ? (double)ok / cfg->hits : 0;
    out->reported_bad = out->detected ? (double)bad / out->detected : 0;
}

extern "C" int hl_false_trigger_test(int trials, int cameras, unsigned seed) {
    Scene scene(seed);
    std::atomic<int> false_hits{0};
    parallel(trials, [&](int i) {
        std::mt19937 rng(seed * 104729 + i);
        const Kind kinds[3] = {kSwingOnly, kBump, kRemoval};
        HLHit hit{};
        if (run(kinds[i % 3], {0, 0, 0}, scene, cameras, rng, hit) == HL_HIT) false_hits++;
    });
    return false_hits;
}

extern "C" void hl_synthetic_hit(double mph, double launch, double spray, int cameras, unsigned seed,
                                 HLCamera *out_cameras, double out_tee[3], HLFrameSink sink, void *context) {
    Scene scene(seed);
    std::mt19937 rng(seed);
    HLHit hit{};
    std::copy(kTee, kTee + 3, out_tee);
    run(kHit, {mph, launch, spray}, scene, cameras, rng, hit, out_cameras, sink, context);
}
