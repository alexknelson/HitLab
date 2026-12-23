// Camera projection and long-range ball flight.
// web/flight.js mirrors hl_flight for the browser demo; `npm test` in web/ compares them.
#include "common.hpp"

using namespace hl;

extern "C" int hl_project(const HLCamera *c, const double w[3], double *u, double *v, double *depth) {
    double X = c->R[0] * w[0] + c->R[1] * w[1] + c->R[2] * w[2] + c->t[0];
    double Y = c->R[3] * w[0] + c->R[4] * w[1] + c->R[5] * w[2] + c->t[1];
    double Z = c->R[6] * w[0] + c->R[7] * w[1] + c->R[8] * w[2] + c->t[2];
    if (depth) *depth = Z;
    if (Z < 0.05) return 0;
    double x = X / Z, y = Y / Z, r2 = x * x + y * y;
    double radial = 1 + r2 * (c->k1 + r2 * (c->k2 + r2 * c->k3));
    double xd = x * radial + 2 * c->p1 * x * y + c->p2 * (r2 + 2 * x * x);
    double yd = y * radial + c->p1 * (r2 + 2 * y * y) + 2 * c->p2 * x * y;
    *u = c->fx * xd + c->cx;
    *v = c->fy * yd + c->cy;
    return 1;
}

extern "C" HLCamera hl_camera_look_at(const double eye[3], const double target[3],
                                      double hfov_deg, int width, int height) {
    Vec3 e{eye[0], eye[1], eye[2]};
    Vec3 forward = (Vec3{target[0], target[1], target[2]} - e).unit();
    Vec3 right = forward.cross({0, 0, 1}).unit();
    Vec3 down = forward.cross(right);
    HLCamera c{};
    c.width = width;
    c.height = height;
    c.fx = c.fy = (width / 2.0) / std::tan(hfov_deg * kPi / 360);
    c.cx = width / 2.0;
    c.cy = height / 2.0;
    const Vec3 rows[3] = {right, down, forward};
    for (int i = 0; i < 3; i++) {
        c.R[i * 3] = rows[i].x;
        c.R[i * 3 + 1] = rows[i].y;
        c.R[i * 3 + 2] = rows[i].z;
        c.t[i] = -rows[i].dot(e);
    }
    c.radius_scale = 1;
    return c;
}

extern "C" int hl_flight(double exit_mph, double launch_deg, double spray_deg, double start_height_m,
                         double *points, int max_points, double *carry_ft, double *total_ft, double *hang_s) {
    const double dt = 0.002;
    double speed = exit_mph / kMphPerMs;
    double la = launch_deg * kPi / 180, sp = spray_deg * kPi / 180;
    Vec3 p{0, 0, std::max(start_height_m, kBallRadius)};
    Vec3 v{speed * std::cos(la) * std::cos(sp), -speed * std::cos(la) * std::sin(sp), speed * std::sin(la)};
    // Spin is not measured: assume backspin grows with launch angle (topspin when hit down).
    double rpm = std::clamp(80.0 * launch_deg, -1200.0, 3000.0);
    Vec3 spin_axis = Vec3{std::sin(sp), std::cos(sp), 0} * -1; // backspin lifts
    double omega = rpm * 2 * kPi / 60;

    int n = 0, step = 0;
    double t = 0, carry = -1, hang = 0;
    bool rolling = false;
    auto record = [&] {
        if (points && n < max_points) {
            points[n * 4] = p.x; points[n * 4 + 1] = p.y; points[n * 4 + 2] = p.z; points[n * 4 + 3] = t;
            n++;
        }
    };
    record();
    while (t < 15) {
        double s = v.norm();
        if (rolling) {
            double flat = std::hypot(v.x, v.y);
            if (flat < 0.3) break;
            double slowed = std::max(0.0, flat - 2.5 * dt);
            v = {v.x * slowed / flat, v.y * slowed / flat, 0};
        } else {
            Vec3 a = v * (-kAeroK * kDragCd * s);
            double S = s > 0.1 ? kBallRadius * std::fabs(omega) / s : 0;
            if (S > 0) {
                double cl = S / (0.4 + 2.32 * S) * (omega >= 0 ? 1 : -1);
                a = a + spin_axis.cross(v.unit()) * (kAeroK * cl * s * s);
            }
            a.z -= kGravity;
            v = v + a * dt;
        }
        p = p + v * dt;
        t += dt;
        if (!rolling && p.z <= kBallRadius && v.z < 0) {
            if (carry < 0) { carry = std::hypot(p.x, p.y); hang = t; }
            p.z = kBallRadius;
            v = {v.x * 0.7, v.y * 0.7, -v.z * 0.35};
            omega = 0;
            if (v.z < 0.6) { rolling = true; v.z = 0; }
        }
        if (++step % 10 == 0) record();
    }
    record();
    if (carry < 0) { carry = std::hypot(p.x, p.y); hang = t; }
    if (carry_ft) *carry_ft = carry * kFtPerM;
    if (total_ft) *total_ft = std::hypot(p.x, p.y) * kFtPerM;
    if (hang_s) *hang_s = hang;
    return n;
}
