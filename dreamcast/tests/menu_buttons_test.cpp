// Round menu prompts: projection, closed silhouette, opacity and safe fallback.
// CPU only; no Vulkan or running game is needed.
#include "menu_buttons.hpp"
#include <cstdio>
#include <limits>

namespace mb = dreamcast::menu_buttons;
namespace ta = dreamcast::ta;
namespace {
unsigned failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) ++failures, std::printf("menu_buttons_test: %s\n", what);
}
ta::Vertex project(double x, double y, double z) {
    const double w = 5 + .1 * x + .03 * y + .2 * z;
    ta::Vertex v{};
    v.x = float(420 + 12 * x / w), v.y = float(410 + (11 * z - 5 * y) / w), v.z = float(1 / w);
    v.u[0] = float(mb::kU + mb::kUV * x), v.v[0] = float(mb::kV + mb::kUV * z);
    v.base[0][0] = float(.7 + .03 * x), v.base[0][1] = float(.6 + .02 * z), v.base[0][2] = float(.5 + .1 * y);
    v.base[0][3] = .9f;
    return v;
}
}
int main() {
    std::vector<ta::Vertex> original{project(0, 1.53333342, 0)};
    for (unsigned ring = 0; ring < 2; ++ring)
        for (unsigned k = 0; k < 16; ++k) {
            const double a = 2 * std::numbers::pi * k / 16, r = ring ? 3 : 1.68;
            original.push_back(project(r * std::cos(a), ring ? 1 : 1.33333337, r * std::sin(a)));
        }
    auto b = mb::fit(original);
    expect(b.valid, "fit a rotated, perspective-projected prompt");
    std::vector<ta::Vertex> face, body;
    mb::draw(b, original.front(), face, body);
    expect(face.size() == mb::kRings * mb::kStripVertices && body.size() == (mb::kRings + mb::kWallRings) * mb::kStripVertices,
           "complete front, back and side strips");
    for (const auto& v : face)
        expect(std::isfinite(v.x) && std::isfinite(v.y) && v.z > 0 && v.base[0][3] == 1 && v.base[1][3] == 1,
               "front stays finite and opaque");
    for (const auto& v : body)
        expect(std::isfinite(v.x) && std::isfinite(v.y) && v.z > 0 && v.base[0][3] == 1,
               "body stays finite and opaque");
    const size_t rim = (mb::kRings - 1) * mb::kStripVertices;
    for (unsigned k = 0; k <= mb::kAround; ++k) {
        const double a = 2 * std::numbers::pi * (k % mb::kAround) / mb::kAround;
        const auto expected = project(3 * std::cos(a), 1, 3 * std::sin(a));
        const auto& actual = face[rim + 2 * k + 1];
        expect(std::hypot(actual.x - expected.x, actual.y - expected.y) < .002,
               "dense rim follows the circle and original projection");
    }
    const auto& start = face[rim + 1];
    const auto& end = face[rim + 2 * mb::kAround + 1];
    expect(start.x == end.x && start.y == end.y && start.z == end.z, "rim closes without a seam");
    ta::Strip s{};
    s.tsp[0] = (4u << 29) | (5u << 26) | (1u << 20);
    const auto opaque = mb::opaque(s);
    expect((opaque.tsp[0] >> 29) == 1 && ((opaque.tsp[0] >> 26) & 7) == 0 && !(opaque.tsp[0] & (1u << 20)) &&
               (opaque.tsp[0] & (1u << 19)), "opaque blending ignores original vertex/texture alpha");
    auto broken = original;
    broken[2].x += 1;
    expect(!mb::fit(broken).valid, "unrecognized geometry falls back");
    broken = original;
    broken[2].x = std::numeric_limits<float>::quiet_NaN();
    expect(!mb::fit(broken).valid && !mb::fit({}).valid, "invalid geometry falls back");
    std::vector<ta::Vertex> coincident{original.front()}, behind = coincident;
    behind.front().z += .001f;
    expect(mb::touches(original, coincident) && !mb::touches(original, behind), "attachment uses depth as well as screen position");
    expect(mb::known(0x614e27691cec9c9f) && mb::known(0xeb739b0c1dd7dd15) && !mb::known(0x539c293c26e52eb6),
           "only menu prompts, never pickup lighting");
    expect(mb::known(0xedd96f53573e004d), "X / Hall of Fame is included");
    std::array<ta::Vertex, 3> light{};
    light[0].u[0] = float(mb::kU - .2), light[0].v[0] = float(mb::kV - .2);
    light[1].u[0] = float(mb::kU + .2), light[1].v[0] = float(mb::kV - .2);
    light[2].u[0] = float(mb::kU), light[2].v[0] = float(mb::kV + .2);
    for (unsigned k = 0; k < 3; ++k)
        for (unsigned c = 0; c < 3; ++c) light[k].base[0][c] = k < 2 ? .3f : 1.25f, light[k].offset[0][c] = k < 2 ? 0 : .2f;
    b.lighting.push_back(light);
    const auto top = b.vertex(.5, 1.4, -std::numbers::pi / 2, original.front(), true);
    const auto bottom = b.vertex(.5, 1.4, std::numbers::pi / 2, original.front(), true);
    expect(top.base[0][0] < bottom.base[0][0] && top.offset[0][0] < bottom.offset[0][0], "original lighting direction stays unchanged");
    expect(top.v[0] < bottom.v[0], "lighting never flips the artwork's UVs");
    const auto hot = b.vertex(.2 / mb::kUV, 1.4, std::numbers::pi / 2, original.front(), true);
    expect(std::abs(hot.base[0][0] - 1.25f) < 1e-5 && std::abs(hot.offset[0][0] - .2f) < 1e-5,
           "retain original diffuse values above one and concentrated specular highlights");
    s.pcw |= 4u;
    expect(mb::opaque(s).pcw & 4u, "specular offset colour remains enabled");
    mb::Row recovered;
    expect(b.object(project(3, -1, 0), recovered) && std::abs(recovered[0] - (mb::kU + 3 * mb::kUV)) < .001 &&
               std::abs(recovered[1] - mb::kV) < .001 && std::abs(recovered[2] + 1) < .001,
           "recover original body coordinates from the face projection");
    const auto rim_point = [&](double angle, double height) {
        auto v = project(3 * std::cos(angle), height, 3 * std::sin(angle));
        const float red = float(.5 + .4 * height);
        v.base[0][0] = red, v.base[0][1] = red * .15f, v.base[0][2] = red * .15f;
        return v;
    };
    const auto a0 = rim_point(-.4, 1), a1 = rim_point(.4, 1), a2 = rim_point(-.4, -1), a3 = rim_point(.4, -1);
    expect(b.add_body_lighting({a0, a1, a2}) && b.add_body_lighting({a1, a2, a3}), "collect original side-wall lighting");
    expect(b.ready() && b.back_lighting.empty(), "a hidden, unsubmitted back cap never disables round prompts");
    auto back_centre = project(0, -1.53333342, 0);
    for (unsigned c = 0; c < 3; ++c) back_centre.base[0][c] = .03f;
    expect(b.add_body_lighting({a2, a3, back_centre}), "collect original rounded-back lighting separately");
    const auto near_side = b.vertex(3, .8, 0, original.front(), false);
    const auto far_side = b.vertex(3, -.8, 0, original.front(), false);
    expect(near_side.base[0][0] > far_side.base[0][0] + .5f && near_side.base[0][1] < near_side.base[0][0] * .2f,
           "body keeps its original depth gradient and rubber colour, not a flat dark band");
    const auto rim_side = b.vertex(3, -1, 0, original.front(), false);
    const auto back_pole = b.vertex(0, -1.53333342, 0, original.front(), false);
    expect(rim_side.base[0][0] > back_pole.base[0][0] + .05f, "rounded back rolls into shade");
    const auto z0 = rim_point(std::numbers::pi - .2, 1), z1 = rim_point(-std::numbers::pi + .2, 1),
               z2 = rim_point(std::numbers::pi - .2, -1), z3 = rim_point(-std::numbers::pi + .2, -1);
    expect(b.add_body_lighting({z0, z1, z2}) && b.add_body_lighting({z1, z2, z3}), "collect side lighting across the angle seam");
    const auto seam0 = b.vertex(3, 0, std::numbers::pi - .00001, original.front(), false);
    const auto seam1 = b.vertex(3, 0, std::numbers::pi + .00001, original.front(), false);
    expect(std::abs(seam0.base[0][0] - seam1.base[0][0]) < .001, "rounded side lighting closes without a seam");
    std::vector<mb::LightingSample> coarse_face, coarse_body;
    const mb::Normal direction{0, .8660254, .5};
    mb::Normal half{.05, .85, .525};
    const double half_length = std::sqrt(mb::dot_normal(half, half));
    for (auto& c : half) c /= half_length;
    const auto original_sample = [&](double radius, double height, double angle, bool face_sample) {
        const mb::Row p{mb::kU + mb::kUV * radius * std::cos(angle), mb::kV + mb::kUV * radius * std::sin(angle), height, 1};
        mb::LightingSample sample{};
        sample.normal = mb::input_normal(p);
        const double diffuse = std::max(0.0, mb::dot_normal(sample.normal, direction));
        const float shine = float(.3 * std::pow(std::max(0.0, mb::dot_normal(sample.normal, half)), 16));
        for (unsigned c = 0; c < 3; ++c) {
            const float material[]{.94f, .21f, .24f}, ambient[]{.17f, 0, 0};
            sample.diffuse[c] = face_sample ? float(.3 + diffuse) : ambient[c] + material[c] * float(diffuse) + shine;
            sample.specular[c] = face_sample ? shine : 0;
        }
        return sample;
    };
    coarse_face.push_back(original_sample(0, 1.53333342, 0, true));
    for (unsigned k = 0; k < 16; ++k) {
        const double angle = k * std::numbers::pi / 8;
        coarse_face.push_back(original_sample(3, 1, angle, true));
        if (!(k & 1)) coarse_face.push_back(original_sample(k % 4 ? 1.697056 : 1.6666667, 1.33333337, angle, true));
        // The visible half is sufficient; hidden body normals are not needed.
        if (k <= 8) {
            coarse_body.push_back(original_sample(3, 1, angle, false));
            coarse_body.push_back(original_sample(3, -1, angle, false));
        }
    }
    mb::SmoothLighting reconstructed;
    expect(reconstructed.fit(coarse_face, coarse_body), "recover native lighting and material from coarse normals");
    expect(std::abs(reconstructed.ambient - .3) < .001 && std::abs(reconstructed.direction[1] - direction[1]) < .001 &&
               std::abs(reconstructed.direction[2] - direction[2]) < .001, "original light direction and ambient are preserved");
    expect(std::abs(reconstructed.specular(half)[0] - .3f) < .01, "evaluate the continuous specular peak between old vertices");
    b.smooth = reconstructed;
    const auto corner_light = b.vertex(3, 1, 3 * std::numbers::pi / 8, original.front(), true);
    const auto middle_light = b.vertex(3, 1, std::numbers::pi / 2, original.front(), true);
    expect(middle_light.base[0][0] > corner_light.base[0][0], "rim brightens continuously toward the light, without the old eight-corner peaks");
    const double angle = std::numbers::pi / 8, step = .001;
    const auto left_light = b.vertex(3, 1, angle - step, original.front(), true);
    const auto at_light = b.vertex(3, 1, angle, original.front(), true);
    const auto right_light = b.vertex(3, 1, angle + step, original.front(), true);
    expect(std::abs((at_light.base[0][0] - left_light.base[0][0]) / step -
                    (right_light.base[0][0] - at_light.base[0][0]) / step) < .005,
           "shading slope is continuous across an old corner");
    expect(std::abs(mb::rounded_normal(3, 1, 0)[1] - mb::rounded_normal(3, 1, angle)[1]) < 1e-10,
           "new rim normals have no alternating bevel tilt");
    ta::Strip text{};
    text.textured = true, text.tsp[0] = 1u << 20;
    text.isp = (7u << 29) | (1u << 26);
    expect((mb::text_strip(text).isp >> 29) == 6 && (mb::text_strip(text).isp & (1u << 26)) &&
               mb::text_strip(text).tsp[0] == text.tsp[0], "briefing glyphs test depth while preserving alpha and disabled writes");
    const mb::Bounds bounds{400, 390, 440, 420, .02f};
    std::vector<ta::Vertex> glyph(4);
    for (auto& v : glyph) v.x = 410, v.y = 400, v.z = .99f, v.base[0][3] = .0863f;
    expect(mb::text_depth(0x7bec88b26ca960c0, text, glyph, bounds) == .02f, "fading briefing text goes behind controls");
    auto shadow = glyph;
    for (auto& v : shadow) v.x -= 1, v.y += 1, v.z = .989f;
    expect(mb::same_glyph(glyph, shadow), "fill and offset shadow are paired despite differing control overlap");
    expect(mb::behind_depth(.99f, .02f) > mb::behind_depth(.989f, .02f) && mb::behind_depth(.99f, .02f) < .02f,
           "moving text behind controls preserves fill/shadow depth order without a tie");
    shadow[0].u[0] += .01f;
    expect(!mb::same_glyph(glyph, shadow), "another glyph is never pulled into a shadow pair");
    for (auto& v : glyph) v.base[0][3] = 1;
    expect(mb::text_depth(0x7bec88b26ca960c0, text, glyph, bounds) == 0, "opaque OK/Back labels retain their own depth");
    for (auto& v : glyph) v.x = 100, v.base[0][3] = .1f;
    expect(mb::text_depth(0x7bec88b26ca960c0, text, glyph, bounds) == 0 &&
               mb::text_depth(0x614e27691cec9c9f, text, glyph, bounds) == 0, "unrelated glyphs and textures are unchanged");
    if (!failures) std::puts("Round menu prompt checks passed");
    return failures ? 1 : 0;
}
