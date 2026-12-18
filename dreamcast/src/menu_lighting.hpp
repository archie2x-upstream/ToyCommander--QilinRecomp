// Recover the prompt's light/material, then shade continuous rounded normals.
// Interpolating colours from the original rim preserves its eight bright facets.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace dreamcast::menu_buttons {
using Normal = std::array<double, 3>;
struct LightingSample {
    Normal normal;
    std::array<float, 3> diffuse, specular;
};
inline double dot_normal(const Normal& a, const Normal& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
template <size_t N>
inline bool solve_light(std::array<std::array<double, N + 1>, N>& a) {
    for (size_t i = 0; i < N; ++i) {
        size_t best = i;
        for (size_t k = i + 1; k < N; ++k)
            if (std::abs(a[k][i]) > std::abs(a[best][i])) best = k;
        if (std::abs(a[best][i]) < 1e-9) return false;
        std::swap(a[i], a[best]);
        const double scale = a[i][i];
        for (size_t j = i; j <= N; ++j) a[i][j] /= scale;
        for (size_t k = 0; k < N; ++k) {
            if (k == i) continue;
            const double scale2 = a[k][i];
            for (size_t j = i; j <= N; ++j) a[k][j] -= scale2 * a[i][j];
        }
    }
    return true;
}

struct SmoothLighting {
    double ambient = 0, power = 16;
    Normal direction{}, highlight{};
    std::array<float, 3> tint{1, 1, 1}, body_ambient{}, body_diffuse{};
    bool valid = false;

    std::array<float, 3> specular(const Normal& n) const {
        const double light = std::pow(std::max(0.0, dot_normal(n, highlight)), power);
        return {float(light * tint[0]), float(light * tint[1]), float(light * tint[2])};
    }

    void fit_specular(std::span<const LightingSample> samples) {
        std::vector<std::pair<Normal, double>> points;
        double maximum = 0, total = 0;
        std::array<double, 3> channels{};
        for (const auto& s : samples) {
            const double value = (s.specular[0] + s.specular[1] + s.specular[2]) / 3.0;
            maximum = std::max(maximum, value);
        }
        for (const auto& s : samples) {
            const double value = (s.specular[0] + s.specular[1] + s.specular[2]) / 3.0;
            if (value < std::max(1e-6, maximum * .001)) continue;
            points.emplace_back(s.normal, value), total += value;
            for (unsigned c = 0; c < 3; ++c) channels[c] += s.specular[c];
        }
        if (points.empty()) return;
        for (unsigned c = 0; c < 3; ++c) tint[c] = float(channels[c] / total);
        double best = std::numeric_limits<double>::infinity();
        const auto attempt = [&](double exponent) {
            if (exponent < 2 || exponent > 96) return;
            std::array<std::array<double, 4>, 3> a{};
            for (const auto& [n, value] : points) {
                const double root = std::pow(value, 1 / exponent);
                for (unsigned i = 0; i < 3; ++i) {
                    for (unsigned j = 0; j < 3; ++j) a[i][j] += n[i] * n[j];
                    a[i][3] += n[i] * root;
                }
            }
            if (!solve_light<3>(a)) return;
            const Normal candidate{a[0][3], a[1][3], a[2][3]};
            const double peak = std::pow(std::sqrt(dot_normal(candidate, candidate)), exponent);
            if (!(peak > 0 && peak < 2)) return;
            double error = 0;
            for (const auto& [n, value] : points) {
                const double d = dot_normal(n, candidate);
                if (!(d > 0)) return;
                const double residual = exponent * std::log(d) - std::log(value);
                error += residual * residual;
            }
            if (error < best) best = error, power = exponent, highlight = candidate;
        };
        for (double exponent = 4; exponent <= 64; exponent += 4) attempt(exponent);
        for (double step = 2; step >= .015625; step *= .5) {
            const double centre = power;
            attempt(centre - step), attempt(centre + step);
        }
        if (!std::isfinite(best)) {
            const auto peak = std::max_element(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            const double strength = std::pow(peak->second, 1 / power);
            for (unsigned i = 0; i < 3; ++i) highlight[i] = peak->first[i] * strength;
        }
    }

    bool fit(std::span<const LightingSample> face, std::span<const LightingSample> body) {
        if (face.size() < 8 || body.size() < 4) return false;
        double minimum = std::numeric_limits<double>::infinity();
        for (const auto& s : face) minimum = std::min(minimum, double(s.diffuse[0] + s.diffuse[1] + s.diffuse[2]) / 3);
        std::array<std::array<double, 5>, 4> a{};
        for (const auto& s : face) {
            const double value = (s.diffuse[0] + s.diffuse[1] + s.diffuse[2]) / 3.0;
            if (value <= minimum + .001) continue;  // clamped ambient samples
            const double row[]{s.normal[0], s.normal[1], s.normal[2], 1};
            for (unsigned i = 0; i < 4; ++i) {
                for (unsigned j = 0; j < 4; ++j) a[i][j] += row[i] * row[j];
                a[i][4] += row[i] * value;
            }
        }
        if (!solve_light<4>(a)) return false;
        ambient = a[3][4], direction = {a[0][4], a[1][4], a[2][4]};
        if (!(ambient >= 0 && ambient < 2) || dot_normal(direction, direction) > 4) return false;
        for (const auto& s : face) {
            const double value = (s.diffuse[0] + s.diffuse[1] + s.diffuse[2]) / 3.0;
            if (std::abs(ambient + std::max(0.0, dot_normal(s.normal, direction)) - value) > .02) return false;
        }
        fit_specular(face);
        double count = 0, sx = 0, sxx = 0;
        std::array<double, 3> sy{}, sxy{};
        for (const auto& s : body) {
            const double x = std::max(0.0, dot_normal(s.normal, direction));
            auto shine = specular(s.normal);
            // Untextured original vertices bake specular into base RGB. At
            // shared front/rim normals its exact separate face sample exists.
            for (const auto& f : face) {
                double distance = 0;
                for (unsigned k = 0; k < 3; ++k) distance += (s.normal[k] - f.normal[k]) * (s.normal[k] - f.normal[k]);
                if (distance < 1e-6) { shine = f.specular; break; }
            }
            ++count, sx += x, sxx += x * x;
            for (unsigned c = 0; c < 3; ++c) {
                const double colour = s.diffuse[c] - shine[c];
                sy[c] += colour, sxy[c] += x * colour;
            }
        }
        const double denominator = count * sxx - sx * sx;
        if (!(denominator > 1e-8)) return false;
        for (unsigned c = 0; c < 3; ++c) {
            const double scale = (count * sxy[c] - sx * sy[c]) / denominator;
            const double base = (sy[c] - scale * sx) / count;
            if (scale < -.02 || base < -.02 || scale > 2 || base > 2) return false;
            body_ambient[c] = float(std::max(base, 0.0)), body_diffuse[c] = float(std::max(scale, 0.0));
        }
        return valid = true;
    }
};
}  // namespace dreamcast::menu_buttons
