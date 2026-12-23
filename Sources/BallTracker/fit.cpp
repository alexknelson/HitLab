// Fit one 3D path to every sighting at its own timestamp (cameras are not synchronised).
#include "common.hpp"
#include <cstdio>
#include <cstring>

using namespace hl;

namespace {

// vx vy vz px py pz t0 offset
constexpr int kParams = 8;

struct Problem {
    const HLCamera *cams;
    int count;
    Vec3 tee;
    const HLSighting *obs;
    std::vector<int> use;
    double t_first;

    void residuals(const double *q, std::vector<double> &out) const {
        out.clear();
        Vec3 v{q[0], q[1], q[2]}, p0{q[3], q[4], q[5]};
        for (int i : use) {
            const HLSighting &s = obs[i];
            const HLCamera &c = cams[s.cam];
            double offset = s.cam == 1 ? q[7] : 0;
            Vec3 p = short_flight(p0, v, s.t + offset - q[6]);
            double w[3] = {p.x, p.y, p.z}, u, vv, z;
            if (!hl_project(&c, w, &u, &vv, &z)) {
                out.insert(out.end(), {100, 100, 100});
                continue;
            }
            double r = c.fx * kBallRadius / z * c.radius_scale;
            out.push_back((u - s.u) / 0.7);
            out.push_back((vv - s.v) / 0.7);
            out.push_back((r - s.r) / 0.6);
        }
        out.push_back((p0.x - tee.x) / 0.02);
        out.push_back((p0.y - tee.y) / 0.02);
        out.push_back((p0.z - tee.z) / 0.02);
        out.push_back(q[7] / 0.005);
        // With one camera, direction is weakly observed: lean toward straight ahead.
        double speed = std::max(5.0, v.norm());
        out.push_back(count == 1 ? v.y / (0.35 * speed) : v.y / (20 * speed));
    }
};

bool solve(double A[kParams][kParams], double *b) {
    for (int col = 0; col < kParams; col++) {
        int pivot = col;
        for (int r = col + 1; r < kParams; r++)
            if (std::fabs(A[r][col]) > std::fabs(A[pivot][col])) pivot = r;
        if (std::fabs(A[pivot][col]) < 1e-12) return false;
        std::swap_ranges(A[col], A[col] + kParams, A[pivot]);
        std::swap(b[col], b[pivot]);
        for (int r = col + 1; r < kParams; r++) {
            double f = A[r][col] / A[col][col];
            for (int k = col; k < kParams; k++) A[r][k] -= f * A[col][k];
            b[r] -= f * b[col];
        }
    }
    for (int r = kParams - 1; r >= 0; r--) {
        for (int k = r + 1; k < kParams; k++) b[r] -= A[r][k] * b[k];
        b[r] /= A[r][r];
    }
    return true;
}

double cost_of(const std::vector<double> &r) {
    double c = 0;
    for (double x : r) { // Huber
        double a = std::fabs(x);
        c += a < 2.5 ? x * x : 2.5 * (2 * a - 2.5);
    }
    return c;
}

double optimise(const Problem &pb, double *q) {
    std::vector<double> r, rp, J;
    double lambda = 1e-3;
    pb.residuals(q, r);
    double cost = cost_of(r);
    for (int iter = 0; iter < 60; iter++) {
        size_t m = r.size();
        J.assign(m * kParams, 0);
        const double step[kParams] = {1e-3, 1e-3, 1e-3, 1e-5, 1e-5, 1e-5, 1e-6, 1e-6};
        for (int k = 0; k < kParams; k++) {
            double saved = q[k];
            q[k] += step[k];
            pb.residuals(q, rp);
            q[k] = saved;
            for (size_t i = 0; i < m; i++) J[i * kParams + k] = (rp[i] - r[i]) / step[k];
        }
        double A[kParams][kParams] = {{0}}, g[kParams] = {0};
        for (size_t i = 0; i < m; i++) {
            double w = std::fabs(r[i]) < 2.5 ? 1 : 2.5 / std::fabs(r[i]);
            for (int a = 0; a < kParams; a++) {
                g[a] -= w * J[i * kParams + a] * r[i];
                for (int c = 0; c < kParams; c++) A[a][c] += w * J[i * kParams + a] * J[i * kParams + c];
            }
        }
        for (int a = 0; a < kParams; a++) A[a][a] += lambda * (A[a][a] + 1e-6);
        if (!solve(A, g)) break;
        double trial[kParams];
        for (int a = 0; a < kParams; a++) trial[a] = q[a] + g[a];
        pb.residuals(trial, rp);
        double next = cost_of(rp);
        if (next < cost) {
            bool done = cost - next < 1e-7 * cost;
            std::memcpy(q, trial, sizeof trial);
            r = rp;
            cost = next;
            lambda *= 0.3;
            if (done) break;
        } else {
            lambda *= 8;
            if (lambda > 1e7) break;
        }
    }
    return cost;
}

/// Worst reprojection error of each sighting, pixels.
double pixel_error(const Problem &pb, const double *q, int i) {
    const HLSighting &s = pb.obs[i];
    Vec3 p = short_flight({q[3], q[4], q[5]}, {q[0], q[1], q[2]}, s.t + (s.cam == 1 ? q[7] : 0) - q[6]);
    double w[3] = {p.x, p.y, p.z}, u, v, z;
    if (!hl_project(&pb.cams[s.cam], w, &u, &v, &z)) return 1e9;
    return std::hypot(u - s.u, v - s.v);
}

double best_fit(const Problem &pb, double *best) {
    double best_cost = 1e300;
    for (double speed : {10.0, 20.0, 35.0}) {
        for (double launch : {-0.1, 0.4}) {
            double q[kParams] = {speed * std::cos(launch), 0, speed * std::sin(launch),
                                 pb.tee.x, pb.tee.y, pb.tee.z, pb.t_first - 0.3 / speed, 0};
            double c = optimise(pb, q);
            if (c < best_cost) {
                best_cost = c;
                std::memcpy(best, q, sizeof q);
            }
        }
    }
    return best_cost;
}

} // namespace

extern "C" void hl_fit(const HLCamera *cams, int count, const double tee[3],
                       const HLSighting *obs, int n, HLHit *hit) {
    *hit = HLHit{};
    auto reject = [&](const char *why) {
        hit->quality = HL_REJECTED;
        std::snprintf(hit->reason, sizeof hit->reason, "%s", why);
    };
    Problem pb{cams, count, {tee[0], tee[1], tee[2]}, obs, {}, 1e300};
    for (int i = 0; i < n; i++) {
        pb.use.push_back(i);
        pb.t_first = std::min(pb.t_first, obs[i].t);
    }
    if (n < 3) return reject("ball seen in too few frames");

    double q[kParams];
    best_fit(pb, q);
    // Drop sightings that are clearly something else, one at a time.
    while (pb.use.size() > 3) {
        int worst = -1;
        double err = 3.0;
        for (size_t k = 0; k < pb.use.size(); k++) {
            double e = pixel_error(pb, q, pb.use[k]);
            if (e > err) { err = e; worst = (int)k; }
        }
        if (worst < 0) break;
        pb.use.erase(pb.use.begin() + worst);
        best_fit(pb, q);
    }

    double sum = 0;
    int per_cam[2] = {0, 0};
    for (int i : pb.use) {
        double e = pixel_error(pb, q, i);
        sum += e * e;
        per_cam[obs[i].cam ? 1 : 0]++;
    }
    Vec3 v{q[0], q[1], q[2]};
    hit->used = (int)pb.use.size();
    hit->rms_px = std::sqrt(sum / hit->used);
    hit->clock_offset_ms = q[7] * 1000;
    hit->velocity[0] = v.x; hit->velocity[1] = v.y; hit->velocity[2] = v.z;
    hit->p0[0] = q[3]; hit->p0[1] = q[4]; hit->p0[2] = q[5];
    hit->exit_mph = v.norm() * kMphPerMs;
    hit->launch_deg = std::atan2(v.z, std::hypot(v.x, v.y)) * 180 / kPi;
    hit->spray_deg = std::atan2(-v.y, v.x) * 180 / kPi;
    hit->direction_measured = per_cam[0] >= 2 && per_cam[1] >= 2;

    if (hit->used < 3 || hit->used < n / 2) return reject("sightings do not form one path");
    if (hit->rms_px > 2.2) return reject("path does not fit the sightings");
    if (hit->exit_mph < 8 || hit->exit_mph > 130) return reject("speed out of range");
    if (std::fabs(hit->spray_deg) > 75 || hit->launch_deg > 75 || hit->launch_deg < -50)
        return reject("direction out of range");

    bool good = hit->rms_px < 1.3 &&
                (hit->direction_measured ? hit->used >= 6
                                         : hit->used >= 5 && std::fabs(hit->spray_deg) < 15);
    hit->quality = good ? HL_GOOD : HL_APPROXIMATE;
    hl_flight(hit->exit_mph, hit->launch_deg, hit->spray_deg, q[5], nullptr, 0,
              &hit->carry_ft, &hit->total_ft, &hit->hang_s);
}
