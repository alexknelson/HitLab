// Ball candidates: pixels brighter than the background, grouped, then shaped-checked.
// A motion-blurred ball is a capsule: width = diameter, extra length = travel.
#include "common.hpp"

namespace hl {

std::vector<Blob> find_blobs(const uint8_t *gray, int stride, const uint8_t *bg,
                             int width, int height, int x0, int y0, int x1, int y1) {
    constexpr int kThreshold = 28;
    x0 = std::max(x0, 0); y0 = std::max(y0, 0);
    x1 = std::min(x1, width); y1 = std::min(y1, height);
    std::vector<Blob> blobs;
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return blobs;

    std::vector<uint8_t> diff((size_t)w * h);
    for (int y = 0; y < h; y++) {
        const uint8_t *g = gray + (size_t)(y + y0) * stride + x0;
        const uint8_t *b = bg + (size_t)(y + y0) * width + x0;
        uint8_t *d = &diff[(size_t)y * w];
        for (int x = 0; x < w; x++) d[x] = g[x] > b[x] ? g[x] - b[x] : 0;
    }

    std::vector<uint8_t> seen(diff.size(), 0);
    std::vector<int> stack, pixels;
    for (int start = 0; start < w * h; start++) {
        if (seen[start] || diff[start] <= kThreshold) continue;
        stack.assign(1, start);
        pixels.clear();
        seen[start] = 1;
        while (!stack.empty()) {
            int i = stack.back();
            stack.pop_back();
            pixels.push_back(i);
            int x = i % w, y = i / w;
            const int near[4] = {x > 0 ? i - 1 : -1, x < w - 1 ? i + 1 : -1,
                                 y > 0 ? i - w : -1, y < h - 1 ? i + w : -1};
            for (int j : near)
                if (j >= 0 && !seen[j] && diff[j] > kThreshold) {
                    seen[j] = 1;
                    stack.push_back(j);
                }
        }
        if (pixels.size() < 30 || pixels.size() > 20000) continue;

        // Re-threshold at half the blob's own contrast so size does not depend on lighting.
        int hist[256] = {0};
        for (int i : pixels) hist[diff[i]]++;
        int peak = 255;
        for (int count = 0, want = (int)pixels.size() / 10; peak > 0; peak--)
            if ((count += hist[peak]) > want) break;
        int half = std::max(kThreshold, peak / 2);

        double n = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
        for (int i : pixels) {
            if (diff[i] <= half) continue;
            double x = i % w, y = i / w;
            n++; sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y;
        }
        if (n < 25) continue;
        double mx = sx / n, my = sy / n;
        double cxx = sxx / n - mx * mx, cyy = syy / n - my * my, cxy = sxy / n - mx * my;
        double angle = 0.5 * std::atan2(2 * cxy, cxx - cyy);
        double ax = std::cos(angle), ay = std::sin(angle);
        double lo = 0, hi = 0, plo = 0, phi = 0;
        for (int i : pixels) {
            if (diff[i] <= half) continue;
            double dx = i % w - mx, dy = i / w - my;
            double a = dx * ax + dy * ay, p = dy * ax - dx * ay;
            lo = std::min(lo, a); hi = std::max(hi, a);
            plo = std::min(plo, p); phi = std::max(phi, p);
        }
        double length = hi - lo + 1, across = phi - plo + 1;
        // Capsule area = pi r^2 + 2 r (length - 2 r); solve for r.
        double disc = length * length - (4 - kPi) * n;
        if (disc < 0) disc = 0;
        double r = (length - std::sqrt(disc)) / (4 - kPi);
        if (r < 3.5 || r > 45) continue;
        if (length / (2 * r) > 3.2) continue;                 // bat, arm, edge
        if (across / (2 * r) > 1.3 || across / (2 * r) < 0.75) continue;
        double model = kPi * r * r + 2 * r * std::max(0.0, length - 2 * r);
        if (n / model < 0.8 || n / model > 1.2) continue;
        blobs.push_back({mx + x0, my + y0, r, length, n, (double)peak});
    }
    return blobs;
}

} // namespace hl
