// Tee watching, arming, tracking and reporting. The app, replay and tests all use this.
#include "common.hpp"
#include <cstdio>
#include <cstring>
#include <deque>

using namespace hl;

namespace {

struct Frame {
    double t;
    std::vector<uint8_t> px;
};

struct CamState {
    HLCamera cam;
    std::vector<float> average;       // running background
    std::vector<uint8_t> background;
    std::deque<Frame> recent;         // last frames, kept for tracking
    double tee_u = 0, tee_v = 0, tee_r = 0;
    bool tee_visible = false;
    float tee_level = 0;              // brightness of the resting ball
    float contrast = 0;               // ball minus surroundings
    int still = 0, gone = 0, seen = 0;
};

constexpr int kStillFrames = 30;      // ~0.3 s of a resting ball arms the engine
constexpr double kTrackSeconds = 0.16;
constexpr size_t kKeep = 8;

/// Mean brightness inside the ball and in a ring around it.
void tee_patch(const CamState &s, const uint8_t *g, int stride, float &inner, float &ring) {
    double in = 0, out = 0;
    int ni = 0, no = 0;
    int R = (int)std::ceil(s.tee_r * 1.8);
    for (int y = (int)s.tee_v - R; y <= (int)s.tee_v + R; y++) {
        if (y < 0 || y >= s.cam.height) continue;
        for (int x = (int)s.tee_u - R; x <= (int)s.tee_u + R; x++) {
            if (x < 0 || x >= s.cam.width) continue;
            double d = std::hypot(x - s.tee_u, y - s.tee_v);
            if (d < s.tee_r * 0.7) { in += g[y * stride + x]; ni++; }
            else if (d > s.tee_r * 1.3 && d < s.tee_r * 1.8 && y < s.tee_v) { out += g[y * stride + x]; no++; }
        }
    }
    inner = ni ? (float)(in / ni) : 0;
    ring = no ? (float)(out / no) : 0;
}

} // namespace

struct HLEngine {
    std::vector<CamState> cams;
    std::vector<HLCamera> models;
    double tee[3];
    HLState state = HL_WAITING;
    double trigger = 0;

    void learn(CamState &s, const uint8_t *g, int stride) {
        if (s.seen++ % 4) return;
        int w = s.cam.width, h = s.cam.height;
        float alpha = s.seen < 40 ? 0.25f : 0.06f;
        bool first = s.seen == 1;
        for (int y = 0; y < h; y++) {
            const uint8_t *row = g + (size_t)y * stride;
            float *a = &s.average[(size_t)y * w];
            uint8_t *b = &s.background[(size_t)y * w];
            for (int x = 0; x < w; x++) {
                a[x] = first ? row[x] : a[x] + alpha * (row[x] - a[x]);
                b[x] = (uint8_t)a[x];
            }
        }
        // The background must not contain the resting ball: paint over it from above.
        if (s.tee_visible) {
            int R = (int)std::ceil(s.tee_r * 1.25);
            int above = (int)(s.tee_v - R - 2);
            for (int y = (int)s.tee_v - R; y <= (int)s.tee_v + R; y++)
                for (int x = (int)s.tee_u - R; x <= (int)s.tee_u + R; x++)
                    if (x >= 0 && y >= 0 && x < w && y < h && above >= 0 &&
                        std::hypot(x - s.tee_u, y - s.tee_v) <= R)
                        s.background[(size_t)y * w + x] = s.background[(size_t)above * w + x];
        }
    }

    /// Follow the ball away from the tee in one camera.
    std::vector<HLSighting> track(int index) {
        CamState &s = cams[index];
        std::vector<HLSighting> path;
        double pu = s.tee_u, pv = s.tee_v, du = 0, dv = 0, pt = 0;
        int lost = 0;
        for (const Frame &f : s.recent) {
            double dt = path.empty() ? 0 : f.t - pt;
            double eu = pu + du * dt, ev = pv + dv * dt;
            double reach = path.empty() ? 1e9 : path.size() == 1 ? 1700 * dt * s.tee_r : 3 * s.tee_r; // 1700 radii/s = 140 mph
            int box = path.empty() ? 100000 : (int)reach + 90;
            auto blobs = find_blobs(f.px.data(), s.cam.width, s.background.data(), s.cam.width, s.cam.height,
                                    (int)eu - box, (int)ev - box, (int)eu + box, (int)ev + box);
            const Blob *best = nullptr;
            double best_score = 1e18;
            for (const Blob &b : blobs) {
                if (b.r < s.tee_r * 0.55 || b.r > s.tee_r * 1.8) continue;
                double from_tee = std::hypot(b.u - s.tee_u, b.v - s.tee_v);
                if (from_tee < 1.2 * s.tee_r) continue;       // still on the tee
                double d = std::hypot(b.u - eu, b.v - ev);
                double score;
                if (path.empty()) {
                    // First sighting: must lie toward the net, and as near the tee as any.
                    double w[3] = {tee[0] + 1.0, tee[1], tee[2] + 0.15}, nu, nv;
                    if (!hl_project(&s.cam, w, &nu, &nv, nullptr)) continue;
                    double ahead = (b.u - s.tee_u) * (nu - s.tee_u) + (b.v - s.tee_v) * (nv - s.tee_v);
                    if (ahead <= 0) continue;
                    score = from_tee;
                } else {
                    if (d > reach) continue;
                    if (std::hypot(b.u - pu, b.v - pv) < 0.3 * s.tee_r) continue;
                    score = d;
                }
                if (score < best_score) { best_score = score; best = &b; }
            }
            if (!best) {
                if (!path.empty() && ++lost >= 3) break;
                continue;
            }
            if (!path.empty()) {
                du = (best->u - pu) / (f.t - pt);
                dv = (best->v - pv) / (f.t - pt);
            }
            pu = best->u; pv = best->v; pt = f.t;
            lost = 0;
            // A ball cut off by the frame edge gives a wrong centre and size.
            if (best->u > best->length && best->v > best->length &&
                best->u < s.cam.width - best->length && best->v < s.cam.height - best->length)
                path.push_back({index, f.t, best->u, best->v, best->r});
        }
        return path;
    }

    HLEvent finish(HLHit *hit) {
        std::vector<HLSighting> all;
        bool fast = false;
        int seen[2] = {0, 0};
        for (size_t i = 0; i < cams.size(); i++) {
            auto path = track((int)i);
            seen[i] = (int)path.size();
            for (size_t k = 1; k < path.size(); k++) {
                double speed = std::hypot(path[k].u - path[k - 1].u, path[k].v - path[k - 1].v) /
                               (path[k].t - path[k - 1].t);
                // More than ~4 m/s at this distance: a hit, not a hand.
                if (speed * cams[i].tee_r > 0 && speed / cams[i].tee_r > 4.0 / kBallRadius) fast = true;
            }
            all.insert(all.end(), path.begin(), path.end());
        }
        HLEvent event = HL_IGNORED;
        if (fast) {
            hl_fit(models.data(), (int)models.size(), tee, all.data(), (int)all.size(), hit);
            event = hit->quality == HL_REJECTED ? HL_MISSED : HL_HIT;
        } else {
            *hit = HLHit{};
            std::snprintf(hit->reason, sizeof hit->reason, "%s",
                          all.empty() ? "the ball left the tee but was not seen flying"
                                      : "nothing seen moving fast enough to be a hit");
        }
        for (size_t i = 0; i < cams.size(); i++) {
            hit->seen[i] = seen[i];
            hit->contrast[i] = cams[i].contrast;
        }
        return event;
    }

    void rearm() {
        state = HL_WAITING;
        for (auto &s : cams) { s.still = 0; s.gone = 0; s.recent.clear(); }
    }
};

extern "C" HLEngine *hl_engine_create(const HLCamera *cameras, int count, const double tee[3]) {
    if (count < 1 || count > 2) return nullptr;
    auto *e = new HLEngine;
    std::memcpy(e->tee, tee, sizeof e->tee);
    for (int i = 0; i < count; i++) {
        CamState s;
        s.cam = cameras[i];
        if (s.cam.radius_scale <= 0) s.cam.radius_scale = 1;
        double z;
        if (!hl_project(&s.cam, tee, &s.tee_u, &s.tee_v, &z) || s.tee_u < 0 || s.tee_v < 0 ||
            s.tee_u >= s.cam.width || s.tee_v >= s.cam.height) {
            delete e;
            return nullptr;
        }
        s.tee_r = s.cam.fx * kBallRadius / z * s.cam.radius_scale;
        s.average.assign((size_t)s.cam.width * s.cam.height, 0);
        s.background.assign((size_t)s.cam.width * s.cam.height, 0);
        e->cams.push_back(std::move(s));
        e->models.push_back(cameras[i]);
        if (e->models.back().radius_scale <= 0) e->models.back().radius_scale = 1;
    }
    return e;
}

extern "C" void hl_engine_destroy(HLEngine *e) { delete e; }

extern "C" HLState hl_engine_state(const HLEngine *e) { return e->state; }

extern "C" HLEvent hl_engine_push(HLEngine *e, int cam, const uint8_t *gray, int stride, double t, HLHit *hit) {
    if (cam < 0 || cam >= (int)e->cams.size()) return HL_NOTHING;
    CamState &s = e->cams[cam];
    int w = s.cam.width, h = s.cam.height;

    Frame f;
    if (s.recent.size() >= kKeep && e->state != HL_TRACKING) {
        f = std::move(s.recent.front());
        s.recent.pop_front();
    }
    f.t = t;
    f.px.resize((size_t)w * h);
    for (int y = 0; y < h; y++) std::memcpy(&f.px[(size_t)y * w], gray + (size_t)y * stride, w);
    s.recent.push_back(std::move(f));

    float inner, ring;
    tee_patch(s, gray, stride, inner, ring);
    bool ball = inner - ring > 30;

    if (e->state == HL_WAITING) {
        s.still = ball && std::fabs(inner - s.tee_level) < 8 ? s.still + 1 : 0;
        s.tee_level = inner;
        s.contrast = inner - ring;
        s.tee_visible = ball;
        e->learn(s, gray, stride);
        bool ready = true;
        for (auto &c : e->cams) ready = ready && c.still >= kStillFrames;
        if (ready) e->state = HL_ARMED;
    } else if (e->state == HL_ARMED) {
        bool left = s.tee_level - inner > std::max(20.0f, s.contrast * 0.5f);
        s.gone = left ? s.gone + 1 : 0;
        if (s.gone >= 2) {
            e->state = HL_TRACKING;
            e->trigger = t;
        } else if (!left) {
            e->learn(s, gray, stride);
        }
    } else if (t - e->trigger >= kTrackSeconds) {
        bool all_done = true;
        for (auto &c : e->cams)
            all_done = all_done && !c.recent.empty() && c.recent.back().t - e->trigger >= kTrackSeconds - 0.02;
        if (all_done || t - e->trigger > kTrackSeconds + 0.3) {
            HLEvent event = e->finish(hit);
            e->rearm();
            return event;
        }
    }
    return HL_NOTHING;
}
