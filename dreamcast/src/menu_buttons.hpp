// Toy Commander's animated A/B/X prompt models: round, opaque replacements
// while their HD textures are loaded. The original front face supplies its
// current projection and lighting, so menu animation and placement survive.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

#include "ta.hpp"
#include "menu_lighting.hpp"

namespace dreamcast::menu_buttons {

inline bool known(uint64_t hash) {
    return hash == 0x614e27691cec9c9f || hash == 0xeb739b0c1dd7dd15 || hash == 0xedd96f53573e004d;
}

// MENU.GHQ's A/B/X models share a cylinder of radius 3, y=-1..1, with
// shallow domed ends at +/-1.533333. Their UVs are linear in model x/z.
constexpr double kU = .466741903, kV = .508588781, kUV = .188249529;
constexpr unsigned kAround = 128, kRings = 16, kWallRings = 8, kStripVertices = 2 * (kAround + 1);
using Row = std::array<double, 4>;
using Triangle = std::array<ta::Vertex, 3>;

struct Light {
    std::array<float, 3> diffuse{}, specular{};
};

inline bool sample_light(std::span<const Triangle> triangles, double u, double v, Light& out, bool periodic = false) {
    const Triangle* best = nullptr;
    double quality = -INFINITY;
    std::array<double, 3> weights{};
    for (const auto& t : triangles) {
        const double at = periodic ? t[0].u[0] + std::remainder(u - t[0].u[0], 2 * std::numbers::pi) : u;
        const double x = at - t[2].u[0], y = v - t[2].v[0];
        const double ax = t[0].u[0] - t[2].u[0], ay = t[0].v[0] - t[2].v[0];
        const double bx = t[1].u[0] - t[2].u[0], by = t[1].v[0] - t[2].v[0];
        const double area = ax * by - bx * ay;
        if (std::abs(area) < 1e-10) continue;
        const double a = (x * by - bx * y) / area, b = (ax * y - x * ay) / area;
        const double near = std::min({a, b, 1 - a - b});
        if (near > quality) best = &t, weights = {a, b, 1 - a - b}, quality = near;
        if (near >= -1e-7) break;
    }
    if (!best) return false;
    // Continue the old polygon's edge lighting to the denser circular rim.
    double sum = 0;
    for (auto& a : weights) a = std::max(a, 0.0), sum += a;
    out = {};
    for (unsigned k = 0; k < 3; ++k)
        for (unsigned c = 0; c < 3; ++c) {
            out.diffuse[c] += float(weights[k] / sum) * (*best)[k].base[0][c];
            out.specular[c] += float(weights[k] / sum) * (*best)[k].offset[0][c];
        }
    return true;
}

inline Row front(const ta::Vertex& v) {
    const double x = (v.u[0] - kU) / kUV, z = (v.v[0] - kV) / kUV;
    const double r = std::hypot(x, z);
    return {v.u[0], v.v[0], r < .5 ? 1.53333342 : r < 2.3 ? 1.33333337 : 1.0, 1};
}

// These describe only the INPUT mesh: its alternating rim normals are the
// cause of the eight bright patches. Recover the light using those normals,
// then evaluate different, rotationally symmetric normals on the new mesh.
inline Normal input_normal(const Row& p) {
    const double x = (p[0] - kU) / kUV, z = (p[1] - kV) / kUV, r = std::hypot(x, z);
    if (r < .5) return {0, p[2] < 0 ? -1.0 : 1.0, 0};
    double y;
    if (r < 2.3) {
        const double t = std::clamp((r - 1.6666667) / (1.697056 - 1.6666667), 0.0, 1.0);
        y = (.98247451 + (.98262006 - .98247451) * t) * (p[2] < 0 ? -1 : 1);
    } else {
        const int corner = int(std::lround(std::atan2(z, x) * 8 / std::numbers::pi)) & 3;
        y = (corner & 1 ? .64490080 : corner == 2 ? .48700961 : .49613893) * std::clamp(p[2], -1.0, 1.0);
    }
    const double radial = std::sqrt(std::max(0.0, 1 - y * y));
    return {radial * x / r, y, radial * z / r};
}

inline Normal rounded_normal(double r, double y, double angle) {
    constexpr double rim_y = .5707;  // normalized mean bevel tilt of the old rim
    double ny, radial;
    if (r >= 2.99999 && std::abs(y) <= 1) {
        ny = rim_y * y;
        radial = std::sqrt(1 - ny * ny);
    } else {
        radial = std::sqrt(1 - rim_y * rim_y) * std::pow(std::clamp(r / 3, 0.0, 1.0), 2.56);
        ny = std::sqrt(1 - radial * radial) * (y < 0 ? -1 : 1);
    }
    return {radial * std::cos(angle), ny, radial * std::sin(angle)};
}

// Four-unknown least squares, used for the projection and the colour fields.
// Reject a degenerate view rather than inventing a button from it.
inline bool solve(double a[4][8]) {
    for (unsigned i = 0; i < 4; ++i) {
        unsigned best = i;
        for (unsigned k = i + 1; k < 4; ++k)
            if (std::abs(a[k][i]) > std::abs(a[best][i])) best = k;
        if (std::abs(a[best][i]) < 1e-10) return false;
        for (unsigned j = 0; j < 8; ++j) std::swap(a[i][j], a[best][j]);
        const double scale = a[i][i];
        for (unsigned j = i; j < 8; ++j) a[i][j] /= scale;
        for (unsigned k = 0; k < 4; ++k) {
            if (k == i) continue;
            const double scale2 = a[k][i];
            for (unsigned j = i; j < 8; ++j) a[k][j] -= scale2 * a[i][j];
        }
    }
    return true;
}

struct Button {
    Row projection[3]{}, colour[3]{};  // homogeneous screen x/y/w; front RGB
    std::array<double, 3> inverse[3]{};
    std::vector<Triangle> lighting, wall_lighting, back_lighting;
    SmoothLighting smooth;
    bool valid = false;

    // Hidden back caps are omitted by the game; they are not a requirement.
    bool ready() const { return valid && !wall_lighting.empty(); }

    static double dot(const Row& a, const Row& b) {
        double out = 0;
        for (unsigned i = 0; i < 4; ++i) out += a[i] * b[i];
        return out;
    }

    bool invert() {
        const auto cross = [](const auto& a, const auto& b) {
            return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        };
        const std::array<double, 3> a{projection[0][0], projection[1][0], projection[2][0]},
                                    b{projection[0][1], projection[1][1], projection[2][1]},
                                    c{projection[0][2], projection[1][2], projection[2][2]};
        const auto bc = cross(b, c);
        const double det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2];
        if (!std::isfinite(det) || std::abs(det) < 1e-10) return false;
        inverse[0] = bc, inverse[1] = cross(c, a), inverse[2] = cross(a, b);
        for (auto& row : inverse)
            for (auto& x : row) x /= det;
        return true;
    }

    bool object(const ta::Vertex& v, Row& out) const {
        if (!(v.z > 0) || !std::isfinite(v.z) || !std::isfinite(v.x) || !std::isfinite(v.y)) return false;
        const double w = 1.0 / v.z;
        const double p[]{v.x * w - projection[0][3], v.y * w - projection[1][3], w - projection[2][3]};
        out = {0, 0, 0, 1};
        for (unsigned i = 0; i < 3; ++i) {
            for (unsigned k = 0; k < 3; ++k) out[i] += inverse[i][k] * p[k];
            if (!std::isfinite(out[i])) return false;
        }
        return true;
    }

    bool add_body_lighting(Triangle triangle) {
        Row p[3];
        for (unsigned k = 0; k < 3; ++k)
            if (!object(triangle[k], p[k])) return false;
        const bool back = p[0][2] < -.98 && p[1][2] < -.98 && p[2][2] < -.98;
        double anchor = 0;
        for (unsigned k = 0; k < 3; ++k) {
            if (back) {
                triangle[k].u[0] = float(p[k][0]), triangle[k].v[0] = float(p[k][1]);
            } else {
                const double angle = std::atan2(p[k][1] - kV, p[k][0] - kU);
                if (k == 0) anchor = angle;
                triangle[k].u[0] = float(anchor + std::remainder(angle - anchor, 2 * std::numbers::pi));
                triangle[k].v[0] = float(p[k][2]);
            }
        }
        (back ? back_lighting : wall_lighting).push_back(triangle);
        return true;
    }

    bool finish_lighting() {
        std::vector<LightingSample> faces, sides;
        const auto append = [](auto& samples, const Normal& normal, const ta::Vertex& v) {
            for (const auto& old : samples) {
                double distance = 0;
                for (unsigned k = 0; k < 3; ++k) distance += (old.normal[k] - normal[k]) * (old.normal[k] - normal[k]);
                if (distance < 1e-10) return;
            }
            samples.push_back({normal, {v.base[0][0], v.base[0][1], v.base[0][2]},
                                      {v.offset[0][0], v.offset[0][1], v.offset[0][2]}});
        };
        for (const auto& triangle : lighting)
            for (const auto& v : triangle) append(faces, input_normal(front(v)), v);
        for (const auto* triangles : {&wall_lighting, &back_lighting})
            for (const auto& triangle : *triangles)
                for (const auto& v : triangle) {
                    Row p;
                    if (!object(v, p)) return false;
                    append(sides, input_normal(p), v);
                }
        return smooth.fit(faces, sides);
    }

    ta::Vertex vertex(double r, double y, double angle, const ta::Vertex& like, bool face) const {
        const Row p{kU + kUV * r * std::cos(angle), kV + kUV * r * std::sin(angle), y, 1};
        const double w = dot(projection[2], p);
        ta::Vertex v = like;
        v.x = float(dot(projection[0], p) / w), v.y = float(dot(projection[1], p) / w), v.z = float(1 / w);
        Light light;
        if (smooth.valid) {
            const auto n = rounded_normal(r, y, angle);
            const double diffuse = std::max(0.0, dot_normal(n, smooth.direction));
            const auto shine = smooth.specular(n);
            for (unsigned c = 0; c < 3; ++c) {
                light.diffuse[c] = face ? float(smooth.ambient + diffuse) :
                    smooth.body_ambient[c] + smooth.body_diffuse[c] * float(diffuse) + shine[c];
                light.specular[c] = face ? shine[c] : 0;
            }
        } else {
            for (unsigned c = 0; c < 3; ++c) light.diffuse[c] = float(std::clamp(dot(colour[c], p), 0.0, 1.0));
            if (face) sample_light(lighting, p[0], p[1], light);
            else if (y <= -1.0 && !back_lighting.empty()) sample_light(back_lighting, p[0], p[1], light);
            else sample_light(wall_lighting, angle, y, light, true);
        }
        for (unsigned volume = 0; volume < 2; ++volume) {
            v.u[volume] = float(p[0]), v.v[volume] = float(p[1]);
            for (unsigned c = 0; c < 3; ++c) {
                v.base[volume][c] = light.diffuse[c];
                v.offset[volume][c] = light.specular[c];
            }
            v.base[volume][3] = 1, v.offset[volume][3] = 0;
        }
        return v;
    }
};

inline Button fit(std::span<const ta::Vertex> vertices) {
    if (vertices.size() < 12) return {};
    double projection[4][8]{}, colour[4][8]{};
    for (const auto& v : vertices) {
        if (!(v.z > 0) || !std::isfinite(v.z) || !std::isfinite(v.x) || !std::isfinite(v.y) ||
            !std::isfinite(v.u[0]) || !std::isfinite(v.v[0])) return {};
        for (unsigned c = 0; c < 3; ++c)
            if (!std::isfinite(v.base[0][c])) return {};
        const Row p = front(v);
        const double w = 1.0 / v.z;
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned j = 0; j < 4; ++j) projection[i][j] += p[i] * p[j], colour[i][j] += p[i] * p[j];
            projection[i][4] += p[i] * v.x * w;
            projection[i][5] += p[i] * v.y * w;
            projection[i][6] += p[i] * w;
            for (unsigned c = 0; c < 3; ++c) colour[i][4 + c] += p[i] * v.base[0][c];
        }
    }
    if (!solve(projection) || !solve(colour)) return {};
    Button out;
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < 4; ++i) out.projection[c][i] = projection[i][4 + c], out.colour[c][i] = colour[i][4 + c];
    if (!out.invert()) return {};
    for (const auto& v : vertices) {
        const Row p = front(v);
        const double w = Button::dot(out.projection[2], p);
        if (!(w > 0) || std::hypot(Button::dot(out.projection[0], p) / w - v.x,
                                  Button::dot(out.projection[1], p) / w - v.y) > .05) return {};
    }
    // Validate the entire replacement, including the unseen back. Clipped
    // or edge-on models keep the original geometry if extrapolation is unsafe.
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < kAround; ++k) {
            const auto v = out.vertex(3, side ? -1.534 : 1.534, 2 * std::numbers::pi * k / kAround, vertices.front(), true);
            if (!(v.z > 0) || !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return {};
        }
    out.valid = true;
    return out;
}

// New strips: kRings for each cap, kWallRings for the side wall.
inline void draw(const Button& b, const ta::Vertex& like, std::vector<ta::Vertex>& face, std::vector<ta::Vertex>& body) {
    face.clear(), body.clear();
    const auto height = [](double r) { return 1.53333342 - .53333342 * std::pow(r / 3, 1.7); };
    for (unsigned ring = 0; ring < kRings; ++ring)
        for (unsigned k = 0; k <= kAround; ++k) {
            const double a = 2 * std::numbers::pi * (k % kAround) / kAround;
            for (unsigned j = 0; j < 2; ++j) {
                const double r = 3.0 * (ring + j) / kRings;
                face.push_back(b.vertex(r, height(r), a, like, true));
                body.push_back(b.vertex(r, -height(r), a, like, false));
            }
        }
    for (unsigned ring = 0; ring < kWallRings; ++ring)
        for (unsigned k = 0; k <= kAround; ++k) {
            const double a = 2 * std::numbers::pi * (k % kAround) / kAround;
            body.push_back(b.vertex(3, 1 - 2.0 * ring / kWallRings, a, like, false));
            body.push_back(b.vertex(3, 1 - 2.0 * (ring + 1) / kWallRings, a, like, false));
        }
}

// A prompt's face and untextured body share exact submitted corners. Do not
// consume another model just because its screen-space bounds overlap.
inline bool touches(std::span<const ta::Vertex> a, std::span<const ta::Vertex> b) {
    return std::any_of(a.begin(), a.end(), [&](const auto& v) {
        return std::any_of(b.begin(), b.end(), [&](const auto& p) { return v.x == p.x && v.y == p.y && v.z == p.z; });
    });
}

struct Bounds { float x0, y0, x1, y1, depth; };

inline bool fading_text(uint64_t hash, const ta::Strip& s, std::span<const ta::Vertex> points) {
    if (hash != 0x7bec88b26ca960c0 || !s.textured || s.two_volumes || !(s.tsp[0] & (1u << 20)) || points.empty()) return false;
    return std::all_of(points.begin(), points.end(), [](const auto& v) { return v.base[0][3] < 1; });
}

inline bool same_glyph(std::span<const ta::Vertex> a, std::span<const ta::Vertex> b) {
    if (a.size() != 4 || b.size() != 4) return false;
    const float dx = a[0].x - b[0].x, dy = a[0].y - b[0].y;
    if (std::abs(dx) > 2 || std::abs(dy) > 2) return false;
    for (unsigned i = 0; i < 4; ++i)
        if (std::abs(a[i].x - b[i].x - dx) > .001f || std::abs(a[i].y - b[i].y - dy) > .001f ||
            std::abs(a[i].u[0] - b[i].u[0]) > 1e-6f || std::abs(a[i].v[0] - b[i].v[0]) > 1e-6f) return false;
    return true;
}

inline float behind_depth(float original, float scale) { return original * scale; }

// Briefing paragraphs fade at the bottom, but the game submits them at
// z=.99, ahead of the 3D controls (~.025). Their opaque OK/Back labels have
// their own depths (.99/.1). Move only overlapping, fading font quads behind
// the controls, preserving the labels and the rest of the page's ordering.
inline float text_depth(uint64_t hash, const ta::Strip& s, std::span<const ta::Vertex> points, const Bounds& b) {
    if (!fading_text(hash, s, points)) return 0;
    Bounds text{points.front().x, points.front().y, points.front().x, points.front().y, 0};
    for (const auto& v : points) {
        text.x0 = std::min(text.x0, v.x), text.y0 = std::min(text.y0, v.y);
        text.x1 = std::max(text.x1, v.x), text.y1 = std::max(text.y1, v.y);
    }
    return text.x1 > b.x0 && text.x0 < b.x1 && text.y1 > b.y0 && text.y0 < b.y1 ? b.depth : 0;
}

inline ta::Strip text_strip(ta::Strip s) {
    // The original font uses ALWAYS, so changing z alone cannot put it
    // behind opaque controls. Retain its blend/clip and disabled depth write.
    s.isp = (s.isp & ~(7u << 29)) | (6u << 29);  // greater or equal
    return s;
}

inline ta::Strip opaque(ta::Strip s) {
    // Keep the replacement opaque, including while the rest of a menu fades.
    // Briefing text has a separate depth correction above.
    s.tsp[0] = (s.tsp[0] & ~((7u << 29) | (7u << 26) | (1u << 20))) | (1u << 29) | (1u << 19);
    s.isp &= ~(3u << 27);  // the closed model supplies both sides
    s.pcw |= 2u;           // smooth interpolated lighting
    // Preserve the original offset-colour enable: it carries specular light.
    return s;
}

}  // namespace dreamcast::menu_buttons
