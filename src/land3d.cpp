// land3d.cpp - the car parks, garages, bus, metro and railway stations and taxi ranks in the 3D view.
// What stands and moves on them follows the operations: as many cars as are parked there, the buses and
// trains of the timetable (landside.h). Everything is simple boxes, and simpler the farther away.
#include "land3d.h"
#include "landside.h"
#include "render3d.h"
#include "sim.h"
#include "termnav.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace {

Vector3 gEye = {0, 0, 0}, gLook = {0, 0, 1};

Vector3 P(Vec2 v, float h = 0) { return {v.x, h, -v.y}; }
Color K(int r, int g, int b, int m = MAT_MATTE) { return mt(Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, 255}, m); }
unsigned hashU(unsigned x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
Vec2 dirOf(float r) { return {cosf(r), sinf(r)}; }

void tri(Vec2 a, Vec2 b, Vec2 c, Color col, float h) { DrawTriangle3D(P(a, h), P(b, h), P(c, h), col); }
void quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color col, float h = 0) { tri(a, b, c, col, h); tri(a, c, d, col, h); }
void strip(Vec2 a, Vec2 b, float w, Color col, float h = 0) {
    Vec2 n = perp(normalize(b - a)) * (w * 0.5f);
    quad(a + n, b + n, b - n, a - n, col, h);
}
void fill(const std::vector<Vec2>& pts, Color col, float h = 0) {
    std::vector<int> t = triangulate(pts);
    for (size_t k = 0; k + 2 < t.size(); k += 3) tri(pts[t[k]], pts[t[k + 1]], pts[t[k + 2]], col, h);
}
void wallQ(Vec2 a, Vec2 b, float y0, float y1, Color c) {
    r3dTri(P(a, y0), P(b, y0), P(b, y1), c);
    r3dTri(P(a, y0), P(b, y1), P(a, y1), c);
}
void box(Vec2 c, float rot, float len, float wid, float h0, float h1, Color col) {
    Vec2 f = dirOf(rot) * (len * 0.5f), s = perp(dirOf(rot)) * (wid * 0.5f);
    Vec2 k[4] = {c - f - s, c + f - s, c + f + s, c - f + s};
    for (int i = 0; i < 4; i++) wallQ(k[i], k[(i + 1) % 4], h0, h1, col);
    r3dTri(P(k[0], h1), P(k[1], h1), P(k[2], h1), col);
    r3dTri(P(k[0], h1), P(k[2], h1), P(k[3], h1), col);
}

// How far away, 1e9 = behind the camera (or too far for a shadow).
float seen(Vec2 p, float h, float r) {
    Vector3 d = {p.x - gEye.x, h - gEye.y, -p.y - gEye.z};
    float l = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    if (r3dShadowPass()) return l > 260 ? 1e9f : std::max(l, 130.0f);
    if (l > r + 20 && d.x * gLook.x + d.y * gLook.y + d.z * gLook.z < -r) return 1e9f;
    return l;
}

void car(Vec2 c, float rot, float h, unsigned seed, bool taxi, float lift = 0) {
    float d = seen(c, h, 4);
    if (d > 700) return;
    static const Color paint[] = {{225, 228, 232, 255}, {38, 40, 46, 255}, {150, 154, 162, 255}, {170, 34, 38, 255}, {34, 70, 130, 255}, {96, 100, 108, 255}, {206, 200, 186, 255}, {40, 92, 66, 255}};
    seed = hashU(seed);
    Color body = taxi ? K(244, 190, 30, MAT_PAINT) : mt(paint[seed % 8], MAT_PAINT);
    const Color glass = K(40, 52, 64, MAT_GLASS), dark = K(26, 27, 30, MAT_RUBBER);
    const bool van = !taxi && (seed >> 5) % 6 == 0;
    float L = van ? 4.9f : 4.3f, b = h + lift;
    Vec2 f = dirOf(rot), s = perp(f);
    if (d > 160) { box(c, rot, L, 1.8f, b + 0.2f, b + (van ? 1.6f : 1.15f), body); return; }
    box(c, rot, L, 1.8f, b + 0.28f, b + 0.92f, body);
    box(c - f * (van ? 0.3f : 0.25f), rot, van ? 3.7f : 2.3f, 1.62f, b + 0.92f, b + (van ? 1.75f : 1.38f), glass);
    box(c - f * (van ? 0.3f : 0.3f), rot, van ? 3.5f : 1.7f, 1.56f, b + (van ? 1.75f : 1.38f), b + (van ? 1.82f : 1.45f), body);
    if (taxi) box(c - f * 0.2f, rot, 0.25f, 0.7f, b + 1.45f, b + 1.65f, K(255, 240, 160, MAT_EMISSIVE));
    if (d > 70) return;
    for (float u : {-1.0f, 1.0f}) for (float v : {-1.0f, 1.0f}) box(c + f * (u * L * 0.31f) + s * (v * 0.84f), rot, 0.62f, 0.2f, b, b + 0.62f, dark);
    for (float v : {-1.0f, 1.0f}) {
        box(c + f * (L * 0.5f) + s * (v * 0.65f), rot, 0.06f, 0.36f, b + 0.55f, b + 0.72f, K(235, 240, 245, MAT_PAINT));
        box(c - f * (L * 0.5f) + s * (v * 0.65f), rot, 0.06f, 0.34f, b + 0.58f, b + 0.76f, K(190, 24, 24, MAT_PAINT));
    }
}

void cityBus(Vec2 c, float rot, unsigned seed, bool doors) {
    float d = seen(c, 0, 8);
    if (d > 900) return;
    const Color body = hashU(seed) % 2 ? K(26, 96, 178, MAT_PAINT) : K(190, 40, 44, MAT_PAINT), roof = K(236, 238, 240, MAT_PAINT), glass = K(38, 50, 62, MAT_GLASS), dark = K(26, 27, 30, MAT_RUBBER);
    Vec2 f = dirOf(rot), s = perp(f);
    box(c, rot, 12.0f, 2.5f, 0.3f, 1.15f, body);
    box(c, rot, 11.9f, 2.44f, 1.15f, 2.45f, glass);
    box(c, rot, 12.0f, 2.5f, 2.45f, 3.0f, roof);
    if (d > 150) return;
    for (int i = 0; i < 7; i++) for (float v : {-1.0f, 1.0f}) box(c + f * (-5.1f + i * 1.7f) + s * (v * 1.22f), rot, 0.12f, 0.06f, 1.1f, 2.5f, body);
    for (float u : {-3.6f, 3.7f}) for (float v : {-1.0f, 1.0f}) box(c + f * u + s * (v * 1.15f), rot, 0.95f, 0.3f, 0, 0.95f, dark);
    for (float u : {-0.6f, 4.9f}) box(c + f * u + s * 1.26f, rot, doors ? 1.3f : 1.1f, 0.04f, 0.35f, 2.4f, doors ? K(255, 236, 190, MAT_EMISSIVE) : K(70, 84, 98, MAT_GLASS));
    box(c + f * 6.0f, rot, 0.05f, 1.6f, 2.5f, 2.85f, K(255, 176, 40, MAT_EMISSIVE));
}

// A letter on a sign, from strokes on a 4 x 6 grid.
void letter(char ch, Vec2 at, Vec2 right, float h0, float size, Color col) {
    struct S { float x0, y0, x1, y1; };
    static const S p[] = {{0, 0, 0, 6}, {0, 6, 3, 6}, {3, 6, 3, 3}, {3, 3, 0, 3}}, m[] = {{0, 0, 0, 6}, {0, 6, 2, 3}, {2, 3, 4, 6}, {4, 6, 4, 0}},
                   b[] = {{0, 0, 0, 6}, {0, 6, 3, 6}, {3, 6, 3, 3}, {0, 3, 3, 3}, {3, 3, 3, 0}, {0, 0, 3, 0}}, r[] = {{0, 0, 0, 6}, {0, 6, 3, 6}, {3, 6, 3, 3}, {3, 3, 0, 3}, {1, 3, 3, 0}},
                   t[] = {{0, 6, 4, 6}, {2, 6, 2, 0}};
    const S* q = ch == 'P' ? p : ch == 'M' ? m : ch == 'B' ? b : ch == 'R' ? r : t;
    int n = ch == 'P' ? 4 : ch == 'M' ? 4 : ch == 'B' ? 6 : ch == 'R' ? 5 : 2;
    float k = size / 6, w = ch == 'M' || ch == 'T' ? 4.0f : 3.0f;
    for (int i = 0; i < n; i++) {
        float x0 = (q[i].x0 - w / 2) * k, x1 = (q[i].x1 - w / 2) * k, y0 = h0 + q[i].y0 * k, y1 = h0 + q[i].y1 * k, dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
        float nx = -dy / l * k * 0.45f, ny = dx / l * k * 0.45f, ex = dx / l * k * 0.4f, ey = dy / l * k * 0.4f;
        Vector3 a = P(at + right * (x0 - ex + nx), y0 - ey + ny), c = P(at + right * (x1 + ex + nx), y1 + ey + ny), d = P(at + right * (x1 + ex - nx), y1 + ey - ny), e = P(at + right * (x0 - ex - nx), y0 - ey - ny);
        DrawTriangle3D(a, c, d, col);
        DrawTriangle3D(a, d, e, col);
    }
}
// The sign of the place on a post: blue (taxis: yellow), the letter on both sides.
void sign(Vec2 at, float rot, char ch, float h, bool taxi = false) {
    if (seen(at, h, 4) > 900) return;
    Vec2 f = dirOf(rot), s = perp(f);
    const Color face = taxi ? K(240, 184, 30, MAT_EMISSIVE) : K(24, 92, 210, MAT_EMISSIVE), ink = taxi ? K(20, 20, 24) : K(250, 250, 250, MAT_EMISSIVE);
    box(at, rot, 0.22f, 0.22f, 0, h, K(120, 126, 134, MAT_METAL));
    box(at, rot, 0.3f, 2.4f, h, h + 2.4f, face);
    letter(ch, at + f * 0.17f, s, h + 0.45f, 1.5f, ink);
    letter(ch, at - f * 0.17f, s * -1.0f, h + 0.45f, 1.5f, ink);
}
void lamp(Vec2 at, float rot) {
    if (seen(at, 4, 4) > 420) return;
    box(at, rot, 0.16f, 0.16f, 0, 8, K(130, 134, 140, MAT_METAL));
    for (float k : {-1.0f, 1.0f}) { box(at + dirOf(rot) * (k * 0.9f), rot, 1.7f, 0.12f, 7.9f, 8.0f, K(130, 134, 140, MAT_METAL)); box(at + dirOf(rot) * (k * 1.6f), rot, 0.6f, 0.3f, 7.8f, 7.92f, K(255, 248, 220, MAT_EMISSIVE)); }
}
void tree(Vec2 at, unsigned seed) {
    if (seen(at, 3, 4) > 420) return;
    float r = 1.1f + (hashU(seed) % 60) * 0.01f;
    box(at, 0.4f, 0.3f, 0.3f, 0, 2.2f, K(96, 72, 50));
    box(at, 0.2f, 2 * r, 2 * r, 2.0f, 3.6f, K(62, 112, 54));
    box(at, 0.9f, 1.4f * r, 1.4f * r, 3.4f, 4.6f, K(74, 126, 62));
}

// The bays in the order in which they fill up.
const std::vector<int>& filling(const LandLayout& l, int id) {
    static std::map<std::pair<int, size_t>, std::vector<int>> kept;
    std::vector<int>& o = kept[{id, l.bays.size()}];
    if (o.size() != l.bays.size()) {
        o.resize(l.bays.size());
        for (size_t i = 0; i < o.size(); i++) o[i] = (int)i;
        std::sort(o.begin(), o.end(), [&](int a, int b) { return hashU(a * 131u + id) < hashU(b * 131u + id); });
    }
    return o;
}

void garage(const PolyArea& p, const LandLayout& l, double cars) {
    const Color slab = K(186, 188, 190, MAT_CONCRETE), wall = K(214, 216, 218, MAT_PAINT), accent = K(40, 110, 190, MAT_PAINT), steel = K(150, 154, 162, MAT_METAL), deck = K(120, 122, 126, MAT_CONCRETE);
    const size_t n = p.pts.size();
    const bool shadow = r3dShadowPass();
    const float rot = atan2f(l.ax.y, l.ax.x);
    for (int k = 0; k < l.levels; k++) {
        float h = k * kGarageLevel;
        if (k > 0) { fill(p.pts, deck, h); fill(p.pts, slab, h - 0.32f); }
        for (size_t i = 0; i < n; i++) {
            Vec2 a = p.pts[i], b = p.pts[(i + 1) % n];
            if (k > 0) wallQ(a, b, h - 0.32f, h + 0.95f, k % 2 ? wall : accent);
            else if (dist(a, b) > 14 && !shadow) { Vec2 d = normalize(b - a); wallQ(a, a + d * (dist(a, b) * 0.5f - 4), 0, 0.95f, wall); wallQ(b - d * (dist(a, b) * 0.5f - 4), b, 0, 0.95f, wall); }
            if (k == l.levels - 1) continue;
            float L = dist(a, b);
            int m = std::max(1, (int)(L / 8));
            if (seen(a, h, 40) < 450) for (int q = 0; q < m; q++) box(lerp(a, b, (float)q / m), rot, 0.5f, 0.5f, h, h + kGarageLevel - 0.32f, slab);
        }
    }
    if (shadow) return;
    // the cars: on the lower levels only the ones near the outside are seen
    const std::vector<int>& o = filling(l, p.id);
    int left = (int)cars;
    for (int k = 0; k < l.levels && left > 0; k++) {
        int here = std::min(left, (int)l.bays.size());
        left -= here;
        for (int i = 0; i < here; i++) {
            const LandSpot& b = l.bays[o[i]];
            if (k < l.levels - 1) {
                float d = 1e9f;
                for (size_t q = 0; q < n; q++) d = std::min(d, distPointSeg(b.pos, p.pts[q], p.pts[(q + 1) % n]));
                if (d > 7.5f) continue;
            }
            car(b.pos, b.rot, k * kGarageLevel, (unsigned)(o[i] * 7 + k * 1009), false);
        }
    }
    // the stairs tower with the sign, the ramp up to the top
    Vec2 t = p.pts[0] + normalize(l.c - p.pts[0]) * 4.2f;
    float top = l.levels * kGarageLevel;
    box(t, rot, 4.4f, 4.4f, 0, top + 0.6f, K(110, 150, 180, MAT_GLASS));
    box(t, rot, 4.8f, 4.8f, top + 0.6f, top + 0.9f, steel);
    sign(t, rot, 'P', top + 0.9f);
}

void station(const PolyArea& p, const LandLayout& l, int id, double now) {
    const float rot = atan2f(l.ax.y, l.ax.x);
    const Vec2 f = l.ax, s = perp(f);
    const Color steel = K(150, 154, 162, MAT_METAL), glass = K(120, 165, 190, MAT_GLASS), dark = K(40, 42, 48), white = K(236, 238, 240, MAT_PAINT), wood = K(160, 120, 82);
    if (p.kind == FK_METRO) {
        if (seen(l.c, 2, 20) > 1200) return;
        // a glass hall over the stairs down
        float L = std::min(l.L - 3, 16.0f), W = std::min(l.W - 2.5f, 9.0f);
        box(l.c, rot, L * 0.55f, W * 0.42f, 0, 0.06f, K(14, 15, 18));                         // the opening ...
        for (int i = 0; i < 6; i++) box(l.c + f * (L * (-0.24f + i * 0.05f)), rot, L * 0.045f, W * 0.4f, 0.06f, 0.1f, K(150 - i * 18, 150 - i * 18, 154 - i * 18));   // ... its steps
        for (float v : {-1.0f, 1.0f}) {
            box(l.c + s * (v * W * 0.24f), rot, L * 0.58f, 0.1f, 0, 1.1f, glass);
            box(l.c + s * (v * W * 0.5f), rot, L, 0.14f, 0.1f, 3.6f, glass);
            for (int i = 0; i <= 4; i++) box(l.c + s * (v * W * 0.5f) + f * (L * (-0.5f + i * 0.25f)), rot, 0.22f, 0.3f, 0, 3.7f, steel);
        }
        box(l.c - f * (L * 0.5f), rot, 0.14f, W, 0.1f, 3.6f, glass);
        box(l.c, rot, L + 1.6f, W + 1.4f, 3.7f, 4.0f, white);
        box(l.c, rot, L * 0.8f, 0.3f, 3.5f, 3.62f, K(255, 248, 224, MAT_EMISSIVE));
        box(l.c + f * (L * 0.5f + 0.85f), rot, 0.14f, W + 1.4f, 3.4f, 4.1f, K(24, 92, 210, MAT_EMISSIVE));
        letter('M', l.c + f * (L * 0.5f + 0.95f), s, 3.5f, 0.55f, K(250, 250, 250, MAT_EMISSIVE));
        sign(l.c + f * (l.L * 0.5f - 1.0f) + s * (l.W * 0.5f - 1.4f), rot, 'M', 5.5f);
        return;
    }
    if (p.kind == FK_BUS) {
        for (size_t k = 0; k < l.bays.size(); k++) {
            Vec2 c = l.bays[k].pos, sh = c + s * 5.2f;
            if (seen(c, 1, 12) > 900) continue;
            box(c + s * 4.0f, rot, std::min(15.0f, l.L / 2), 4.6f, 0, 0.07f, K(176, 178, 180, MAT_CONCRETE));
            // the shelter: posts, a glass back, a bench, the roof
            for (float u : {-3.6f, 0.0f, 3.6f}) box(sh + f * u + s * 0.55f, rot, 0.12f, 0.12f, 0, 2.6f, steel);
            box(sh + s * 0.6f, rot, 7.4f, 0.06f, 0.35f, 2.3f, glass);
            box(sh + s * 0.25f, rot, 5.0f, 0.4f, 0.42f, 0.5f, wood);
            box(sh - s * 0.1f, rot, 8.0f, 1.9f, 2.6f, 2.75f, white);
            box(c + s * 2.0f + f * 6.4f, rot, 0.1f, 0.1f, 0, 3.0f, steel);
            box(c + s * 2.0f + f * 6.4f, rot, 0.08f, 0.8f, 2.2f, 3.0f, K(24, 92, 210, MAT_EMISSIVE));
            // the bus of the timetable: it drives in, stands, drives off
            double a = landArrival(l, id, (int)k, now + 10), t = now - a;   // (< 0: coming)
            float lo = dot(p.pts[0] - c, f), hi = lo;
            for (auto& q : p.pts) { lo = std::min(lo, dot(q - c, f)); hi = std::max(hi, dot(q - c, f)); }
            float u = 0;
            if (t < 0) u = -(float)(t * t) * 0.55f;
            else if (t > l.dwell) { float q = (float)(t - l.dwell); if (q > 14) continue; u = q * q * 0.45f; }
            if (u < lo + 6.2f || u > hi - 6.2f) { if (t < 0 || t > l.dwell) continue; u = 0; }
            cityBus(c + f * u, l.bays[k].rot, (unsigned)(id * 31 + k * 7 + (int)floor(a / l.period)), t > 2 && t < l.dwell - 4);
        }
        sign(l.c + f * (l.L * 0.5f - 1.2f) + s * (l.W * 0.5f - 1.4f), rot, 'B', 4.6f);
        return;
    }
    if (p.kind == FK_TRAIN) {
        const Color rail = K(120, 112, 108, MAT_METAL);
        const float half = l.L * 0.5f - 0.6f;
        for (size_t k = 0; k < l.tracks.size(); k++) {
            Vec2 c = l.tracks[k].pos;
            if (seen(c, 2, l.L * 0.5f) > 1500) continue;
            for (float v : {-0.75f, 0.75f}) box(c + s * v, rot, half * 2, 0.12f, 0.02f, 0.18f, rail);
            for (float e : {-1.0f, 1.0f}) {   // it comes out of a tunnel and goes into one
                Vec2 q = c + f * (e * half);
                box(q, rot, 1.4f, 5.0f, 4.6f, 5.6f, K(150, 152, 156, MAT_CONCRETE));
                for (float v : {-2.2f, 2.2f}) box(q + s * v, rot, 1.4f, 0.7f, 0, 4.6f, K(150, 152, 156, MAT_CONCRETE));
                box(q + f * (e * 0.3f), rot, 0.3f, 3.8f, 0, 4.6f, K(10, 11, 13));
            }
            // the train: five cars (as many as the platform takes), cut off where the tunnels begin
            double a = landArrival(l, id, (int)k, now + 14), t = now - a;
            float off = 0, way = l.L + 60;
            if (t < 0) off = -(float)(t * t) / (14.0f * 14.0f) * way;
            else if (t > l.dwell) { float q = (float)(t - l.dwell); if (q > 16) continue; off = q * q / 256.0f * way; }
            if (k % 2) off = -off;
            int n = std::max(2, std::min(8, (int)((l.L - 6) / 21)));
            const Color body = K(224, 228, 232, MAT_PAINT), band = k % 2 ? K(26, 130, 110, MAT_PAINT) : K(200, 40, 50, MAT_PAINT), win = K(30, 40, 52, MAT_GLASS);
            for (int i = 0; i < n; i++) {
                float mid = off + (i - (n - 1) * 0.5f) * 20.6f, u0 = std::max(-half, mid - 10), u1 = std::min(half, mid + 10);
                if (u1 - u0 < 0.5f) continue;
                Vec2 m = c + f * ((u0 + u1) * 0.5f);
                float L = u1 - u0;
                box(m, rot, L, 2.8f, 0.35f, 1.3f, band);
                box(m, rot, L, 2.78f, 1.3f, 1.75f, body);
                box(m, rot, L, 2.74f, 1.75f, 2.75f, win);
                box(m, rot, L, 2.8f, 2.75f, 3.75f, body);
                if (t >= 2 && t < l.dwell - 4)
                    for (float u : {-5.5f, 5.5f}) if (mid + u > u0 + 1 && mid + u < u1 - 1) for (float v : {-1.0f, 1.0f}) box(c + f * (mid + u) + s * (v * 1.41f), rot, 1.3f, 0.04f, 0.5f, 2.7f, K(255, 236, 190, MAT_EMISSIVE));
            }
        }
        // the platform roof, benches, the sign
        Vec2 h = l.hall.pos;
        float W = l.tracks.size() > 1 ? l.W - 13 : std::max(3.0f, l.W - 9);
        float L = l.L * 0.6f;
        for (float u = -L * 0.5f + 2; u <= L * 0.5f - 1; u += 9) {
            if (seen(h + f * u, 3, 10) > 800) continue;
            box(h + f * u, rot, 0.3f, 0.3f, 0, 4.4f, steel);
            box(h + f * (u + 3), rot, 2.2f, 0.5f, 0.4f, 0.5f, wood);
        }
        box(h, rot, L, W, 4.4f, 4.65f, K(176, 186, 196, MAT_METAL));
        box(h, rot, L * 0.95f, 0.25f, 4.3f, 4.4f, K(255, 248, 224, MAT_EMISSIVE));
        sign(h - f * (L * 0.5f + 4), rot, 'R', 5.0f);
        return;
    }
    // taxis
    for (size_t k = 0; k < l.bays.size(); k++)
        if (hashU((unsigned)(id * 97 + k * 13) + (unsigned)(now / (80 + k * 7))) % 10 < (k < 3 ? 9u : 7u)) car(l.bays[k].pos, l.bays[k].rot, 0, (unsigned)k * 11u, true);
    sign(l.c + f * (l.L * 0.5f - 1.0f) + s * (l.W * 0.5f - 0.9f), rot, 'T', 3.4f, true);
}

}  // namespace

void landCamera(Camera3D cam) {
    gEye = cam.position;
    Vector3 d = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
    float l = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    gLook = l > 0 ? Vector3{d.x / l, d.y / l, d.z / l} : Vector3{0, 0, 1};
}

void drawLandGround(const Airport& ap) {
    const Color asphalt = K(70, 72, 78, MAT_ASPHALT), line = K(220, 224, 228, MAT_PAINT), paving = K(150, 150, 146, MAT_CONCRETE), path = K(176, 172, 162, MAT_CONCRETE), ballast = K(112, 106, 98);
    const LandPlan& plan = landPlan(ap);
    // the footpaths first: what they lead to lies over their ends
    for (auto& k : plan.places)
        for (auto& w : k.ways) {
            if (w.len > k.nearest() * 1.6f + 20) continue;   // (from the doors that are near to it)
            for (size_t i = 0; i + 1 < w.pts.size(); i++) strip(w.pts[i], w.pts[i + 1], 4.2f, path);
        }
    if (!plan.places.empty())   // a forecourt where they meet
        for (auto& t : ap.terminals)
            for (auto& d : navFor(t).doors) {
                if (d.floor != 0) continue;
                Vec2 a = perp(d.out);
                bool clear = true;
                for (float u : {-22.0f, 0.0f, 22.0f}) for (float v : {8.0f, 26.0f})
                    for (auto* q : {&ap.aprons, &ap.terminals, &ap.vparks, &ap.taxiways}) for (auto& z : *q) if (pointInPoly(d.kerb + a * u + d.out * v, z.pts)) clear = false;
                if (clear) strip(d.kerb + d.out * 1.0f, d.kerb + d.out * 27.0f, 46.0f, path);
            }
    for (auto& p : ap.freezones) {
        if (p.kind <= FK_PLAIN || p.kind >= FK_KINDS || p.pts.size() < 3) continue;
        const LandLayout& l = landLayout(p);
        const float rot = atan2f(l.ax.y, l.ax.x);
        const Vec2 s = perp(l.ax);
        fill(p.pts, p.kind == FK_METRO || p.kind == FK_TRAIN ? paving : asphalt);
        if (p.kind == FK_CARPARK || p.kind == FK_GARAGE)
            for (auto& b : l.bays) {
                if (seen(b.pos, 0, 3) > 500) continue;
                Vec2 n = dirOf(b.rot) * 2.5f, q = perp(dirOf(b.rot)) * 1.25f;
                strip(b.pos - n - q, b.pos + n - q, 0.1f, line);
                strip(b.pos - n + q, b.pos + n + q, 0.1f, line);
            }
        if (p.kind == FK_BUS)
            for (auto& b : l.bays) {
                for (float v : {-1.5f, 1.5f}) strip(b.pos - l.ax * 6.5f + s * v, b.pos + l.ax * 6.5f + s * v, 0.12f, K(236, 190, 40, MAT_PAINT));
            }
        if (p.kind == FK_TAXI)
            for (auto& b : l.bays) strip(b.pos - l.ax * 2.9f - s * 1.2f, b.pos - l.ax * 2.9f + s * 1.2f, 0.12f, K(236, 190, 40, MAT_PAINT));
        for (auto& t : l.tracks) {
            strip(t.pos - l.ax * (l.L * 0.5f), t.pos + l.ax * (l.L * 0.5f), 4.0f, ballast);
            for (float u = -l.L * 0.5f + 0.5f; u < l.L * 0.5f; u += 1.2f) if (seen(t.pos + l.ax * u, 0, 2) < 260) strip(t.pos + l.ax * u - s * 1.3f, t.pos + l.ax * u + s * 1.3f, 0.3f, K(86, 70, 58));
            for (float v : {-2.15f, 2.15f}) strip(t.pos - l.ax * (l.L * 0.5f) + s * v, t.pos + l.ax * (l.L * 0.5f) + s * v, 0.18f, K(244, 200, 40, MAT_PAINT));
        }
        (void)rot;
    }
    // in front of the entrances: the lane where people are set down
    for (auto& t : ap.terminals)
        for (auto& d : navFor(t).doors) {
            if (d.floor != 0) continue;
            Vec2 a = perp(d.out), c = d.kerb + d.out * 4.2f;
            bool clear = true;
            for (float u : {-19.0f, 0.0f, 19.0f}) {
                for (auto* v : {&ap.aprons, &ap.terminals, &ap.vparks, &ap.taxiways}) for (auto& q : *v) if (pointInPoly(c + a * u, q.pts)) clear = false;
                for (auto& q : ap.freezones) if (q.kind != FK_PLAIN && pointInPoly(c + a * u, q.pts)) clear = false;
            }
            if (!clear) continue;
            strip(c - a * 24.0f, c + a * 24.0f, 6.4f, asphalt);
            strip(d.pos, d.kerb + d.out * 1.0f, 8.0f, path);
            for (float u = -22; u < 22; u += 6) strip(c + a * u + d.out * 0.8f, c + a * (u + 3) + d.out * 0.8f, 0.14f, line);
        }
}

void drawLandThings(const Airport& ap, const Sim* sim) {
    const double now = sim ? sim->now : 43200;
    const bool shadow = r3dShadowPass();
    for (auto& p : ap.freezones) {
        if (p.kind <= FK_PLAIN || p.kind >= FK_KINDS || p.pts.size() < 3) continue;
        const LandLayout& l = landLayout(p);
        if (!l.ok) continue;
        double cars = l.cars * 0.55;
        if (sim) { LandUse u = sim->landUse(p.id); cars = u.cars > 0 || u.people > 0 ? u.cars : l.cars * 0.35; }
        if (p.kind == FK_CARPARK) {
            const std::vector<int>& o = filling(l, p.id);
            for (int i = 0; i < (int)o.size() && i < (int)cars; i++) car(l.bays[o[i]].pos, l.bays[o[i]].rot + (hashU(o[i] * 3u) % 4 == 0 ? kPi : 0.0f), 0, (unsigned)(o[i] * 7 + p.id), false);
            if (shadow) continue;
            const float rot = atan2f(l.ax.y, l.ax.x);
            Vec2 s = perp(l.ax);
            for (float u = -l.L * 0.5f + 12; u < l.L * 0.5f - 6; u += 34)
                for (float v = -l.W * 0.5f + 8; v < l.W * 0.5f - 4; v += 32) { Vec2 q = l.c + l.ax * u + s * v; if (pointInPoly(q, p.pts)) lamp(q, rot); }
            for (size_t i = 0; i < p.pts.size(); i++) {   // trees along the edge
                Vec2 a = p.pts[i], b = p.pts[(i + 1) % p.pts.size()];
                float L = dist(a, b);
                Vec2 d = normalize(b - a);
                for (float u = 9; u < L - 8; u += 15) tree(a + d * u - perp(d) * -0.2f, (unsigned)(i * 71 + (int)u));
            }
            sign(p.pts[0] + normalize(l.c - p.pts[0]) * 2.0f, rot, 'P', 4.2f);
        } else if (p.kind == FK_GARAGE) garage(p, l, cars);
        else station(p, l, p.id, now);
    }
    if (shadow || !sim || !sim->opened) return;
    // cars that set people down at the doors
    for (auto& t : ap.terminals)
        for (auto& d : navFor(t).doors) {
            if (d.floor != 0 || seen(d.kerb, 0, 25) > 600) continue;
            Vec2 a = perp(d.out), c = d.kerb + d.out * 2.9f;
            for (int k = -3; k <= 3; k++) {
                unsigned slot = hashU((unsigned)(d.item * 53 + (k + 5) * 17)), when = (unsigned)((now + slot % 90) / 90);
                if (hashU(slot + when * 7u) % 100 > 42) continue;
                Vec2 q = c + a * (k * 6.2f);
                bool clear = true;
                for (auto* v : {&ap.aprons, &ap.terminals, &ap.vparks, &ap.taxiways}) for (auto& z : *v) if (pointInPoly(q, z.pts)) clear = false;
                for (auto& z : ap.freezones) if (z.kind != FK_PLAIN && pointInPoly(q, z.pts)) clear = false;
                if (clear) car(q, atan2f(a.y, a.x), 0, slot + when, hashU(slot + when) % 5 == 0);
            }
        }
}
