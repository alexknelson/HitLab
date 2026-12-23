#pragma once
#include "vision.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace hl {

constexpr double kPi = 3.14159265358979323846;
constexpr double kBallRadius = 0.0368;   // m, baseball
constexpr double kBallMass = 0.145;      // kg
constexpr double kAirDensity = 1.2;      // kg/m^3
constexpr double kDragCd = 0.38;
constexpr double kGravity = 9.80665;
constexpr double kMphPerMs = 2.2369363;
constexpr double kFtPerM = 3.2808399;
// Drag and lift share this factor: rho * A / (2 m).
constexpr double kAeroK = kAirDensity * kPi * kBallRadius * kBallRadius / (2 * kBallMass);

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3 &o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3 &o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    double dot(const Vec3 &o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3 &o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double norm() const { return std::sqrt(dot(*this)); }
    Vec3 unit() const { double n = norm(); return n > 0 ? *this * (1 / n) : *this; }
};

/// Position shortly after contact. Spin matters little over the few metres we see.
inline Vec3 short_flight(const Vec3 &p0, const Vec3 &v, double tau) {
    if (tau <= 0) return p0;
    Vec3 a = v * (-kAeroK * kDragCd * v.norm());
    a.z -= kGravity;
    return p0 + v * tau + a * (0.5 * tau * tau);
}

struct Blob {
    double u, v, r;
    double length, area, contrast;
};

/// Bright, roughly round (or motion-stretched) things that differ from the background.
std::vector<Blob> find_blobs(const uint8_t *gray, int stride, const uint8_t *bg,
                             int width, int height, int x0, int y0, int x1, int y1);

} // namespace hl
