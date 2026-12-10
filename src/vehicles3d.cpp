// vehicles3d.cpp - see vehicles3d.h.
// Every model is put together from small primitives in the vehicle's own frame: u runs forward,
// v to the left, h up from the ground. Windows are see-through: their triangles are held back and
// drawn last, blended over what stands behind them, so the driver and the cabin show.
#include "vehicles3d.h"
#include "render3d.h"
#include "airport.h"
#include "rlgl.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

// ---------------------------------------------------------------- drawing toolkit

struct V3 { float u, v, h; };
inline V3 operator+(V3 a, V3 b) { return {a.u + b.u, a.v + b.v, a.h + b.h}; }
inline V3 operator-(V3 a, V3 b) { return {a.u - b.u, a.v - b.v, a.h - b.h}; }
inline V3 operator*(V3 a, float k) { return {a.u * k, a.v * k, a.h * k}; }
inline V3 cross3(V3 a, V3 b) { return {a.v * b.h - a.h * b.v, a.h * b.u - a.u * b.h, a.u * b.v - a.v * b.u}; }
inline float len3(V3 a) { return sqrtf(a.u * a.u + a.v * a.v + a.h * a.h); }
inline V3 unit3(V3 a) { float l = len3(a); return l > 1e-6f ? a * (1 / l) : V3{1, 0, 0}; }

inline Color K(int r, int g, int b, int m = MAT_MATTE) { return mt(Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, 255}, m); }

unsigned hash32(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
float hash01(unsigned x) { return (hash32(x) & 0xffff) / 65535.0f; }

const Color cWhite = K(236, 238, 240, MAT_PAINT), cBlue = K(22, 78, 150, MAT_PAINT), cYellow = K(244, 196, 24, MAT_PAINT);
const Color cRed = K(204, 36, 30, MAT_PAINT), cOrange = K(240, 120, 20, MAT_PAINT), cDark = K(36, 38, 44), cBlack = K(16, 16, 19, MAT_PAINT);
const Color cSteel = K(150, 154, 160, MAT_METAL), cChrome = K(208, 212, 218, MAT_METAL), cGrey = K(122, 126, 132), cTyre = K(26, 26, 30, MAT_RUBBER);
const Color cGlass = K(16, 28, 40, MAT_GLASS), cGlassFar = K(44, 70, 94, MAT_GLASS), cMirror = K(150, 170, 190, MAT_GLASS);
const Color cHeadOn = K(255, 250, 225, MAT_EMISSIVE), cHeadOff = K(226, 230, 234, MAT_METAL), cTailOn = K(255, 40, 30, MAT_EMISSIVE), cTailDim = K(190, 26, 20, MAT_EMISSIVE);
const Color cTailOff = K(128, 18, 16, MAT_PAINT), cAmberOff = K(214, 120, 18, MAT_PAINT), cAmberOn = K(255, 170, 30, MAT_EMISSIVE);

// The frame the primitives are placed in.
struct Frame { Vec2 o{0, 0}, f{1, 0}, s{0, 1}; float base = 0; };
Frame F;
int gLod = 0;           // 0 close up, 1 across the apron, 2 far, 3 a speck
bool gShadow = false;   // the shadow pass: the outline is enough

inline Vector3 W(V3 p) { return {F.o.x + F.f.x * p.u + F.s.x * p.v, F.base + p.h, -(F.o.y + F.f.y * p.u + F.s.y * p.v)}; }
inline bool fine() { return gLod == 0; }   // lettering, handles, lamps: the parts a few centimetres big

// A frame inside the current one for parts that turn: steered wheels, bags, things set at an angle.
struct Sub {
    Frame saved;
    Sub(float u, float v, float yaw, float h = 0) : saved(F) {
        Vec2 f = F.f * cosf(yaw) + F.s * sinf(yaw);
        F.o = F.o + F.f * u + F.s * v;
        F.f = f;
        F.s = perp(f);
        F.base += h;
    }
    ~Sub() { F = saved; }
};

void T(V3 a, V3 b, V3 c, Color col) { DrawTriangle3D(W(a), W(b), W(c), col); }
void Q(V3 a, V3 b, V3 c, V3 d, Color col) {
    T(a, b, c, col);
    T(a, c, d, col);
}

// Glass. Close up it is blended over what is behind it (after the rest of the model: flushGlass);
// far off it is a dark reflecting sheet. It throws no shadow, so the sun lights the cabin.
struct Pane { Vector3 a, b, c; Color col; };
std::vector<Pane> gPanes;
void G(V3 a, V3 b, V3 c, V3 d, Color col = cGlass) {
    if (gLod >= 2) { Q(a, b, c, d, cGlassFar); return; }
    if (gShadow) return;
    gPanes.push_back({W(a), W(b), W(c), col});
    gPanes.push_back({W(a), W(c), W(d), col});
}
void flushGlass() {
    if (gPanes.empty()) return;
    // Two layers: the tint darkens what is behind the pane (multiplied), then the reflection of the
    // sky is added ("screen"), so the pane shows what is behind it where it is dark. No depth is
    // written: whatever is drawn later behind a pane is not cut out by it.
    const Color tint = K(168, 190, 200, MAT_EMISSIVE);
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlSetBlendFactors(RL_DST_COLOR, RL_ZERO, RL_FUNC_ADD);
    rlSetBlendMode(RL_BLEND_CUSTOM);
    for (auto& p : gPanes) DrawTriangle3D(p.a, p.b, p.c, tint);
    rlDrawRenderBatchActive();
    rlSetBlendFactors(RL_ONE, RL_ONE_MINUS_SRC_COLOR, RL_FUNC_ADD);
    rlSetBlendMode(RL_BLEND_CUSTOM);
    for (auto& p : gPanes) DrawTriangle3D(p.a, p.b, p.c, p.col);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlSetBlendMode(RL_BLEND_ALPHA);
    gPanes.clear();
}

// Sets the frame and the level of detail for one model; its glass is drawn when the model is complete.
struct Build {
    Build(Vec2 c, float rot, float camDist) {
        F = Frame{c, {cosf(rot), sinf(rot)}, {-sinf(rot), cosf(rot)}, 0};
        gShadow = r3dShadowPass();
        gLod = camDist < 90 ? 0 : camDist < 250 ? 1 : camDist < 700 ? 2 : 3;
        if (gShadow && gLod == 0) gLod = 1;
    }
    ~Build() { flushGlass(); }
};

enum { FBACK = 1, FFRONT = 2, FRIGHT = 4, FLEFT = 8, FBOT = 16, FTOP = 32, FSIDES = 15 };   // faces of a box to leave out

// A solid with eight corners: 0..3 round the bottom (back right, front right, front left, back left), 4..7 above them.
void hexa(const V3* p, Color c, int skip = 0) {
    if (!(skip & FBACK)) Q(p[0], p[3], p[7], p[4], c);
    if (!(skip & FFRONT)) Q(p[1], p[2], p[6], p[5], c);
    if (!(skip & FRIGHT)) Q(p[0], p[1], p[5], p[4], c);
    if (!(skip & FLEFT)) Q(p[3], p[2], p[6], p[7], c);
    if (!(skip & FBOT)) Q(p[0], p[1], p[2], p[3], c);
    if (!(skip & FTOP)) Q(p[4], p[5], p[6], p[7], c);
}
void bx(float u0, float u1, float v0, float v1, float h0, float h1, Color c, int skip = 0) {
    V3 p[8] = {{u0, v0, h0}, {u1, v0, h0}, {u1, v1, h0}, {u0, v1, h0}, {u0, v0, h1}, {u1, v0, h1}, {u1, v1, h1}, {u0, v1, h1}};
    hexa(p, c, skip);
}
// The same box by its centre and size.
void bxc(float u, float v, float lu, float lv, float h0, float h1, Color c, int skip = 0) {
    bx(u - lu * 0.5f, u + lu * 0.5f, v - lv * 0.5f, v + lv * 0.5f, h0, h1, c, skip);
}

// A bar of rectangular section from a to b: w across (level), t the other way.
void beam(V3 a, V3 b, float w, float t, Color c, bool caps = false) {
    V3 d = unit3(b - a);
    V3 side = fabsf(d.h) > 0.999f ? V3{0, 1, 0} : unit3(cross3(V3{0, 0, 1}, d));
    V3 up = cross3(d, side);
    side = side * (w * 0.5f);
    up = up * (t * 0.5f);
    V3 p[4] = {a - side - up, a + side - up, a + side + up, a - side + up}, q[4] = {b - side - up, b + side - up, b + side + up, b - side + up};
    for (int i = 0; i < 4; i++) Q(p[i], p[(i + 1) & 3], q[(i + 1) & 3], q[i], c);
    if (caps) {
        Q(p[0], p[1], p[2], p[3], c);
        Q(q[0], q[1], q[2], q[3], c);
    }
}

// Bands between rings round an axis through c: ring i lies x[i] along the axis `ax` at radius
// rho[i] (0 = on the axis), col[i] paints the band from ring i to ring i + 1. e1 and e2 span the
// plane across the axis; their lengths set the two half axes of an oval section.
void lathe(V3 c, V3 ax, V3 e1, V3 e2, const float* x, const float* rho, const Color* col, int rings, int n, float phase = 0) {
    for (int k = 0; k < n; k++) {
        float a0 = phase + 2 * kPi * k / n, a1 = phase + 2 * kPi * (k + 1) / n;
        V3 d0 = e1 * cosf(a0) + e2 * sinf(a0), d1 = e1 * cosf(a1) + e2 * sinf(a1);
        for (int i = 0; i + 1 < rings; i++) {
            V3 p0 = c + ax * x[i], p1 = c + ax * x[i + 1];
            if (rho[i] <= 0 && rho[i + 1] <= 0) continue;
            if (rho[i] <= 0) T(p0, p1 + d0 * rho[i + 1], p1 + d1 * rho[i + 1], col[i]);
            else if (rho[i + 1] <= 0) T(p0 + d0 * rho[i], p0 + d1 * rho[i], p1, col[i]);
            else Q(p0 + d0 * rho[i], p0 + d1 * rho[i], p1 + d1 * rho[i + 1], p1 + d0 * rho[i + 1], col[i]);
        }
    }
}

// A round bar from a (radius ra) to b (radius rb); caps: 1 = closed at a, 2 = at b.
void cyl(V3 a, V3 b, float ra, float rb, int n, Color c, int caps = 3) {
    V3 d = b - a;
    float L = len3(d);
    if (L < 1e-5f) return;
    d = d * (1 / L);
    V3 e1 = unit3(cross3(d, fabsf(d.h) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), e2 = cross3(d, e1);
    const float x[4] = {0, 0, L, L}, rho[4] = {(caps & 1) ? 0.0f : -1.0f, ra, rb, (caps & 2) ? 0.0f : -1.0f};
    const Color col[3] = {c, c, c};
    int first = (caps & 1) ? 0 : 1, rings = ((caps & 2) ? 4 : 3) - first;
    lathe(a, d, e1, e2, x + first, rho + first, col, rings, n);
}
void cylV(float u, float v, float h0, float h1, float r, int n, Color c, int caps = 2) { cyl({u, v, h0}, {u, v, h1}, r, r, n, c, caps); }

// A side view outline (u, h) pushed through from v0 to v1: cab shells, bonnets, mudguards.
void prismV(std::initializer_list<Vec2> prof, float v0, float v1, Color c, bool caps = true, bool closed = true) {
    std::vector<Vec2> p(prof);
    size_t n = p.size();
    for (size_t i = 0; i + (closed ? 0 : 1) < n; i++) {
        Vec2 a = p[i], b = p[(i + 1) % n];
        Q({a.x, v0, a.y}, {b.x, v0, b.y}, {b.x, v1, b.y}, {a.x, v1, a.y}, c);
    }
    if (!caps) return;
    std::vector<int> t = triangulate(p);
    for (size_t k = 0; k + 2 < t.size(); k += 3)
        for (float v : {v0, v1}) T({p[t[k]].x, v, p[t[k]].y}, {p[t[k + 1]].x, v, p[t[k + 1]].y}, {p[t[k + 2]].x, v, p[t[k + 2]].y}, c);
}
// A cross section (v, h) pushed through from u0 to u1.
void prismU(std::initializer_list<Vec2> prof, float u0, float u1, Color c, bool caps = true, bool closed = true) {
    std::vector<Vec2> p(prof);
    size_t n = p.size();
    for (size_t i = 0; i + (closed ? 0 : 1) < n; i++) {
        Vec2 a = p[i], b = p[(i + 1) % n];
        Q({u0, a.x, a.y}, {u0, b.x, b.y}, {u1, b.x, b.y}, {u1, a.x, a.y}, c);
    }
    if (!caps) return;
    std::vector<int> t = triangulate(p);
    for (size_t k = 0; k + 2 < t.size(); k += 3)
        for (float u : {u0, u1}) T({u, p[t[k]].x, p[t[k]].y}, {u, p[t[k + 1]].x, p[t[k + 1]].y}, {u, p[t[k + 2]].x, p[t[k + 2]].y}, c);
}

// The piece of a side panel over a wheel: from the round cut-out (centre uc at height hc, half axes
// ru and rh) up to hTop. lip = how far the dark rim of the arch reaches in under the body (0 = none).
void archPanel(float uc, float v, float hc, float ru, float rh, float hTop, int n, Color c, float lip = 0) {
    for (int k = 0; k < n; k++) {
        float a0 = kPi * k / n, a1 = kPi * (k + 1) / n;
        V3 p0 = {uc - ru * cosf(a0), v, hc + rh * sinf(a0)}, p1 = {uc - ru * cosf(a1), v, hc + rh * sinf(a1)};
        Q(p0, p1, {p1.u, v, hTop}, {p0.u, v, hTop}, c);
        if (lip != 0) Q(p0, p1, {p1.u, v - lip, p1.h}, {p0.u, v - lip, p0.h}, cBlack);
    }
}

// The 3 x 5 block letters: five rows of three bits, top row first.
unsigned glyph(char ch) {
    static const unsigned short digit[10] = {075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717};
    static const unsigned short letter[26] = {075755, 065656, 074447, 065556, 074647, 074644, 074557, 055755, 072227, 011157, 055655, 044447, 057755,
                                              065555, 075557, 075744, 075571, 075655, 074717, 072222, 055557, 055552, 055775, 055255, 055222, 071247};
    if (ch >= '0' && ch <= '9') return digit[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return letter[ch - 'A'];
    return ch == '-' ? 000700 : ch == '/' ? 011244 : ch == '.' ? 000002 : 0;
}
float textWidth(const char* s, float cell) { return (4.0f * (float)strlen(s) - 1.0f) * cell; }
// Lettering painted on a flat face: org = its lower left corner, right = the way it reads, cell = one block.
void text(const char* s, V3 org, V3 right, V3 up, float cell, Color col) {
    for (int i = 0; s[i]; i++) {
        unsigned g = glyph(s[i]);
        for (int r = 0; r < 5; r++) {
            int row = (g >> (12 - 3 * r)) & 7;
            for (int c0 = 0; c0 < 3; c0++) {
                if (!((row >> (2 - c0)) & 1)) continue;
                int c1 = c0;
                while (c1 < 2 && ((row >> (1 - c1)) & 1)) c1++;
                V3 a = org + right * ((i * 4 + c0) * cell) + up * ((4 - r) * cell), e = right * ((c1 - c0 + 1) * cell);
                Q(a, a + e, a + e + up * cell, a + up * cell, col);
                c0 = c1;
            }
        }
    }
}
// The same, centred on c.
void textC(const char* s, V3 c, V3 right, V3 up, float cell, Color col) {
    text(s, c - right * (textWidth(s, cell) * 0.5f) - up * (2.5f * cell), right, up, cell, col);
}

// Cuts a flat polygon down to the part with x between 0 and w (p has room for 8 corners).
int clipX(Vec2* p, int n, float w) {
    Vec2 q[8];
    for (int pass = 0; pass < 2; pass++) {
        int m = 0;
        for (int i = 0; i < n; i++) {
            Vec2 a = p[i], b = p[(i + 1) % n];
            float da = pass ? w - a.x : a.x, db = pass ? w - b.x : b.x;
            if (da >= 0 && m < 8) q[m++] = a;
            if ((da >= 0) != (db >= 0) && m < 8) q[m++] = a + (b - a) * (da / (da - db));
        }
        n = m;
        for (int i = 0; i < n; i++) p[i] = q[i];
    }
    return n;
}
// Slanted warning stripes filling a flat rectangle: org = its lower left corner, w along right, h along up.
void stripes(V3 org, V3 right, V3 up, float w, float h, float pitch, float slant, Color c0, Color c1) {
    float sh = slant * h;
    int k0 = (int)floorf(std::min(0.0f, -sh) / pitch) - 1, k1 = (int)ceilf((w + std::max(0.0f, -sh)) / pitch) + 1;
    for (int k = k0; k <= k1; k++)
        for (int j = 0; j < 2; j++) {
            float x0 = (k + j * 0.5f) * pitch, x1 = x0 + pitch * 0.5f;
            Vec2 p[8] = {{x0, 0}, {x1, 0}, {x1 + sh, h}, {x0 + sh, h}};
            int n = clipX(p, 4, w);
            for (int i = 1; i + 1 < n; i++)
                T(org + right * p[0].x + up * p[0].y, org + right * p[i].x + up * p[i].y, org + right * p[i + 1].x + up * p[i + 1].y, j ? c1 : c0);
        }
}

// ---------------------------------------------------------------- parts the vehicles share

// A road wheel standing on the ground at (u, v): tyre with rounded shoulders, dished rim, hub.
// out = +1 when its outer face looks left, -1 right; rim = false for the inner one of a twin pair.
void wheel(float u, float v, float r, float w, float out, float steer, float spin, Color rimCol, bool rim = true) {
    if (gLod >= 3) return;
    float hw = w * 0.5f;
    if (gLod == 2) { bx(u - r * 0.9f, u + r * 0.9f, v - hw, v + hw, 0, r * 2, cTyre, FBOT); return; }
    V3 c = {u, v, r}, ax = {-sinf(steer) * out, cosf(steer) * out, 0}, e1 = {cosf(steer), sinf(steer), 0}, e2 = {0, 0, 1};
    if (gLod == 1 || !rim) {
        const float x[5] = {-hw, -hw, hw, hw, hw}, rho[5] = {0, r, r, r * 0.6f, 0};
        const Color col[4] = {cTyre, cTyre, cTyre, rim ? rimCol : cTyre};
        lathe(c, ax, e1, e2, x, rho, col, 5, gLod == 1 ? 8 : 14);
        return;
    }
    const float x[10] = {-hw, -hw, -hw * 0.78f, hw * 0.78f, hw, hw * 0.82f, hw * 0.3f, hw * 0.3f, hw * 0.66f, hw * 0.66f};
    const float rho[10] = {0, r * 0.82f, r, r, r * 0.82f, r * 0.6f, r * 0.52f, r * 0.24f, r * 0.2f, 0};
    const Color dish = K(rimCol.r * 4 / 5, rimCol.g * 4 / 5, rimCol.b * 4 / 5, 255 - rimCol.a), hub = K(60, 62, 68, MAT_METAL);
    const Color col[9] = {cTyre, cTyre, K(34, 34, 38, MAT_RUBBER), cTyre, cTyre, dish, rimCol, hub, hub};
    lathe(c, ax, e1, e2, x, rho, col, 10, 14, spin);
    for (int k = 0; k < 5; k++) {   // hand holes in the rim: they show the wheel turning
        float a = spin + k * 2 * kPi / 5;
        V3 d = e1 * cosf(a) + e2 * sinf(a), t = e1 * -sinf(a) + e2 * cosf(a), m = c + ax * (hw * 0.3f + 0.006f) + d * (r * 0.39f);
        Q(m - t * (r * 0.07f) - d * (r * 0.06f), m + t * (r * 0.07f) - d * (r * 0.06f), m + t * (r * 0.09f) + d * (r * 0.06f), m - t * (r * 0.09f) + d * (r * 0.06f), cBlack);
    }
}
// The twin wheels of a driven axle: v = the middle of the outer tyre.
void twinWheel(float u, float v, float r, float w, float out, float spin, Color rimCol) {
    wheel(u, v, r, w, out, 0, spin, rimCol);
    if (gLod <= 1) wheel(u, v - out * (w + 0.05f), r, w, out, 0, spin, rimCol, false);
}

// The amber beacon; it flashes while the vehicle works.
void beacon(float u, float v, float h, const VehState& st) {
    bool on = st.beacon && fmodf(r3dTime() * 1.6f + (st.seed % 5) * 0.2f, 1.0f) < 0.5f;
    Color lens = on ? cAmberOn : cAmberOff;
    if (gLod >= 2) {   // far off the flash is all there is to see, so it is drawn larger
        if (on || gLod == 2) bxc(u, v, 0.26f, 0.26f, h, h + 0.26f, lens, FBOT);
        return;
    }
    cylV(u, v, h, h + 0.05f, 0.085f, 8, cDark, 0);
    const float x[4] = {0.05f, 0.17f, 0.215f, 0.215f}, rho[4] = {0.07f, 0.07f, 0.04f, 0};
    const Color col[3] = {lens, lens, lens};
    lathe({u, v, h}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}, x, rho, col, 4, 8);
}

// A door mirror on its arm: root on the body, the glass at head looks back along -u.
void mirror(V3 root, V3 head, float w, float tall) {
    if (gLod >= 2) return;
    beam(root, head, 0.035f, 0.035f, cDark);
    bx(head.u - 0.05f, head.u + 0.04f, head.v - w * 0.5f, head.v + w * 0.5f, head.h - tall, head.h + 0.02f, cDark);
    if (fine()) Q({head.u - 0.056f, head.v - w * 0.5f + 0.02f, head.h - tall + 0.02f}, {head.u - 0.056f, head.v + w * 0.5f - 0.02f, head.h - tall + 0.02f},
                  {head.u - 0.056f, head.v + w * 0.5f - 0.02f, head.h}, {head.u - 0.056f, head.v - w * 0.5f + 0.02f, head.h}, cMirror);
}

// A seat facing +u: the cushion top is 0.45 above base, where the seated figure sits.
void seat(float u, float v, float base, Color cloth, float w = 0.46f) {
    bx(u - 0.24f, u + 0.24f, v - w * 0.5f, v + w * 0.5f, base + 0.33f, base + 0.45f, cloth);
    bx(u - 0.33f, u - 0.24f, v - w * 0.5f, v + w * 0.5f, base + 0.33f, base + 1.08f, cloth);
    bxc(u - 0.04f, v, 0.12f, 0.12f, base, base + 0.33f, cDark, FBOT | FTOP);
}

// Steering wheel on its column, in front of a driver who looks along +u; lean = how far the column tips back.
void steeringWheel(float u, float v, float h, float r, float lean) {
    V3 hub = {u, v, h}, ax = {-sinf(lean), 0, cosf(lean)}, e1 = {0, 1, 0}, e2 = cross3(ax, e1);
    beam(hub - ax * 0.4f, hub, 0.05f, 0.05f, cDark);
    const float x[2] = {0, 0}, rho[2] = {r, r * 0.8f};
    const Color col[1] = {cBlack};
    lathe(hub, ax, e1, e2, x, rho, col, 2, 10);
    beam(hub - e1 * (r * 0.8f), hub + e1 * (r * 0.8f), 0.03f, 0.015f, cBlack);
    beam(hub, hub - e2 * (r * 0.8f), 0.03f, 0.015f, cBlack);
}

// The driver, when one is aboard and the cab is near enough to see into.
void driver(float u, float v, float base, const VehState& st) {
    if (!st.driver || gLod >= 2 || gShadow) return;
    vehSeatedFigure(F.o + F.f * u + F.s * v, F.base + base, atan2f(F.f.y, F.f.x), st.seed * 31u + 7u);
}

// Number plate: c = its centre, right = the way it reads, out = the way it faces.
void plate(V3 c, V3 right, V3 out, const char* txt, Color bg) {
    V3 up = {0, 0, 1}, a = c - right * 0.23f - up * 0.055f + out * 0.006f;
    Q(a, a + right * 0.46f, a + right * 0.46f + up * 0.11f, a + up * 0.11f, bg);
    textC(txt, c + out * 0.012f, right, up, 0.014f, cBlack);
}

// The fleet number painted on a vehicle: a letter for its kind and two digits from its seed.
struct FleetNo {
    char s[8], reg[12];
    FleetNo(char prefix, unsigned seed) {
        snprintf(s, sizeof s, "%c%02u", prefix, 10 + hash32(seed * 2654435761u + 17u) % 89);
        snprintf(reg, sizeof reg, "AP %s", s);
    }
};

// ---------------------------------------------------------------- apron bus

// A passenger standing in the bus: a few boxes, the head shows through the windows.
void standee(float u, float v, float base, unsigned seed) {
    static const Color shirts[8] = {{200, 60, 60, 255}, {60, 110, 200, 255}, {230, 200, 80, 255}, {70, 160, 110, 255},
                                    {240, 240, 240, 255}, {60, 60, 70, 255}, {180, 100, 190, 255}, {235, 140, 60, 255}};
    static const Color skins[3] = {{232, 190, 160, 255}, {198, 150, 115, 255}, {140, 98, 72, 255}};
    static const Color hairs[4] = {{40, 32, 28, 255}, {92, 62, 40, 255}, {204, 172, 110, 255}, {150, 150, 150, 255}};
    unsigned h = hash32(seed);
    Sub sub(u, v, (float)(h % 628) * 0.01f, base);
    float k = 0.93f + (float)((h >> 12) % 12) * 0.01f;   // people differ in height
    Color top = shirts[h % 8], legs = (h >> 8) % 2 ? Color{50, 56, 74, 255} : Color{92, 82, 70, 255};
    if (gLod >= 1) {
        bx(-0.12f, 0.12f, -0.2f, 0.2f, 0, 1.46f * k, top, FBOT);
        bx(-0.1f, 0.1f, -0.1f, 0.1f, 1.46f * k, 1.74f * k, skins[(h >> 4) % 3], FBOT);
        return;
    }
    bx(-0.1f, 0.1f, -0.18f, 0.18f, 0, 0.86f * k, legs, FBOT | FTOP);
    bx(-0.12f, 0.12f, -0.21f, 0.21f, 0.86f * k, 1.46f * k, top, FBOT);
    for (float sg : {-1.0f, 1.0f}) bx(-0.06f, 0.06f, sg * 0.21f, sg * 0.31f, 0.86f * k, 1.42f * k, top, FBOT);
    bx(-0.1f, 0.1f, -0.1f, 0.1f, 1.48f * k, 1.72f * k, skins[(h >> 4) % 3], FBOT);
    bx(-0.12f, 0.1f, -0.11f, 0.11f, 1.67f * k, 1.78f * k, hairs[(h >> 10) % 4], FBOT);
}

}  // namespace

void drawApronBus3D(Vec2 c, float rot, int aboard, bool doorsOpen, const VehState& st) {
    Build build(c, rot, st.camDist);
    const float L = 6.25f, Wd = 1.33f, FH = 0.36f, SK = 0.26f, SILL = 1.10f, WT = 2.45f, CR = 2.74f, RF = 2.96f;
    const float axF = 4.35f, axR = -3.95f, wr = 0.48f, RA = 0.56f;
    const float doorU[3] = {2.5f, 0.0f, -2.5f};
    const Color body = cWhite, pillar = K(22, 24, 28, MAT_PAINT), lining = K(186, 190, 196), floorC = K(70, 72, 78), cloth = K(28, 66, 132);
    if (gLod >= 2) {   // far off: the slab, its window band and the stripe
        bx(-L, L, -Wd, Wd, 0.25f, SILL, body, FBOT);
        bx(-L, L, -Wd, Wd, SILL, WT, cGlassFar, FBOT | FTOP);
        bx(-L, L, -Wd, Wd, WT, RF, body, FBOT);
        if (gLod == 2) {
            for (float sg : {-1.0f, 1.0f}) {
                Q({-L, sg * (Wd + 0.02f), SK}, {L, sg * (Wd + 0.02f), SK}, {L, sg * (Wd + 0.02f), 0.52f}, {-L, sg * (Wd + 0.02f), 0.52f}, cBlue);
                wheel(axF, sg * (Wd - 0.17f), wr, 0.3f, sg, 0, 0, cWhite);
                wheel(axR, sg * (Wd - 0.17f), wr, 0.3f, sg, 0, 0, cWhite);
            }
            bx(1.6f, 4.2f, -0.85f, 0.85f, RF, RF + 0.26f, cGrey, FBOT);
            bx(-4.6f, -2.6f, -0.85f, 0.85f, RF, RF + 0.26f, cGrey, FBOT);
        }
        beacon(5.3f, 0.8f, RF, st);
        return;
    }

    // ---- running gear and underbody
    float spin = st.roll / wr;
    for (float sg : {-1.0f, 1.0f}) {
        wheel(axF, sg * (Wd - 0.17f), wr, 0.30f, sg, st.steer, spin, cWhite);
        twinWheel(axR, sg * (Wd - 0.17f), wr, 0.27f, sg, spin, cWhite);
    }
    bx(-L + 0.4f, L - 0.4f, -0.72f, 0.72f, 0.2f, FH - 0.01f, cDark, FTOP);

    // ---- the shell: plan outlines at the skirt, the waist, the window tops, the cant rail and the roof
    auto ring = [&](float h, V3* o) {
        float fr = h <= SILL ? 0.0f : std::min(0.19f, (h - SILL) * 0.12f);   // the front leans back above the waist
        float rr = h <= 1.4f ? 0.0f : std::min(0.10f, (h - 1.4f) * 0.08f);
        o[0] = {L - 0.32f - fr, Wd, h}; o[1] = {L - fr, Wd - 0.34f, h}; o[2] = {L - fr, -(Wd - 0.34f), h}; o[3] = {L - 0.32f - fr, -Wd, h};
        o[4] = {-L + 0.28f + rr, -Wd, h}; o[5] = {-L + rr, -(Wd - 0.30f), h}; o[6] = {-L + rr, Wd - 0.30f, h}; o[7] = {-L + 0.28f + rr, Wd, h};
    };
    V3 oS[8], oF[8], oW[8], oT[8], oC[8];
    ring(SK, oS); ring(FH, oF); ring(SILL, oW); ring(WT, oT); ring(CR, oC);
    const V3 oR[8] = {{L - 0.8f, 1.06f, RF}, {L - 0.5f, 0.8f, RF}, {L - 0.5f, -0.8f, RF}, {L - 0.8f, -1.06f, RF},
                      {-L + 0.7f, -1.06f, RF}, {-L + 0.42f, -0.8f, RF}, {-L + 0.42f, 0.8f, RF}, {-L + 0.7f, 1.06f, RF}};
    auto wall = [&](const V3* a, const V3* b, int i, Color col) { Q(a[i], a[(i + 1) & 7], b[(i + 1) & 7], b[i], col); };
    auto lid = [&](const V3* o, Color col) {
        Q(o[0], o[1], o[2], o[3], col);
        Q(o[0], o[3], o[4], o[7], col);
        Q(o[7], o[4], o[5], o[6], col);
    };
    lid(oF, floorC);
    lid(oR, body);
    for (int i = 0; i < 8; i++) {
        wall(oC, oR, i, body);
        if (i != 1) wall(oT, oC, i, body);
    }
    // front: mask, wrap-round windscreen, the dark header with the destination display
    for (int i = 0; i < 3; i++) {
        wall(oS, oW, i, body);
        G(oW[i], oW[i + 1], oT[i + 1], oT[i]);
    }
    wall(oT, oC, 1, cBlack);
    // rear: engine cover, corner posts, rear window
    V3 oE[8];
    ring(1.5f, oE);
    for (int i = 4; i < 7; i++) wall(oS, oE, i, body);
    wall(oE, oT, 4, body);
    wall(oE, oT, 6, body);
    G(oE[5], oE[6], oT[6], oT[5]);

    // ---- the sides: skirt panels, wheel arches, door openings; then the window band
    const float uA = -L + 0.28f, uB = L - 0.32f, gA = -L + 0.68f, gB = L - 0.82f;
    auto panel = [&](float v, float a, float b) {
        Q({a, v, SK}, {b, v, SK}, {b, v, 0.50f}, {a, v, 0.50f}, cBlue);
        Q({a, v, 0.50f}, {b, v, 0.50f}, {b, v, 0.55f}, {a, v, 0.55f}, cYellow);
        Q({a, v, 0.55f}, {b, v, 0.55f}, {b, v, SILL}, {a, v, SILL}, body);
    };
    auto arch = [&](float sg, float uc) {
        float v = sg * Wd;
        archPanel(uc, v, wr, RA, RA * 0.95f, SILL, gLod == 0 ? 8 : 5, body, fine() ? sg * 0.1f : 0.0f);
        // the housing the wheel turns in, a box inside the cabin
        bx(uc - 0.64f, uc + 0.64f, std::min(sg * 0.74f, v - sg * 0.01f), std::max(sg * 0.74f, v - sg * 0.01f), FH, SILL - 0.06f, lining, FBOT | (sg > 0 ? FLEFT : FRIGHT));
    };
    auto glassRun = [&](float sg, float a, float b) {   // one pane with a pillar at each end
        float v = sg * Wd;
        G({a, v - sg * 0.012f, SILL}, {b, v - sg * 0.012f, SILL}, {b, v - sg * 0.012f, WT}, {a, v - sg * 0.012f, WT});
        for (float u : {a, b}) {
            if (gLod == 0) bx(u - 0.045f, u + 0.045f, std::min(v, v - sg * 0.06f), std::max(v, v - sg * 0.06f), SILL, WT, pillar, FBOT | FTOP);
            else Q({u - 0.045f, v, SILL}, {u + 0.045f, v, SILL}, {u + 0.045f, v, WT}, {u - 0.045f, v, WT}, pillar);
        }
    };
    auto leaf = [&](float a, float b, float v) {   // one glazed door leaf from a to b in the plane v
        const float t = 0.05f;
        if (gLod >= 1) {
            G({a, v, FH + 0.03f}, {b, v, FH + 0.03f}, {b, v, 2.40f}, {a, v, 2.40f});
            for (float u : {a, b - t}) Q({u, v - 0.004f, FH + 0.03f}, {u + t, v - 0.004f, FH + 0.03f}, {u + t, v - 0.004f, 2.40f}, {u, v - 0.004f, 2.40f}, pillar);
            return;
        }
        bx(a, a + t, v - 0.02f, v + 0.02f, FH + 0.03f, 2.40f, pillar);
        bx(b - t, b, v - 0.02f, v + 0.02f, FH + 0.03f, 2.40f, pillar);
        for (float h : {FH + 0.03f, 1.06f, 2.33f}) bx(a + t, b - t, v - 0.02f, v + 0.02f, h, h + 0.07f, pillar, FBACK | FFRONT);
        G({a + t, v, FH + 0.10f}, {b - t, v, FH + 0.10f}, {b - t, v, 1.06f}, {a + t, v, 1.06f});
        G({a + t, v, 1.13f}, {b - t, v, 1.13f}, {b - t, v, 2.33f}, {a + t, v, 2.33f});
        bx((a + b) * 0.5f - 0.02f, (a + b) * 0.5f + 0.02f, v + 0.02f, v + 0.06f, 1.2f, 1.9f, cYellow);   // grab handle inside
    };
    for (float sg : {-1.0f, 1.0f}) {
        float v = sg * Wd;
        panel(v, uA, axR - RA);
        arch(sg, axR);
        arch(sg, axF);
        panel(v, axF + RA, uB);
        Q({uA, v, SILL}, {gA, v, SILL}, {gA, v, WT}, oT[sg > 0 ? 7 : 4], body);   // the solid corners of the window band
        Q({gB, v, SILL}, {uB, v, SILL}, oT[sg > 0 ? 0 : 3], {gB, v, WT}, body);
        if (sg > 0) {
            panel(v, axR + RA, axF - RA);
            const float cut[10] = {gA, -4.6f, -3.3f, -1.95f, -0.65f, 0.65f, 1.95f, 3.3f, 4.6f, gB};
            for (int i = 0; i < 9; i++) glassRun(sg, cut[i], cut[i + 1]);
            continue;
        }
        float at = axR + RA;
        for (int d = 2; d >= 0; d--) {   // right side: the three double doors, from the rear one forwards
            float a = doorU[d] - 0.70f, b = doorU[d] + 0.70f;
            panel(v, at, a);
            Q({a, v, SK}, {b, v, SK}, {b, v, FH}, {a, v, FH}, pillar);                 // the sill under the doorway
            Q({a, v, 2.40f}, {b, v, 2.40f}, {b, v, WT}, {a, v, WT}, pillar);           // ... and the header over it
            bx(a, b, v, v + 0.09f, FH, FH + 0.012f, cYellow, FBOT);                    // the yellow edge of the floor
            float open = doorsOpen ? 0.71f : 0.0f, vl = doorsOpen ? v - 0.085f : v;
            leaf(a - open, doorU[d] - 0.005f - open, vl);
            leaf(doorU[d] + 0.005f + open, b + open, vl);
            if (fine()) bxc(doorU[d], v - 0.02f, 0.12f, 0.04f, 2.47f, 2.53f, doorsOpen ? cAmberOn : cAmberOff);   // door warning lamp
            at = b;
        }
        panel(v, at, axF - RA);
        const float cut[10] = {gA, -4.6f, -3.2f, -1.8f, -0.7f, 0.7f, 1.8f, 3.2f, 4.5f, gB};
        for (int i = 0; i < 9; i++)
            if (i != 2 && i != 4 && i != 6) glassRun(sg, cut[i], cut[i + 1]);
    }

    // ---- outside fittings
    const float nose = L + 0.05f;
    for (int i = 0; i < 3; i++) {   // front bumper round the corners
        V3 a = oS[i], b = oS[i + 1];
        a.u += 0.05f; b.u += 0.05f; a.h = b.h = 0.22f;
        V3 a1 = a, b1 = b;
        a1.h = b1.h = 0.52f;
        Q(a, b, b1, a1, cDark);
        Q(a1, b1, {oS[i + 1].u, oS[i + 1].v, 0.52f}, {oS[i].u, oS[i].v, 0.52f}, cDark);
    }
    for (int i = 4; i < 7; i++) {   // rear bumper
        V3 a = oS[i], b = oS[i + 1];
        a.u -= 0.05f; b.u -= 0.05f; a.h = b.h = 0.22f;
        V3 a1 = a, b1 = b;
        a1.h = b1.h = 0.50f;
        Q(a, b, b1, a1, cDark);
        Q(a1, b1, {oS[i + 1].u, oS[i + 1].v, 0.50f}, {oS[i].u, oS[i].v, 0.50f}, cDark);
    }
    for (float sg : {-1.0f, 1.0f}) {   // lamps
        bx(L, L + 0.02f, sg * 0.62f - 0.13f, sg * 0.62f + 0.13f, 0.62f, 0.78f, st.lights ? cHeadOn : cHeadOff, FBACK);
        bx(L, L + 0.02f, sg * 0.88f - 0.09f, sg * 0.88f + 0.09f, 0.62f, 0.78f, st.lights ? cHeadOn : cHeadOff, FBACK);
        bx(-L - 0.02f, -L, sg * 0.9f - 0.07f, sg * 0.9f + 0.07f, 0.95f, 1.2f, st.brake ? cTailOn : st.lights ? cTailDim : cTailOff, FFRONT);
        bx(-L - 0.02f, -L, sg * 0.9f - 0.07f, sg * 0.9f + 0.07f, 1.22f, 1.34f, cAmberOff, FFRONT);
        bx(-L - 0.02f, -L, sg * 0.9f - 0.07f, sg * 0.9f + 0.07f, 0.8f, 0.93f, cHeadOff, FFRONT);
    }
    // roof: two air-conditioning units, hatches, the beacon
    for (float u0 : {1.7f, -4.5f}) {
        prismU({{-0.86f, RF}, {0.86f, RF}, {0.86f, RF + 0.2f}, {0.7f, RF + 0.29f}, {-0.7f, RF + 0.29f}, {-0.86f, RF + 0.2f}}, u0, u0 + 2.3f, K(214, 217, 221, MAT_PAINT));
        if (fine())
            for (float du : {0.6f, 1.7f}) {
                cylV(u0 + du, 0, RF + 0.29f, RF + 0.31f, 0.34f, 12, cDark);
                cylV(u0 + du, 0, RF + 0.31f, RF + 0.33f, 0.1f, 8, cGrey);
            }
    }
    beacon(5.3f, 0.8f, RF, st);
    for (float sg : {-1.0f, 1.0f}) mirror({L - 0.3f, sg * Wd, 2.62f}, {L + 0.3f, sg * (Wd + 0.22f), 2.42f}, 0.2f, 0.5f);

    if (fine()) {
        for (float u : {0.2f, -1.4f}) bxc(u, 0, 0.8f, 0.62f, RF, RF + 0.05f, K(206, 209, 214, MAT_PAINT), FBOT);
        bx(4.0f, 4.03f, -0.4f, -0.37f, RF, RF + 0.5f, cDark, FBOT);   // radio aerial
        // lettering: the operator on the cant rail, the fleet number on the flanks, the rear and the roof
        FleetNo fleet('B', st.seed);
        const char* no = fleet.s;
        textC("AERODROME", {0, Wd + 0.012f, 2.6f}, {-1, 0, 0}, {0, 0, 1}, 0.036f, cBlue);
        textC("AERODROME", {0, -Wd - 0.012f, 2.6f}, {1, 0, 0}, {0, 0, 1}, 0.036f, cBlue);
        textC(no, {5.42f, Wd + 0.012f, 0.82f}, {-1, 0, 0}, {0, 0, 1}, 0.045f, cBlue);
        textC(no, {5.42f, -Wd - 0.012f, 0.82f}, {1, 0, 0}, {0, 0, 1}, 0.045f, cBlue);
        textC(no, {-L - 0.012f, -0.55f, 1.25f}, {0, -1, 0}, {0, 0, 1}, 0.045f, cBlue);
        textC(no, {-0.6f, 0, RF + 0.012f}, {0, -1, 0}, {1, 0, 0}, 0.2f, cBlue);
        // destination display, number plates, grilles
        textC("TERMINAL", {oT[1].u - 0.002f, 0, 2.6f}, {0, 1, 0}, {-0.1f, 0, 0.995f}, 0.034f, cAmberOn);
        plate({nose, 0, 0.37f}, {0, 1, 0}, {1, 0, 0}, fleet.reg, cWhite);
        plate({-nose, 0, 0.36f}, {0, -1, 0}, {-1, 0, 0}, fleet.reg, cYellow);
        bx(L, L + 0.012f, -0.42f, 0.42f, 0.6f, 0.78f, cBlack, FBACK);
        for (int k = 0; k < 5; k++) bx(-L - 0.012f, -L, -0.7f, 0.7f, 0.58f + k * 0.085f, 0.63f + k * 0.085f, cBlack, FFRONT);   // engine louvres
        stripes({-L - 0.062f, 1.0f, 0.26f}, {0, -1, 0}, {0, 0, 1}, 2.0f, 0.18f, 0.3f, 1.0f, cRed, cWhite);
        bx(oT[5].u - 0.02f, oT[5].u, -0.3f, 0.3f, 2.5f, 2.56f, st.brake ? cTailOn : cTailOff, FFRONT);   // high brake lamp
        // wipers, resting on the windscreen
        for (float sg : {-1.0f, 1.0f}) beam({L + 0.012f, sg * 0.3f, SILL + 0.03f}, {L - 0.07f, sg * 0.3f + 0.55f, SILL + 0.75f}, 0.03f, 0.02f, cBlack);
        for (float u : {-5.2f, -1.2f, 1.3f, 5.0f})   // side marker lamps
            for (float sg : {-1.0f, 1.0f}) bxc(u, sg * (Wd + 0.008f), 0.1f, 0.016f, 0.6f, 0.65f, cAmberOff, FBOT | FTOP);
    }

    // ---- inside
    if (gShadow) return;
    if (fine()) {
        // the driver's place on the left, a low partition and a pane behind it
        bx(5.55f, 5.95f, -1.15f, 1.15f, FH, 1.05f, cDark, FBOT);
        bx(4.82f, 4.86f, 0.12f, Wd - 0.02f, FH, 1.2f, lining, FBOT);
        G({4.84f, 0.12f, 1.2f}, {4.84f, Wd - 0.02f, 1.2f}, {4.84f, Wd - 0.02f, 2.0f}, {4.84f, 0.12f, 2.0f});
        seat(5.15f, 0.72f, FH + 0.12f, cDark);
        steeringWheel(5.58f, 0.72f, 1.12f, 0.24f, 0.5f);
        driver(5.15f, 0.72f, FH + 0.12f, st);
        // seats: a bench across the back, pairs on the rear wheel housings, tip-up rows along the left wall
        for (int i = 0; i < 5; i++) seat(-5.5f, -1.0f + i * 0.5f, FH + 0.2f, cloth);
        for (float sg : {-1.0f, 1.0f})
            for (float u : {-4.25f, -3.55f}) seat(u, sg * 1.04f, SILL - 0.42f, cloth);
        for (float u0 : {-2.6f, 1.2f})
            for (int i = 0; i < 3; i++) {
                Sub s(u0 + i * 0.5f, 0.96f, -kPi * 0.5f);
                seat(0, 0, FH, cloth);
            }
        { Sub s(4.1f, -1.04f, kPi); seat(0, 0, SILL - 0.42f, cloth); }
        { Sub s(4.6f, -1.04f, kPi); seat(0, 0, SILL - 0.42f, cloth); }
        // stanchions at the doors and down the middle, a grab rail under the roof on each side
        for (int d = 0; d < 3; d++)
            for (float e : {-0.76f, 0.76f}) beam({doorU[d] + e, -Wd + 0.12f, FH}, {doorU[d] + e, -Wd + 0.12f, RF - 0.02f}, 0.04f, 0.04f, cYellow);
        for (float u : {-3.4f, -1.25f, 1.25f, 3.5f}) beam({u, 0.05f, FH}, {u, 0.05f, RF - 0.02f}, 0.04f, 0.04f, cYellow);
        for (float sg : {-1.0f, 1.0f}) beam({-5.0f, sg * 0.62f, 2.02f}, {4.7f, sg * 0.62f, 2.02f}, 0.035f, 0.035f, cYellow);
    } else {
        bx(5.55f, 5.95f, -1.15f, 1.15f, FH, 1.05f, cDark, FBOT);
        driver(5.15f, 0.72f, FH + 0.12f, st);
    }
    // the passengers stand between the doors: places on a loose grid, taken in a scattered order
    int n = std::max(0, std::min(aboard, 40));
    for (int k = 0, placed = 0; k < 44 && placed < n; k++) {
        int slot = (k * 17 + (int)(st.seed % 44)) % 44, col = slot / 4, row = slot % 4;
        unsigned h = hash32(st.seed * 977u + (unsigned)slot);
        float u = -3.15f + col * 0.64f + (hash01(h) - 0.5f) * 0.16f, v = -0.86f + row * 0.48f + (hash01(h + 1) - 0.5f) * 0.12f;
        standee(u, v, FH, h);
        placed++;
    }
}

// ---------------------------------------------------------------- refueller

void drawFuelTruck3D(Vec2 c, float rot, float fill, bool pumping, const VehState& st) {
    Build build(c, rot, st.camDist);
    const float wr = 0.48f, axF = 3.75f, axR1 = -1.75f, axR2 = -3.05f;
    const float TH = 2.04f, RV = 1.17f, RH = 0.86f, tA = -4.42f, tB = 2.72f, top = TH + RH;                      // the tank: axis height, half axes, ends
    const float cb = 3.02f, cf = 4.76f, cw = 1.2f, cFloor = 1.08f, waist = 1.74f, cTop = 2.8f, wsTop = 4.5f;    // the cab
    const Color frame = cDark, band = cRed, grate = K(92, 96, 102, MAT_METAL), locker = K(226, 228, 232, MAT_PAINT);
    const V3 tc = {0, 0, TH}, tax = {1, 0, 0}, te1 = {0, RV, 0}, te2 = {0, 0, RH};
    fill = std::max(0.0f, std::min(1.0f, fill));
    if (gLod >= 2) {   // far off: chassis, cab, the tank as an eight-sided tube with its red band
        bx(-4.7f, 4.85f, -1.1f, 1.1f, 0.45f, 1.05f, frame, FBOT);
        bx(cb, cf, -cw, cw, 1.0f, cTop + 0.08f, cWhite, FBOT);
        bx(cb + 0.3f, cf + 0.03f, -cw - 0.02f, cw + 0.02f, waist, cTop - 0.1f, cGlassFar, FBACK | FBOT | FTOP);
        const float x[4] = {tA, tA, tB, tB}, rho[4] = {0, 1, 1, 0};
        const Color col[3] = {cWhite, cWhite, cWhite};
        lathe(tc, tax, te1, te2, x, rho, col, 4, 8);
        if (gLod == 2)
            for (float sg : {-1.0f, 1.0f}) {
                float v = sg * (RV + 0.03f);
                Q({tA + 0.3f, v, TH - 0.27f}, {tB - 0.3f, v, TH - 0.27f}, {tB - 0.3f, v, TH + 0.05f}, {tA + 0.3f, v, TH + 0.05f}, band);
                for (float u : {axF, axR1, axR2}) wheel(u, sg * 1.04f, wr, 0.3f, sg, 0, 0, cWhite);
            }
        beacon(3.8f, 0.7f, cTop + 0.09f, st);
        return;
    }
    float spin = st.roll / wr;

    // ---- chassis and running gear
    for (float sg : {-1.0f, 1.0f}) {
        bx(-4.62f, 3.1f, sg * 0.44f - 0.05f, sg * 0.44f + 0.05f, 0.7f, 0.94f, frame);
        wheel(axF, sg * 1.04f, wr, 0.3f, sg, st.steer, spin, cWhite);
        twinWheel(axR1, sg * 1.05f, wr, 0.27f, sg, spin, cWhite);
        twinWheel(axR2, sg * 1.05f, wr, 0.27f, sg, spin, cWhite);
        // the mudguard over the pair of rear axles, the mud flap behind them, the under-run rails ahead of them
        prismV({{axR2 - 0.66f, 0.62f}, {axR2 - 0.5f, 1.06f}, {axR1 + 0.5f, 1.06f}, {axR1 + 0.66f, 0.62f}}, sg * 0.58f, sg * 1.21f, cBlack, false, false);
        Q({axR2 - 0.7f, sg * 0.6f, 0.14f}, {axR2 - 0.7f, sg * 1.2f, 0.14f}, {axR2 - 0.66f, sg * 1.2f, 0.66f}, {axR2 - 0.66f, sg * 0.6f, 0.66f}, cBlack);
        for (float h : {0.5f, 0.78f}) beam({axR1 + 0.72f, sg * 1.17f, h}, {0.2f, sg * 1.17f, h}, 0.04f, 0.08f, cSteel, true);
        for (float u : {axR1 + 0.9f, 0.05f}) beam({u, sg * 1.13f, 0.46f}, {u, sg * 1.13f, 0.94f}, 0.05f, 0.05f, frame);
    }
    for (float u : {axF, axR1, axR2}) cyl({u, -0.9f, wr}, {u, 0.9f, wr}, 0.08f, 0.08f, 6, frame, 0);
    for (float u : {-3.9f, -0.6f, 2.3f}) bx(u - 0.08f, u + 0.08f, -0.8f, 0.8f, 0.94f, 1.36f, frame, FBOT);   // the saddles the tank lies in
    bx(-4.78f, -4.62f, -1.2f, 1.2f, 0.62f, 0.98f, frame);                                                  // rear cross member with the lamps
    bx(-4.86f, -4.76f, -1.2f, 1.2f, 0.4f, 0.56f, cWhite);                                                  // under-run bar
    for (float sg : {-1.0f, 1.0f}) bx(-4.8f, -4.62f, sg * 0.5f - 0.04f, sg * 0.5f + 0.04f, 0.5f, 0.64f, frame, FTOP);
    cyl({1.0f, -0.92f, 0.62f}, {2.5f, -0.92f, 0.62f}, 0.27f, 0.27f, 10, cSteel);                           // the truck's own diesel tank

    // ---- the tank: an oval tube with dished ends, stiffening rings, the red band along each flank
    {
        const float x[6] = {tA, tA + 0.08f, tA + 0.26f, tB - 0.26f, tB - 0.08f, tB}, rho[6] = {0, 0.66f, 1, 1, 0.66f, 0};
        const Color col[5] = {cWhite, cWhite, cWhite, cWhite, cWhite};
        lathe(tc, tax, te1, te2, x, rho, col, 6, gLod == 0 ? 20 : 12);
    }
    auto flank = [&](float sg, float a0, float a1, float u0, float u1, Color col) {   // a ribbon along the tank between two angles from its middle line
        float m = (a0 + a1) * 0.5f, k = 0.014f;
        const float a[3] = {a0, m, a1};
        for (int i = 0; i < 2; i++) {
            float v0 = sg * (RV + k) * cosf(a[i]), h0 = TH + (RH + k) * sinf(a[i]), v1 = sg * (RV + k) * cosf(a[i + 1]), h1 = TH + (RH + k) * sinf(a[i + 1]);
            Q({u0, v0, h0}, {u1, v0, h0}, {u1, v1, h1}, {u0, v1, h1}, col);
        }
    };
    for (float sg : {-1.0f, 1.0f}) flank(sg, -0.32f, 0.0f, tA + 0.3f, tB - 0.3f, band);
    bx(tA + 0.5f, tB - 0.35f, -0.36f, 0.36f, top - 0.03f, top + 0.03f, grate);   // catwalk
    for (float u : {-3.1f, -0.9f, 1.3f}) cylV(u, 0, top + 0.03f, top + 0.15f, 0.3f, gLod == 0 ? 12 : 8, cSteel);   // manholes
    {   // The handrail of the catwalk stands up while the truck pumps; on the road it lies folded on the tank.
        float u0 = tA + 0.6f, u1 = tB - 0.45f;
        if (pumping) {
            for (int i = 0; i <= 4; i++) beam({u0 + (u1 - u0) * i / 4, 0.4f, top}, {u0 + (u1 - u0) * i / 4, 0.4f, top + 0.8f}, 0.035f, 0.035f, cYellow);
            beam({u0, 0.4f, top + 0.8f}, {u1, 0.4f, top + 0.8f}, 0.035f, 0.035f, cYellow);
            beam({u0, 0.4f, top + 0.42f}, {u1, 0.4f, top + 0.42f}, 0.03f, 0.03f, cYellow);
        } else
            for (float v : {0.4f, 0.47f}) beam({u0, v, top + 0.05f}, {u1, v, top + 0.05f}, 0.035f, 0.035f, cYellow);
    }
    // rear: the ladder to the catwalk and the sight gauge that shows how full the tank is
    for (float v : {-0.62f, -0.22f}) {
        beam({tA - 0.07f, v, 0.98f}, {tA - 0.07f, v, top + 0.05f}, 0.04f, 0.04f, cSteel);
        beam({tA - 0.07f, v, top + 0.05f}, {tA + 0.55f, v, top + 0.05f}, 0.04f, 0.04f, cSteel);
    }
    for (int i = 0; i < 7; i++) beam({tA - 0.07f, -0.62f, 1.1f + i * 0.28f}, {tA - 0.07f, -0.22f, 1.1f + i * 0.28f}, 0.03f, 0.03f, cSteel);
    {
        float gl = 1.3f + 1.45f * fill;
        cylV(tA - 0.07f, 0.42f, 1.3f, gl, 0.045f, 6, K(236, 160, 30, MAT_PAINT), 0);
        cylV(tA - 0.07f, 0.42f, gl, 2.75f, 0.045f, 6, K(210, 220, 226, MAT_GLASS), 0);
        for (float h : {1.24f, 2.75f}) bx(tA - 0.13f, tA + 0.1f, 0.36f, 0.48f, h, h + 0.06f, cSteel);
    }

    // ---- cab: floor, back wall, roof, the panels under the glass; then the glass
    bx(cb, cf, -cw, cw, cFloor - 0.08f, cFloor, cWhite);
    bx(cb, cb + 0.05f, -cw, cw, cFloor, cTop, cWhite, FBOT);
    bx(cb, wsTop + 0.05f, -cw, cw, cTop, cTop + 0.09f, cWhite);
    Q({cf, -cw, 0.62f}, {cf, cw, 0.62f}, {cf + 0.02f, cw, waist}, {cf + 0.02f, -cw, waist}, cWhite);
    G({cf + 0.02f, -cw + 0.07f, waist}, {cf + 0.02f, cw - 0.07f, waist}, {wsTop, cw - 0.07f, cTop}, {wsTop, -cw + 0.07f, cTop});
    bx(cf - 0.1f, cf + 0.14f, -cw, cw, 0.38f, 0.76f, K(58, 60, 66));   // bumper
    for (float sg : {-1.0f, 1.0f}) {
        float v = sg * cw;
        Q({cb, v, 0.62f}, {axF - 0.58f, v, 0.62f}, {axF - 0.58f, v, waist}, {cb, v, waist}, cWhite);
        archPanel(axF, v, wr, 0.58f, 0.54f, waist, gLod == 0 ? 8 : 5, cWhite, fine() ? sg * 0.14f : 0.0f);
        Q({axF + 0.58f, v, 0.62f}, {cf, v, 0.62f}, {cf + 0.02f, v, waist}, {axF + 0.58f, v, waist}, cWhite);
        Q({cb, v, waist}, {cb + 0.14f, v, waist}, {cb + 0.14f, v, cTop}, {cb, v, cTop}, cWhite);
        beam({cf + 0.02f, sg * (cw - 0.035f), waist}, {wsTop, sg * (cw - 0.035f), cTop}, 0.07f, 0.07f, cWhite);
        G({cb + 0.14f, v - sg * 0.01f, waist}, {cf - 0.02f, v - sg * 0.01f, waist}, {wsTop - 0.03f, v - sg * 0.01f, cTop}, {cb + 0.14f, v - sg * 0.01f, cTop});
        mirror({cf - 0.1f, v, 2.5f}, {cf + 0.16f, sg * (cw + 0.3f), 2.5f}, 0.2f, 0.62f);
        Q({cb + 0.02f, sg * (cw + 0.012f), 1.14f}, {cf, sg * (cw + 0.012f), 1.14f}, {cf, sg * (cw + 0.012f), 1.34f}, {cb + 0.02f, sg * (cw + 0.012f), 1.34f}, band);
        // lamps: head lamp and indicator in the bumper, the cluster on the rear cross member
        bx(cf + 0.14f, cf + 0.16f, sg * 0.86f - 0.16f, sg * 0.86f + 0.16f, 0.5f, 0.68f, st.lights ? cHeadOn : cHeadOff, FBACK);
        bx(cf + 0.14f, cf + 0.16f, sg * 1.11f - 0.06f, sg * 1.11f + 0.06f, 0.5f, 0.68f, cAmberOff, FBACK);
        bx(-4.8f, -4.78f, sg * 0.98f - 0.14f, sg * 0.98f + 0.14f, 0.72f, 0.9f, st.brake ? cTailOn : st.lights ? cTailDim : cTailOff, FFRONT);
        bx(-4.8f, -4.78f, sg * 0.74f - 0.07f, sg * 0.74f + 0.07f, 0.72f, 0.9f, cAmberOff, FFRONT);
        // fire extinguisher on its shelf behind the cab
        bx(2.76f, 2.98f, std::min(sg * 0.9f, sg * 1.16f), std::max(sg * 0.9f, sg * 1.16f), 0.94f, 1.0f, frame);
        cylV(2.87f, sg * 1.03f, 1.0f, 1.46f, 0.085f, 8, cRed);
        cylV(2.87f, sg * 1.03f, 1.46f, 1.56f, 0.03f, 6, cBlack);
    }
    bx(wsTop - 0.02f, cf + 0.06f, -cw + 0.04f, cw - 0.04f, cTop - 0.02f, cTop + 0.04f, cBlack);   // sun visor
    beacon(3.8f, 0.7f, cTop + 0.09f, st);
    beacon(3.8f, -0.7f, cTop + 0.09f, st);

    // ---- the pump cabinet on the left flank: hose reel and meters behind a flap that swings up; a plain locker on the right
    const float k0 = 0.25f, k1 = 2.25f, kb = 0.62f, kv = 1.2f, kh0 = 0.52f, kh1 = 1.5f;
    bx(k0, k1, kb, kv, kh0, kh1, locker, pumping ? FLEFT : 0);
    bx(k0, k1, -kv, -0.66f, 0.98f, kh1 - 0.2f, locker);
    cyl({2.42f, 1.0f, 0.76f}, {2.42f, 1.18f, 0.76f}, 0.15f, 0.15f, 10, cYellow);   // bonding cable reel
    if (pumping) {
        Q({k0, kv, kh1}, {k1, kv, kh1}, {k1, kv + 0.6f, kh1 + 0.32f}, {k0, kv + 0.6f, kh1 + 0.32f}, locker);
        for (float u : {k0 + 0.04f, k1 - 0.04f}) beam({u, kv - 0.02f, kh1 - 0.45f}, {u, kv + 0.46f, kh1 + 0.24f}, 0.025f, 0.025f, cChrome);
        Q({k0, kb + 0.012f, kh0}, {k1, kb + 0.012f, kh0}, {k1, kb + 0.012f, kh1}, {k0, kb + 0.012f, kh1}, K(64, 68, 76));
        // the reel with the hose wound on it, its axle across the truck
        cyl({0.8f, kb + 0.1f, 1.0f}, {0.8f, kv - 0.12f, 1.0f}, 0.3f, 0.3f, 12, cTyre, 0);
        for (float v : {kb + 0.08f, kv - 0.12f}) cyl({0.8f, v, 1.0f}, {0.8f, v + 0.025f, 1.0f}, 0.4f, 0.4f, 12, cRed);
        cyl({0.8f, kv - 0.1f, 1.0f}, {0.8f, kv - 0.06f, 1.0f}, 0.08f, 0.08f, 8, cChrome);
        // the meter panel: lit counter, the level of the tank as a bar, gauges, valves, the stop button
        bx(1.32f, 2.17f, kb + 0.02f, kb + 0.1f, 0.6f, 1.44f, K(196, 200, 206, MAT_METAL));
        bx(1.4f, 1.84f, kb + 0.1f, kb + 0.115f, 1.2f, 1.36f, K(110, 255, 150, MAT_EMISSIVE), FRIGHT);
        bx(1.95f, 2.09f, kb + 0.1f, kb + 0.11f, 0.7f, 1.36f, cBlack, FRIGHT);
        bx(1.97f, 2.07f, kb + 0.11f, kb + 0.118f, 0.72f, 0.72f + 0.62f * fill, cAmberOn, FRIGHT);
        if (fine()) {
            for (float u : {1.5f, 1.74f}) {
                cyl({u, kb + 0.1f, 1.02f}, {u, kb + 0.13f, 1.02f}, 0.09f, 0.09f, 10, cWhite);
                beam({u, kb + 0.135f, 1.02f}, {u + 0.05f, kb + 0.135f, 1.08f}, 0.012f, 0.004f, cRed);
                cyl({u, kb + 0.1f, 0.78f}, {u, kb + 0.2f, 0.78f}, 0.025f, 0.025f, 6, cSteel);
                cyl({u, kb + 0.2f, 0.78f}, {u, kb + 0.22f, 0.78f}, 0.08f, 0.08f, 8, cRed);
            }
            cyl({1.4f, kb + 0.1f, 0.68f}, {1.4f, kb + 0.16f, 0.68f}, 0.04f, 0.04f, 8, cRed);
            cyl({1.1f, kb + 0.1f, 0.62f}, {1.1f, kv - 0.1f, 0.62f}, 0.07f, 0.05f, 8, cChrome);   // the coupling in its holder
            // the bonding cable, run out over the ground towards the aircraft
            beam({2.42f, 1.19f, 0.66f}, {2.6f, 1.9f, 0.03f}, 0.02f, 0.02f, cDark);
            beam({2.6f, 1.9f, 0.03f}, {2.9f, 3.4f, 0.03f}, 0.02f, 0.02f, cDark);
        }
    }

    if (fine()) {
        FleetNo fleet('F', st.seed);
        for (float u : {-2.05f, 0.35f}) {   // stiffening rings
            const float x[4] = {u - 0.03f, u - 0.03f, u + 0.03f, u + 0.03f}, rho[4] = {1, 1.012f, 1.012f, 1};
            const Color col[3] = {cChrome, cChrome, cChrome};
            lathe(tc, tax, te1, te2, x, rho, col, 4, 20);
        }
        for (float u : {-3.1f, -0.9f, 1.3f}) {
            cylV(u, 0, top + 0.15f, top + 0.19f, 0.2f, 10, K(120, 124, 130, MAT_METAL));
            cylV(u + 0.42f, 0.18f, top + 0.03f, top + 0.2f, 0.05f, 6, cSteel);   // vent
        }
        for (float sg : {-1.0f, 1.0f}) {
            float v = sg * (cw + 0.012f);
            V3 rt = {-sg, 0, 0};
            flank(sg, 0.04f, 0.09f, tA + 0.3f, tB - 0.3f, cYellow);
            // "JET A-1" on the shoulder of the tank, laid on the slope there
            const float a = 0.42f;
            V3 n = unit3({0, sg * RH * cosf(a), RV * sinf(a)}), up = unit3({0, -sg * RV * sinf(a), RH * cosf(a)});
            textC("JET A-1", V3{-1.0f, sg * RV * cosf(a), TH + RH * sinf(a)} + n * 0.035f, rt, up, 0.07f, band);
            // the flammable-liquid diamond
            float dv = sg * (RV + 0.022f);
            Q({-3.75f, dv, TH - 0.14f}, {-3.55f, dv, TH - 0.34f}, {-3.35f, dv, TH - 0.14f}, {-3.55f, dv, TH + 0.06f}, cWhite);
            Q({-3.72f, dv + sg * 0.004f, TH - 0.14f}, {-3.55f, dv + sg * 0.004f, TH - 0.31f}, {-3.38f, dv + sg * 0.004f, TH - 0.14f}, {-3.55f, dv + sg * 0.004f, TH + 0.03f}, cRed);
            // fleet number, door seams, handle, the steps up to the cab ahead of the wheel
            textC(fleet.s, {3.75f, v, 1.54f}, rt, {0, 0, 1}, 0.045f, band);
            for (float u : {cb + 0.2f, cf - 0.2f}) Q({u, v, cFloor}, {u + 0.015f, v, cFloor}, {u + 0.015f, v, waist}, {u, v, waist}, cGrey);
            bxc(cb + 0.36f, sg * (cw + 0.015f), 0.14f, 0.03f, 1.6f, 1.64f, cChrome);
            for (float h : {0.5f, 0.8f}) bx(axF + 0.62f, cf - 0.12f, std::min(sg * 1.0f, sg * 1.24f), std::max(sg * 1.0f, sg * 1.24f), h, h + 0.04f, cBlack);
            // locker doors
            float l0 = sg > 0 ? kh0 + 0.04f : 1.02f, l1 = sg > 0 ? kh1 - 0.04f : kh1 - 0.24f, lv = sg * (kv + 0.008f);
            for (float u : {k0 + 0.66f, k0 + 1.33f}) Q({u, lv, l0}, {u + 0.015f, lv, l0}, {u + 0.015f, lv, l1}, {u, lv, l1}, cGrey);
            if (sg < 0 || !pumping) textC("NO SMOKING", {k0 + 1.0f, sg * (kv + 0.012f), sg > 0 ? 1.34f : 1.2f}, rt, {0, 0, 1}, 0.026f, cRed);
        }
        textC(fleet.s, {3.7f, 0, cTop + 0.1f}, {0, -1, 0}, {1, 0, 0}, 0.13f, band);
        // front: grille, wipers, number plate; the orange plate with the numbers of the load at both ends; the striped under-run bar
        bx(cf + 0.02f, cf + 0.04f, -0.72f, 0.72f, 0.98f, 1.5f, cBlack, FBACK);
        for (int i = 0; i < 4; i++) bx(cf + 0.04f, cf + 0.05f, -0.68f, 0.68f, 1.04f + i * 0.11f, 1.08f + i * 0.11f, cChrome, FBACK);
        for (float v0 : {-0.75f, 0.15f}) beam({cf + 0.035f, v0, waist + 0.04f}, {cf - 0.13f, v0 + 0.6f, waist + 0.66f}, 0.03f, 0.02f, cBlack);
        plate({cf + 0.14f, 0.1f, 0.56f}, {0, 1, 0}, {1, 0, 0}, fleet.reg, cWhite);
        plate({-4.78f, -0.1f, 0.82f}, {0, -1, 0}, {-1, 0, 0}, fleet.reg, cYellow);
        for (int e = 0; e < 2; e++) {
            V3 pc = e ? V3{-4.78f, 0.36f, 0.8f} : V3{cf + 0.14f, -0.52f, 0.57f}, rt = {0, e ? -1.0f : 1.0f, 0}, out = {e ? -1.0f : 1.0f, 0, 0}, up = {0, 0, 1};
            V3 a = pc - rt * 0.2f - up * 0.15f + out * 0.006f;
            Q(a, a + rt * 0.4f, a + rt * 0.4f + up * 0.3f, a + up * 0.3f, cOrange);
            textC("30", pc + up * 0.07f + out * 0.012f, rt, up, 0.02f, cBlack);
            textC("1863", pc - up * 0.07f + out * 0.012f, rt, up, 0.02f, cBlack);
        }
        stripes({-4.862f, 1.2f, 0.4f}, {0, -1, 0}, {0, 0, 1}, 2.4f, 0.16f, 0.32f, 1.0f, cRed, cWhite);
        cyl({4.4f, -1.0f, 0.36f}, {4.82f, -1.0f, 0.36f}, 0.05f, 0.05f, 8, cSteel, 2);   // the exhaust ends at the front, away from the fuel
        // cab fittings
        bx(4.3f, cf - 0.02f, -1.1f, 1.1f, cFloor, 1.62f, cDark, FBOT);
        bx(cb + 0.2f, 4.3f, -0.22f, 0.22f, cFloor, 1.36f, cDark, FBOT);
        for (float sg : {-1.0f, 1.0f}) seat(3.62f, sg * 0.62f, cFloor, K(52, 56, 64));
        steeringWheel(4.22f, 0.62f, 1.74f, 0.23f, 0.35f);
    }
    driver(3.62f, 0.62f, cFloor, st);
}

// ---------------------------------------------------------------- pushback tug

void drawPushbackTug3D(Vec2 c, float rot, const VehState& st) {
    Build build(c, rot, st.camDist);
    const float L = 2.5f, Wd = 1.2f, wr = 0.5f, ax = 1.335f, deck = 1.07f, hull = 0.66f;
    const float c0 = -0.2f, c1 = 1.45f, cv0 = 0.0f, cv1 = 1.14f, cWaist = 1.36f, cTop = 1.98f;   // the cab, offset to the left
    const Color body = K(246, 178, 22, MAT_PAINT), post = K(40, 42, 48, MAT_PAINT);
    if (gLod >= 2) {
        bx(-L, L, -Wd, Wd, 0.3f, deck, body, FBOT);
        bx(c0, c1, cv0, cv1, deck, cTop, cGlassFar, FBOT);
        bx(c0 - 0.06f, c1 + 0.06f, cv0 - 0.06f, cv1 + 0.06f, cTop, cTop + 0.08f, cWhite);
        if (gLod == 2) {
            bx(-1.95f, 1.5f, -1.12f, -0.12f, deck, deck + 0.34f, body, FBOT);
            for (float e : {-1.0f, 1.0f})
                for (float sg : {-1.0f, 1.0f}) wheel(e * ax, sg * (Wd - 0.2f), wr, 0.42f, sg, 0, 0, cDark);
        }
        beacon(0.2f, 0.9f, cTop + 0.08f, st);
        return;
    }
    float spin = st.roll / wr;

    // ---- hull: a slab between the wheels, a heavy block at each end, plates over the wheel wells
    bx(-L + 0.5f, L - 0.5f, -hull, hull, 0.3f, deck, body);
    for (float e : {-1.0f, 1.0f}) {   // the two ends are alike: the tug pushes and pulls
        float a = e * (L - 0.55f), b = e * (L - 0.1f), n = e * L;
        prismV({{a, 0.34f}, {b, 0.34f}, {n, 0.48f}, {n, 0.9f}, {b - e * 0.06f, deck}, {a, deck}}, -Wd, Wd, body);
        // the tow coupling: two lugs and the pin through them
        for (float h : {0.5f, 0.68f}) bx(std::min(n, n + e * 0.22f), std::max(n, n + e * 0.22f), -0.13f, 0.13f, h, h + 0.05f, cDark);
        cylV(n + e * 0.12f, 0, 0.44f, 0.82f, 0.03f, 6, cChrome);
        for (float sg : {-1.0f, 1.0f}) {
            bx(std::min(e * 0.72f, a), std::max(e * 0.72f, a), std::min(sg * hull, sg * Wd), std::max(sg * hull, sg * Wd), deck - 0.05f, deck, body);
            wheel(e * ax, sg * (Wd - 0.22f), wr, 0.42f, sg, e > 0 ? st.steer : -st.steer * 0.6f, spin, K(60, 62, 68, MAT_PAINT));
            // lamps in the face of the block: white ahead, red behind
            Color lampC = e > 0 ? (st.lights ? cHeadOn : cHeadOff) : (st.brake ? cTailOn : st.lights ? cTailDim : cTailOff);
            bx(std::min(n, n + e * 0.015f), std::max(n, n + e * 0.015f), sg * 0.92f - 0.11f, sg * 0.92f + 0.11f, 0.62f, 0.76f, lampC, e > 0 ? FBACK : FFRONT);
        }
        if (fine()) stripes({n + e * 0.012f, e > 0 ? -0.7f : 0.7f, 0.5f}, {0, e, 0}, {0, 0, 1}, 1.4f, 0.1f, 0.24f, 1.0f, cBlack, body);
    }
    cyl({ax, -0.8f, wr}, {ax, 0.8f, wr}, 0.1f, 0.1f, 6, cDark, 0);
    cyl({-ax, -0.8f, wr}, {-ax, 0.8f, wr}, 0.1f, 0.1f, 6, cDark, 0);
    for (float sg : {-1.0f, 1.0f}) {   // the pods between the wheels, with a step cut into each
        float v0 = std::min(sg * hull, sg * Wd), v1 = std::max(sg * hull, sg * Wd);
        bx(-0.72f, 0.72f, v0, v1, 0.34f, deck, body);
        if (!fine()) continue;
        bx(-0.3f, 0.3f, std::min(sg * Wd, sg * (Wd + 0.012f)), std::max(sg * Wd, sg * (Wd + 0.012f)), 0.5f, 0.74f, cBlack, sg > 0 ? FRIGHT : FLEFT);
        bx(-0.3f, 0.3f, std::min(sg * (Wd - 0.1f), sg * (Wd + 0.06f)), std::max(sg * (Wd - 0.1f), sg * (Wd + 0.06f)), 0.5f, 0.53f, cSteel);
    }

    // ---- engine cover along the right side, the lower deck behind the cab, exhaust stack
    bx(-1.95f, 1.5f, -1.12f, -0.12f, deck, deck + 0.34f, body, FBOT);
    bx(-1.95f, c0, -0.12f, 1.12f, deck, deck + 0.16f, body, FBOT);
    cylV(-1.55f, -0.62f, deck + 0.34f, 1.95f, 0.055f, 8, cSteel, 0);
    cyl({-1.55f, -0.62f, 1.95f}, {-1.62f, -0.62f, 2.04f}, 0.06f, 0.06f, 8, cSteel, 2);
    cylV(-0.6f, -0.62f, deck + 0.34f, deck + 0.52f, 0.14f, 10, cDark);   // air cleaner
    // hand rail along the left edge of the rear deck
    for (float u : {-1.85f, -1.1f, -0.35f}) beam({u, 1.06f, deck + 0.16f}, {u, 1.06f, deck + 0.7f}, 0.035f, 0.035f, cBlack);
    beam({-1.85f, 1.06f, deck + 0.7f}, {-0.35f, 1.06f, deck + 0.7f}, 0.035f, 0.035f, cBlack);

    // ---- the cab: a low band of sheet, glass all round on four posts, a flat roof
    bx(c0, c1, cv0, cv1, deck, cWaist, body, FBOT | FTOP);
    for (float u : {c0 + 0.03f, c1 - 0.03f})
        for (float v : {cv0 + 0.03f, cv1 - 0.03f}) beam({u, v, cWaist}, {u, v, cTop}, 0.06f, 0.06f, post);
    G({c1, cv0 + 0.06f, cWaist}, {c1, cv1 - 0.06f, cWaist}, {c1, cv1 - 0.06f, cTop}, {c1, cv0 + 0.06f, cTop});
    G({c0, cv0 + 0.06f, cWaist}, {c0, cv1 - 0.06f, cWaist}, {c0, cv1 - 0.06f, cTop}, {c0, cv0 + 0.06f, cTop});
    G({c0 + 0.06f, cv0, cWaist}, {c1 - 0.06f, cv0, cWaist}, {c1 - 0.06f, cv0, cTop}, {c0 + 0.06f, cv0, cTop});
    G({c0 + 0.06f, cv1, cWaist}, {c1 - 0.06f, cv1, cWaist}, {c1 - 0.06f, cv1, cTop}, {c0 + 0.06f, cv1, cTop});
    bx(c0 - 0.06f, c1 + 0.06f, cv0 - 0.06f, cv1 + 0.06f, cTop, cTop + 0.08f, cWhite);
    beacon(0.2f, 0.9f, cTop + 0.08f, st);
    mirror({c1 - 0.05f, cv1, cTop - 0.1f}, {c1 + 0.2f, cv1 + 0.22f, cTop - 0.1f}, 0.16f, 0.36f);
    for (float e : {-1.0f, 1.0f}) {   // work lamps under the roof edge, both ways
        float u = e > 0 ? c1 + 0.06f : c0 - 0.06f;
        for (float v : {cv0 + 0.2f, cv1 - 0.2f}) bx(std::min(u, u + e * 0.05f), std::max(u, u + e * 0.05f), v - 0.07f, v + 0.07f, cTop - 0.02f, cTop + 0.07f, st.lights ? cHeadOn : cHeadOff);
    }
    if (fine()) {
        FleetNo fleet('T', st.seed);
        bx(1.12f, c1 - 0.02f, cv0 + 0.04f, cv1 - 0.04f, deck, cWaist - 0.02f, cDark, FBOT);   // dashboard
        seat(0.35f, 0.57f, 0.5f, K(52, 56, 64));
        steeringWheel(0.98f, 0.57f, 1.42f, 0.2f, 0.45f);
        beam({c1 + 0.012f, 0.35f, cWaist + 0.03f}, {c1 + 0.012f, 0.8f, cWaist + 0.45f}, 0.02f, 0.03f, cBlack);   // wiper
        Q({c0 + 0.2f, cv1 + 0.01f, deck + 0.02f}, {c0 + 0.215f, cv1 + 0.01f, deck + 0.02f}, {c0 + 0.215f, cv1 + 0.01f, cWaist}, {c0 + 0.2f, cv1 + 0.01f, cWaist}, cDark);   // door seam
        bxc(c0 + 0.36f, cv1 + 0.015f, 0.12f, 0.03f, cWaist - 0.1f, cWaist - 0.06f, cChrome);
        // louvres of the engine cover, the fleet number on the pods and on the roof
        for (int i = 0; i < 6; i++) bx(-1.6f + i * 0.22f, -1.48f + i * 0.22f, -1.13f, -1.12f, deck + 0.06f, deck + 0.28f, cBlack, FLEFT);
        textC(fleet.s, {0.0f, Wd + 0.012f, 0.9f}, {-1, 0, 0}, {0, 0, 1}, 0.045f, cBlack);
        textC(fleet.s, {0.0f, -Wd - 0.012f, 0.9f}, {1, 0, 0}, {0, 0, 1}, 0.045f, cBlack);
        textC(fleet.s, {0.62f, 0.57f, cTop + 0.092f}, {0, -1, 0}, {1, 0, 0}, 0.09f, cBlack);
        Q({-1.9f, -0.05f, deck + 0.172f}, {-0.3f, -0.05f, deck + 0.172f}, {-0.3f, 0.95f, deck + 0.172f}, {-1.9f, 0.95f, deck + 0.172f}, K(52, 54, 60));   // anti-slip mat
    }
    driver(0.35f, 0.57f, 0.5f, st);
}

// ---------------------------------------------------------------- baggage tractor and carts

void drawBaggageTractor3D(Vec2 c, float rot, const VehState& st) {
    Build build(c, rot, st.camDist);
    const float wr = 0.31f, axF = 1.0f, axR = -0.85f, Wd = 0.74f, roofH = 1.96f;
    const Color body = cBlue, post = K(40, 42, 48, MAT_PAINT);
    if (gLod >= 2) {
        bx(-1.6f, 1.58f, -Wd + 0.1f, Wd - 0.1f, 0.25f, 0.95f, body, FBOT);
        if (gLod == 2) {
            bx(-1.25f, 0.62f, -0.7f, 0.7f, roofH, roofH + 0.06f, cWhite);
            bx(-1.1f, -0.98f, -0.6f, 0.6f, 0.9f, roofH, post, FBOT | FTOP);
            for (float sg : {-1.0f, 1.0f}) {
                wheel(axF, sg * 0.62f, wr, 0.2f, sg, 0, 0, cWhite);
                wheel(axR, sg * 0.63f, wr + 0.03f, 0.22f, sg, 0, 0, cWhite);
            }
        }
        beacon(-0.9f, 0.4f, roofH + 0.06f, st);
        return;
    }
    float spin = st.roll / wr;
    // ---- body: bonnet with a sloping nose, the footwell, the seat box, the ballast block at the back
    prismV({{0.42f, 0.34f}, {1.5f, 0.34f}, {1.58f, 0.5f}, {1.56f, 0.8f}, {1.3f, 0.97f}, {0.42f, 1.04f}}, -0.5f, 0.5f, body);
    bx(-0.5f, 0.42f, -0.72f, 0.72f, 0.34f, 0.42f, cDark);
    bx(-1.05f, -0.38f, -0.5f, 0.5f, 0.34f, 0.7f, body);
    bx(-1.6f, -1.05f, -0.5f, 0.5f, 0.34f, 0.94f, body);
    bx(1.5f, 1.63f, -0.7f, 0.7f, 0.3f, 0.5f, cDark);   // front bumper
    for (float sg : {-1.0f, 1.0f}) {
        wheel(axF, sg * 0.62f, wr, 0.2f, sg, st.steer, spin, cWhite);
        wheel(axR, sg * 0.63f, wr + 0.03f, 0.22f, sg, 0, spin, cWhite);
        float v0 = std::min(sg * 0.5f, sg * 0.76f), v1 = std::max(sg * 0.5f, sg * 0.76f);
        prismV({{axF - 0.42f, 0.46f}, {axF - 0.3f, 0.68f}, {axF + 0.3f, 0.68f}, {axF + 0.42f, 0.46f}}, v0, v1, body, false, false);   // mudguards
        prismV({{axR - 0.46f, 0.46f}, {axR - 0.32f, 0.74f}, {axR + 0.32f, 0.74f}, {axR + 0.46f, 0.46f}}, v0, v1, body, false, false);
        // the canopy stands on four posts
        beam({0.4f, sg * 0.58f, 1.02f}, {0.4f, sg * 0.58f, roofH}, 0.05f, 0.05f, post);
        beam({-1.05f, sg * 0.58f, 0.7f}, {-1.05f, sg * 0.58f, roofH}, 0.05f, 0.05f, post);
        bx(1.57f, 1.59f, sg * 0.34f - 0.08f, sg * 0.34f + 0.08f, 0.6f, 0.74f, st.lights ? cHeadOn : cHeadOff, FBACK);
        bx(-1.62f, -1.6f, sg * 0.4f - 0.06f, sg * 0.4f + 0.06f, 0.74f, 0.86f, st.brake ? cTailOn : st.lights ? cTailDim : cTailOff, FFRONT);
        mirror({0.42f, sg * 0.6f, 1.6f}, {0.52f, sg * 0.82f, 1.62f}, 0.12f, 0.2f);
    }
    bx(-1.25f, 0.62f, -0.7f, 0.7f, roofH, roofH + 0.06f, cWhite);
    G({0.4f, -0.55f, 1.06f}, {0.4f, 0.55f, 1.06f}, {0.4f, 0.55f, roofH - 0.04f}, {0.4f, -0.55f, roofH - 0.04f});   // windscreen
    for (float h : {1.0f, 1.3f, 1.6f, 1.9f}) beam({-1.05f, -0.58f, h}, {-1.05f, 0.58f, h}, 0.03f, 0.03f, post);        // load guard behind the seats
    beacon(-0.9f, 0.4f, roofH + 0.06f, st);
    // the hitch: plates one above the other and a drop pin, for drawbars of any height
    for (float h : {0.38f, 0.5f}) bx(-1.74f, -1.6f, -0.12f, 0.12f, h, h + 0.04f, cDark);
    cylV(-1.68f, 0, 0.34f, 0.62f, 0.025f, 6, cChrome);
    if (fine()) {
        FleetNo fleet('G', st.seed);
        bx(0.3f, 0.42f, -0.5f, 0.5f, 0.9f, 1.08f, cDark);   // dashboard
        steeringWheel(0.16f, 0.3f, 1.04f, 0.17f, 0.55f);
        for (float sg : {-1.0f, 1.0f}) seat(-0.66f, sg * 0.3f, 0.38f, K(40, 42, 50), 0.5f);
        beam({0.412f, -0.2f, 1.1f}, {0.412f, 0.2f, 1.5f}, 0.02f, 0.03f, cBlack);   // wiper
        stripes({-1.612f, 0.5f, 0.36f}, {0, -1, 0}, {0, 0, 1}, 1.0f, 0.3f, 0.28f, 1.0f, cYellow, cBlack);
        textC(fleet.s, {0.95f, 0.512f, 0.82f}, {-1, 0, 0}, {0, 0, 1}, 0.04f, cWhite);
        textC(fleet.s, {0.95f, -0.512f, 0.82f}, {1, 0, 0}, {0, 0, 1}, 0.04f, cWhite);
        textC(fleet.s, {-0.3f, 0, roofH + 0.072f}, {0, -1, 0}, {1, 0, 0}, 0.09f, cBlue);
    }
    driver(-0.66f, 0.3f, 0.38f, st);
}

namespace {

// One piece of luggage on a cart, standing on h0: suitcases of all sizes, now and then a holdall.
void bag(float u, float v, float h0, float lu, float lv, float hh, float yaw, unsigned seed) {
    static const unsigned char pal[12][3] = {{28, 30, 36}, {34, 44, 86}, {120, 24, 30}, {60, 62, 70}, {24, 84, 70}, {150, 96, 40},
                                             {96, 40, 110}, {186, 40, 44}, {40, 110, 170}, {214, 150, 30}, {80, 84, 60}, {160, 164, 170}};
    unsigned h = hash32(seed);
    const unsigned char* p = pal[h % 12];
    bool hard = (h >> 5) % 3 == 0;
    Color col = K(p[0], p[1], p[2], hard ? MAT_PAINT : MAT_MATTE);
    Sub sub(u, v, yaw, h0);
    if (gLod >= 1) { bx(-lu * 0.5f, lu * 0.5f, -lv * 0.5f, lv * 0.5f, 0, hh, col, FBOT); return; }
    if ((h >> 9) % 5 == 0) {   // a holdall: a roll with two handles
        float r = std::min(lu, hh) * 0.5f;
        cyl({0, -lv * 0.5f, r}, {0, lv * 0.5f, r}, r, r, 8, col);
        for (float e : {-0.12f, 0.12f}) bx(-0.02f, 0.02f, e - 0.02f, e + 0.02f, 2 * r - 0.01f, 2 * r + 0.04f, cBlack, FBOT);
        return;
    }
    bx(-lu * 0.5f, lu * 0.5f, -lv * 0.5f, lv * 0.5f, 0, hh, col, FBOT);
    bx(-0.02f, 0.02f, -0.07f, 0.07f, hh, hh + 0.035f, cBlack, FBOT);   // handle
    if ((h >> 13) % 3 == 0) bx(-lu * 0.5f - 0.004f, lu * 0.5f + 0.004f, lv * 0.2f, lv * 0.2f + 0.05f, 0, hh + 0.004f, K(230, 200, 40), FBOT);   // a strap round it
    else if (hard)
        for (float e : {-0.3f, 0.3f}) bx(-lu * 0.5f - 0.004f, lu * 0.5f + 0.004f, lv * e - 0.012f, lv * e + 0.012f, 0.02f, hh - 0.02f, K(p[0] * 2 / 3, p[1] * 2 / 3, p[2] * 2 / 3, MAT_PAINT), FBOT | FTOP);
    if ((h >> 17) % 2 == 0) bx(-lu * 0.5f - 0.006f, -lu * 0.5f, -lv * 0.36f, -lv * 0.36f + 0.06f, hh - 0.14f, hh - 0.03f, K(240, 240, 236), FFRONT);   // the tag
}

}  // namespace

void drawBaggageCart3D(Vec2 c, float rot, float load, const VehState& st) {
    Build build(c, rot, st.camDist);
    const float L = 1.4f, Wd = 0.76f, deck = 0.52f, roofH = 1.78f, wr = 0.2f;
    const Color wall = K(178, 182, 188, MAT_METAL), roofC = K(214, 217, 222, MAT_PAINT), tarp = K(30, 70, 128);
    load = std::max(0.0f, std::min(1.0f, load));
    int bags = (int)(load * 22.0f + 0.5f);
    if (gLod >= 2) {
        bx(-L, L, -Wd, Wd, 0.28f, deck, cDark, FBOT);
        bx(-L, L, -Wd, Wd, roofH, roofH + 0.05f, roofC);
        for (float u : {-L, -0.02f, L - 0.04f}) bx(u, u + 0.04f, -Wd, Wd, deck, roofH, wall, FBOT | FTOP);
        if (bags) bx(-L + 0.1f, L - 0.1f, -Wd + 0.1f, Wd - 0.1f, deck, deck + 0.25f + 0.55f * load, K(70, 62, 78), FBOT);
        return;
    }
    float spin = st.roll / wr;
    // ---- frame, deck, the drawbar and the hitch behind
    bx(-L, L, -Wd, Wd, deck - 0.1f, deck, cDark);
    for (float sg : {-1.0f, 1.0f}) {
        for (float u : {-0.95f, 0.95f}) wheel(u, sg * (Wd - 0.12f), wr, 0.14f, sg, 0, spin, cYellow);
        beam({L, sg * 0.3f, 0.44f}, {L + 0.5f, 0, 0.44f}, 0.05f, 0.05f, cDark);
        bx(-L, L, std::min(sg * Wd, sg * (Wd - 0.03f)), std::max(sg * Wd, sg * (Wd - 0.03f)), deck, deck + 0.08f, cSteel, FBOT);   // the lip that keeps the bags on
        cyl({-L + 0.05f, sg * (Wd - 0.03f), roofH - 0.07f}, {L - 0.05f, sg * (Wd - 0.03f), roofH - 0.07f}, 0.06f, 0.06f, 6, tarp);   // the curtain, rolled up
        for (float u : {-L + 0.03f, L - 0.03f}) beam({u, sg * (Wd - 0.03f), deck}, {u, sg * (Wd - 0.03f), roofH}, 0.05f, 0.05f, cSteel);
    }
    for (float u : {-0.95f, 0.95f}) cyl({u, -Wd + 0.2f, wr}, {u, Wd - 0.2f, wr}, 0.035f, 0.035f, 6, cDark, 0);
    bx(L + 0.48f, L + 0.6f, -0.05f, 0.05f, 0.41f, 0.47f, cSteel);
    bx(-L - 0.12f, -L, -0.1f, 0.1f, 0.4f, 0.48f, cDark);
    // ---- end walls, the wall between the two bays, the roof
    for (float u : {-L + 0.03f, 0.0f, L - 0.03f}) Q({u, -Wd + 0.03f, deck}, {u, Wd - 0.03f, deck}, {u, Wd - 0.03f, roofH}, {u, -Wd + 0.03f, roofH}, wall);
    bx(-L - 0.03f, L + 0.03f, -Wd - 0.03f, Wd + 0.03f, roofH, roofH + 0.05f, roofC);
    if (hash32(st.seed + 5u) % 3 == 0)   // one curtain left hanging over the rear bay
        Q({-L + 0.06f, -Wd + 0.01f, deck + 0.06f}, {-0.03f, -Wd + 0.01f, deck + 0.06f}, {-0.03f, -Wd + 0.01f, roofH - 0.1f}, {-L + 0.06f, -Wd + 0.01f, roofH - 0.1f}, tarp);
    if (fine()) {
        FleetNo fleet('C', st.seed);
        textC(fleet.s, {L - 0.018f, 0, 1.45f}, {0, 1, 0}, {0, 0, 1}, 0.04f, cBlue);
        textC(fleet.s, {-L + 0.018f, 0, 1.45f}, {0, -1, 0}, {0, 0, 1}, 0.04f, cBlue);
        for (float sg : {-1.0f, 1.0f}) {
            bxc(-L - 0.004f, sg * 0.6f, 0.008f, 0.12f, deck - 0.09f, deck - 0.02f, cTailOff);
            bxc(0.0f, sg * (Wd + 0.004f), 0.14f, 0.008f, deck - 0.09f, deck - 0.03f, cAmberOff);
        }
    }
    // ---- the bags: each bay takes eight cases standing in two rows and three more lying on top
    for (int k = 0; k < bags; k++) {
        int bay = k % 2, i = k / 2;
        unsigned h = hash32(st.seed * 131u + (unsigned)k);
        float r0 = hash01(h), r1 = hash01(h + 1), r2 = hash01(h + 2), r3 = hash01(h + 3);
        float u0 = bay ? 0.06f : -L + 0.08f;
        if (i < 8) bag(u0 + 0.17f + (float)(i / 2) * 0.305f, (i % 2 ? 0.34f : -0.34f) + (r3 - 0.5f) * 0.06f, deck, 0.2f + r0 * 0.07f, 0.5f + r1 * 0.14f, 0.36f + r2 * 0.16f, (r3 - 0.5f) * 0.12f, h);
        else {
            static const float pu[3] = {0.36f, 0.92f, 0.62f}, pv[3] = {-0.32f, -0.26f, 0.36f};
            bag(u0 + pu[i - 8], pv[i - 8], deck + 0.52f, 0.36f + r0 * 0.1f, 0.56f + r1 * 0.12f, 0.2f + r2 * 0.08f, (r3 - 0.5f) * 0.7f + (i == 10 ? 1.57f : 0.0f), h);
        }
    }
}

// ---------------------------------------------------------------- mobile passenger stairs

namespace {

// The stair truck in its own frame: u forward (towards the aircraft), the low cab in front, the
// flight of stairs climbing over it to a platform that reaches past the bumper. sill = the height
// of the platform; deployed = standing at a door (stabilisers down).
void stairTruck(float sill, bool deployed, const VehState& st) {
    const float wr = 0.45f, axF = 2.25f, axR = -2.05f, Wd = 1.1f, deckH = 1.0f, cab0 = 1.75f, cab1 = 3.3f, cabTop = 2.05f;
    const float uD = 3.9f, plat = 1.4f, sw = 0.75f;   // front edge of the platform, its depth, half the width of the flight
    const Color body = cWhite, rail = cYellow, tread = K(150, 154, 160, MAT_METAL), stripe = cBlue, post = K(40, 42, 48, MAT_PAINT);
    sill = std::max(sill, cabTop + 0.4f);   // the platform stands over the cab
    const float uTop = uD - plat, rise = sill - deckH;
    const float run = std::min(std::max(2.4f, rise * 1.45f), uTop + 3.4f), uFoot = uTop - run;
    auto lineH = [&](float u) { return deckH + (u - uFoot) / run * rise; };   // the nosing line of the flight
    const float spin = st.roll / wr;

    if (gLod >= 2) {
        bx(-3.3f, cab1, -Wd, Wd, 0.4f, deckH, body, FBOT);
        bx(cab0, cab1, -Wd, Wd, deckH, cabTop, cGlassFar, FBOT);
        beam({uFoot, 0, deckH + 0.05f}, {uTop, 0, sill - 0.15f}, sw * 2, 0.3f, tread, true);
        bx(uTop, uD, -sw, sw, sill - 0.3f, sill, tread);
        if (gLod == 2)
            for (float sg : {-1.0f, 1.0f}) beam({uFoot, sg * sw, deckH + 1.0f}, {uTop, sg * sw, sill + 1.0f}, 0.1f, 0.1f, rail);
        beacon(cab0 + 0.4f, -0.6f, cabTop + 0.08f, st);
        return;
    }

    // ---- running gear and chassis
    for (float sg : {-1.0f, 1.0f}) {
        wheel(axF, sg * (Wd - 0.2f), wr, 0.34f, sg, st.steer, spin, cSteel);
        twinWheel(axR, sg * (Wd - 0.2f), wr, 0.3f, sg, spin, cSteel);
    }
    bx(-3.25f, 3.1f, -0.45f, 0.45f, 0.45f, 0.72f, cDark);
    bx(-3.3f, cab0, -Wd, Wd, 0.72f, deckH, body);
    bx(-3.3f, cab0, -Wd - 0.01f, Wd + 0.01f, 0.8f, 0.9f, stripe, FBACK | FFRONT | FTOP | FBOT);
    for (float sg : {-1.0f, 1.0f}) {
        float v0 = std::min(sg * (Wd - 0.42f), sg * (Wd + 0.03f)), v1 = std::max(sg * (Wd - 0.42f), sg * (Wd + 0.03f));
        bx(axR - 0.62f, axR + 0.62f, v0, v1, deckH, deckH + 0.05f, cDark);   // mudguards
        Color tail = st.brake ? cTailOn : st.lights ? cTailDim : cTailOff;
        bx(-3.41f, -3.3f, sg * 0.85f - 0.12f, sg * 0.85f + 0.12f, 0.74f, 0.9f, tail, FFRONT);
        // stabilisers at the back corners: down on their pads at a door, raised on the road
        float legLo = deployed ? 0.06f : 0.36f, vL = sg * (Wd + 0.12f);
        bxc(-3.0f, vL, 0.14f, 0.14f, legLo + 0.08f, 0.85f, cDark);
        bxc(-3.0f, vL, 0.34f, 0.34f, legLo, legLo + 0.08f, cBlack);
        beam({-3.0f, sg * Wd, 0.8f}, {-3.0f, vL, 0.8f}, 0.12f, 0.12f, cDark);
    }
    bx(-3.42f, -3.3f, -Wd, Wd, 0.42f, 0.72f, cBlack);   // rear bumper
    // the ladder up to the deck at the back
    for (float h : {0.42f, 0.72f}) bx(-3.55f, -3.3f, -0.4f, 0.4f, h - 0.03f, h, tread);

    // ---- the cab: a lower body, glass all round on four posts, a flat roof
    bx(cab0, cab1, -Wd, Wd, 0.72f, 1.3f, body, FTOP);
    bx(cab0, cab1, -Wd - 0.01f, Wd + 0.01f, 0.8f, 0.9f, stripe, FBACK | FFRONT | FTOP | FBOT);
    for (float u : {cab0 + 0.04f, cab1 - 0.04f})
        for (float v : {-Wd + 0.04f, Wd - 0.04f}) beam({u, v, 1.3f}, {u, v, cabTop}, 0.07f, 0.07f, post);
    G({cab1, -Wd + 0.07f, 1.3f}, {cab1, Wd - 0.07f, 1.3f}, {cab1, Wd - 0.07f, cabTop}, {cab1, -Wd + 0.07f, cabTop});
    G({cab0, -Wd + 0.07f, 1.3f}, {cab0, Wd - 0.07f, 1.3f}, {cab0, Wd - 0.07f, cabTop}, {cab0, -Wd + 0.07f, cabTop});
    for (float sg : {-1.0f, 1.0f})
        G({cab0 + 0.07f, sg * Wd, 1.3f}, {cab1 - 0.07f, sg * Wd, 1.3f}, {cab1 - 0.07f, sg * Wd, cabTop}, {cab0 + 0.07f, sg * Wd, cabTop});
    bx(cab0 - 0.03f, cab1 + 0.03f, -Wd - 0.03f, Wd + 0.03f, cabTop, cabTop + 0.08f, body);
    bx(cab1, cab1 + 0.14f, -Wd, Wd, 0.45f, 0.72f, cBlack);   // front bumper
    for (float sg : {-1.0f, 1.0f}) {
        bx(cab1, cab1 + 0.015f, sg * 0.78f - 0.14f, sg * 0.78f + 0.14f, 0.9f, 1.06f, st.lights ? cHeadOn : cHeadOff, FBACK);
        bx(cab1, cab1 + 0.015f, sg * 1.0f - 0.05f, sg * 1.0f + 0.05f, 0.9f, 1.06f, cAmberOff, FBACK);
    }
    mirror({cab1 - 0.05f, Wd, cabTop - 0.15f}, {cab1 + 0.2f, Wd + 0.22f, cabTop - 0.15f}, 0.16f, 0.32f);
    mirror({cab1 - 0.05f, -Wd, cabTop - 0.15f}, {cab1 + 0.2f, -Wd - 0.22f, cabTop - 0.15f}, 0.16f, 0.32f);
    beacon(cab0 + 0.4f, -0.6f, cabTop + 0.08f, st);
    if (fine()) {
        FleetNo fleet('S', st.seed);
        bx(cab1 - 0.35f, cab1 - 0.03f, -Wd + 0.06f, Wd - 0.06f, 1.0f, 1.3f, cDark, FBOT);   // dashboard
        seat(2.45f, 0.5f, 0.8f, K(52, 56, 64));
        steeringWheel(2.95f, 0.5f, 1.55f, 0.2f, 0.5f);
        textC(fleet.s, {(cab0 + cab1) * 0.5f, Wd + 0.015f, 1.1f}, {-1, 0, 0}, {0, 0, 1}, 0.04f, cBlack);
        textC(fleet.s, {(cab0 + cab1) * 0.5f, -Wd - 0.015f, 1.1f}, {1, 0, 0}, {0, 0, 1}, 0.04f, cBlack);
        textC(fleet.reg, {cab1 + 0.15f, 0, 0.58f}, {0, -1, 0}, {0, 0, 1}, 0.022f, cWhite);
    }
    driver(2.45f, 0.5f, 0.8f, st);

    // ---- the lifting frame: two rams under the flight, two posts behind the cab under the platform
    float uRam = uFoot + run * 0.5f;
    for (float sg : {-1.0f, 1.0f}) {
        cyl({uRam - 0.6f, sg * 0.45f, deckH}, {uRam, sg * 0.45f, lineH(uRam) - 0.32f}, 0.1f, 0.07f, 8, cChrome);
        beam({cab0 - 0.15f, sg * 0.6f, deckH}, {cab0 - 0.15f, sg * 0.6f, sill - 0.3f}, 0.16f, 0.16f, body);
        beam({cab0 - 0.15f, sg * 0.6f, sill - 0.35f}, {uD - 0.2f, sg * 0.6f, sill - 0.35f}, 0.14f, 0.12f, body);
        // the stringers: deep side beams of the flight
        beam({uFoot, sg * sw, deckH - 0.05f}, {uTop, sg * sw, sill - 0.12f}, 0.08f, 0.34f, body, true);
        if (fine()) beam({uFoot, sg * (sw + 0.045f), deckH - 0.05f}, {uTop, sg * (sw + 0.045f), sill - 0.12f}, 0.01f, 0.08f, stripe);
    }
    beam({cab0 - 0.15f, -0.6f, sill - 0.6f}, {cab0 - 0.15f, 0.6f, sill - 0.6f}, 0.1f, 0.1f, body);

    // ---- the treads
    int steps = std::max(4, (int)ceilf(rise / 0.19f));
    float go = run / steps;
    for (int i = 1; i <= steps; i++) {
        float h = deckH + rise * i / steps, u = uFoot + go * i;
        if (i < steps) bx(u - go, u + 0.03f, -sw + 0.04f, sw - 0.04f, h - 0.045f, h, tread);
        if (fine()) bx(u - go, u - go + 0.02f, -sw + 0.04f, sw - 0.04f, h - rise / steps, h - 0.045f, cDark);   // riser
    }
    // ---- the platform, its bumpers, and the canopy over it
    bx(uTop - 0.05f, uD, -sw - 0.05f, sw + 0.05f, sill - 0.12f, sill, tread);
    bx(uTop - 0.05f, uD, -sw - 0.05f, sw + 0.05f, sill - 0.3f, sill - 0.12f, body, FTOP);
    bx(uD, uD + 0.1f, -sw - 0.05f, sw + 0.05f, sill - 0.28f, sill - 0.04f, cBlack);   // rubber buffer against the fuselage
    if (fine()) stripes({uD - 0.6f, -sw + 0.05f, sill + 0.004f}, {0, 1, 0}, {1, 0, 0}, sw * 2 - 0.1f, 0.5f, 0.3f, 0.6f, cYellow, cBlack);
    for (float sg : {-1.0f, 1.0f}) {
        float v = sg * (sw + 0.02f);
        // hand rails: posts along the flight and the platform, a top rail and a knee rail
        for (float u = uFoot + 0.1f; u < uTop; u += 0.9f) beam({u, v, lineH(u)}, {u, v, lineH(u) + 1.0f}, 0.045f, 0.045f, rail);
        beam({uFoot + 0.1f, v, lineH(uFoot + 0.1f) + 1.0f}, {uTop, v, sill + 1.0f}, 0.06f, 0.06f, rail);
        beam({uFoot + 0.1f, v, lineH(uFoot + 0.1f) + 0.5f}, {uTop, v, sill + 0.5f}, 0.04f, 0.04f, rail);
        for (float u : {uTop, uTop + 0.65f, uD - 0.1f}) beam({u, v, sill}, {u, v, sill + 1.05f}, 0.05f, 0.05f, rail);
        beam({uTop, v, sill + 1.05f}, {uD - 0.1f, v, sill + 1.05f}, 0.06f, 0.06f, rail);
        beam({uTop, v, sill + 0.55f}, {uD - 0.1f, v, sill + 0.55f}, 0.04f, 0.04f, rail);
        // white side panels of the platform, the canopy posts
        Q({uTop, v, sill}, {uD - 0.12f, v, sill}, {uD - 0.12f, v, sill + 0.45f}, {uTop, v, sill + 0.45f}, body);
        beam({uTop - 0.02f, v, sill + 1.05f}, {uTop - 0.02f, v, sill + 2.15f}, 0.06f, 0.06f, cSteel);
        beam({uTop - 0.02f, v, sill + 2.15f}, {uD - 0.5f, v, sill + 2.15f}, 0.06f, 0.06f, cSteel);
    }
    bx(uTop - 0.1f, uD - 0.45f, -sw - 0.1f, sw + 0.1f, sill + 2.15f, sill + 2.22f, body);
    if (fine()) beam({uTop - 0.1f, 0, sill + 2.1f}, {uD - 0.45f, 0, sill + 2.1f}, 0.05f, 0.05f, cHeadOff);   // lamp under the canopy
}

}  // namespace

void drawStairTruck3D(Vec2 door, Vec2 away, float sill, const VehState& st) {
    Vec2 f = normalize(away) * -1.0f;
    Build build(door - f * 3.9f, atan2f(f.y, f.x), st.camDist);
    stairTruck(sill, true, st);
}

void drawStairTruckDriving3D(Vec2 c, float rot, const VehState& st) {
    Build build(c, rot, st.camDist);
    stairTruck(2.4f, false, st);
}

// ---------------------------------------------------------------- the fuel farm

namespace {

// A vertical tank standing on the ground at (u, v): shell, cone roof, wind girder, a stair winding up, a rail round the roof, a level gauge facing -v.
void storageTank(float u, float v, float r, float H, float fill, int number) {
    const Color shell = K(226, 228, 230, MAT_PAINT), roofC = K(196, 200, 204, MAT_METAL), band = K(22, 78, 150, MAT_PAINT);
    const int n = r > 5 ? 32 : 24;
    const float cone = r * 0.18f;
    {
        const float x[5] = {0, 0.35f, H, H, H + cone}, rho[5] = {r + 0.15f, r, r, r + 0.05f, 0};
        const Color col[4] = {K(120, 122, 126), shell, roofC, roofC};
        lathe({u, v, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}, x, rho, col, 5, n);
    }
    {   // the blue band under the roof and the girder half way up
        const float x[2] = {H - 1.2f, H - 0.6f}, rho[2] = {r + 0.02f, r + 0.02f};
        const Color col[1] = {band};
        lathe({u, v, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}, x, rho, col, 2, n);
        const float x2[2] = {H * 0.5f, H * 0.5f + 0.15f}, rho2[2] = {r + 0.12f, r + 0.12f};
        const Color col2[1] = {K(170, 174, 180, MAT_METAL)};
        lathe({u, v, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}, x2, rho2, col2, 2, n);
    }
    // the stair winds a third of the way round, from the front left up to the roof
    const float a0 = kPi * 1.05f, a1 = kPi * 1.75f, rs = r + 0.55f;
    const int segs = 14;
    for (int i = 0; i < segs; i++) {
        float t0 = (float)i / segs, t1 = (float)(i + 1) / segs;
        float b0 = a0 + (a1 - a0) * t0, b1 = a0 + (a1 - a0) * t1;
        V3 p0 = {u + cosf(b0) * rs, v + sinf(b0) * rs, H * t0}, p1 = {u + cosf(b1) * rs, v + sinf(b1) * rs, H * t1};
        beam(p0, p1, 0.8f, 0.06f, K(150, 154, 160, MAT_METAL));
        V3 q0 = {u + cosf(b0) * (rs + 0.42f), v + sinf(b0) * (rs + 0.42f), H * t0 + 1.0f}, q1 = {u + cosf(b1) * (rs + 0.42f), v + sinf(b1) * (rs + 0.42f), H * t1 + 1.0f};
        beam(q0, q1, 0.05f, 0.05f, cYellow);
        beam(q0, {q0.u, q0.v, H * t0}, 0.04f, 0.04f, cYellow);
    }
    // the rail round the edge of the roof
    for (int k = 0; k < 16; k++) {
        float b0 = 2 * kPi * k / 16, b1 = 2 * kPi * (k + 1) / 16, rr = r - 0.2f;
        V3 p0 = {u + cosf(b0) * rr, v + sinf(b0) * rr, H + 1.05f}, p1 = {u + cosf(b1) * rr, v + sinf(b1) * rr, H + 1.05f};
        beam(p0, p1, 0.05f, 0.05f, cYellow);
        beam({p0.u, p0.v, H + 0.03f}, p0, 0.04f, 0.04f, cYellow);
    }
    // the level gauge: a white board on the front, a scale, and the float marker at the level
    float gu = 1.3f, vs = v - sqrtf(std::max(0.0f, r * r - (gu + 0.3f) * (gu + 0.3f))) - 0.08f;
    float g0 = 0.8f, g1 = H - 1.5f, lvl = g0 + (g1 - g0) * std::max(0.0f, std::min(1.0f, fill));
    Q({u - gu - 0.3f, vs, g0 - 0.2f}, {u - gu + 0.3f, vs, g0 - 0.2f}, {u - gu + 0.3f, vs, g1 + 0.2f}, {u - gu - 0.3f, vs, g1 + 0.2f}, cWhite);
    Q({u - gu - 0.06f, vs - 0.01f, g0}, {u - gu + 0.06f, vs - 0.01f, g0}, {u - gu + 0.06f, vs - 0.01f, g1}, {u - gu - 0.06f, vs - 0.01f, g1}, cDark);
    Color lv = fill > 0.5f ? K(40, 170, 70, MAT_EMISSIVE) : fill > 0.2f ? K(240, 170, 30, MAT_EMISSIVE) : K(220, 50, 40, MAT_EMISSIVE);
    Q({u - gu - 0.06f, vs - 0.02f, g0}, {u - gu + 0.06f, vs - 0.02f, g0}, {u - gu + 0.06f, vs - 0.02f, lvl}, {u - gu - 0.06f, vs - 0.02f, lvl}, lv);
    bx(u - gu - 0.2f, u - gu + 0.2f, vs - 0.08f, vs - 0.02f, lvl - 0.08f, lvl + 0.08f, cRed);
    for (int i = 0; i <= 4; i++) {
        float h = g0 + (g1 - g0) * i / 4;
        Q({u - gu - 0.25f, vs - 0.01f, h - 0.02f}, {u - gu - 0.1f, vs - 0.01f, h - 0.02f}, {u - gu - 0.1f, vs - 0.01f, h + 0.02f}, {u - gu - 0.25f, vs - 0.01f, h + 0.02f}, cBlack);
    }
    // the tank number and what it holds, painted on the front
    char num[8];
    snprintf(num, sizeof num, "T%d", number);
    float vf = v - r - 0.03f;
    textC(num, {u + 0.2f, vf, H * 0.62f}, {1, 0, 0}, {0, 0, 1}, 0.22f, cBlack);
    textC("JET A-1", {u + 0.2f, vf - 0.2f, H * 0.62f - 1.6f}, {1, 0, 0}, {0, 0, 1}, 0.09f, band);
}

}  // namespace

void drawFuelDepot3D(const std::vector<Vec2>& outline, float fill, unsigned seed) {
    size_t n = outline.size();
    if (n < 3) return;
    size_t best = 0;
    float bl = -1;
    Vec2 c = {0, 0};
    for (size_t i = 0; i < n; i++) {
        float d = dist(outline[i], outline[(i + 1) % n]);
        if (d > bl) { bl = d; best = i; }
        c = c + outline[i];
    }
    c = c * (1.0f / (float)n);
    Vec2 f = normalize(outline[(best + 1) % n] - outline[best]);
    Build build(c, atan2f(f.y, f.x), 0);
    auto loc = [&](Vec2 p) { Vec2 d = p - c; return Vec2{dot(d, F.f), dot(d, F.s)}; };
    auto map = [&](float u, float v) { return c + F.f * u + F.s * v; };
    auto inside = [&](float u, float v) { return pointInPoly(map(u, v), outline); };
    float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
    for (auto& p : outline) {
        Vec2 q = loc(p);
        u0 = std::min(u0, q.x); u1 = std::max(u1, q.x); v0 = std::min(v0, q.y); v1 = std::max(v1, q.y);
    }
    const float width = u1 - u0, depth = v1 - v0;
    const Color conc = K(178, 176, 170), wallC = K(196, 194, 188), dark = K(60, 62, 66), pipeC = K(214, 196, 40, MAT_PAINT);

    // ---- the fence round the whole area: posts every 3 m, two rails, a mesh band
    for (size_t i = 0; i < n; i++) {
        Vec2 a = loc(outline[i]), b = loc(outline[(i + 1) % n]);
        float L = dist(a, b);
        int k = std::max(1, (int)(L / 3.0f));
        for (int j = 0; j < k; j++) {
            Vec2 p = lerp(a, b, (float)j / k);
            beam({p.x, p.y, 0}, {p.x, p.y, 2.2f}, 0.07f, 0.07f, dark);
        }
        for (float h : {0.15f, 1.1f, 2.15f}) beam({a.x, a.y, h}, {b.x, b.y, h}, 0.04f, 0.04f, dark);
        if (fine()) Q({a.x, a.y, 0.15f}, {b.x, b.y, 0.15f}, {b.x, b.y, 2.15f}, {a.x, a.y, 2.15f}, K(90, 110, 96, MAT_GLASS));
    }

    // ---- the front strip: the loading bay under its canopy and the pump house
    float fd = std::max(10.0f, std::min(22.0f, depth * 0.36f));
    float bayV = v0 + fd * 0.5f, bayU = (u0 + u1) * 0.5f + width * 0.1f;
    float cu = std::min(7.0f, width * 0.22f), cv = std::min(4.5f, fd * 0.32f);   // half sizes of the canopy
    Q({bayU - cu, bayV - cv, 0.03f}, {bayU + cu, bayV - cv, 0.03f}, {bayU + cu, bayV + cv, 0.03f}, {bayU - cu, bayV + cv, 0.03f}, conc);
    for (float sg : {-1.0f, 1.0f}) {   // the bay lines, and a stop line
        float vv = bayV + sg * (cv - 0.3f);
        Q({bayU - cu, vv - 0.08f, 0.04f}, {bayU + cu, vv - 0.08f, 0.04f}, {bayU + cu, vv + 0.08f, 0.04f}, {bayU - cu, vv + 0.08f, 0.04f}, cYellow);
    }
    for (float su : {-1.0f, 1.0f})
        for (float sv : {-1.0f, 1.0f}) {
            float pu = bayU + su * (cu - 0.4f), pv = bayV + sv * (cv + 0.3f);
            bxc(pu, pv, 0.35f, 0.35f, 0, 6.0f, cWhite);
            bxc(pu, pv, 0.6f, 0.6f, 0, 0.5f, cYellow);   // the crash guard round its foot
        }
    bx(bayU - cu - 0.5f, bayU + cu + 0.5f, bayV - cv - 0.8f, bayV + cv + 0.8f, 6.0f, 6.6f, cWhite);
    bx(bayU - cu - 0.52f, bayU + cu + 0.52f, bayV - cv - 0.82f, bayV + cv + 0.82f, 6.15f, 6.45f, K(206, 44, 36, MAT_PAINT), FTOP | FBOT);
    textC("JET A-1", {bayU, bayV - cv - 0.84f, 6.3f}, {1, 0, 0}, {0, 0, 1}, 0.05f, cWhite);
    for (int i = 0; i < 3; i++) {   // lamps under the canopy
        float lu = bayU - cu * 0.6f + cu * 0.6f * i;
        bxc(lu, bayV, 1.2f, 0.3f, 5.92f, 6.0f, K(255, 248, 225, MAT_EMISSIVE), FTOP);
    }
    // the loading island between the lanes: a meter cabinet and a loading arm reaching over the truck
    float iv = bayV + cv + 0.3f;
    bxc(bayU, iv, 2.0f, 0.9f, 0, 0.25f, cYellow);
    bxc(bayU, iv, 1.0f, 0.6f, 0.25f, 1.9f, K(210, 214, 218, MAT_METAL));
    bxc(bayU, iv - 0.31f, 0.6f, 0.02f, 1.2f, 1.6f, K(30, 60, 40, MAT_EMISSIVE));   // the meter display
    cylV(bayU + 0.8f, iv, 0.25f, 4.2f, 0.12f, 10, cSteel);
    cyl({bayU + 0.8f, iv, 4.2f}, {bayU + 0.8f, iv - cv * 0.9f, 4.0f}, 0.1f, 0.1f, 10, cSteel);
    cyl({bayU + 0.8f, iv - cv * 0.9f, 4.0f}, {bayU + 0.8f, iv - cv * 0.9f, 3.0f}, 0.09f, 0.09f, 10, cDark);

    // the pump house at the left end of the front strip
    float pu0 = u0 + 3.0f, pu1 = std::min(pu0 + 9.0f, bayU - cu - 2.0f), pv0 = v0 + 3.0f, pv1 = std::min(pv0 + 6.5f, v0 + fd - 1.0f);
    bool house = pu1 - pu0 > 4.0f && inside(pu0, pv0) && inside(pu1, pv1);
    if (house) {
        const float ph = 3.6f;
        bx(pu0, pu1, pv0, pv1, 0, ph, wallC);
        bx(pu0 - 0.3f, pu1 + 0.3f, pv0 - 0.3f, pv1 + 0.3f, ph, ph + 0.25f, dark);
        float dm = (pu0 + pu1) * 0.5f;
        Q({dm - 1.2f, pv0 - 0.02f, 0}, {dm + 1.2f, pv0 - 0.02f, 0}, {dm + 1.2f, pv0 - 0.02f, 2.8f}, {dm - 1.2f, pv0 - 0.02f, 2.8f}, K(150, 154, 160, MAT_METAL));   // roller door
        for (int i = 0; i < 9; i++) Q({dm - 1.2f, pv0 - 0.03f, 0.3f * i}, {dm + 1.2f, pv0 - 0.03f, 0.3f * i}, {dm + 1.2f, pv0 - 0.03f, 0.3f * i + 0.03f}, {dm - 1.2f, pv0 - 0.03f, 0.3f * i + 0.03f}, cDark);
        G({pu0 + 0.6f, pv0 - 0.02f, 1.6f}, {dm - 1.6f, pv0 - 0.02f, 1.6f}, {dm - 1.6f, pv0 - 0.02f, 2.6f}, {pu0 + 0.6f, pv0 - 0.02f, 2.6f}, cGlassFar);
        textC("PUMPS", {dm, pv0 - 0.03f, 3.15f}, {1, 0, 0}, {0, 0, 1}, 0.07f, cBlack);
        bx(pu1 - 2.4f, pu1 - 0.6f, pv1 - 2.0f, pv1 - 0.6f, ph + 0.25f, ph + 1.0f, K(170, 174, 180, MAT_METAL));   // the air handler on the roof
        // the pipe from the pump house to the loading arm
        cyl({pu1, (pv0 + pv1) * 0.5f, 0.7f}, {bayU + 0.8f, (pv0 + pv1) * 0.5f, 0.7f}, 0.14f, 0.14f, 10, pipeC, 0);
        cyl({bayU + 0.8f, (pv0 + pv1) * 0.5f, 0.7f}, {bayU + 0.8f, iv, 0.7f}, 0.14f, 0.14f, 10, pipeC, 0);
    }

    // ---- the tanks inside the bund wall behind the strip
    float vt0 = v0 + fd + 1.0f, vt1 = v1 - 2.0f, zd = vt1 - vt0;
    if (zd < 7) return;
    // as many tanks as the depot holds (depotTanks: 400 t, about 500 m3 each), as large as fit
    const int want = depotTanks(outline);
    int rows = 1, cols = want;
    float D = 0;
    for (int rr = 1; rr <= 3; rr++) {
        int cc = (want + rr - 1) / rr;
        float d = std::min({(width - 6.0f) / cc - 3.0f, (zd - 2.0f) / rr - 3.0f, 11.0f});
        if (d > D + 0.01f) { D = d; rows = rr; cols = cc; }
    }
    if (D < 4) return;
    float pitch = D + 3.0f, r = D * 0.5f;
    float H = std::max(6.0f, std::min(14.0f, 500.0f / (kPi * r * r)));
    float gu0 = (u0 + u1) * 0.5f - pitch * cols * 0.5f, gv0 = (vt0 + vt1) * 0.5f - pitch * rows * 0.5f;
    // the bund: a low concrete wall round the tank field, its floor a little darker
    float bu0 = gu0 - 0.6f, bu1 = gu0 + pitch * cols + 0.6f, bv0 = gv0 - 0.6f, bv1 = gv0 + pitch * rows + 0.6f;
    Q({bu0, bv0, 0.02f}, {bu1, bv0, 0.02f}, {bu1, bv1, 0.02f}, {bu0, bv1, 0.02f}, K(150, 150, 146));
    const Vec2 bc[4] = {{bu0, bv0}, {bu1, bv0}, {bu1, bv1}, {bu0, bv1}};
    for (int i = 0; i < 4; i++) beam({bc[i].x, bc[i].y, 0.6f}, {bc[(i + 1) % 4].x, bc[(i + 1) % 4].y, 0.6f}, 0.35f, 1.2f, wallC, true);
    // steps over the bund wall, on the front
    for (int i = 0; i < 4; i++) bxc((bu0 + bu1) * 0.5f, bv0 - 0.4f - 0.3f * (3 - i) + 0.3f, 1.2f, 0.3f, 0, 0.3f * (i + 1), wallC);
    int number = 1;
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < cols; i++) {
            float tu = gu0 + pitch * (i + 0.5f), tv = gv0 + pitch * (j + 0.5f);
            if (number > want) break;
            if (!inside(tu - r, tv - r) || !inside(tu + r, tv - r) || !inside(tu - r, tv + r) || !inside(tu + r, tv + r)) continue;
            // each tank shows the common level, a little different from tank to tank
            float lvl = std::max(0.0f, std::min(1.0f, fill + (hash01(seed * 31u + (unsigned)number) - 0.5f) * 0.12f));
            if (fill <= 0.001f) lvl = 0;
            storageTank(tu, tv, r, H, lvl, number);
            // its outlet: a pipe on the ground to the header along the front of the bund, a valve on it
            float pv = tv - r;
            cyl({tu + r * 0.5f, pv + 0.6f, 0.6f}, {tu + r * 0.5f, bv0 + 1.0f, 0.6f}, 0.16f, 0.16f, 10, pipeC, 0);
            cylV(tu + r * 0.5f, (pv + bv0) * 0.5f + 0.3f, 0.45f, 1.1f, 0.22f, 10, cRed);
            bxc(tu + r * 0.5f, pv + 0.3f, 0.5f, 0.5f, 0, 0.6f, cGrey);
            number++;
        }
    // the header pipe along the front of the bund, out over the wall and down to the pump house
    float hv = bv0 + 1.0f;
    cyl({bu0 + 1.0f, hv, 0.6f}, {bu1 - 1.0f, hv, 0.6f}, 0.2f, 0.2f, 12, pipeC);
    for (float u = bu0 + 2.0f; u < bu1 - 1.0f; u += 4.0f) bxc(u, hv, 0.3f, 0.6f, 0, 0.4f, cGrey);   // pipe supports
    if (house) {
        float xu = std::max(bu0 + 1.0f, std::min(bu1 - 1.0f, (pu0 + pu1) * 0.5f));
        cyl({xu, hv, 0.6f}, {xu, hv, 1.6f}, 0.2f, 0.2f, 12, pipeC, 0);
        cyl({xu, hv, 1.6f}, {xu, pv1 + 0.5f, 1.6f}, 0.2f, 0.2f, 12, pipeC, 0);
        cyl({xu, pv1 + 0.5f, 1.6f}, {xu, pv1, 1.6f}, 0.2f, 0.2f, 12, pipeC, 0);
    }
}
