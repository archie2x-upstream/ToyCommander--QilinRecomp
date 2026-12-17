// Balls the game draws with a few dozen triangles, found in a scene and drawn round.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

#include "ta.hpp"

namespace dreamcast::balls {

// Toy Commander's pick-ups (weapons and shields, boost, fuel and repair): the
// textures of their bubbles. Each is a picture of the ball's face, laid on by
// the direction the surface faces: u = (1 - nx) / 2, v = (1 - ny) / 2.
inline bool known(uint64_t texture_hash) {
    constexpr std::array<uint64_t, 4> kBalls = {0x539c293c26e52eb6, 0x63f52e82e9752edf, 0xcd35ecbc63e85849, 0x180abf2bcf6ddd9a};
    return std::find(kBalls.begin(), kBalls.end(), texture_hash) != kBalls.end();
}

struct View {
    double x = 320, y = 240;  // where the eye looks, in the game's pixels
    double widen = 1;         // how much wider they are drawn than high (Source::widen): the game's cameras narrow the world by it
    double focal = 0;         // the screen's distance, in pixels of their height
};
struct Ball {
    double x = 0, y = 0, z = 0, r = 0;
    double error = 1;  // the points' mean distance from the sphere, in radii
};

// The sphere nearest to some points of a projected model (least squares).
inline Ball fit(std::span<const ta::Vertex> points, const View& view, double focal) {
    double mean[3] = {};
    const double n = double(points.size());
    const auto at = [&](const ta::Vertex& v, double* p) {
        p[2] = 1.0 / double(v.z);
        p[0] = (double(v.x) - view.x) * view.widen * p[2] / focal, p[1] = (double(v.y) - view.y) * p[2] / focal;
    };
    double p[3];
    for (const ta::Vertex& v : points) {
        at(v, p);
        for (int k = 0; k < 3; ++k) mean[k] += p[k] / n;
    }
    double size = 0;
    for (const ta::Vertex& v : points) {
        at(v, p);
        for (int k = 0; k < 3; ++k) size += (p[k] - mean[k]) * (p[k] - mean[k]) / n;
    }
    size = std::sqrt(size);
    if (!(size > 0) || !std::isfinite(size)) return {};
    // |q|^2 = 2 q.c + d, with q measured from the mean
    double m[4][5] = {};
    for (const ta::Vertex& v : points) {
        at(v, p);
        double row[5] = {0, 0, 0, 1, 0};
        for (int k = 0; k < 3; ++k) {
            const double q = (p[k] - mean[k]) / size;
            row[k] = 2 * q, row[4] += q * q;
        }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 5; ++j) m[i][j] += row[i] * row[j];
    }
    for (int i = 0; i < 4; ++i) {
        int best = i;
        for (int k = i + 1; k < 4; ++k)
            if (std::fabs(m[k][i]) > std::fabs(m[best][i])) best = k;
        if (std::fabs(m[best][i]) < 1e-9 * n) return {};
        std::swap_ranges(m[i], m[i] + 5, m[best]);
        for (int k = 0; k < 4; ++k) {
            if (k == i) continue;
            const double by = m[k][i] / m[i][i];
            for (int j = i; j < 5; ++j) m[k][j] -= by * m[i][j];
        }
    }
    double c[3], square = m[3][4] / m[3][3];
    for (int k = 0; k < 3; ++k) c[k] = m[k][4] / m[k][k], square += c[k] * c[k];
    if (!(square > 0)) return {};
    const double r = std::sqrt(square);
    double error = 0;
    for (const ta::Vertex& v : points) {
        at(v, p);
        double d = 0;
        for (int k = 0; k < 3; ++k) d += ((p[k] - mean[k]) / size - c[k]) * ((p[k] - mean[k]) / size - c[k]);
        error += std::fabs(std::sqrt(d) - r) / (n * r);
    }
    return {mean[0] + c[0] * size, mean[1] + c[1] * size, mean[2] + c[2] * size, r * size, error};
}

// The ball some triangles' corners lie on, and the view's focal length; its
// radius is 0 if there is none. The focal length is measured for each ball:
// the game's cameras differ, and a wrong one draws the ball out of shape.
inline Ball find(std::vector<ta::Vertex>& points, View& view) {
    constexpr double kEnough = 0.006, kNearest = 150, kFarthest = 2500, kStep = 1.08;
    const auto before = [](const ta::Vertex& a, const ta::Vertex& b) { return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z; };
    std::sort(points.begin(), points.end(), before);
    points.erase(std::unique(points.begin(), points.end(), [&](const auto& a, const auto& b) { return !before(a, b) && !before(b, a); }), points.end());
    if (points.size() < 12) return {};
    for (const ta::Vertex& v : points)
        if (!(v.z > 0) || !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return {};
    Ball best;
    const auto attempt = [&](double focal) {
        if (const Ball b = fit(points, view, focal); b.error < best.error) best = b, view.focal = focal;
    };
    for (double f = kNearest; f < kFarthest; f *= kStep) attempt(f);
    for (double step = std::sqrt(kStep); step > 1.0005; step = std::sqrt(step)) {
        const double middle = view.focal;
        attempt(middle / step), attempt(middle * step);
    }
    // Too near, part of it is behind the eye.
    if (best.error > kEnough || view.focal < kNearest * kStep || view.focal > kFarthest / kStep || best.z < best.r * 1.02) return {};
    return best;
}

constexpr uint32_t kRings = 10, kAround = 64, kRingVertices = (kAround + 1) * 2;

// The side of the ball that is seen, to its outline: kRings strips of
// kRingVertices. `like` gives the colours.
inline void draw(const Ball& ball, const View& view, const ta::Vertex& like, std::vector<ta::Vertex>& out) {
    const double far = std::sqrt(ball.x * ball.x + ball.y * ball.y + ball.z * ball.z);
    const double to[3] = {-ball.x / far, -ball.y / far, -ball.z / far};  // towards the eye
    double a[3] = {to[2], 0, -to[0]};  // across it (never along y: the ball is in front)
    const double across = std::hypot(a[0], a[2]);
    a[0] /= across, a[2] /= across;
    const double b[3] = {to[1] * a[2] - to[2] * a[1], to[2] * a[0] - to[0] * a[2], to[0] * a[1] - to[1] * a[0]};
    const double widest = std::sqrt(std::max(0.0, 1 - ball.r * ball.r / (far * far)));
    const auto vertex = [&](uint32_t ring, uint32_t k) {
        const double s = widest * std::sin(std::numbers::pi / 2 * ring / kRings), c = std::sqrt(1 - s * s);
        const double turn = 2 * std::numbers::pi * (k % kAround) / kAround, x = s * std::cos(turn), y = s * std::sin(turn);
        double n[3];
        for (int i = 0; i < 3; ++i) n[i] = to[i] * c + a[i] * x + b[i] * y;
        ta::Vertex v = like;
        const double z = ball.z + ball.r * n[2];
        v.x = float(view.x + (ball.x + ball.r * n[0]) / z * view.focal / view.widen), v.y = float(view.y + (ball.y + ball.r * n[1]) / z * view.focal);
        v.z = float(1 / z);
        for (int i = 0; i < 2; ++i) v.u[i] = float(0.5 - 0.5 * n[0]), v.v[i] = float(0.5 - 0.5 * n[1]);
        return v;
    };
    for (uint32_t ring = 0; ring < kRings; ++ring)
        for (uint32_t k = 0; k <= kAround; ++k) out.push_back(vertex(ring, k)), out.push_back(vertex(ring + 1, k));
}

}  // namespace dreamcast::balls
