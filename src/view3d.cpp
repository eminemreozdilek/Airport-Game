// view3d.cpp - turns the 2D design into a lit 3D scene.
// Design map (x east, y north)  ->  3D world (x, height, -y).
// All geometry here is immediate-mode; the surface material rides in the colour's alpha
// (mt() in render3d.h) and the scene shader does the lighting, reflections and shadows.
#include "view3d.h"
#include "aircraft3d.h"
#include "land3d.h"
#include "people3d.h"
#include "render3d.h"
#include "sim.h"
#include "termnav.h"
#include "ui.h"
#include "vehicles3d.h"
#include "rlgl.h"
#include <algorithm>
#include <string>

static inline Vector3 P(Vec2 v, float h = 0) { return {v.x, h, -v.y}; }
static inline Color K(int r, int g, int b, int m = MAT_MATTE) { return mt(Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, 255}, m); }

// Darker tone of a colour, keeping its material.
static Color shade3(Color c) {
    c.r = (unsigned char)(c.r * 7 / 10); c.g = (unsigned char)(c.g * 7 / 10); c.b = (unsigned char)(c.b * 7 / 10);
    return c;
}

static void tri(Vec2 a, Vec2 b, Vec2 c, Color col, float h = 0) { DrawTriangle3D(P(a, h), P(b, h), P(c, h), col); }

static void quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color col, float h = 0) {
    tri(a, b, c, col, h);
    tri(a, c, d, col, h);
}

// A flat strip of the given width along a->b.
static void strip(Vec2 a, Vec2 b, float w, Color col, float h = 0) {
    Vec2 n = perp(normalize(b - a)) * (w * 0.5f);
    quad(a + n, b + n, b - n, a - n, col, h);
}

static void disc(Vec2 c, float r, Color col) {
    const int N = 14;
    for (int i = 0; i < N; i++) {
        float a0 = 2 * kPi * i / N, a1 = 2 * kPi * (i + 1) / N;
        tri(c, c + Vec2{cosf(a0), sinf(a0)} * r, c + Vec2{cosf(a1), sinf(a1)} * r, col);
    }
}

static void polyFill(const std::vector<Vec2>& pts, Color col, float h = 0) {
    std::vector<int> t = triangulate(pts);
    for (size_t k = 0; k + 2 < t.size(); k += 3) tri(pts[t[k]], pts[t[k + 1]], pts[t[k + 2]], col, h);
}

static void polyOutline(const std::vector<Vec2>& pts, float w, Color col) {
    size_t n = pts.size();
    for (size_t i = 0; i < n; i++) strip(pts[i], pts[(i + 1) % n], w, col);
}

// Upright quad over the segment a->b, with separate heights at each end.
static void wallQ(Vec2 a, float a0, float a1, Vec2 b, float b0, float b1, Color c) {
    r3dTri(P(a, a0), P(b, b0), P(b, b1), c);
    r3dTri(P(a, a0), P(b, b1), P(a, a1), c);
}
static void wallQ(Vec2 a, Vec2 b, float y0, float y1, Color c) { wallQ(a, y0, y1, b, y0, y1, c); }

// An upright box: centre c on the map, long axis along rot, from height h0 to h1.
static void box(Vec2 c, float rot, float len, float wid, float h0, float h1, Color col) {
    Vec2 f = Vec2{cosf(rot), sinf(rot)} * (len * 0.5f), s = Vec2{-sinf(rot), cosf(rot)} * (wid * 0.5f);
    Vec2 k[4] = {c - f - s, c + f - s, c + f + s, c - f + s};
    for (int i = 0; i < 4; i++) wallQ(k[i], k[(i + 1) % 4], h0, h1, col);
    r3dTri(P(k[0], h1), P(k[1], h1), P(k[2], h1), col);
    r3dTri(P(k[0], h1), P(k[2], h1), P(k[3], h1), col);
    if (h0 > 0.3f) {
        r3dTri(P(k[0], h0), P(k[1], h0), P(k[2], h0), col);
        r3dTri(P(k[0], h0), P(k[2], h0), P(k[3], h0), col);
    }
}

// A rectangular tube from a (floor at ha) to b (floor at hb): the enclosed corridors of a jetway.
static void corridor(Vec2 a, float ha, Vec2 b, float hb, float w, float H, Color wallC, Color glassC, Color roofC, bool glazed) {
    if (dist(a, b) < 0.05f) return;
    Vec2 n = perp(normalize(b - a)) * (w * 0.5f);
    for (float sg : {-1.0f, 1.0f}) {
        Vec2 o = n * sg;
        if (glazed) {
            wallQ(a + o, ha, ha + 0.9f, b + o, hb, hb + 0.9f, wallC);
            wallQ(a + o, ha + 0.9f, ha + H - 0.55f, b + o, hb + 0.9f, hb + H - 0.55f, glassC);
            wallQ(a + o, ha + H - 0.55f, ha + H, b + o, hb + H - 0.55f, hb + H, wallC);
        } else {
            wallQ(a + o, ha, ha + 0.45f, b + o, hb, hb + 0.45f, roofC);
            wallQ(a + o, ha + 0.45f, ha + H, b + o, hb + 0.45f, hb + H, wallC);
        }
    }
    DrawTriangle3D(P(a + n, ha + H), P(b + n, hb + H), P(b - n, hb + H), roofC);
    DrawTriangle3D(P(a + n, ha + H), P(b - n, hb + H), P(a - n, ha + H), roofC);
    DrawTriangle3D(P(a + n, ha), P(b + n, hb), P(b - n, hb), roofC);
    DrawTriangle3D(P(a + n, ha), P(b - n, hb), P(a - n, ha), roofC);
    wallQ(b + n, b - n, hb, hb + H, wallC);
    wallQ(a + n, a - n, ha, ha + H, wallC);
}

static unsigned hashU(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}

// ---------------------------------------------------------------- runway

// Seven-segment digit painted on the ground (runway designators).
static void seg7(int digit, Vec2 origin, Vec2 right, Vec2 up, float w, float h, float th, Color c) {
    static const int mask[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    int m = mask[digit % 10];
    auto rect = [&](float x0, float y0, float x1, float y1) {
        quad(origin + right * x0 + up * y0, origin + right * x1 + up * y0, origin + right * x1 + up * y1,
             origin + right * x0 + up * y1, c);
    };
    if (m & 0x01) rect(0, h - th, w, h);
    if (m & 0x02) rect(w - th, h * 0.5f, w, h);
    if (m & 0x04) rect(w - th, 0, w, h * 0.5f);
    if (m & 0x08) rect(0, 0, w, th);
    if (m & 0x10) rect(0, 0, th, h * 0.5f);
    if (m & 0x20) rect(0, h * 0.5f, th, h);
    if (m & 0x40) rect(0, h * 0.5f - th * 0.5f, w, h * 0.5f + th * 0.5f);
}

static void drawRunway3D(const Runway& r) {
    const Color asphalt = K(46, 47, 52, MAT_ASPHALT), shoulder = K(70, 72, 76, MAT_ASPHALT), white = K(232, 232, 228);
    const Color rubber = K(34, 35, 39, MAT_ASPHALT);
    Vec2 d = r.dir();
    float L = r.length(), W = r.width;
    strip(r.a, r.b, W + 15, shoulder);
    strip(r.a, r.b, W, asphalt);
    if (L < 120) return;
    Vec2 n = perp(d);
    // tyre rubber in the touchdown zones
    if (L > 900)
        for (int e = 0; e < 2; e++) {
            Vec2 o = e == 0 ? r.a : r.b, f = e == 0 ? d : d * -1.0f;
            for (float sg : {-1.0f, 1.0f}) {
                Vec2 c = o + n * (sg * W * 0.09f);
                strip(c + f * 280, c + f * 760, W * 0.11f, rubber);
            }
        }
    // side stripes
    for (float s : {-1.0f, 1.0f}) {
        Vec2 off = n * (s * (W * 0.5f - 1.5f));
        strip(r.a + off, r.b + off, 0.9f, white);
    }
    // centreline dashes
    for (float u = 90; u + 30 < L - 90; u += 50) strip(r.a + d * u, r.a + d * (u + 30), 0.9f, white);

    float k = W / 45.0f;
    for (int e = 0; e < 2; e++) {
        Vec2 o = e == 0 ? r.a : r.b;       // threshold end
        Vec2 f = e == 0 ? d : d * -1.0f;   // landing direction
        Vec2 right = {f.y, -f.x};
        // threshold "piano keys"
        int keys = (int)((W * 0.5f - 3.0f) / 3.6f);
        for (int i = 0; i < keys; i++)
            for (float s : {-1.0f, 1.0f}) {
                Vec2 c = o + right * (s * (2.7f + i * 3.6f));
                strip(c + f * 6, c + f * 36, 1.8f, white);
            }
        // designator
        float hdg = headingOf(f);
        int num = (int)std::lround(hdg / 10.0f);
        if (num <= 0) num = 36;
        if (num > 36) num -= 36;
        float dw = 5.0f * k, dh = 13.0f * k, th = 1.3f * k, gap = 3.0f * k;
        Vec2 base = o + f * 46;
        seg7(num / 10, base + right * (-dw - gap * 0.5f), right, f, dw, dh, th, white);
        seg7(num % 10, base + right * (gap * 0.5f), right, f, dw, dh, th, white);
        // touchdown zone bars and the aiming point
        if (L > 1200) {
            for (float u : {150.0f, 450.0f, 600.0f})
                for (float s : {-1.0f, 1.0f})
                    for (int b = 0; b < (u < 200 ? 3 : 2); b++) {
                        Vec2 c = o + right * (s * (W * 0.14f + b * 2.4f * k));
                        strip(c + f * u, c + f * (u + 22.5f), 1.5f * k, white);
                    }
            for (float s : {-1.0f, 1.0f}) {
                Vec2 c = o + right * (s * W * 0.22f);
                strip(c + f * 300, c + f * 345, 6.0f * k, white);
            }
        }
    }
}

// Edge lights, threshold and end lights: small lamps standing beside the runway.
static void drawRunwayLights(const Runway& r) {
    Vec2 d = r.dir(), n = perp(d);
    float L = r.length(), W = r.width;
    if (L < 200) return;
    const Color lampW = K(255, 250, 225, MAT_EMISSIVE), lampG = K(60, 255, 110, MAT_EMISSIVE), lampR = K(255, 60, 50, MAT_EMISSIVE);
    for (float u = 0; u <= L; u += 60)
        for (float s : {-1.0f, 1.0f}) box(r.a + d * u + n * (s * (W * 0.5f + 2.0f)), 0, 0.35f, 0.35f, 0, 0.4f, lampW);
    for (int e = 0; e < 2; e++) {
        Vec2 o = e == 0 ? r.a : r.b, f = e == 0 ? d : d * -1.0f;
        for (float v = -W * 0.5f; v <= W * 0.5f + 0.01f; v += 3.0f) {
            box(o + n * v - f * 1.0f, 0, 0.35f, 0.35f, 0, 0.4f, lampG);
            box(o + n * v - f * 3.0f, 0, 0.35f, 0.35f, 0, 0.4f, lampR);
        }
    }
}

// ---------------------------------------------------------------- terminal building

static float floorBase(const PolyArea& t, int fi) {
    float b = 0;
    for (int i = 0; i < fi && i < (int)t.floors.size(); i++) b += t.floors[i].height;
    return b;
}

// One storey of curtain wall on the edge a->b: spandrel panel, glazing with mullions, head band.
static void facadeStorey(Vec2 a, Vec2 b, Vec2 out, float y0, float y1) {
    const Color panel = K(226, 229, 232), glass = K(70, 110, 140, MAT_GLASS), frame = K(96, 102, 110, MAT_METAL);
    float len = dist(a, b);
    if (len < 0.05f) return;
    Vec2 e = (b - a) / len;
    float g0 = y0 + 0.9f, g1 = y1 - 0.6f;
    if (g1 < g0 + 0.5f) { wallQ(a, b, y0, y1, panel); return; }
    wallQ(a, b, y0, g0, panel);
    wallQ(a, b, g0, g1, glass);
    wallQ(a, b, g1, y1, panel);
    int cols = std::max(1, (int)(len / 3.0f));
    Vec2 lift = out * 0.12f;
    for (int c = 0; c <= cols; c++) {
        float u = len * c / cols;
        Vec2 m0 = a + e * std::max(0.0f, u - 0.07f) + lift, m1 = a + e * std::min(len, u + 0.07f) + lift;
        wallQ(m0, m1, g0, g1, frame);
    }
    // a transom half way up tall glazing
    if (g1 - g0 > 4.0f) wallQ(a + lift, b + lift, (g0 + g1) * 0.5f - 0.06f, (g0 + g1) * 0.5f + 0.06f, frame);
}

// Doors and gates that sit in the outer wall, seen from outside.
static void drawWallItem3D(const TermItem& it, float base) {
    Vec2 out = {cosf(it.rot), sinf(it.rot)};
    float w, d;
    itemSize(it, w, d);
    const Color frame = K(70, 76, 84, MAT_METAL), glass = K(40, 70, 95, MAT_GLASS), white = K(236, 238, 240, MAT_PAINT);
    if (it.type == ItemType::Entrance) {
        box(it.pos + out * 0.25f, it.rot, 0.5f, w, base, base + 2.7f, glass);
        box(it.pos + out * 0.3f, it.rot, 0.6f, 0.25f, base, base + 2.7f, frame);
        for (float sg : {-1.0f, 1.0f}) box(it.pos + out * 0.3f + perp(out) * (sg * w * 0.5f), it.rot, 0.6f, 0.25f, base, base + 2.9f, frame);
        box(it.pos + out * 2.2f, it.rot, 4.6f, w + 3.0f, base + 3.0f, base + 3.3f, white);      // canopy
        box(it.pos + out * 4.3f, it.rot, 0.12f, w * 0.6f, base + 3.3f, base + 4.0f, K(60, 170, 255, MAT_EMISSIVE));
        for (float sg : {-1.0f, 1.0f}) box(it.pos + out * 4.2f + perp(out) * (sg * (w * 0.5f + 1.2f)), it.rot, 0.25f, 0.25f, base, base + 3.0f, frame);
    } else {
        bool bus = it.type == ItemType::BusGate;
        float dw = bus ? w * 0.7f : 2.4f;
        box(it.pos + out * 0.2f, it.rot, 0.4f, dw, base, base + 2.4f, glass);
        for (float sg : {-1.0f, 1.0f}) box(it.pos + out * 0.2f + perp(out) * (sg * dw * 0.5f), it.rot, 0.45f, 0.2f, base, base + 2.6f, frame);
        box(it.pos + out * 0.25f, it.rot, 0.5f, dw + 0.4f, base + 2.4f, base + 2.95f, K(30, 60, 120, MAT_EMISSIVE));   // gate sign
        if (bus) box(it.pos + out * 2.0f, it.rot, 4.0f, w + 2.0f, base + 3.0f, base + 3.25f, white);
    }
}

static void drawTerminal3D(const PolyArea& t) {
    if (t.pts.size() < 3) return;
    float H = std::max(3.0f, t.height);
    const Color fascia = K(240, 242, 244, MAT_PAINT), roofC = K(188, 192, 196), soffit = K(214, 216, 218);
    std::vector<float> levels = {0};
    for (auto& f : t.floors) levels.push_back(std::min(H, levels.back() + f.height));
    if (t.floors.empty()) {   // no floors designed yet: storeys of about five metres
        int ns = std::max(1, (int)std::lround(H / 5.0f));
        for (int i = 1; i <= ns; i++) levels.push_back(H * i / ns);
    } else if (levels.back() < H - 0.5f) levels.push_back(H);
    for (size_t l = 0; l + 1 < levels.size(); l++) {
        if (levels[l + 1] <= levels[l] + 0.5f) continue;
        const std::vector<Vec2>& op = floorPts(t, (int)l);
        bool cw = polyArea(op) < 0;
        for (size_t i = 0; i < op.size(); i++) {
            Vec2 a = op[i], b = op[(i + 1) % op.size()];
            if (dist(a, b) < 0.05f) continue;
            Vec2 e = normalize(b - a);
            facadeStorey(a, b, cw ? Vec2{-e.y, e.x} : Vec2{e.y, -e.x}, levels[l], levels[l + 1]);
        }
        // where the storey above is another shape: the roof of this one shows beside it
        if (l + 2 < levels.size() && &floorPts(t, (int)l + 1) != &op) {
            polyFill(op, roofC, levels[l + 1] + 0.12f);
            for (size_t i = 0; i < op.size(); i++) wallQ(op[i], op[(i + 1) % op.size()], levels[l + 1] - 0.3f, levels[l + 1] + 0.12f, fascia);
        }
    }
    const std::vector<Vec2>& top = floorPts(t, (int)t.floors.size() - 1);   // the roof lies on the top floor
    size_t n = top.size();
    bool ccw = polyArea(top) > 0;
    for (size_t i = 0; i < n; i++) {
        Vec2 a = top[i], b = top[(i + 1) % n];
        if (dist(a, b) < 0.05f) continue;
        Vec2 e = normalize(b - a);
        Vec2 out = ccw ? Vec2{e.y, -e.x} : Vec2{-e.y, e.x};
        // roof edge: an overhanging canopy with a deep fascia
        Vec2 o = out * 1.8f;
        DrawTriangle3D(P(a, H + 0.25f), P(b, H + 0.25f), P(b + o, H + 0.25f), roofC);
        DrawTriangle3D(P(a, H + 0.25f), P(b + o, H + 0.25f), P(a + o, H + 0.25f), roofC);
        DrawTriangle3D(P(a, H - 0.45f), P(b, H - 0.45f), P(b + o, H - 0.45f), soffit);
        DrawTriangle3D(P(a, H - 0.45f), P(b + o, H - 0.45f), P(a + o, H - 0.45f), soffit);
        wallQ(a + o, b + o, H - 0.45f, H + 0.25f, fascia);
        wallQ(a, a + o, H - 0.45f, H + 0.25f, fascia);
        wallQ(b, b + o, H - 0.45f, H + 0.25f, fascia);
    }
    polyFill(top, roofC, H + 0.25f);
    // rooftop plant: air handling units and skylights spread over the roof
    std::vector<int> tr = triangulate(top);
    for (size_t k = 0; k + 2 < tr.size(); k += 3) {
        Vec2 a = top[tr[k]], b = top[tr[k + 1]], c = top[tr[k + 2]];
        float area = fabsf(cross(b - a, c - a)) * 0.5f;
        if (area < 220) continue;
        Vec2 m = (a + b + c) / 3.0f;
        unsigned h = hashU((unsigned)(k * 977 + t.id * 131));
        float rot = (h % 2) ? 0.0f : kPi * 0.5f;
        box(m, rot, 6.0f, 3.2f, H + 0.25f, H + 2.1f, K(168, 172, 178, MAT_METAL));
        box(m + Vec2{4.5f, 2.0f}, rot, 2.0f, 2.0f, H + 0.25f, H + 1.3f, K(150, 154, 160, MAT_METAL));
        if (area > 900) {
            Vec2 q = lerp(m, a, 0.45f);
            box(q, rot, 9.0f, 3.0f, H + 0.25f, H + 0.75f, K(90, 140, 175, MAT_GLASS));
            Vec2 q2 = lerp(m, b, 0.45f);
            box(q2, rot, 9.0f, 3.0f, H + 0.25f, H + 0.75f, K(90, 140, 175, MAT_GLASS));
        }
    }
    for (size_t fi = 0; fi < t.floors.size(); fi++)
        for (auto& it : t.floors[fi].items)
            if (itemOnWall(it.type)) drawWallItem3D(it, floorBase(t, (int)fi));
}

// ---------------------------------------------------------------- people and furniture

static Vector3 gLookV = {0, 0, 1};  // ... and where it looks
// A box like box(), collected with the other people of the picture (r3dFlush draws them).
static void pbox(Vec2 c, float rot, float len, float wid, float h0, float h1, Color col) {
    Vec2 f = Vec2{cosf(rot), sinf(rot)} * (len * 0.5f), s = Vec2{-sinf(rot), cosf(rot)} * (wid * 0.5f);
    const Vec2 k[4] = {c - f - s, c + f - s, c + f + s, c - f + s};
    Vector3 a[4], b[4];
    for (int i = 0; i < 4; i++) { a[i] = P(k[i], h0); b[i] = P(k[i], h1); }
    for (int i = 0; i < 4; i++) { int j = (i + 1) % 4; r3dTri(a[i], a[j], b[j], col); r3dTri(a[i], b[j], b[i], col); }
    r3dTri(b[0], b[1], b[2], col);
    r3dTri(b[0], b[2], b[3], col);
}
static Vector3 gCam = {0, 0, 0};   // camera position, for the level of detail of small things
static const Sim* gSim = nullptr;  // operations are running: passengers and desk staff are the simulated ones
static int gTermId = 0;            // the terminal being drawn

static Color airlineColor(int a, int m = MAT_PAINT) {
    static const unsigned char c[8][3] = {{40, 110, 220}, {210, 40, 50}, {240, 130, 30}, {30, 150, 90},
                                          {130, 70, 190}, {40, 60, 130}, {20, 160, 170}, {240, 200, 40}};
    a = ((a % 8) + 8) % 8;
    return K(c[a][0], c[a][1], c[a][2], m);
}

// Who works at a terminal object.
static int staffRole(ItemType t) {
    switch (t) {
        case ItemType::Police: case ItemType::Passport: case ItemType::Customs: return R_POLICE;
        case ItemType::Security: return R_SECURITY;
        case ItemType::RampOffice: return R_RAMP;
        case ItemType::CheckIn: case ItemType::GateDesk: case ItemType::TicketDesk: case ItemType::BagDrop:
        case ItemType::InfoDesk: case ItemType::Lounge: case ItemType::Oversize: case ItemType::LostFound: return R_AGENT;
        default: return R_STAFF;
    }
}

// A person. pose: 0 standing, 1 walking, 2 seated. The clothes follow the role: passengers in
// everyday colours, business travellers in suits, airline agents in navy with a red scarf,
// security in white shirts and caps, police, cabin crew in the airline colour, pilots with cap and
// gold stripes, ramp workers in hi-vis vests with ear defenders, fuellers in orange with a helmet.
static void figure(Vec2 p, float base, float rot, unsigned seed, int role, int pose, float phase, int gesture = 0, int carry = 0) {
    float dx = p.x - gCam.x, dy = base - gCam.y, dz = -p.y - gCam.z;
    float d2 = dx * dx + dy * dy + dz * dz;
    bool shadow = r3dShadowPass();
    if (d2 > 1500.0f * 1500.0f || (shadow && d2 > 220.0f * 220.0f)) return;
    if (!shadow && d2 > 100) {   // outside the picture
        float ahead = dx * gLookV.x + (dy + 0.9f) * gLookV.y + dz * gLookV.z;
        if (ahead < 0 || ahead * ahead < 0.42f * d2) return;
    }
    int lod = shadow ? 2 : d2 < 75.0f * 75.0f ? 0 : d2 < 280.0f * 280.0f ? 1 : 2;
    static const Color shirts[] = {{200, 60, 60, 255}, {60, 110, 200, 255}, {222, 196, 96, 255}, {70, 150, 110, 255},
                                   {236, 236, 236, 255}, {60, 60, 70, 255}, {160, 100, 180, 255}, {226, 136, 70, 255},
                                   {120, 170, 215, 255}, {96, 104, 116, 255}, {206, 186, 160, 255}, {40, 84, 92, 255}, {230, 150, 170, 255}, {110, 60, 60, 255}, {150, 160, 110, 255}, {34, 52, 96, 255}};
    static const Color trousers[] = {{50, 56, 74, 255}, {92, 82, 70, 255}, {44, 72, 116, 255}, {38, 38, 42, 255}, {150, 136, 110, 255}, {104, 108, 114, 255}};
    static const Color skins[] = {{236, 198, 172, 255}, {224, 180, 148, 255}, {198, 150, 115, 255}, {166, 120, 88, 255}, {128, 88, 64, 255}, {96, 66, 50, 255}};
    static const Color hairs[] = {{40, 32, 28, 255}, {92, 62, 40, 255}, {204, 172, 110, 255}, {20, 20, 24, 255}, {150, 150, 150, 255}};
    seed = hashU(seed);
    if (role == R_PAX && seed % 7 == 0) role = R_BUSINESS;
    Color skin = skins[(seed >> 4) % 6], hair = hairs[(seed >> 10) % 5];
    Color top = shirts[(seed >> 1) % 16], legs = trousers[(seed >> 8) % 6];
    Color accent = {0, 0, 0, 0}, hat = {0, 0, 0, 255};
    bool woman = (seed >> 13) % 2, tie = false, band = false, skirt = false, cap = false, stripes = false, muffs = false, helmet = false;
    switch (role) {
        case R_BUSINESS: top = legs = (seed >> 9) % 2 ? Color{52, 56, 66, 255} : Color{34, 44, 78, 255}; tie = !woman; break;
        case R_AGENT: top = legs = {28, 44, 96, 255}; accent = {214, 40, 52, 255}; skirt = woman; break;
        case R_SECURITY: top = {236, 238, 240, 255}; legs = {30, 32, 38, 255}; cap = true; hat = {30, 32, 38, 255}; tie = true; break;
        case R_POLICE: top = legs = {24, 34, 70, 255}; cap = true; hat = {24, 34, 70, 255}; break;
        case R_CREW:
            top = legs = (seed >> 9) % 2 ? Color{150, 24, 44, 255} : Color{16, 84, 110, 255};
            accent = {240, 200, 70, 255};
            skirt = woman;
            cap = woman;
            hat = top;
            break;
        case R_PILOT: top = legs = {22, 26, 40, 255}; cap = true; hat = {240, 240, 240, 255}; stripes = true; tie = true; break;
        case R_RAMP: top = {214, 232, 40, 255}; legs = {40, 46, 60, 255}; band = true; muffs = true; break;
        case R_FUEL: top = legs = {240, 120, 20, 255}; band = true; helmet = true; hat = {40, 90, 200, 255}; break;
        case R_STAFF: top = {140, 180, 225, 255}; legs = {44, 48, 60, 255}; break;
        default: break;
    }
    if (role == R_RAMP || role == R_FUEL) top = mt(top, MAT_PAINT);
    const bool trolleyCase = role == R_CREW || role == R_PILOT || (role == R_BUSINESS && (seed >> 16) % 2) || (role == R_PAX && (seed >> 16) % 3 != 0);
    if (!shadow && d2 < 34.0f * 34.0f) {   // close enough to see a face
        PersonLook q;
        q.seed = seed;
        q.passenger = role == R_PAX;
        q.woman = woman;
        q.formal = role == R_BUSINESS || role == R_AGENT || role == R_PILOT || role == R_CREW;
        q.tie = tie;
        q.tieCol = role == R_BUSINESS ? Color{170, 30, 40, 255} : Color{24, 24, 28, 255};
        q.skirt = skirt;
        q.vest = band;
        q.stripes = stripes;
        q.muffs = muffs;
        q.hat = helmet ? 2 : cap ? 1 : 0;
        q.hatCol = hat;
        q.skin = skin; q.hair = hair; q.top = top; q.legs = legs; q.scarf = accent;
        q.suitcase = trolleyCase;
        q.backpack = role == R_PAX && (seed >> 18) % 3 == 0;
        q.handbag = role == R_PAX && woman && !q.backpack && (seed >> 20) % 2;
        q.briefcase = role == R_BUSINESS && !trolleyCase;
        drawPersonNear(p, base, rot, q, pose, phase, gesture, carry);
        return;
    }
    const Color silver = K(205, 210, 216, MAT_METAL), white = {240, 240, 240, 255}, dark = {24, 24, 28, 255}, gold = K(226, 186, 60, MAT_METAL);
    Vec2 f = {cosf(rot), sinf(rot)}, s = {-sinf(rot), cosf(rot)};
    if (pose == 2) {
        pbox(p + f * 0.1f, rot, 0.5f, 0.4f, base + 0.45f, base + 0.6f, legs);
        pbox(p - f * 0.12f, rot, 0.24f, 0.42f, base + 0.6f, base + 1.15f, top);
        pbox(p - f * 0.12f, rot, 0.2f, 0.2f, base + 1.2f, base + 1.42f, skin);
        if (lod == 0) {
            if (cap) pbox(p - f * 0.12f, rot, 0.23f, 0.23f, base + 1.4f, base + 1.48f, hat);
            else pbox(p - f * 0.14f, rot, 0.22f, 0.22f, base + 1.37f, base + 1.46f, hair);
            if (band) pbox(p - f * 0.12f, rot, 0.26f, 0.44f, base + 0.8f, base + 0.87f, silver);
        }
        return;
    }
    if (lod == 2) {
        pbox(p, rot, 0.24f, 0.38f, base, base + 0.86f, legs);
        pbox(p, rot, 0.26f, 0.42f, base + 0.86f, base + 1.72f, top);
        return;
    }
    float sw = pose == 1 ? sinf(phase) : 0.0f;
    if (lod == 1) {
        pbox(p + s * 0.09f + f * (0.15f * sw), rot, 0.17f, 0.15f, base, base + 0.86f, legs);
        pbox(p - s * 0.09f - f * (0.15f * sw), rot, 0.17f, 0.15f, base, base + 0.86f, legs);
        pbox(p, rot, 0.24f, 0.44f, base + 0.86f, base + 1.46f, top);
        if (band) pbox(p, rot, 0.26f, 0.46f, base + 1.08f, base + 1.16f, silver);
        pbox(p, rot, 0.2f, 0.2f, base + 1.5f, base + 1.74f, skin);
        if (cap || helmet) pbox(p, rot, 0.24f, 0.24f, base + 1.7f, base + 1.8f, hat);
        else pbox(p - f * 0.02f, rot, 0.22f, 0.22f, base + 1.68f, base + 1.78f, hair);
        if (gesture == 1)
            for (float sg : {-1.0f, 1.0f}) pbox(p + s * (sg * 0.45f), rot, 0.06f, 0.06f, base + 1.5f, base + 2.4f, K(255, 120, 20, MAT_EMISSIVE));
        return;
    }
    float b0 = base + (pose == 1 ? fabsf(cosf(phase)) * 0.03f : 0.0f);
    for (float sg : {-1.0f, 1.0f}) {   // legs and shoes
        float lift = std::max(0.0f, -sw * sg) * 0.07f;
        Vec2 lp = p + s * (0.09f * sg) + f * (0.17f * sw * sg);
        if (skirt) pbox(lp, rot, 0.12f, 0.12f, base + lift, b0 + 0.5f, skin);
        else pbox(lp, rot, 0.17f, 0.15f, base + lift, b0 + 0.86f, legs);
        pbox(lp + f * 0.04f, rot, 0.26f, 0.13f, base + lift, base + lift + 0.08f, dark);
    }
    if (skirt) pbox(p, rot, 0.26f, 0.38f, b0 + 0.45f, b0 + 0.9f, legs);
    pbox(p, rot, 0.24f, 0.42f, b0 + 0.86f, b0 + 1.46f, top);
    for (float sg : {-1.0f, 1.0f}) {   // arms
        if (gesture == 1) {            // the marshaller holds the wands up and waves them in
            float wave = 0.2f * sinf(r3dTime() * 3.2f);
            pbox(p + s * (sg * 0.31f), rot, 0.12f, 0.11f, b0 + 1.36f, b0 + 1.92f, top);
            Vec2 hp = p + s * (sg * (0.33f + wave));
            pbox(hp, rot, 0.06f, 0.06f, b0 + 1.92f, b0 + 2.45f, K(255, 120, 20, MAT_EMISSIVE));
            continue;
        }
        Vec2 ap = p + s * (0.27f * sg) - f * (0.15f * sw * sg);
        pbox(ap, rot, 0.12f, 0.11f, b0 + 0.9f, b0 + 1.44f, top);
        pbox(ap, rot, 0.1f, 0.09f, b0 + 0.82f, b0 + 0.9f, skin);
        if (stripes) {
            pbox(ap, rot, 0.13f, 0.12f, b0 + 0.93f, b0 + 0.99f, gold);
            pbox(p + s * (sg * 0.17f), rot, 0.12f, 0.1f, b0 + 1.46f, b0 + 1.48f, gold);
        }
    }
    if (tie || role == R_BUSINESS) {   // shirt front and tie
        pbox(p + f * 0.122f, rot, 0.02f, 0.13f, b0 + 1.12f, b0 + 1.45f, white);
        if (tie) pbox(p + f * 0.134f, rot, 0.02f, 0.05f, b0 + 1.1f, b0 + 1.44f, role == R_BUSINESS ? Color{170, 30, 40, 255} : dark);
    }
    if (accent.a) pbox(p, rot, 0.25f, 0.3f, b0 + 1.42f, b0 + 1.48f, accent);   // scarf
    if (band) {                                                                 // reflective bands of the vest
        pbox(p, rot, 0.26f, 0.44f, b0 + 1.06f, b0 + 1.13f, silver);
        pbox(p, rot, 0.26f, 0.44f, b0 + 1.29f, b0 + 1.34f, silver);
    }
    pbox(p, rot, 0.1f, 0.12f, b0 + 1.44f, b0 + 1.5f, skin);
    pbox(p, rot, 0.2f, 0.2f, b0 + 1.5f, b0 + 1.74f, skin);
    if (helmet) pbox(p, rot, 0.26f, 0.24f, b0 + 1.7f, b0 + 1.83f, hat);
    else if (cap) {
        pbox(p, rot, 0.23f, 0.23f, b0 + 1.72f, b0 + 1.81f, hat);
        if (role != R_CREW) pbox(p + f * 0.15f, rot, 0.1f, 0.2f, b0 + 1.72f, b0 + 1.74f, dark);
        if (role == R_POLICE) pbox(p, rot, 0.24f, 0.24f, b0 + 1.72f, b0 + 1.75f, white);
    } else {
        pbox(p - f * 0.02f, rot, 0.22f, 0.22f, b0 + 1.68f, b0 + 1.78f, hair);
        if (woman) pbox(p - f * 0.1f, rot, 0.06f, 0.22f, b0 + 1.46f, b0 + 1.7f, hair);
    }
    if (muffs) for (float sg : {-1.0f, 1.0f}) pbox(p + s * (sg * 0.12f), rot, 0.1f, 0.05f, b0 + 1.56f, b0 + 1.68f, Color{200, 44, 40, 255});
    // luggage
    bool trolley = pose == 1 && trolleyCase && !(carry & 4);
    if (trolley) {
        Vec2 bp = p - f * 0.5f + s * 0.25f;
        Color bc = role == R_CREW || role == R_PILOT ? Color{26, 28, 34, 255} : Color{(unsigned char)(50 + seed % 150), (unsigned char)(50 + (seed >> 8) % 110), (unsigned char)(60 + (seed >> 16) % 130), 255};
        pbox(bp, rot, 0.24f, 0.36f, base + 0.06f, base + 0.62f, bc);
        pbox(bp + f * 0.1f, rot, 0.03f, 0.03f, base + 0.62f, base + 0.95f, silver);
    } else if (role == R_PAX && (seed >> 18) % 3 == 0) {
        pbox(p - f * 0.19f, rot, 0.14f, 0.3f, b0 + 1.0f, b0 + 1.42f, Color{(unsigned char)(40 + (seed >> 5) % 120), (unsigned char)(50 + (seed >> 11) % 90), (unsigned char)(60 + (seed >> 17) % 110), 255});
    } else if (role == R_BUSINESS) {
        pbox(p + s * 0.3f - f * (0.15f * sw), rot, 0.34f, 0.08f, b0 + 0.5f, b0 + 0.78f, Color{84, 58, 40, 255});
    }
}

// A figure that only decorates the still picture: with operations running the passengers are real.
static void person(Vec2 p, float base, float rot, unsigned seed, bool seated = false, int role = R_PAX) {
    if (gSim && role == R_PAX) return;
    figure(p, base, rot, seed, role, seated ? 2 : 0, 0);
}
// Staff of a desk or checkpoint: with operations running they are placed by the simulation.
static void staff(Vec2 p, float base, float rot, unsigned seed, int role) {
    if (!gSim) figure(p, base, rot, seed, role, 0, 0);
}

static void tableSetAt(Vec2 p, float rot, float base, unsigned sd) {
    const Color wood = K(170, 130, 90), dark = K(46, 48, 54);
    box(p, rot, 0.9f, 0.9f, base + 0.7f, base + 0.76f, wood);
    box(p, rot, 0.14f, 0.14f, base, base + 0.7f, dark);
    for (int q = 0; q < 4; q++) {
        float a = rot + q * kPi * 0.5f;
        Vec2 c = p + Vec2{cosf(a), sinf(a)} * 0.85f;
        box(c, rot, 0.4f, 0.4f, base, base + 0.45f, dark);
        if (!gSim && (hashU(sd + q) % 3) == 0) figure(c, base, a + kPi, sd + q, R_PAX, 2, 0);
    }
}

// One terminal object as 3D furniture. base = floor level, floorH = storey height. topEnd = it is
// the upper end of stairs / an escalator that comes up from the floor below: drawn as the opening
// they arrive through, not as another flight going up.
static void drawItem3D(const TermItem& it, float base, float floorH, bool topEnd = false) {
    if (itemOnWall(it.type)) { drawWallItem3D(it, base); return; }
    float w, d;
    itemSize(it, w, d);
    unsigned char cr, cg, cb;
    itemRGB(it.type, cr, cg, cb);
    const Color col = K(cr, cg, cb, MAT_PAINT), colM = K(cr, cg, cb), sign = K(cr, cg, cb, MAT_EMISSIVE);
    const Color dark = K(46, 48, 54), steel = K(160, 164, 172, MAT_METAL), glass = K(110, 165, 195, MAT_GLASS);
    const Color white = K(238, 240, 242, MAT_PAINT), rubber = K(36, 38, 42, MAT_RUBBER), screen = K(70, 160, 240, MAT_EMISSIVE);
    const Color wood = K(170, 130, 90);
    Vec2 f = {cosf(it.rot), sinf(it.rot)}, s = {-sinf(it.rot), cosf(it.rot)};
    float rot = it.rot;
    unsigned seed = (unsigned)it.id * 7919u;
    // u = forward (towards the front of the object), v = sideways; heights are above the floor
    auto at = [&](float u, float v) { return it.pos + f * u + s * v; };
    auto bx = [&](float u, float v, float lenU, float widV, float h0, float h1, Color c) {
        box(at(u, v), rot, lenU, widV, base + h0, base + h1, c);
    };
    auto monitor = [&](float u, float v) {   // a desk monitor facing the agent (backwards)
        bx(u, v, 0.06f, 0.5f, 1.2f, 1.55f, dark);
        bx(u - 0.04f, v, 0.02f, 0.44f, 1.23f, 1.52f, screen);
        bx(u, v, 0.08f, 0.08f, 1.1f, 1.2f, dark);
    };
    auto tableSet = [&](float u, float v, unsigned sd) {
        bx(u, v, 0.9f, 0.9f, 0.7f, 0.76f, wood);
        bx(u, v, 0.14f, 0.14f, 0, 0.7f, dark);
        for (int q = 0; q < 4; q++) {
            float a = q * kPi * 0.5f;
            Vec2 o = {cosf(a) * 0.85f, sinf(a) * 0.85f};
            bx(u + o.x, v + o.y, 0.4f, 0.4f, 0, 0.45f, dark);
            if ((hashU(sd + q) % 3) == 0) person(at(u + o.x, v + o.y), base, rot + a + kPi, sd + q, true);
        }
    };
    if (topEnd && (itemShape(it.type) == 'e' || itemShape(it.type) == 'x')) {
        bool esc = itemShape(it.type) == 'e';
        float hw = esc ? w * 0.3f : w * 0.42f, L = d;
        Vec2 a0 = it.pos - f * (L * 0.5f), a1 = it.pos + f * (L * 0.5f);
        // the well: dark, with the steps going down into it (lighter nosings, darker risers)
        const int N = esc ? 14 : 16;
        for (int i = 0; i < N; i++) {
            Vec2 p0 = lerp(a0, a1, (float)i / N), p1 = lerp(a0, a1, (float)(i + 1) / N);
            Color c = i % 2 ? K(70, 72, 78, MAT_METAL) : K(28, 30, 34);
            if (i < N / 3) c = K(14, 15, 18);   // deep down, in shadow
            DrawTriangle3D(P(p0 + s * hw, base + 0.01f), P(p1 + s * hw, base + 0.01f), P(p1 - s * hw, base + 0.01f), c);
            DrawTriangle3D(P(p0 + s * hw, base + 0.01f), P(p1 - s * hw, base + 0.01f), P(p0 - s * hw, base + 0.01f), c);
        }
        // glass balustrades round the opening (open only at the arrival end), with a black hand rail on top
        for (float sg : {-1.0f, 1.0f}) {
            Vec2 o = s * ((hw + 0.08f) * sg);
            wallQ(a0 + o, base, base + 1.05f, a1 + o, base, base + 1.05f, glass);
            wallQ(a0 + o, base + 1.0f, base + 1.1f, a1 + o, base + 1.0f, base + 1.1f, rubber);
            wallQ(a0 + o, base - 0.02f, base + 0.12f, a1 + o, base - 0.02f, base + 0.12f, steel);
        }
        wallQ(a0 + s * (hw + 0.08f), base, base + 1.05f, a0 - s * (hw + 0.08f), base, base + 1.05f, glass);
        wallQ(a0 + s * (hw + 0.08f), base + 1.0f, base + 1.1f, a0 - s * (hw + 0.08f), base + 1.0f, base + 1.1f, rubber);
        if (esc) {
            // the newels where the hand rails turn down at the top, the comb plate, the floor plate beyond it
            for (float sg : {-1.0f, 1.0f}) bx(d * 0.5f + 0.25f, sg * (hw + 0.08f), 0.5f, 0.14f, 0, 1.05f, steel);
            bx(d * 0.5f + 0.12f, 0, 0.24f, hw * 2, 0, 0.03f, K(230, 190, 40, MAT_PAINT));
            bx(d * 0.5f + 0.75f, 0, 1.0f, hw * 2 + 0.3f, 0, 0.025f, steel);
            bx(d * 0.5f + 0.75f, 0, 0.12f, hw * 2 + 0.3f, 2.3f, 2.6f, sign);   // the lit sign over the way down
        }
        return;
    }
    switch (itemShape(it.type)) {
        case 'r': {  // room: low walls (cut open), a glazed front with a door gap and a lit sign
            const float th = 0.2f, Hh = 1.5f;
            bool shop = itemCat(it.type) == IC_SHOPS;
            bx(0, 0, d, w, 0, 0.04f, shade3(colM));
            bx(-d * 0.5f + th * 0.5f, 0, th, w, 0, Hh, white);
            bx(0, w * 0.5f - th * 0.5f, d, th, 0, Hh, white);
            bx(0, -w * 0.5f + th * 0.5f, d, th, 0, Hh, white);
            bx(d * 0.5f - th * 0.5f, w * 0.34f, 0.08f, w * 0.32f, 0, Hh, shop ? glass : white);
            bx(d * 0.5f - th * 0.5f, -w * 0.34f, 0.08f, w * 0.32f, 0, Hh, shop ? glass : white);
            // sign board over the door, in the object's colour
            bx(d * 0.5f, w * 0.5f - 0.1f, 0.2f, 0.2f, 0, 2.6f, steel);
            bx(d * 0.5f, -w * 0.5f + 0.1f, 0.2f, 0.2f, 0, 2.6f, steel);
            bx(d * 0.5f, 0, 0.14f, w, 2.1f, 2.7f, sign);
            if (it.type == ItemType::Cafe || it.type == ItemType::Restaurant || it.type == ItemType::Bar || it.type == ItemType::Lounge ||
                it.type == ItemType::StaffRoom) {
                bx(-d * 0.5f + 1.0f, 0, 0.8f, w * 0.6f, 0.04f, 1.05f, wood);                 // bar counter
                person(at(-d * 0.5f + 0.45f, 0), base, rot, seed, false, staffRole(it.type));
                int nx = std::max(1, (int)((d - 3.0f) / 2.6f)), ny = std::max(1, (int)((w - 1.5f) / 2.6f));
                for (int i = 0; i < nx; i++)
                    for (int j = 0; j < ny; j++)
                        tableSet(-d * 0.5f + 2.9f + i * 2.6f, -w * 0.5f + 1.6f + j * 2.6f, seed + i * 17 + j * 31);
            } else if (shop) {
                bx(d * 0.12f, w * 0.25f, 0.7f, 1.8f, 0.04f, 1.0f, wood);                     // till
                person(at(d * 0.12f - 0.6f, w * 0.25f), base, rot, seed, false, R_STAFF);
                int rows = std::max(1, (int)((w - 2.0f) / 2.2f));
                for (int i = 0; i < rows; i++) {                                              // shelves with goods
                    float v = -w * 0.5f + 1.3f + i * 2.2f;
                    bx(-d * 0.18f, v, d * 0.5f, 0.5f, 0.04f, 1.35f, K(210, 206, 196));
                    bx(-d * 0.18f, v, d * 0.48f, 0.56f, 0.5f, 0.75f, K(220, 90, 70));
                    bx(-d * 0.18f, v, d * 0.48f, 0.56f, 0.95f, 1.2f, K(70, 130, 210));
                }
            } else if (it.type == ItemType::WC || it.type == ItemType::BabyRoom) {
                int nc = std::max(2, (int)(w / 1.1f));
                for (int i = 0; i < nc; i++) {
                    float v = -w * 0.5f + (i + 0.5f) * w / nc;
                    bx(-d * 0.5f + 0.9f, v, 1.4f, 0.06f, 0, 1.4f, K(180, 200, 215));          // cubicle partitions
                    bx(-d * 0.5f + 0.5f, v + w / nc * 0.5f - 0.1f, 0.5f, 0.4f, 0, 0.42f, white);
                }
                bx(d * 0.15f, w * 0.5f - 0.5f, 1.6f, 0.5f, 0.7f, 0.85f, white);               // wash basins
            } else if (it.type == ItemType::BagSort || it.type == ItemType::Storage || it.type == ItemType::LostFound) {
                bx(0, 0, d * 0.7f, 1.0f, 0, 0.6f, steel);
                bx(0, 0, d * 0.7f, 0.8f, 0.6f, 0.66f, rubber);
                for (int i = 0; i < 5; i++) {
                    unsigned h = hashU(seed + i);
                    bx(-d * 0.3f + i * d * 0.15f, 0, 0.7f, 0.45f, 0.66f, 0.95f, K(60 + h % 160, 60 + (h >> 8) % 120, 60 + (h >> 16) % 120));
                }
            } else {                                                                          // offices: desks, screens, people
                int nd = std::max(1, (int)(w / 3.0f));
                for (int i = 0; i < nd; i++) {
                    float v = -w * 0.5f + (i + 0.5f) * w / nd;
                    bx(-d * 0.1f, v, 0.8f, 1.6f, 0.7f, 0.76f, wood);
                    bx(-d * 0.1f, v - 0.7f, 0.7f, 0.06f, 0, 0.7f, dark);
                    bx(-d * 0.1f, v + 0.7f, 0.7f, 0.06f, 0, 0.7f, dark);
                    bx(-d * 0.1f + 0.2f, v, 0.05f, 0.5f, 0.86f, 1.2f, dark);
                    bx(-d * 0.1f + 0.16f, v, 0.02f, 0.44f, 0.89f, 1.17f, screen);
                    bx(-d * 0.1f - 0.75f, v, 0.45f, 0.45f, 0, 0.45f, dark);
                    if (hashU(seed + i) % 3) person(at(-d * 0.1f - 0.75f, v), base, rot, seed + i, true, staffRole(it.type));
                }
            }
            break;
        }
        case 'd': {  // staffed desk: counter, monitor, agent, a passenger in front
            bx(d * 0.15f, 0, d * 0.4f, w, 0, 1.08f, col);
            bx(d * 0.15f, 0, d * 0.4f + 0.2f, w + 0.1f, 1.08f, 1.14f, white);
            int na = std::max(1, (int)(w / 3.0f));
            if (it.type == ItemType::GateDesk) na = it.staff == 2 ? 2 : 1;   // one or two gate agents
            for (int i = 0; i < na; i++) {
                float v = -w * 0.5f + (i + 0.5f) * w / na;
                if (it.type == ItemType::GateDesk) v = na == 1 ? 0.0f : (i == 0 ? -1.0f : 1.0f);
                monitor(d * 0.15f, v);
                if (it.type == ItemType::GateDesk || it.type == ItemType::TicketDesk) staff(at(-d * 0.2f, v), base, rot, seed + i, R_AGENT);
                else person(at(-d * 0.2f, v), base, rot, seed + i, false, staffRole(it.type));
                if (hashU(seed + 50 + i) % 2) person(at(d * 0.5f + 0.5f, v), base, rot + kPi, seed + 90 + i);
            }
            // header sign on two posts
            bx(d * 0.15f, w * 0.5f, 0.1f, 0.1f, 0, 2.5f, steel);
            bx(d * 0.15f, -w * 0.5f, 0.1f, 0.1f, 0, 2.5f, steel);
            bx(d * 0.15f, 0, 0.1f, w, 2.1f, 2.5f, sign);
            break;
        }
        case 'k': {  // one check-in desk: counter and monitor, the scale belt beside it, the collector belt behind, a display above
            std::string lab = gSim ? gSim->deskLabel(gTermId, it.id) : "";
            bool open = !gSim || (!lab.empty() && lab != "CLOSED");
            Color own = it.airline >= 0 ? airlineColor(it.airline) : col;
            bx(0.75f, -0.25f, 0.9f, 1.5f, 0, 1.08f, own);
            bx(0.75f, -0.25f, 1.1f, 1.6f, 1.08f, 1.14f, white);
            monitor(0.75f, -0.25f);
            bx(0.25f, 0.9f, d * 0.72f, 0.6f, 0, 0.34f, steel);
            bx(0.25f, 0.9f, d * 0.7f, 0.5f, 0.34f, 0.38f, rubber);
            bx(-d * 0.5f + 0.45f, 0, 0.9f, w + 0.4f, 0, 0.5f, steel);
            bx(-d * 0.5f + 0.45f, 0, 0.7f, w + 0.4f, 0.5f, 0.54f, rubber);
            staff(at(-0.15f, -0.2f), base, rot, seed, R_AGENT);
            if (!gSim && hashU(seed + 40) % 3) {
                person(at(d * 0.5f + 0.5f, -0.2f), base, rot + kPi, seed + 70);
                unsigned h = hashU(seed + 200);
                bx(d * 0.5f + 0.4f, 0.6f, 0.3f, 0.45f, 0, 0.7f, K(50 + h % 150, 50 + (h >> 8) % 110, 60 + (h >> 16) % 130));   // suitcase
            }
            bx(0.75f, w * 0.5f - 0.06f, 0.1f, 0.1f, 0, 2.9f, steel);
            bx(0.75f, -w * 0.5f + 0.06f, 0.1f, 0.1f, 0, 2.9f, steel);
            bx(0.75f, 0, 0.14f, w - 0.1f, 2.35f, 2.9f, dark);
            bx(0.83f, 0, 0.02f, w - 0.5f, 2.42f, 2.84f, !open ? K(34, 38, 46) : it.airline >= 0 ? airlineColor(it.airline, MAT_EMISSIVE) : screen);
            break;
        }
        case 'm':  // machine / kiosk / small unit with a lit screen
            bx(0, 0, d * 0.8f, w * 0.9f, 0, 1.25f, col);
            bx(d * 0.1f, 0, d * 0.5f, w * 0.8f, 1.25f, 1.65f, white);
            bx(d * 0.4f + 0.02f, 0, 0.03f, w * 0.6f, 1.0f, 1.55f, screen);
            break;
        case 'b': {  // baggage reclaim carousel with bags riding on it
            bx(0, 0, d, w, 0, 0.42f, steel);
            bx(0, 0, d - 0.2f, w - 0.2f, 0.42f, 0.47f, rubber);
            bx(0, 0, d - 2.4f, w - 2.4f, 0.47f, 1.0f, white);
            bx(0, 0, 0.5f, w - 5.0f, 1.0f, 1.9f, dark);
            bx(0.27f, 0, 0.02f, w - 5.4f, 1.1f, 1.8f, screen);
            float move = fmodf(r3dTime() * 0.35f, 1.0f);
            int nb = std::max(4, (int)(w / 2.2f));
            for (int i = 0; i < nb; i++) {
                unsigned h = hashU(seed + i);
                float u = fmodf((i + (h % 100) * 0.006f) / nb + move, 1.0f);   // position round the belt, 0..1
                float per = 2 * (w - 1.2f) + 2 * (d - 1.2f), q = u * per;
                float pu, pv;
                float a = w - 1.2f, b = d - 1.2f;
                if (q < a) { pu = b * 0.5f; pv = -a * 0.5f + q; }
                else if (q < a + b) { pu = b * 0.5f - (q - a); pv = a * 0.5f; }
                else if (q < 2 * a + b) { pu = -b * 0.5f; pv = a * 0.5f - (q - a - b); }
                else { pu = -b * 0.5f + (q - 2 * a - b); pv = -a * 0.5f; }
                bx(pu, pv, 0.5f, 0.75f, 0.47f, 0.8f, K(50 + h % 170, 50 + (h >> 8) % 120, 60 + (h >> 16) % 140));
            }
            for (int i = 0; i < 4; i++) person(at(d * 0.5f + 0.7f, -w * 0.3f + i * w * 0.2f), base, rot + kPi, seed + 300 + i);
            break;
        }
        case 'g':  // automatic gates: a row of narrow lanes with glass flaps
            for (int i = 0; i <= (int)(w / 1.0f); i++) {
                float v = -w * 0.5f + i * w / std::max(1, (int)(w / 1.0f));
                bx(0, v, d * 0.6f, 0.2f, 0, 1.0f, steel);
                bx(0, v, d * 0.2f, 0.22f, 1.0f, 1.08f, K(60, 220, 120, MAT_EMISSIVE));
                if (i < (int)(w / 1.0f)) bx(0, v + 0.5f, 0.05f, 0.7f, 0.2f, 0.95f, glass);
            }
            bx(0, w * 0.5f, 0.1f, 0.1f, 0, 2.5f, steel);
            bx(0, -w * 0.5f, 0.1f, 0.1f, 0, 2.5f, steel);
            bx(0, 0, 0.1f, w, 2.1f, 2.5f, sign);
            break;
        case 'a': {  // one security lane: trays and x-ray on the belt side, the walk-through arch beside it, a search table behind
            const float bv = -0.7f, lv = 0.9f;   // the belt line and the line people walk
            const Color arch = K(90, 100, 115, MAT_PAINT), tray = K(120, 130, 140);
            bx(0, bv, d - 0.6f, 0.9f, 0, 0.78f, steel);
            bx(0, bv, d - 0.8f, 0.75f, 0.78f, 0.82f, rubber);
            bx(0.3f, bv, 1.7f, 1.15f, 0.82f, 1.55f, K(210, 214, 220, MAT_PAINT));
            bx(0.3f, bv, 1.72f, 0.8f, 0.86f, 1.3f, dark);
            for (int i = 0; i < 3; i++) bx(-d * 0.5f + 0.9f + i * 0.75f, bv, 0.55f, 0.45f, 0.82f, 0.94f, tray);
            bx(d * 0.5f - 1.0f, bv, 0.55f, 0.45f, 0.82f, 0.94f, tray);
            bx(0, lv - 0.5f, 0.45f, 0.12f, 0, 2.1f, arch);
            bx(0, lv + 0.5f, 0.45f, 0.12f, 0, 2.1f, arch);
            bx(0, lv, 0.45f, 1.12f, 2.1f, 2.25f, arch);
            bx(0.24f, lv, 0.02f, 0.5f, 2.12f, 2.22f, K(60, 220, 120, MAT_EMISSIVE));
            bx(0, lv + 1.05f, 0.06f, 1.0f, 0, 1.25f, glass);                    // nobody walks round the arch
            bx(0, w * 0.5f - 0.04f, d, 0.06f, 0, 1.1f, glass);                 // screens between the lanes
            bx(0, -w * 0.5f + 0.04f, d, 0.06f, 0, 1.1f, glass);
            bx(d * 0.5f - 0.9f, lv + 1.4f, 1.4f, 0.55f, 0.72f, 0.78f, steel);   // the table where bags are searched
            bx(d * 0.5f - 0.9f, lv + 1.4f, 0.08f, 0.08f, 0, 0.72f, steel);
            bx(0.3f, bv - 0.95f, 0.5f, 0.5f, 0, 0.9f, dark);                    // the screen of the x-ray operator
            bx(0.3f, bv - 0.95f, 0.06f, 0.45f, 0.95f, 1.3f, screen);
            staff(at(0.3f, 1.9f), base, rot - kPi * 0.5f, seed, R_SECURITY);
            staff(at(0.2f, -2.05f), base, rot + kPi * 0.5f, seed + 1, R_SECURITY);
            if (!gSim) person(at(-1.0f, lv), base, rot, seed + 2);
            bx(-d * 0.5f + 0.3f, w * 0.5f - 0.06f, 0.1f, 0.1f, 0, 2.6f, steel);
            bx(-d * 0.5f + 0.3f, -w * 0.5f + 0.06f, 0.1f, 0.1f, 0, 2.6f, steel);
            bx(-d * 0.5f + 0.3f, 0, 0.1f, w, 2.2f, 2.6f, sign);
            break;
        }
        case 'o': {  // passport booth / customs: an officer beside the lane, one person at a time
            const float bv = -0.75f, lv = 1.0f;
            const Color body = K(56, 66, 96, MAT_PAINT);
            if (it.type == ItemType::Passport) {
                bx(0, bv - 0.9f, 1.7f, 0.08f, 0, 2.0f, body);                  // the booth: back, ends, a counter with glass
                for (float sg : {-1.0f, 1.0f}) {
                    bx(sg * 0.82f, bv - 0.2f, 0.08f, 1.4f, 0, 1.05f, body);
                    bx(sg * 0.82f, bv - 0.2f, 0.05f, 1.4f, 1.05f, 2.0f, glass);
                }
                bx(0, bv + 0.5f, 1.7f, 0.1f, 0, 1.05f, body);
                bx(0, bv + 0.5f, 1.7f, 0.05f, 1.25f, 2.0f, glass);
                bx(0, bv + 0.62f, 0.5f, 0.26f, 1.05f, 1.1f, white);            // the shelf where the passport is stamped
                bx(0, bv - 0.2f, 1.9f, 1.6f, 2.0f, 2.1f, white);
                bx(0, bv - 0.2f, 0.12f, 1.3f, 2.1f, 2.5f, sign);
            } else {
                bx(0, bv, d * 0.7f, 0.9f, 0.72f, 0.8f, steel);                  // the customs bench
                for (float sg : {-1.0f, 1.0f}) bx(sg * d * 0.3f, bv, 0.1f, 0.8f, 0, 0.72f, steel);
                bx(0, bv - 1.0f, 0.12f, 0.12f, 0, 2.5f, steel);
                bx(0, bv - 1.0f, 0.12f, 1.6f, 2.1f, 2.5f, sign);
            }
            bx(0, lv + 0.9f, d, 0.05f, 0.9f, 0.96f, steel);                     // the rail on the far side of the lane
            for (float sg : {-1.0f, 1.0f}) bx(sg * d * 0.5f, lv + 0.9f, 0.07f, 0.07f, 0, 0.96f, steel);
            bx(-d * 0.5f - 0.3f, lv, 0.12f, 1.3f, 0, 0.015f, K(240, 200, 40, MAT_PAINT));   // wait behind this line
            staff(at(0, bv), base, rot + kPi * 0.5f, seed, R_POLICE);
            if (!gSim && hashU(seed + 3) % 2) person(at(0, lv), base, rot - kPi * 0.5f, seed + 2);
            break;
        }
        case 'D': {  // a door in an interior wall. The one-way exit has a lit green header and arrows on the floor.
            bool oneWay = it.type == ItemType::ExitDoor;
            for (float sg : {-1.0f, 1.0f}) {
                bx(0, sg * w * 0.5f, 0.3f, 0.12f, 0, 2.2f, steel);
                bx(0.45f, sg * (w * 0.5f - 0.05f), 0.9f, 0.05f, 0.05f, 2.05f, glass);   // the leaves stand open
            }
            bx(0, 0, 0.3f, w + 0.12f, 2.1f, 2.32f, oneWay ? K(40, 210, 110, MAT_EMISSIVE) : steel);
            if (oneWay) {
                for (int i = 0; i < 3; i++) bx(-1.3f + i * 1.3f, 0, 0.55f, 0.8f, 0, 0.015f, K(40, 190, 100, MAT_PAINT));
                bx(0.2f, 0, 0.04f, w * 0.5f, 2.36f, 2.7f, K(220, 40, 40, MAT_EMISSIVE));   // seen from outside: no entry
            }
            break;
        }
        case 'x': {  // stairs going up, glass balustrades
            const int N = 16;
            float Hs = floorH;
            for (int i = 0; i < N; i++)
                bx(-d * 0.5f + (i + 0.5f) * d / N, 0, d / N, w * 0.8f, 0, (i + 1) * Hs / N, K(190, 192, 196));
            for (float sg : {-1.0f, 1.0f})
                wallQ(at(-d * 0.5f, sg * w * 0.42f), base, base + 1.0f, at(d * 0.5f, sg * w * 0.42f), base + Hs, base + Hs + 1.0f, glass);
            break;
        }
        case 'e': {  // escalator: inclined belt with balustrades
            float Hs = floorH, hw = w * 0.3f;
            Vec2 a0 = it.pos - f * (d * 0.5f), a1 = it.pos + f * (d * 0.5f);
            for (float sg : {-1.0f, 1.0f}) {
                Vec2 o = s * (hw * sg);
                wallQ(a0 + o, base, base + 1.0f, a1 + o, base + Hs, base + Hs + 1.0f, glass);
                wallQ(a0 + o * 1.25f, base, base + 0.25f, a1 + o * 1.25f, base + Hs - 0.25f, base + Hs + 0.05f, steel);
            }
            for (int i = 0; i < 18; i++) {   // the steps: grooved treads, a yellow edge on every other one
                float t0 = i / 18.0f, t1 = (i + 1) / 18.0f;
                Vec2 p0 = lerp(a0, a1, t0), p1 = lerp(a0, a1, t1);
                float h0 = base + 0.1f + (Hs - 0.1f) * t0, h1 = base + 0.1f + (Hs - 0.1f) * t1;
                Color c = i % 2 ? K(70, 72, 78, MAT_METAL) : K(40, 42, 46, MAT_METAL);
                DrawTriangle3D(P(p0 + s * hw, h0), P(p1 + s * hw, h1), P(p1 - s * hw, h1), c);
                DrawTriangle3D(P(p0 + s * hw, h0), P(p1 - s * hw, h1), P(p0 - s * hw, h0), c);
                if (i % 2 == 0) wallQ(p1 + s * hw, h1, h1 + 0.02f, p1 - s * hw, h1, h1 + 0.02f, K(230, 190, 40, MAT_PAINT));
            }
            for (float sg : {-1.0f, 1.0f})   // the black hand rails on the glass
                wallQ(a0 + s * (hw * sg), base + 1.0f, base + 1.08f, a1 + s * (hw * sg), base + Hs + 1.0f, base + Hs + 1.08f, rubber);
            bx(-d * 0.5f - 0.3f, 0, 0.6f, w * 0.7f, 0, 0.1f, steel);
            break;
        }
        case 'w':  // moving walkway
            bx(0, 0, d, w * 0.5f, 0, 0.14f, rubber);
            bx(0, w * 0.3f, d, 0.08f, 0, 1.0f, glass);
            bx(0, -w * 0.3f, d, 0.08f, 0, 1.0f, glass);
            bx(d * 0.5f, 0, 0.5f, w * 0.7f, 0, 0.16f, steel);
            bx(-d * 0.5f, 0, 0.5f, w * 0.7f, 0, 0.16f, steel);
            break;
        case 'l':  // glass elevator
            bx(0, 0, d, w, 0, floorH, glass);
            bx(d * 0.5f, 0, 0.06f, w * 0.5f, 0, 2.1f, steel);
            bx(0, 0, d * 0.8f, w * 0.8f, 0, 0.1f, dark);
            break;
        case 's': {  // seating: back-to-back rows of single seats on a beam, some occupied
            int rows = std::max(1, (int)(d / 2.0f));
            float pitch = d / rows;
            int ns = std::max(1, (int)(w / 0.6f));
            bool sofa = it.type == ItemType::Sofa;
            for (int r = 0; r < rows; r++) {
                float u0 = -d * 0.5f + (r + 0.5f) * pitch;
                bool dbl = pitch >= 1.5f;
                float ub = dbl ? u0 : u0 - 0.3f;
                bx(ub, 0, sofa ? 0.25f : 0.1f, w, 0.3f, sofa ? 0.8f : 0.92f, shade3(colM));     // back
                bx(ub, 0, 0.12f, w - 0.2f, 0.22f, 0.3f, steel);                                  // beam
                bx(ub, w * 0.5f - 0.3f, 0.5f, 0.08f, 0, 0.26f, steel);
                bx(ub, -w * 0.5f + 0.3f, 0.5f, 0.08f, 0, 0.26f, steel);
                for (int q = 0; q < ns; q++) {
                    float v = -w * 0.5f + (q + 0.5f) * w / ns;
                    for (int side = 0; side < (dbl ? 2 : 1); side++) {
                        float sg = side == 0 ? 1.0f : -1.0f;
                        float us = dbl ? u0 + sg * 0.36f : u0 + 0.05f;
                        bx(us, v, 0.5f, w / ns - 0.08f, 0.3f, 0.45f, colM);
                        unsigned h = hashU(seed + r * 131 + q * 17 + side);
                        if (h % 4 == 0) person(at(us, v), base, rot + (sg > 0 ? 0.0f : kPi), h, true);
                    }
                }
            }
            break;
        }
        case 't':
            tableSet(0, 0, seed);
            break;
        case 'p':  // planter
            bx(0, 0, d, w, 0, 0.5f, K(120, 92, 62));
            bx(0, 0, d * 0.8f, w * 0.8f, 0.5f, 1.2f, colM);
            bx(0, 0, d * 0.5f, w * 0.5f, 1.2f, 1.7f, K(60, 130, 60));
            break;
        case 'q': {  // queue barrier: posts and a belt
            int np = std::max(2, (int)(w / 1.5f) + 1);
            for (int i = 0; i < np; i++) {
                float v = -w * 0.5f + i * w / (np - 1);
                bx(0, v, 0.1f, 0.1f, 0, 1.0f, steel);
                bx(0, v, 0.3f, 0.3f, 0, 0.04f, steel);
            }
            bx(0, 0, 0.03f, w, 0.85f, 0.93f, col);
            for (int i = 0; i < 3; i++) person(at(0.6f, -w * 0.3f + i * w * 0.3f), base, rot + kPi * 0.5f, seed + i);
            break;
        }
        case 'f':  // floor area (play mat, trolley bay)
            bx(0, 0, d, w, 0, 0.06f, colM);
            if (it.type == ItemType::TrolleyBay) {
                for (int i = 0; i < 5; i++) {
                    bx(-d * 0.3f + i * 0.35f, 0, 0.3f, w * 0.7f, 0.2f, 0.26f, steel);
                    bx(-d * 0.3f + i * 0.35f - 0.12f, 0, 0.04f, w * 0.7f, 0.2f, 0.95f, steel);
                }
            } else if (it.type == ItemType::BagSort) {   // a loop of belt with bags going round, and the scanner they pass
                const float t0 = gSim ? (float)fmod(gSim->now, 3600.0) : 0.0f, lu = d * 0.5f - 0.9f, lv = w * 0.5f - 0.9f;
                for (float k : {-1.0f, 1.0f}) {
                    bx(k * lu, 0, 1.0f, w - 0.8f, 0.5f, 0.7f, rubber);
                    bx(0, k * lv, d - 0.8f, 1.0f, 0.5f, 0.7f, rubber);
                    bx(k * lu, 0, 1.1f, w - 0.8f, 0.06f, 0.5f, steel);
                    bx(0, k * lv, d - 0.8f, 1.1f, 0.06f, 0.5f, steel);
                }
                bx(0, -lv, 1.6f, 1.7f, 0.5f, 2.0f, K(70, 110, 170, MAT_PAINT));
                bx(0, -lv, 1.7f, 0.9f, 0.7f, 1.4f, dark);
                const float per = 4 * (lu + lv);
                for (int i = 0; i < 12; i++) {
                    unsigned h = hashU(seed + i);
                    float q = fmodf(i * per / 12 + t0 * 0.8f, per), u, v;
                    bool along = true;
                    if (q < 2 * lu) { u = -lu + q; v = -lv; }
                    else if (q < 2 * lu + 2 * lv) { u = lu; v = -lv + q - 2 * lu; along = false; }
                    else if (q < 4 * lu + 2 * lv) { u = lu - (q - 2 * lu - 2 * lv); v = lv; }
                    else { u = -lu; v = lv - (q - 4 * lu - 2 * lv); along = false; }
                    bx(u, v, along ? 0.7f : 0.45f, along ? 0.45f : 0.7f, 0.7f, 0.95f, K(60 + h % 160, 60 + (h >> 8) % 120, 60 + (h >> 16) % 120));
                }
            } else {
                bx(d * 0.2f, w * 0.2f, 1.2f, 1.2f, 0.06f, 0.9f, K(230, 80, 80, MAT_PAINT));
                bx(-d * 0.2f, -w * 0.2f, 1.0f, 1.0f, 0.06f, 0.6f, K(80, 150, 230, MAT_PAINT));
                bx(-d * 0.25f, w * 0.25f, 0.8f, 1.6f, 0.06f, 0.35f, K(250, 210, 60, MAT_PAINT));
            }
            break;
        case 'c':  // flight information screen on two posts
            bx(0, w * 0.4f, 0.12f, 0.12f, 0, 1.6f, steel);
            bx(0, -w * 0.4f, 0.12f, 0.12f, 0, 1.6f, steel);
            bx(0, 0, 0.12f, w, 1.6f, 2.5f, dark);
            bx(0.07f, 0, 0.02f, w * 0.94f, 1.68f, 2.42f, screen);
            bx(-0.07f, 0, 0.02f, w * 0.94f, 1.68f, 2.42f, screen);
            break;
        default:
            bx(0, 0, d, w, 0, 1.2f, col);
            break;
    }
}

// A drawn queue line: a lane between two rows of belt posts, from the tail to the head at the desk.
static void drawQueueLane(const TermWall& w, float base) {
    size_t n = w.pts.size();
    if (n < 2) return;
    const Color post = K(60, 64, 72, MAT_METAL), belt = K(30, 80, 170, MAT_PAINT);
    for (float sg : {-1.0f, 1.0f}) {
        std::vector<Vec2> off(n);
        for (size_t i = 0; i < n; i++) {
            Vec2 d0 = normalize(i > 0 ? w.pts[i] - w.pts[i - 1] : w.pts[1] - w.pts[0]);
            Vec2 d1 = i + 1 < n ? normalize(w.pts[i + 1] - w.pts[i]) : d0;
            Vec2 n0 = perp(d0), m = n0 + perp(d1);
            m = len(m) > 0.1f ? normalize(m) : n0;
            off[i] = w.pts[i] + m * (sg * 0.55f / std::max(0.35f, dot(m, n0)));
        }
        for (size_t i = 0; i + 1 < n; i++) {
            Vec2 a = off[i], b = off[i + 1];
            float L = dist(a, b);
            if (L < 0.05f) continue;
            float rot = atan2f(b.y - a.y, b.x - a.x);
            box((a + b) * 0.5f, rot, L, 0.04f, base + 0.86f, base + 0.93f, belt);
            int np = std::max(1, (int)(L / 2.0f));
            for (int k = 0; k <= np; k++) {
                Vec2 q = lerp(a, b, (float)k / np);
                box(q, rot, 0.07f, 0.07f, base, base + 0.98f, post);
                box(q, rot, 0.3f, 0.3f, base, base + 0.03f, post);
            }
        }
    }
    Vec2 d0 = w.pts[1] - w.pts[0];
    box(w.pts[0], atan2f(d0.y, d0.x), 0.12f, 1.1f, base, base + 0.015f, K(240, 200, 40, MAT_PAINT));   // wait here
}

// The rooms of a floor (spaces closed by walls that were given a use): a tinted floor, a lit sign
// over the door and the furniture their tenants put in.
struct RoomGeom {
    int version = -1;
    struct Tile { Vec2 a, b; Color c; };
    struct Thing { Vec2 p; int kind; unsigned seed; int role; };   // kind: 0 table, 1 shelf, 2 cubicle, 3 office desk, 4 crates, 5 counter
    struct Sign { Vec2 p; float rot; Color c; };
    std::vector<Tile> tiles;
    std::vector<Thing> things;
    std::vector<Sign> signs;
};

static void buildRoomGeom(const PolyArea& t, int fi, const TermNav& nav, RoomGeom& g) {
    g.tiles.clear();
    g.things.clear();
    g.signs.clear();
    const NavFloor& fl = nav.floors[fi];
    std::vector<std::pair<Vec2, Vec2>> segs;
    const std::vector<Vec2>& op = floorPts(t, fi);
    for (size_t i = 0; i < op.size(); i++) segs.push_back({op[i], op[(i + 1) % op.size()]});
    for (auto& w : t.floors[fi].walls)
        if (w.kind == WK_WALL)
            for (size_t i = 0; i + 1 < w.pts.size(); i++) segs.push_back({w.pts[i], w.pts[i + 1]});
    for (size_t ri = 0; ri < nav.rooms.size(); ri++) {
        const NavRoom& r = nav.rooms[ri];
        if (r.floor != fi || !r.closed || r.cells.empty()) continue;
        unsigned char cr, cg, cb;
        roomRGB(r.type, cr, cg, cb);
        Color tint = K((cr + 2 * 214) / 3, (cg + 2 * 214) / 3, (cb + 2 * 210) / 3, MAT_FLOOR);
        auto inRoom = [&](int x, int y) { return fl.in(x, y) && fl.room[y * fl.w + x] == (short)ri; };
        for (int c : r.cells) {
            int x = c % fl.w, y = c / fl.w;
            Vec2 m = fl.centre(c);
            // the tint runs up to the wall, not just to the edge of the last free cell
            float dw = 9;
            bool edge = !inRoom(x - 1, y) || !inRoom(x + 1, y) || !inRoom(x, y - 1) || !inRoom(x, y + 1);
            if (edge) for (auto& sg : segs) dw = std::min(dw, distPointSeg(m, sg.first, sg.second));
            float ext = edge ? std::max(0.0f, std::min(1.2f, dw - 0.6f)) : 0.0f;
            Vec2 a = m - Vec2{0.5f, 0.5f}, b = m + Vec2{0.5f, 0.5f};
            if (!inRoom(x - 1, y)) a.x -= ext;
            if (!inRoom(x + 1, y)) b.x += ext;
            if (!inRoom(x, y - 1)) a.y -= ext;
            if (!inRoom(x, y + 1)) b.y += ext;
            g.tiles.push_back({a, b, tint});
        }
        std::vector<NavThing> stuff;
        nav.furniture((int)ri, stuff);
        for (auto& n : stuff)
            g.things.push_back({n.p, n.kind, n.seed, n.kind == 5 && r.type == TZoneType::Lounge ? R_AGENT : r.type == TZoneType::Police ? R_POLICE : r.type == TZoneType::RampOffice ? R_RAMP : R_STAFF});
        if (r.doors > 0) g.signs.push_back({r.door, r.doorRot, K(cr, cg, cb, MAT_EMISSIVE)});
    }
}

static void drawRooms3D(const PolyArea& t, int fi, float base) {
    TermNav& nav = navFor(t);
    if (fi >= (int)nav.floors.size()) return;
    static std::map<long long, RoomGeom> cache;
    RoomGeom& g = cache[((long long)t.id << 8) | (unsigned)fi];
    if (g.version != nav.version) { buildRoomGeom(t, fi, nav, g); g.version = nav.version; }
    for (auto& q : g.tiles) {
        DrawTriangle3D(P(q.a, base + 0.05f), P({q.b.x, q.a.y}, base + 0.05f), P(q.b, base + 0.05f), q.c);
        DrawTriangle3D(P(q.a, base + 0.05f), P(q.b, base + 0.05f), P({q.a.x, q.b.y}, base + 0.05f), q.c);
    }
    const Color wood = K(170, 130, 90), dark = K(46, 48, 54), white = K(238, 240, 242, MAT_PAINT), steel = K(160, 164, 172, MAT_METAL);
    const Color screen = K(70, 160, 240, MAT_EMISSIVE);
    float b = base + 0.08f;
    for (auto& th : g.things) {
        Vec2 p = th.p;
        unsigned h = th.seed;
        switch (th.kind) {
            case 0: tableSetAt(p, tableTurn(h), b, h); break;
            case 1:   // a shelf with goods on two levels
                box(p, 0, 2.3f, 0.55f, b, b + 1.35f, K(210, 206, 196));
                box(p, 0, 2.2f, 0.62f, b + 0.5f, b + 0.75f, K(90 + h % 150, 70 + (h >> 8) % 120, 60 + (h >> 16) % 130));
                box(p, 0, 2.2f, 0.62f, b + 0.95f, b + 1.2f, K(60 + (h >> 4) % 150, 90 + (h >> 12) % 120, 80 + (h >> 20) % 150));
                break;
            case 2:   // a cubicle
                box(p + Vec2{0, 0.75f}, 0, 1.5f, 0.06f, b, b + 1.25f, K(180, 200, 215));
                box(p + Vec2{0, -0.75f}, 0, 1.5f, 0.06f, b, b + 1.25f, K(180, 200, 215));
                box(p + Vec2{-0.75f, 0}, 0, 0.06f, 1.5f, b, b + 1.25f, K(180, 200, 215));
                box(p + Vec2{-0.4f, 0}, 0, 0.5f, 0.4f, b, b + 0.42f, white);
                break;
            case 4:   // stacked crates
                for (int k = 0; k < 3; k++) {
                    unsigned hh = hashU(h + k);
                    box(p + Vec2{(k - 1) * 0.8f, (float)(hh % 3) * 0.2f - 0.2f}, 0, 0.7f, 0.9f, b, b + 0.5f + (hh % 3) * 0.3f, K(150 + hh % 60, 120 + (hh >> 8) % 50, 80 + (hh >> 16) % 40));
                }
                break;
            case 5:   // the counter of the shop or cafe, with the till
                box(p, 0, 2.4f, 0.7f, b, b + 1.05f, wood);
                box(p + Vec2{0.6f, 0}, 0, 0.3f, 0.3f, b + 1.05f, b + 1.3f, dark);
                figure(p + Vec2{0, -0.7f}, b, kPi * 0.5f, h, th.role, 0, 0);
                break;
            default:  // an office desk with a screen and someone at it
                box(p, 0, 1.6f, 0.8f, b + 0.7f, b + 0.76f, wood);
                box(p + Vec2{-0.7f, 0}, 0, 0.06f, 0.7f, b, b + 0.7f, dark);
                box(p + Vec2{0.7f, 0}, 0, 0.06f, 0.7f, b, b + 0.7f, dark);
                box(p + Vec2{0, 0.2f}, 0, 0.5f, 0.05f, b + 0.86f, b + 1.2f, dark);
                box(p + Vec2{0, 0.16f}, 0, 0.44f, 0.02f, b + 0.89f, b + 1.17f, screen);
                box(p + Vec2{0, -0.75f}, 0, 0.45f, 0.45f, b, b + 0.45f, dark);
                if (h % 3) figure(p + Vec2{0, -0.75f}, b, kPi * 0.5f, h, th.role, 2, 0);
                break;
        }
    }
    for (auto& sg : g.signs) {
        Vec2 sd = perp(Vec2{cosf(sg.rot), sinf(sg.rot)});
        for (float k : {-1.0f, 1.0f}) box(sg.p + sd * (k * 1.45f), sg.rot, 0.1f, 0.1f, b, b + 2.75f, steel);
        box(sg.p, sg.rot, 0.12f, 2.9f, b + 2.25f, b + 2.75f, sg.c);
    }
}

// A terminal cut open through one floor: lower storeys stay closed, the cut floor shows its
// slab with the passenger zones tinted, low walls with their doors, conveyors, queue lanes, the
// rooms and every object on it.
static void drawTerminalCut(const PolyArea& t, int fi) {
    if (t.pts.size() < 3 || t.floors.empty()) return;
    fi = std::max(0, std::min(fi, (int)t.floors.size() - 1));
    const std::vector<Vec2>& plan = floorPts(t, fi);
    size_t n = plan.size();
    float base = floorBase(t, fi);
    const Floor& fl = t.floors[fi];
    const float cutH = 1.3f;
    bool ccw = polyArea(plan) > 0;
    const Color cutCol = K(236, 238, 240, MAT_PAINT), capCol = K(120, 126, 134);
    float yl = 0;   // the storeys below stay closed, each with its own outline
    for (int l = 0; l < fi; l++) {
        const std::vector<Vec2>& op = floorPts(t, l);
        bool cw = polyArea(op) < 0;
        for (size_t i = 0; i < op.size(); i++) {
            Vec2 a = op[i], b = op[(i + 1) % op.size()];
            if (dist(a, b) < 0.05f) continue;
            Vec2 e = normalize(b - a);
            facadeStorey(a, b, cw ? Vec2{-e.y, e.x} : Vec2{e.y, -e.x}, yl, yl + t.floors[l].height);
        }
        yl += t.floors[l].height;
        if (&floorPts(t, l + 1) != &op) polyFill(op, K(188, 192, 196), yl - 0.02f);   // its roof, where the next one is another shape
    }
    for (size_t i = 0; i < n; i++) {
        Vec2 a = plan[i], b = plan[(i + 1) % n];
        if (dist(a, b) < 0.05f) continue;
        Vec2 e = normalize(b - a);
        Vec2 out = ccw ? Vec2{e.y, -e.x} : Vec2{-e.y, e.x};
        // the cut wall has a thickness, so the section reads as a section
        Vec2 in = out * -0.35f;
        wallQ(a, b, base, base + cutH, cutCol);
        wallQ(a + in, b + in, base, base + cutH, cutCol);
        DrawTriangle3D(P(a, base + cutH), P(b, base + cutH), P(b + in, base + cutH), capCol);
        DrawTriangle3D(P(a, base + cutH), P(b + in, base + cutH), P(a + in, base + cutH), capCol);
    }
    polyFill(plan, K(206, 208, 204, MAT_FLOOR), base + 0.01f);
    for (auto& z : fl.zones) if (z.type == TZoneType::Secured && z.pts.size() >= 3) polyFill(z.pts, K(226, 210, 156, MAT_FLOOR), base + 0.04f);
    for (auto& z : fl.zones) if (z.type == TZoneType::Intl && z.pts.size() >= 3) polyFill(z.pts, K(204, 178, 226, MAT_FLOOR), base + 0.07f);

    gTermId = t.id;
    drawRooms3D(t, fi, base);
    for (auto& w : fl.walls) {
        if (w.kind == WK_QUEUE) { drawQueueLane(w, base + 0.08f); continue; }
        for (size_t i = 0; i + 1 < w.pts.size(); i++) {
            Vec2 a = w.pts[i], b = w.pts[i + 1];
            float L = dist(a, b);
            if (L < 0.05f) continue;
            float rot = atan2f(b.y - a.y, b.x - a.x);
            Vec2 m = (a + b) * 0.5f;
            if (w.kind == WK_CONVEYOR) {  // conveyor belt with a few bags on it
                box(m, rot, L + 0.6f, 1.2f, base, base + 0.6f, K(160, 164, 172, MAT_METAL));
                box(m, rot, L + 0.6f, 0.9f, base + 0.6f, base + 0.66f, K(36, 38, 42, MAT_RUBBER));
                Vec2 dv = (b - a) / L;
                float move = fmodf(r3dTime() * 0.8f, 3.0f);
                for (float u = move; u < L; u += 3.0f) {
                    unsigned h = hashU((unsigned)(w.id * 31 + (int)((u - move) / 3.0f + 0.5f) + i * 7));
                    box(a + dv * u, rot, 0.75f, 0.5f, base + 0.66f, base + 0.98f, K(50 + h % 170, 50 + (h >> 8) % 120, 60 + (h >> 16) % 140));
                }
            } else {
                // doors and checkpoints that stand in this wall leave an opening in it
                Vec2 e = (b - a) / L;
                std::vector<std::pair<float, float>> gaps;
                for (auto& it : fl.items) {
                    if (!itemOpening(it.type) || distPointSeg(it.pos, a, b) > 0.9f) continue;
                    float iw, id;
                    itemSize(it, iw, id);
                    float c = dot(it.pos - a, e);
                    gaps.push_back({c - iw * 0.5f, c + iw * 0.5f});
                }
                std::sort(gaps.begin(), gaps.end());
                float u = -0.125f, end = L + 0.125f;
                auto piece = [&](float u0, float u1) {
                    if (u1 - u0 > 0.05f) box(a + e * ((u0 + u1) * 0.5f), rot, u1 - u0, 0.25f, base, base + cutH, K(240, 242, 244, MAT_PAINT));
                };
                for (auto& gp : gaps) {
                    piece(u, std::min(gp.first, end));
                    u = std::max(u, gp.second);
                }
                piece(u, end);
            }
        }
    }
    for (auto& it : fl.items) {
        bool top = isFloorLink(it.type) && it.type != ItemType::Elevator && fi > 0 && floorLinkPartner(t, fi, it, fi - 1) >= 0 &&
                   (fi + 1 >= (int)t.floors.size() || floorLinkPartner(t, fi, it, fi + 1) < 0);
        drawItem3D(it, base + 0.08f, fl.height, top);
    }
}

// ---------------------------------------------------------------- ground vehicles

// The models themselves are in vehicles3d.cpp; here is what ties them to the scene.
void vehSeatedFigure(Vec2 p, float base, float rot, unsigned seed) { person(p, base, rot, seed, true, R_RAMP); }

static float vehCamDist(Vec2 p) {
    float dx = p.x - gCam.x, dz = -p.y - gCam.z;
    return sqrtf(dx * dx + gCam.y * gCam.y + dz * dz);
}

// A vehicle of the still life: standing, nobody aboard, lamps off. Its seed comes from where it stands.
static VehState vehStill(Vec2 p) {
    VehState st;
    st.driver = false;
    st.seed = hashU((unsigned)((int)(p.x * 2.0f) * 73856093 ^ (int)(p.y * 2.0f) * 19349663));
    st.camDist = vehCamDist(p);
    return st;
}

static void drawFuelTruck(Vec2 c, float rot) { drawFuelTruck3D(c, rot, 0.7f, false, vehStill(c)); }

static void drawBus(Vec2 c, float rot) { drawApronBus3D(c, rot, 0, true, vehStill(c)); }

// The still life calls the tractor of its baggage train "tug" and stands it facing its own carts:
// it is drawn turned round, the carts follow behind it.
static void drawTug(Vec2 c, float rot) { drawBaggageTractor3D(c, rot + kPi, vehStill(c)); }

// The still life spaces its train 0.6 m wider than the drawbars reach: the carts close up.
static void drawBaggageCart(Vec2 c, float rot, unsigned seed) {
    VehState st = vehStill(c);
    st.seed = seed;
    drawBaggageCart3D(c + Vec2{cosf(rot), sinf(rot)} * 0.6f, rot, 0.25f + (float)(hashU(seed) % 70) * 0.01f, st);
}

// Mobile stairs: the top platform sits at the aircraft door, the truck stands away from the fuselage.
static void drawStairCar(Vec2 door, Vec2 away, float sill) { drawStairTruck3D(door, away, sill, vehStill(door)); }

// A vehicle in its bay, the way the operations park them: its front a metre inside the front of the bay.
static void drawInBay(const ParkBay& b, int kind) {
    Vec2 f = {cosf(b.rot), sinf(b.rot)}, front = b.pos + f * (b.depth * 0.5f - 1.0f);
    auto at = [&](float len) { return front - f * (len * 0.5f); };
    unsigned h = hashU((unsigned)(b.pos.x * 7.0f + b.pos.y * 13.0f));
    if (kind == V_BUS) drawApronBus3D(at(12.5f), b.rot, 0, false, vehStill(at(12.5f)));
    else if (kind == V_FUEL) drawFuelTruck3D(at(9.6f), b.rot, 0.4f + (float)(h % 60) * 0.01f, false, vehStill(at(9.6f)));
    else if (kind == V_STAIRS) drawStairTruckDriving3D(at(7.2f), b.rot, vehStill(at(7.2f)));
    else if (kind == V_TUG) drawPushbackTug3D(at(5.0f), b.rot, vehStill(at(5.0f)));
    else {
        Vec2 t = at(3.2f);
        drawBaggageTractor3D(t, b.rot, vehStill(t));
        for (int k = 0; k < 3; k++) {
            Vec2 q = t - f * (3.6f + 3.4f * k);
            VehState st = vehStill(q);
            drawBaggageCart3D(q, b.rot, (st.seed >> 4) % 3 == 0 ? 0.0f : (float)((st.seed >> 8) % 100) * 0.01f, st);
        }
    }
}

// A vehicle park without operations (main menu): the fuel depot stands on its own ground, in any other
// park six bays in ten hold a vehicle.
static void drawParkedVehicles(const Airport& ap, const PolyArea& vp) {
    if (vp.pts.size() < 3) return;
    if (isDepot(vp.kind)) {   // the fuel depot
        drawFuelDepot3D(vp.pts, 0.7f, (unsigned)vp.id);
        return;
    }
    const std::vector<ParkBay>& bays = parkLayout(ap, vp).bays;
    for (size_t i = 0; i < bays.size() && i < 60; i++) {
        unsigned h = hashU((unsigned)i * 31u + (unsigned)vp.id);
        if (h % 10 >= 6) continue;
        static const int longOnes[] = {V_BAGS, V_BUS, V_FUEL, V_BAGS, V_BUS}, shortOnes[] = {V_STAIRS, V_TUG};
        if (bays[i].depth < 13) { if (bays[i].depth >= 8.5f) drawInBay(bays[i], shortOnes[(h >> 8) % 2]); else drawInBay(bays[i], V_TUG); }
        else drawInBay(bays[i], longOnes[(h >> 8) % 5]);
    }
}

// What is painted on the ground of a vehicle park: the bays, a kerb along the closed sides, and broken
// lines where the vehicles drive in and out.
static void drawParkMarks(const Airport& ap, const PolyArea& vp) {
    const ParkLayout& l = parkLayout(ap, vp);
    const Color line = K(214, 218, 222, MAT_PAINT), kerb = K(150, 152, 156, MAT_CONCRETE);
    for (auto& b : l.bays) {
        Vec2 n = {cosf(b.rot), sinf(b.rot)}, s = perp(n), f = b.pos + n * (b.depth * 0.5f), r = b.pos - n * (b.depth * 0.5f);
        for (float sg : {-1.0f, 1.0f}) strip(r + s * (sg * kBayWidth * 0.5f), f + s * (sg * kBayWidth * 0.5f), 0.12f, line);
        strip(r - s * (kBayWidth * 0.5f), r + s * (kBayWidth * 0.5f), 0.12f, line);
    }
    for (size_t i = 0; i < vp.pts.size(); i++) {
        Vec2 a = vp.pts[i], b = vp.pts[(i + 1) % vp.pts.size()];
        float L = dist(a, b);
        if (L < 0.5f) continue;
        bool open = false;
        for (auto& e : l.exits) if (dist(e.first, a) < 0.01f && dist(e.second, b) < 0.01f) open = true;
        Vec2 d = (b - a) / L;
        if (open) for (float u = 0; u < L; u += 4) strip(a + d * u, a + d * std::min(L, u + 2), 0.3f, line);
        else box((a + b) * 0.5f, atan2f(d.y, d.x), L, 0.35f, 0, 0.28f, kerb);
    }
}

// ---------------------------------------------------------------- stands, aircraft, jetways

// The aircraft type parked on a stand (nullptr = stand is empty).
static const AircraftInfo* standAircraft(const Stand& s) {
    if (s.apronId < 0) return nullptr;
    if (s.boarding != Boarding::Jetway && s.id % 4 == 0) return nullptr;  // leave some stands empty
    return aircraftForStand(s.code, s.width, s.length, s.id);
}

// Map position (on the fuselage skin) and sill height of the front-left door of the parked aircraft.
static Vec2 standDoor(const Stand& s, const AircraftInfo* ac, float& sill, float sg = 1) {
    float fwd, side;
    aircraftDoor(ac, fwd, side, sill);
    return s.parkPos(ac->L) + s.nose() * fwd + s.side() * (side * sg);
}

// How far the bridge is docked right now, 0 (parked, swung away) .. 1 (at the door). Until the
// game simulates turnarounds every bridge runs its own slow cycle: dock, board, retract, wait.
static float jetwayDock(const Stand& s) {
    float p = fmodf(r3dTime() + s.id * 13.7f, 70.0f);
    return p < 8 ? p / 8 : p < 52 ? 1.0f : p < 60 ? 1 - (p - 52) / 8 : 0.0f;
}

// The passenger boarding bridge. It is L-shaped: a fixed glazed corridor leaves the gate and runs
// out into the stand area to the rotunda; from there the telescopic tunnel swings and extends to
// the aircraft door. The tunnel rolls on a wheel bogie and carries the cab with its canopy.
// dock: 0 = parked, swung away .. 1 = at the aircraft door; negative = the demonstration cycle.
static void drawJetway3D(const Airport& ap, const Stand& s, const AircraftInfo* ac, float dock = -1) {
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* g = ap.findGate(s.gateId, &t, &fi);
    if (!g || !t) return;
    float hg = floorBase(*t, fi) + 0.3f;
    Vec2 gp = g->pos, out = normalize(s.pos - g->pos);
    nearestWall(*t, g->pos, gp, out, fi);
    float sill = 3.4f, sg = jetSide(s, g->pos);   // the bridge docks on the side its gate is on
    Vec2 door = ac ? standDoor(s, ac, sill, sg) : s.pos + s.nose() * (s.length * 0.24f) + s.side() * (sg * (s.width * 0.05f + 1.9f));
    Vec2 rotunda, cab;
    jetwayLayout(gp, out, door, s.side() * sg, rotunda, cab);
    float hr = sill - 0.05f;   // bridge floor at the aircraft end = door sill

    const Color white = K(228, 232, 236, MAT_PAINT), white2 = K(206, 212, 218, MAT_PAINT), glass = K(84, 130, 160, MAT_GLASS);
    const Color roofC = K(150, 156, 164, MAT_PAINT), steel = K(120, 126, 134, MAT_METAL), rubber = K(34, 36, 40, MAT_RUBBER);
    const Color accent = K(30, 90, 170, MAT_PAINT);

    // 1. fixed corridor: gate -> rotunda, on columns
    float L1 = dist(gp, rotunda);
    Vec2 d1 = L1 > 0.1f ? (rotunda - gp) / L1 : out;
    float a1 = atan2f(d1.y, d1.x);
    Vec2 c1end = L1 > 2.5f ? rotunda - d1 * 1.9f : rotunda;
    corridor(gp, hg, c1end, hr, 2.9f, 2.7f, white, glass, roofC, true);
    int ncol = std::max(1, (int)(L1 / 9.0f));
    for (int i = 1; i <= ncol; i++) {
        float u = (float)i / (ncol + 1);
        box(lerp(gp, c1end, u), a1, 0.5f, 0.5f, 0, hg + (hr - hg) * u, steel);
        box(lerp(gp, c1end, u), a1, 0.7f, 2.4f, hg + (hr - hg) * u - 0.3f, hg + (hr - hg) * u, steel);
    }
    // 1b. a jetway gate on another floor shares this bridge: its own corridor runs to the same rotunda
    if (s.gate2Id >= 0) {
        const PolyArea* t2 = nullptr;
        int f2 = 0;
        const TermItem* g2 = ap.findGate(s.gate2Id, &t2, &f2);
        if (g2 && t2) {
            Vec2 gp2 = g2->pos, out2 = out;
            nearestWall(*t2, g2->pos, gp2, out2, f2);
            float h2 = floorBase(*t2, f2) + 0.3f;
            float L2 = dist(gp2, rotunda);
            Vec2 d2 = L2 > 0.1f ? (rotunda - gp2) / L2 : out2;
            corridor(gp2, h2, L2 > 2.5f ? rotunda - d2 * 1.9f : rotunda, hr + (h2 > hg ? 0.35f : -0.35f), 2.9f, 2.7f, white2, glass, roofC, true);
        }
    }

    if (dock < 0) dock = ac ? jetwayDock(s) : 0.0f;
    const Vec2 rotunda1 = rotunda, cab1 = cab;
    const float hr1 = hr, dock1 = dock * dock * (3 - 2 * dock);
    auto tunnel = [&](Vec2 rotunda, Vec2 cab, float hr, float dock) {
        // 2. rotunda on its column
        DrawCylinderEx(P(rotunda, 0), P(rotunda, hr - 0.2f), 0.65f, 0.65f, 14, steel);
        DrawCylinderEx(P(rotunda, 0), P(rotunda, 0.4f), 1.3f, 1.3f, 14, K(110, 112, 116));
        DrawCylinderEx(P(rotunda, hr - 0.25f), P(rotunda, hr + 2.8f), 2.35f, 2.35f, 22, white);
        DrawCylinderEx(P(rotunda, hr + 0.95f), P(rotunda, hr + 2.0f), 2.38f, 2.38f, 22, glass);
        DrawCylinderEx(P(rotunda, hr + 2.8f), P(rotunda, hr + 3.15f), 2.55f, 2.2f, 22, roofC);

        // 3. telescopic tunnel: swings about the rotunda and slides in and out
        Vec2 dd = cab - rotunda;
        float LD = std::max(4.0f, len(dd)), aD = atan2f(dd.y, dd.x);
        float swing = rad(34.0f);
        Vec2 tA = {cosf(aD + swing), sinf(aD + swing)}, tB = {cosf(aD - swing), sinf(aD - swing)};
        float aR = dot(tA, s.nose()) > dot(tB, s.nose()) ? aD + swing : aD - swing;   // parked: swung towards the nose
        float LR = std::max(4.5f, LD * 0.62f);
        float ang = aR + (aD - aR) * dock, Lc = LR + (LD - LR) * dock;
        Vec2 td = {cosf(ang), sinf(ang)};
        Vec2 tip = rotunda + td * Lc;
        float LA = LD * 0.58f, LB = LD * 0.56f;
        corridor(rotunda + td * 2.0f, hr, rotunda + td * std::max(2.6f, LA), hr, 3.0f, 2.75f, white, glass, roofC, false);        // outer section
        corridor(rotunda + td * std::max(2.1f, Lc - LB), hr + 0.1f, tip - td * 1.0f, hr + 0.1f, 2.5f, 2.5f, white2, glass, roofC, false);   // inner section
        {   // airline-blue stripe along the outer section
            Vec2 n = perp(td) * 1.52f;
            for (float sg : {-1.0f, 1.0f})
                wallQ(rotunda + td * 2.0f + n * sg, rotunda + td * std::max(2.6f, LA) + n * sg, hr + 1.3f, hr + 1.75f, accent);
        }

        // 4. the cab keeps facing the fuselage; its canopy closes on the door when docked
        Vec2 toAc = s.side() * -1.0f;
        float cabRot = atan2f(toAc.y, toAc.x);
        box(tip, cabRot, 2.0f, 3.4f, hr - 0.2f, hr + 2.75f, white);
        box(tip + toAc * 0.2f, cabRot, 1.2f, 3.46f, hr + 0.9f, hr + 2.0f, glass);             // operator's windows
        float reach = 0.05f + 0.45f * dock;                                                     // the bellows close on the door
        box(tip + toAc * (1.0f + reach * 0.5f), cabRot, reach, 2.4f, hr - 0.05f, hr + 2.45f, rubber);
        box(tip + toAc * 0.1f, cabRot, 2.4f, 3.6f, hr + 2.75f, hr + 2.95f, roofC);
        box(tip + perp(toAc) * 1.5f, cabRot, 0.3f, 0.3f, hr + 2.95f, hr + 3.25f, K(255, 170, 30, MAT_EMISSIVE));   // warning beacon

        // 5. drive bogie under the tunnel
        Vec2 bp = rotunda + td * (Lc * 0.78f), bn = perp(td);
        box(bp, ang, 0.55f, 0.55f, 1.0f, hr, steel);
        box(bp, ang + kPi * 0.5f, 3.0f, 0.5f, 0.55f, 1.0f, steel);
        for (float sg : {-1.0f, 1.0f}) {
            box(bp + bn * (sg * 1.35f), ang + kPi * 0.5f, 0.45f, 1.0f, 0, 1.0f, rubber);
            box(bp + bn * (sg * 1.35f), ang + kPi * 0.5f, 0.5f, 0.5f, 0.3f, 0.7f, steel);
        }
        // service stairs from the cab down to the apron
        Vec2 st0 = tip + perp(toAc) * -1.9f, st1 = st0 + s.side() * (hr * 1.2f);
        wallQ(st0 + perp(toAc) * 0.4f, hr, hr + 0.05f, st1 + perp(toAc) * 0.4f, 0.1f, 0.15f, steel);
        DrawTriangle3D(P(st0 + perp(toAc) * 0.4f, hr), P(st1 + perp(toAc) * 0.4f, 0.1f), P(st1 - perp(toAc) * 0.4f, 0.1f), steel);
        DrawTriangle3D(P(st0 + perp(toAc) * 0.4f, hr), P(st1 - perp(toAc) * 0.4f, 0.1f), P(st0 - perp(toAc) * 0.4f, hr), steel);
    };
    tunnel(rotunda1, cab1, hr1, dock1);
    if (s.bridges == 2) {   // a double bridge: the second tunnel, to the second door ahead of the wing
        JetGeom two = jetGeom(ap, s, ac, true);
        const bool used = ac && aircraftDoors(ac).size() >= 3;   // (a smaller aircraft has no such door: it stays parked)
        float h2 = used ? two.hDoor - 0.05f : hr;
        corridor(rotunda1, hr, two.rotunda, h2, 2.9f, 2.7f, white, glass, roofC, false);
        tunnel(two.rotunda, two.cab, h2, used ? dock1 : 0.0f);
    }
}

// The ATC tower: a low base building on its outline, a concrete shaft and the glass cab on top
// with the controllers' eyes at t.height.
static void drawTower3D(const PolyArea& t) {
    if (t.pts.size() < 3) return;
    const Color base = K(196, 192, 182, MAT_CONCRETE), shaft = K(214, 212, 206, MAT_CONCRETE);
    const Color glass = K(46, 82, 104, MAT_GLASS), dark = K(52, 56, 62, MAT_METAL), white = K(236, 238, 240, MAT_PAINT);
    const float baseH = 9.0f, eye = std::max(15.0f, t.height);
    size_t n = t.pts.size();
    for (size_t i = 0; i < n; i++) {
        wallQ(t.pts[i], t.pts[(i + 1) % n], 0, baseH, base);
        wallQ(t.pts[(i + 1) % n], t.pts[i], 0, baseH, base);
        wallQ(t.pts[i], t.pts[(i + 1) % n], baseH - 0.6f, baseH, white);
        wallQ(t.pts[(i + 1) % n], t.pts[i], baseH - 0.6f, baseH, white);
    }
    polyFill(t.pts, base, baseH);
    Vec2 c = polyCentroid(t.pts);
    float cab0 = eye - 2.2f;
    DrawCylinderEx(P(c, baseH), P(c, cab0 - 1.2f), 4.6f, 3.9f, 16, shaft);
    DrawCylinderEx(P(c, cab0 - 3.2f), P(c, cab0 - 1.2f), 3.9f, 7.6f, 8, shaft);    // the flared neck under the cab
    DrawCylinderEx(P(c, cab0 - 1.2f), P(c, cab0), 7.8f, 7.8f, 8, white);           // cab floor
    DrawCylinderEx(P(c, cab0), P(c, eye + 2.6f), 7.4f, 8.2f, 8, glass);            // leaning-out glass, no reflections on the ground
    DrawCylinderEx(P(c, eye + 2.6f), P(c, eye + 3.4f), 8.8f, 8.4f, 8, white);       // roof
    DrawCylinderEx(P(c, eye + 3.4f), P(c, eye + 12.0f), 0.25f, 0.12f, 6, dark);     // antenna mast
    DrawCylinderEx(P(c, eye + 12.0f), P(c, eye + 12.6f), 0.35f, 0.35f, 6, K(255, 40, 30, MAT_EMISSIVE));   // obstruction light
    for (int k = 0; k < 8; k++) {   // the mullions of the cab glazing
        float a = 2 * kPi * (k + 0.5f) / 8;
        Vec2 d = {cosf(a), sinf(a)};
        DrawCylinderEx(P(c + d * 7.25f, cab0), P(c + d * 8.05f, eye + 2.6f), 0.14f, 0.14f, 4, dark);
    }
}

// The underside of upper floors that reach out over the apron, with lights in it, and the columns
// that hold them up. cutFloor: only the floors up to the one that is cut open are there.
static void drawOverhang(const Airport& ap, const PolyArea& t, int cutFloor) {
    const Color soffit = K(206, 209, 212), column = K(186, 188, 186, MAT_CONCRETE), light = K(255, 246, 220, MAT_EMISSIVE), yellow = K(240, 200, 30);
    bool any = false;
    float under = 1e9f;
    for (int fi = 1; fi < (int)t.floors.size(); fi++) {
        if ((cutFloor >= 0 && fi > cutFloor) || !hasOverhang(t, fi)) continue;
        const std::vector<Vec2>& o = t.floors[fi].outline;
        float y = floorBase(t, fi) - 0.05f;
        std::vector<int> tr = triangulate(o);
        for (size_t k = 0; k + 2 < tr.size(); k += 3) DrawTriangle3D(P(o[tr[k]], y), P(o[tr[k + 2]], y), P(o[tr[k + 1]], y), soffit);
        for (size_t i = 0; i < o.size(); i++) wallQ(o[i], o[(i + 1) % o.size()], y - 0.5f, y + 0.1f, soffit);   // the edge beam
        any = true;
        under = std::min(under, y);
    }
    if (!any) return;
    for (Vec2 c : overhangColumns(ap, t)) {
        DrawCylinderEx(P(c, 0), P(c, under), 0.42f, 0.42f, 12, column);
        DrawCylinderEx(P(c, 0.05f), P(c, 1.2f), 0.47f, 0.47f, 12, yellow);   // what a driver sees
        box(c + Vec2{0, 1.6f}, 0, 1.2f, 0.3f, under - 0.12f, under - 0.04f, light);
    }
}

// ---------------------------------------------------------------- the scene

static void drawGround(const Airport& ap) {
    const Color grass = K(88, 128, 70, MAT_GRASS), grass2 = K(96, 136, 74, MAT_GRASS);
    const Color taxiAsphalt = K(64, 65, 70, MAT_ASPHALT), concrete = K(158, 158, 152, MAT_CONCRETE), freeCol = K(126, 130, 114, MAT_CONCRETE);
    const Color yellow = K(240, 200, 30), white = K(232, 232, 228), red = K(200, 60, 50);

    Vec2 mn{-2000, -2000}, mx{2000, 2000};
    ap.bounds(mn, mx);
    Vec2 c = (mn + mx) * 0.5f;
    const float G = 45000;
    quad({c.x - G, c.y - G}, {c.x + G, c.y - G}, {c.x + G, c.y + G}, {c.x - G, c.y + G}, grass);
    // mown airfield area around the layout
    float m = 260;
    quad({mn.x - m, mn.y - m}, {mx.x + m, mn.y - m}, {mx.x + m, mx.y + m}, {mn.x - m, mx.y + m}, grass2);

    for (auto& f : ap.freezones) polyFill(f.pts, freeCol);
    drawLandGround(ap);
    for (auto& p : ap.paths) {
        for (size_t i = 0; i + 1 < p.pts.size(); i++) strip(p.pts[i], p.pts[i + 1], p.width, taxiAsphalt);
        for (size_t i = 1; i + 1 < p.pts.size(); i++) disc(p.pts[i], p.width * 0.5f, taxiAsphalt);
    }
    for (auto& t : ap.taxiways) polyFill(t.pts, taxiAsphalt);
    // An apron is one open concrete surface: it is laid over the taxi path asphalt, so on the apron
    // only the yellow lines show where aircraft move.
    // service roads: asphalt outside the aprons, on an apron they are only painted lanes
    const Color roadCol = K(54, 56, 62, MAT_ASPHALT);
    for (auto& r : ap.roads) {
        for (size_t i = 0; i + 1 < r.pts.size(); i++) strip(r.pts[i], r.pts[i + 1], r.width, roadCol);
        for (size_t i = 1; i + 1 < r.pts.size(); i++) disc(r.pts[i], r.width * 0.5f, roadCol);
    }
    for (auto& a : ap.aprons) polyFill(a.pts, concrete);
    for (auto& v : ap.vparks) {
        polyFill(v.pts, K(76, 78, 84, MAT_ASPHALT));
        if (isDepot(v.kind)) polyOutline(v.pts, 0.3f, red);
        else drawParkMarks(ap, v);
    }
    for (auto& r : ap.roads) {
        for (size_t i = 0; i + 1 < r.pts.size(); i++) {
            Vec2 a = r.pts[i], b = r.pts[i + 1], d = normalize(b - a), n = perp(d) * (r.width * 0.5f - 0.3f);
            strip(a + n, b + n, 0.2f, white);
            strip(a - n, b - n, 0.2f, white);
            float L = dist(a, b);
            for (float u = 2; u + 3 < L; u += 9) strip(a + d * u, a + d * (u + 3), 0.2f, white);
        }
    }
    for (auto& r : ap.runways) drawRunway3D(r);

    // markings
    for (auto& a : ap.aprons) polyOutline(a.pts, 0.5f, red);
    for (auto& p : ap.paths)
        for (size_t i = 0; i + 1 < p.pts.size(); i++) {
            strip(p.pts[i], p.pts[i + 1], 0.6f, yellow);
            if (!p.dir) continue;  // one-way: painted arrows along the centreline
            Vec2 a = p.pts[i], dv = normalize(p.pts[i + 1] - a);
            Vec2 fw = dv * (p.dir == 1 ? 1.0f : -1.0f), sd = perp(fw);
            float L = dist(a, p.pts[i + 1]);
            for (float u = std::min(20.0f, L * 0.5f); u < L - 5; u += 60) {
                Vec2 q = a + dv * u;
                tri(q + fw * 5.0f, q - fw * 2.0f + sd * 2.2f, q - fw * 2.0f - sd * 2.2f, yellow);
            }
        }
    for (auto& s : ap.stands) {
        Vec2 k[4];
        s.corners(k);
        for (int i = 0; i < 4; i++) strip(k[i], k[(i + 1) % 4], 0.4f, white);
        strip(s.entrance(), s.stopPoint(), 0.5f, yellow);
        Vec2 bar = s.side() * (s.width * 0.12f);
        strip(s.stopPoint() + bar, s.stopPoint() - bar, 0.6f, yellow);
        // red-hatched safety zone where the bridge or stairs work
        Vec2 hz = s.pos + s.nose() * (s.length * 0.2f) + s.side() * (s.width * 0.3f);
        for (int i = -2; i <= 2; i++) strip(hz + s.nose() * (i * 1.6f) - s.side() * 2.5f, hz + s.nose() * (i * 1.6f + 2.0f) + s.side() * 2.5f, 0.25f, red);
    }
}

// What moves: the simulation and this frame's people.
struct SceneDyn {
    const Sim* sim = nullptr;
    std::vector<SimPerson> people;
};

static void drawSimVehicle(const Airport& ap, const Sim& sim, const SimVehicle& v) {
    Vec2 f = {cosf(v.rot), sinf(v.rot)};
    bool moving = v.state == 1 || v.state == 3;
    const Flight* fl = v.flight >= 0 ? sim.flightById(v.flight) : nullptr;
    VehState st;
    st.beacon = v.working;
    st.brake = v.state == 2;
    st.lights = moving;
    st.driver = moving || v.attached || (v.state == 2 && (v.kind == V_BUS || v.kind == V_TUG));   // the others get out to work
    st.seed = (unsigned)(&v - sim.vehicles.data());
    st.camDist = vehCamDist(v.pos);
    st.roll = v.s;
    if (moving && v.path.size() >= 2 && v.cum.size() == v.path.size()) {   // the front wheels point at the way ahead
        size_t k = 1;
        while (k + 1 < v.path.size() && v.cum[k] < v.s + 3.0f) k++;
        Vec2 d = v.path[k] - v.pos;
        bool rev = v.s < v.revUntil - 0.05f || v.s > v.revFrom + 0.05f;
        if (len(d) > 0.5f) {
            float turn = remainderf(atan2f(d.y, d.x) + (rev ? kPi : 0.0f) - v.rot, 2 * kPi);
            st.steer = std::max(-0.6f, std::min(0.6f, turn * (rev ? -1.5f : 1.5f)));
        }
    }
    switch (v.kind) {
        case V_STAIRS:
            if (v.state == 2) {
                float run = std::max(3.0f, v.sill * 1.5f);
                drawStairTruck3D(v.pos + f * (run - 0.2f), f * -1.0f, v.sill, st);
            } else drawStairTruckDriving3D(v.pos + f * 0.5f, v.rot, st);   // 0.5 m ahead: where the truck of the raised stairs stands
            break;
        case V_BUS:
            // the doors are open whenever it stands at a stop
            drawApronBus3D(v.pos, v.rot, v.aboard, v.state == 2 || v.atPause, st);
            break;
        case V_FUEL: {
            // the gauge shows how full its tank is; the pump runs while it stands at the aircraft
            drawFuelTruck3D(v.pos, v.rot, std::max(0.0f, std::min(1.0f, v.tank / kTruckTank)), v.state == 2, st);
            const Stand* s = fl && v.state == 2 ? ap.findStand(fl->stand) : nullptr;
            if (s && fl->fuel < 1) {   // the hose from the reel in the side cabinet to the wing
                Vec2 a = v.pos + f * 1.0f + perp(f) * 1.2f, b = s->pos - s->side() * (fl->ac->W * 0.5f + 2.6f) - s->nose() * (fl->ac->L * 0.06f);
                Vec2 m = lerp(a, b, 0.5f);
                DrawCylinderEx(P(a, 1.0f), P(m, 0.12f), 0.06f, 0.06f, 6, K(30, 30, 34, MAT_RUBBER));
                DrawCylinderEx(P(m, 0.12f), P(b, fl->ac->W * 0.55f), 0.06f, 0.06f, 6, K(30, 30, 34, MAT_RUBBER));
            }
            break;
        }
        case V_BAGS: {
            drawBaggageTractor3D(v.pos, v.rot, st);
            // The bags on the carts: arriving bags pile up as the hold empties, departing ones go as it fills.
            // on the road: full on the way to load, empty otherwise
            float load = 0;
            if (fl && v.state == 2) load = fl->bagOff < 1 ? fl->bagOff : 1 - fl->bagOn;
            else if (fl && v.state == 1 && fl->bagOff >= 1) load = 1;
            for (int c = 0; c < 3; c++) {
                VehState cs = st;
                cs.seed = st.seed * 3u + (unsigned)c + 1u;
                cs.camDist = vehCamDist(v.cart[c]);
                drawBaggageCart3D(v.cart[c], v.cartRot[c], std::max(0.0f, std::min(1.0f, load * 3 - (float)c)), cs);
            }
            break;
        }
        default:
            drawPushbackTug3D(v.pos, v.rot, st);
            if (fl && fl->ac && (v.attached || v.state == 2)) {   // the tow bar from the tug's front coupling to the nose gear
                Vec2 n = {cosf(fl->pose.rot), sinf(fl->pose.rot)};
                Vec2 a = v.pos + f * 2.62f, b = fl->pose.pos + n * (fl->ac->L * 0.5f - fl->ac->W * 0.85f - 0.3f);
                if (dist(a, b) < 12.0f) {
                    DrawCylinderEx(P(a, 0.52f), P(b, 0.4f), 0.07f, 0.07f, 8, K(244, 196, 24, MAT_PAINT));
                    box(lerp(a, b, 0.55f), atan2f(n.y, n.x), 0.3f, 0.9f, 0.0f, 0.3f, K(30, 30, 34, MAT_RUBBER));
                }
            }
            break;
    }
}

static void drawSimScene(const Airport& ap, int cutFloor, const SceneDyn& dyn) {
    const Sim& sim = *dyn.sim;
    r3dFlush();   // (the buildings stand there before the windows of the vehicles are drawn over them)
    for (auto& v : sim.vehicles) drawSimVehicle(ap, sim, v);
    {   // the fuel depots: their tanks show how much fuel is in stock
        double cap = sim.fuelCapacity();
        float fill = cap > 0 ? (float)std::min(1.0, sim.fuelStock / cap) : 0.0f;
        for (auto& vp : ap.vparks)
            if (isDepot(vp.kind)) drawFuelDepot3D(vp.pts, fill, (unsigned)vp.id);
    }
    for (auto& s : ap.stands) {
        if (s.boarding != Boarding::Jetway) continue;
        const Flight* f = sim.flightOnStand(s.id);
        drawJetway3D(ap, s, f ? f->ac : nullptr, f ? f->bridge : 0.0f);
    }
    for (auto& f : sim.flights) {
        if (!sim.visible(f) || !f.ac) continue;
        drawAircraftPose(f.ac, f.pose, f.livery);
        if (f.ph != Phase::Parked && f.ph != Phase::PushWait) continue;
        const Stand* s = ap.findStand(f.stand);
        if (!s) continue;
        const Color cone = K(255, 110, 20, MAT_PAINT);
        for (float sg : {-1.0f, 1.0f}) {   // cones at the wing tips, chocks at the nose wheel
            box(s->pos + s->side() * (sg * f.ac->span * 0.5f), s->rot, 0.4f, 0.4f, 0, 0.6f, cone);
            box(s->pos + s->side() * (sg * f.ac->span * 0.5f) - s->nose() * 3.0f, s->rot, 0.4f, 0.4f, 0, 0.6f, cone);
            box(s->pos + s->nose() * (f.ac->L * 0.36f + sg * 0.45f) + s->side() * 0.0f, s->rot, 0.25f, 0.7f, 0, 0.18f, K(240, 200, 30, MAT_PAINT));
        }
        // small aircraft and walk-out stands: the aircraft's own stairs
        bool jet = s->boarding == Boarding::Jetway && jetGeom(ap, *s, f.ac).ok;
        bool own = !jet && (s->boarding == Boarding::Walk || f.airline < 0 || ownStairs(f.ac));
        if (own && f.connected) {
            float fwd, side, sill;
            aircraftDoor(f.ac, fwd, side, sill);
            Vec2 door = s->pos + s->nose() * fwd + s->side() * side, sd = s->side();
            const int N = 6;
            float run = 0.1f + sill * 1.3f;
            for (int i = 0; i < N; i++) {
                float u = (i + 0.5f) / N, h1 = sill * (1 - (float)i / N), h0 = std::max(0.0f, h1 - sill / N - 0.05f);
                box(door + sd * (0.3f + run * u), s->rot + kPi * 0.5f, run / N, 0.8f, h0, h1 - sill / N * 0.5f, K(190, 194, 200, MAT_METAL));
            }
            for (float sg : {-1.0f, 1.0f})
                wallQ(door + sd * 0.3f + s->nose() * (sg * 0.42f), sill + 0.3f, sill + 0.9f, door + sd * (0.3f + run) + s->nose() * (sg * 0.42f), 0.75f, 0.85f,
                      K(160, 164, 172, MAT_METAL));
        }
    }
    for (auto& sp : dyn.people) {
        if (sp.floor >= 0 && sp.floor != cutFloor) continue;
        figure(sp.pos, sp.h, sp.rot, sp.seed, sp.role, sp.seated ? 2 : sp.walking ? 1 : 0, sp.phase, sp.gesture, sp.carry);
    }
}

static void drawScene(const Airport& ap, int cutFloor, const FlyingAircraft* fly, const SceneDyn& dyn) {
    bool shadowPass = r3dShadowPass();
    if (!shadowPass) {
        // ground layers: all coplanar, painted back-to-front with the depth test off
        rlDrawRenderBatchActive();
        rlDisableDepthTest();
        drawGround(ap);
        rlDrawRenderBatchActive();
        rlEnableDepthTest();
        for (auto& r : ap.runways) drawRunwayLights(r);
    }

    for (auto& t : ap.terminals) {
        if (cutFloor >= 0 && !t.floors.empty()) drawTerminalCut(t, cutFloor);
        else drawTerminal3D(t);
        drawOverhang(ap, t, cutFloor);
    }
    for (auto& t : ap.towers) drawTower3D(t);
    drawLandThings(ap, dyn.sim);

    // ground-level doors where the passengers of stair and walk-out stands enter the building
    if (cutFloor < 0)
        for (auto& s : ap.stands) {
            Vec2 dp, out;
            if (!standWalkDoor(ap, s, dp, out)) continue;
            float rot = atan2f(out.y, out.x);
            box(dp + out * 0.2f, rot, 0.4f, 2.6f, 0, 2.4f, K(40, 70, 95, MAT_GLASS));
            for (float sg : {-1.0f, 1.0f}) box(dp + out * 0.2f + perp(out) * (sg * 1.3f), rot, 0.45f, 0.2f, 0, 2.6f, K(70, 76, 84, MAT_METAL));
            box(dp + out * 0.25f, rot, 0.5f, 3.0f, 2.4f, 2.95f, K(30, 120, 60, MAT_EMISSIVE));
            box(dp + out * 1.6f, rot, 3.0f, 4.4f, 3.0f, 3.2f, K(236, 238, 240, MAT_PAINT));
        }

    // apron floodlight masts at the apron corners
    for (auto& a : ap.aprons) {
        Vec2 cen = polyCentroid(a.pts);
        size_t stepN = std::max<size_t>(1, a.pts.size() / 8);
        for (size_t i = 0; i < a.pts.size(); i += stepN) {
            Vec2 p = lerp(a.pts[i], cen, 0.02f);
            bool inTerm = false;
            for (auto& t : ap.terminals)
                for (int fi = 0; fi < std::max(1, (int)t.floors.size()); fi++) if (insideOrOn(p, floorPts(t, fi), 3.0f)) inTerm = true;
            if (inTerm) continue;
            float rot = atan2f(cen.y - p.y, cen.x - p.x);
            box(p, rot, 0.5f, 0.5f, 0, 24.0f, K(150, 154, 160, MAT_METAL));
            box(p, rot, 1.2f, 1.2f, 0, 0.6f, K(140, 140, 136));
            box(p + Vec2{cosf(rot), sinf(rot)} * 0.6f, rot, 1.0f, 3.4f, 24.0f, 24.8f, K(70, 74, 80, MAT_METAL));
            box(p + Vec2{cosf(rot), sinf(rot)} * 1.12f, rot, 0.06f, 3.0f, 24.1f, 24.7f, K(255, 248, 220, MAT_EMISSIVE));
        }
    }

    if (dyn.sim) {
        drawSimScene(ap, cutFloor, dyn);
        rlDrawRenderBatchActive();
        return;
    }

    // no operations running (main menu): a still life of parked aircraft and their equipment
    for (auto& v : ap.vparks) drawParkedVehicles(ap, v);
    for (auto& s : ap.stands) {
        const AircraftInfo* ac = standAircraft(s);
        if (s.boarding == Boarding::Jetway) drawJetway3D(ap, s, ac);
        if (!ac) continue;
        float sill;
        Vec2 d = standDoor(s, ac, sill);
        if (s.boarding == Boarding::StairCar || s.boarding == Boarding::Bus) drawStairCar(d, s.side(), sill);
        if (s.boarding == Boarding::Bus)
            drawBus(d + s.side() * (std::max(3.0f, sill * 1.5f) + 7.0f) + s.nose() * kBusAhead, s.rot);
        Vec2 P = s.parkPos(ac->L);   // the aircraft stops with its nose at the stop line
        if (s.id % 2 == 0)
            drawFuelTruck(P - s.side() * (ac->W * 0.5f + 6.0f) - s.nose() * (ac->L * 0.30f), s.rot);   // behind the right wing
        Vec2 bc = P - s.side() * (ac->W * 0.5f + 3.5f) + s.nose() * (ac->L * 0.42f);                  // baggage train by the forward hold
        drawTug(bc, s.rot + kPi);
        drawBaggageCart(bc - s.nose() * 4.2f, s.rot, (unsigned)s.id * 3);
        drawBaggageCart(bc - s.nose() * 7.6f, s.rot, (unsigned)s.id * 3 + 1);
        for (float sg : {-1.0f, 1.0f}) {
            box(P + s.side() * (sg * ac->span * 0.48f), s.rot, 0.4f, 0.4f, 0, 0.6f, K(255, 110, 20, MAT_PAINT));
            box(P + s.side() * (sg * ac->span * 0.48f) - s.nose() * 3.0f, s.rot, 0.4f, 0.4f, 0, 0.6f, K(255, 110, 20, MAT_PAINT));
        }
        drawAircraftModel(ac, P, 0, s.rot, 0, s.id);
    }
    if (fly && fly->on) drawAircraftModel(aircraftById("A320"), fly->pos, fly->alt, fly->rot, fly->pitch, 0);
    rlDrawRenderBatchActive();
}

void renderAirport3D(const Airport& ap, Camera3D cam, Vec2 focus, float focusDist, int cutFloor, const FlyingAircraft* fly, const Sim* sim) {
    gCam = cam.position;
    {
        Vector3 d = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
        float l = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
        if (l > 0) gLookV = {d.x / l, d.y / l, d.z / l};
    }
    landCamera(cam);
    SceneDyn dyn;
    dyn.sim = sim;
    gSim = sim;
    if (sim) sim->people(dyn.people);
    r3dRender(cam, focus, focusDist, [&]() { drawScene(ap, cutFloor, fly, dyn); });
}

Camera3D orbitCamera(Vec2 target, float yaw, float pitch, float distance) {
    Camera3D cam{};
    cam.target = P(target, 0);
    cam.position = {cam.target.x + distance * cosf(pitch) * sinf(yaw), distance * sinf(pitch),
                    cam.target.z + distance * cosf(pitch) * cosf(yaw)};
    cam.up = {0, 1, 0};
    cam.fovy = 45;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}
