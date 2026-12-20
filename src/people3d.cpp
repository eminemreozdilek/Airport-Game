// people3d.cpp - a person seen from near: round limbs that bend at the elbow and the knee, a face, hair in
// different cuts, clothes by role and by chance, and what they carry. Farther away view3d.cpp draws
// simpler figures. One person is about 350 triangles.
#include "people3d.h"
#include "render3d.h"
#include "raylib.h"
#include <algorithm>
#include <cmath>

namespace {

unsigned hashU(unsigned x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
Color K(int r, int g, int b, int m = MAT_MATTE) { return mt(Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, 255}, m); }
Color dim(Color c, float k) { c.r = (unsigned char)std::min(255.0f, c.r * k); c.g = (unsigned char)std::min(255.0f, c.g * k); c.b = (unsigned char)std::min(255.0f, c.b * k); return c; }

struct V { float f, s, h; };      // ahead, to the left, up
V operator+(V a, V b) { return {a.f + b.f, a.s + b.s, a.h + b.h}; }
V operator-(V a, V b) { return {a.f - b.f, a.s - b.s, a.h - b.h}; }
V operator*(V a, float k) { return {a.f * k, a.s * k, a.h * k}; }
float dot3(V a, V b) { return a.f * b.f + a.s * b.s + a.h * b.h; }
V cross(V a, V b) { return {a.s * b.h - a.h * b.s, a.h * b.f - a.f * b.h, a.f * b.s - a.s * b.f}; }
V norm(V a) { float l = sqrtf(dot3(a, a)); return l > 1e-6f ? a * (1 / l) : V{0, 0, 1}; }

Vec2 gAt, gF, gS;
float gBase = 0, gScale = 1;
Vector3 W(V v) {
    Vec2 p = gAt + gF * (v.f * gScale) + gS * (v.s * gScale);
    return {p.x, gBase + v.h * gScale, -p.y};
}
void T(V a, V b, V c, Color k) { r3dTri(W(a), W(b), W(c), k); }

// A round body along a -> b: rings at shares of the way with a half width along e1 and along e2.
struct Ring { float u, r1, r2; };
void body(V a, V b, V e1, const Ring* r, int rings, int n, Color c, bool capA = true, bool capB = true) {
    V ax = b - a, e2 = norm(cross(norm(ax), e1));
    e1 = norm(cross(e2, norm(ax)));
    Vector3 prev[12], cur[12];
    static float cs[13][12], sn[13][12];   // (the corners of a ring with n sides)
    if (cs[n][0] == 0) for (int i = 0; i < n; i++) { cs[n][i] = cosf(2 * PI * (i + 0.5f) / n); sn[n][i] = sinf(2 * PI * (i + 0.5f) / n); }
    for (int k = 0; k < rings; k++) {
        V m = a + ax * r[k].u;
        for (int i = 0; i < n; i++) {
            float u = cs[n][i] * r[k].r1, v = sn[n][i] * r[k].r2;
            cur[i] = W({m.f + e1.f * u + e2.f * v, m.s + e1.s * u + e2.s * v, m.h + e1.h * u + e2.h * v});
        }
        if (k > 0)
            for (int i = 0; i < n; i++) { int j = (i + 1) % n; r3dTri(prev[i], prev[j], cur[j], c); r3dTri(prev[i], cur[j], cur[i], c); }
        if ((k == 0 && capA) || (k == rings - 1 && capB)) for (int i = 1; i + 1 < n; i++) r3dTri(cur[0], cur[i], cur[i + 1], c);
        std::copy(cur, cur + n, prev);
    }
}
void limb(V a, V b, float ra, float rb, Color c, int n = 6) {
    Ring r[2] = {{0, ra, ra}, {1, rb, rb}};
    body(a, b, {1, 0.01f, 0.02f}, r, 2, n, c);
}
void block(V c, float lf, float ls, float h0, float h1, Color k) {
    V q[8];
    for (int i = 0; i < 8; i++) q[i] = {c.f + (i & 1 ? lf : -lf) / 2, c.s + (i & 2 ? ls : -ls) / 2, c.h + (i & 4 ? h1 : h0)};
    static const int s[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (auto& f : s) { T(q[f[0]], q[f[1]], q[f[2]], k); T(q[f[0]], q[f[2]], q[f[3]], k); }
}

}  // namespace

void drawPersonNear(Vec2 at, float base, float rot, const PersonLook& L, int pose, float phase, int gesture, int carry) {
    const unsigned s0 = L.seed;
    gAt = at;
    gF = {cosf(rot), sinf(rot)};
    gS = {-gF.y, gF.x};
    gBase = base;
    const bool child = L.passenger && s0 % 11 == 0;
    gScale = child ? 0.62f + 0.12f * ((s0 >> 21) % 8) / 8.0f : (L.woman ? 0.95f : 1.0f) + 0.10f * ((s0 >> 21) % 16) / 16.0f - 0.04f;
    const float wide = (L.passenger ? 0.92f + 0.22f * ((s0 >> 25) % 8) / 8.0f : 1.0f) * (L.woman ? 0.92f : 1.0f);
    const bool sit = pose == 2, walk = pose == 1;
    const float t = r3dTime();
    const Color skin = L.skin, top = L.top, legs = L.legs, shoe = L.passenger && (s0 >> 14) % 3 == 0 ? K(232, 232, 234) : K(30, 28, 30), dark = K(28, 28, 32);
    const int cut = (int)((s0 >> 11) % 5);             // hair: 0 short, 1 parted, 2 long / bun, 3 curly, 4 bald or cap
    const bool shorts = L.passenger && !L.formal && !L.skirt && (s0 >> 17) % 7 == 0, sleeves = L.passenger && !L.formal && (s0 >> 19) % 3 == 0;
    const bool dress = L.passenger && L.woman && !L.formal && (s0 >> 23) % 4 == 0;

    // the stride: hips, knees and feet
    const float sw = walk ? sinf(phase) : 0.0f, bob = walk ? fabsf(cosf(phase)) * 0.025f : sinf(t * 1.3f + (s0 % 40)) * 0.003f;
    const float hip = sit ? 0.55f : 0.90f + bob, sh = hip + 0.54f, back = sit ? -0.16f : 0.0f;
    for (float sg : {-1.0f, 1.0f}) {
        V h = {back, sg * 0.095f * wide, hip}, k, a;
        if (sit) { k = {0.27f, sg * 0.11f, 0.50f}; a = {0.29f + 0.05f * ((s0 >> 6) % 3), sg * (0.10f + 0.02f * ((s0 >> 8) % 3)), 0.09f}; }
        else {
            float q = sw * sg, lift = std::max(0.0f, -cosf(phase) * sg) * (walk ? 1.0f : 0.0f);
            k = {0.02f + q * 0.17f + lift * 0.07f, sg * 0.095f, 0.49f + bob + lift * 0.02f};
            a = {q * 0.31f - lift * 0.06f, sg * 0.09f, 0.085f + lift * 0.10f};
        }
        const bool bare = shorts || L.skirt || dress;
        limb(h, k, 0.083f * wide, 0.062f, bare && !shorts ? skin : legs);
        limb(k, a, 0.058f, 0.043f, bare ? skin : legs);
        block({a.f + 0.055f, a.s, a.h}, 0.26f, 0.095f, -0.085f, 0.01f, shoe);
    }
    if (L.skirt || dress) {
        Ring r[2] = {{0, 0.125f, 0.16f * wide}, {1, 0.17f, 0.20f * wide}};
        if (sit) body({back, 0, hip + 0.06f}, {0.24f, 0, 0.52f}, {0, 0, 1}, r, 2, 8, dress ? top : legs);
        else body({0, 0, hip + 0.05f}, {sw * 0.02f, 0, 0.47f}, {1, 0, 0}, r, 2, 8, dress ? top : legs);
    }
    // the trunk: hips, waist, chest, shoulders
    {
        Ring r[5] = {{0, 0.115f, 0.155f * wide}, {0.35f, L.woman ? 0.10f : 0.112f, (L.woman ? 0.130f : 0.152f) * wide}, {0.72f, 0.125f, 0.172f * wide}, {0.94f, 0.10f, 0.185f * wide}, {1.0f, 0.06f, 0.09f}};
        body({back, 0, hip - 0.04f}, {back, 0, sh + 0.03f}, {1, 0, 0}, r, 5, 8, top);
    }
    if (L.formal) {   // the front of the shirt, the tie
        block({back + 0.118f, 0, 0}, 0.02f, 0.11f, hip + 0.22f, sh, K(240, 241, 243));
        if (L.tie) block({back + 0.132f, 0, 0}, 0.012f, 0.045f, hip + 0.16f, sh - 0.01f, L.tieCol);
        block({back, 0, 0}, 0.245f, 0.32f * wide, hip - 0.12f, hip + 0.04f, top);   // the jacket hangs over the belt
    } else if (L.passenger && (s0 >> 27) % 3 == 0) block({back + 0.128f, 0, 0}, 0.012f, 0.14f, hip + 0.24f, hip + 0.38f, dim(top, 1.45f));   // a print on the shirt
    if (L.scarf.a) { Ring r[2] = {{0, 0.085f, 0.105f}, {1, 0.07f, 0.08f}}; body({back, 0, sh - 0.02f}, {back, 0, sh + 0.06f}, {1, 0, 0}, r, 2, 8, L.scarf); }
    if (L.vest) for (float h : {0.18f, 0.34f}) block({back, 0, 0}, 0.262f, 0.36f * wide, hip + h, hip + h + 0.05f, K(214, 218, 224, MAT_METAL));
    // arms
    const bool phone = L.passenger && !walk && gesture != 2 && !(carry & 1) && (s0 >> 9) % 4 == 0;
    V hands[2];
    for (int i = 0; i < 2; i++) {
        float sg = i ? 1.0f : -1.0f;       // 0 = right
        V sd = {back, sg * 0.205f * wide, sh - 0.045f}, el, ha;
        if (gesture == 1) {                // the marshaller's wands
            float wv = 0.14f * sinf(t * 3.2f);
            el = {0.03f, sg * 0.36f, sh + 0.10f};
            ha = {0.05f, sg * (0.36f + wv), sh + 0.36f};
        } else if (sit) {
            el = {back + 0.06f, sg * 0.24f, sh - 0.30f};
            ha = {0.14f, sg * 0.09f, 0.66f};
            if (i == 0 && (carry & 1 || gesture == 2)) { float up = std::max(0.0f, sinf(t * 0.5f + (s0 % 50))); up = up * up * up; ha = {0.17f - 0.04f * up, -0.07f, 0.78f + 0.42f * up}; }   // a sip now and then
            if (phone) ha = {0.16f, sg * 0.05f, 0.86f};
        } else if (phone || (gesture == 2 && i == 0) || (i == 0 && carry & 1)) {
            el = {back + 0.03f, sg * 0.245f, sh - 0.31f};
            ha = phone ? V{0.23f, sg * 0.06f, sh - 0.20f} : V{0.27f, sg * 0.17f, sh - (gesture == 2 ? 0.05f + 0.12f * sinf(t * 0.9f + (s0 % 30)) : 0.24f)};
        } else {
            float q = -sw * sg * 0.75f;
            el = {back + q * 0.13f - 0.01f, sg * 0.245f * wide, sh - 0.31f};
            ha = {back + q * 0.30f + 0.05f + fabsf(q) * 0.03f, sg * 0.245f * wide, sh - 0.55f};
        }
        limb(sd, el, 0.050f, 0.042f, top);
        limb(el, ha, 0.040f, 0.031f, sleeves ? skin : top);
        V d = norm(ha - el);
        limb(ha, ha + d * 0.085f, 0.030f, 0.024f, skin, 5);
        hands[i] = ha + d * 0.06f;
        if (L.stripes) limb(ha - d * 0.09f, ha - d * 0.05f, 0.042f, 0.041f, K(226, 186, 60, MAT_METAL), 6);
        if (gesture == 1) limb(hands[i], hands[i] + V{0, 0, 0.5f}, 0.028f, 0.028f, K(255, 120, 20, MAT_EMISSIVE), 6);
    }
    if (phone) block(hands[0] + V{0.02f, 0.06f, 0}, 0.02f, 0.085f, 0.0f, 0.15f, K(90, 150, 210, MAT_EMISSIVE));
    if (carry & 1) {
        limb(hands[0] + V{0.02f, 0, 0.0f}, hands[0] + V{0.02f, 0, 0.11f}, 0.028f, 0.037f, K(246, 246, 244), 7);
        limb(hands[0] + V{0.02f, 0, 0.11f}, hands[0] + V{0.02f, 0, 0.125f}, 0.039f, 0.036f, K(96, 60, 40), 7);
    }
    // the head: it looks about a little while its owner stands
    const float turn = walk ? 0.0f : 0.35f * sinf(t * 0.37f + (s0 % 60)) , nod = phone ? -0.03f : 0.0f;
    const V hc = {back + 0.015f, 0, sh + 0.19f};
    limb({back, 0, sh - 0.02f}, hc + V{0, 0, -0.07f}, 0.050f, 0.046f, skin, 6);
    const V fw = {cosf(turn), sinf(turn), nod}, sdv = {-sinf(turn), cosf(turn), 0};
    {
        Ring r[5] = {{0, 0.045f, 0.040f}, {0.22f, 0.088f, 0.072f}, {0.55f, 0.098f, 0.080f}, {0.85f, 0.080f, 0.066f}, {1, 0.035f, 0.030f}};
        body(hc + V{0, 0, -0.115f}, hc + V{0, 0, 0.115f}, fw, r, 5, 8, skin);
        auto on = [&](float f, float s, float h) { return hc + fw * f + sdv * s + V{0, 0, h}; };
        limb(on(0.085f, 0, -0.005f), on(0.112f, 0, -0.022f), 0.012f, 0.014f, dim(skin, 0.93f), 4);             // the nose
        for (float sg : {-1.0f, 1.0f}) limb(on(0.084f, sg * 0.032f, 0.012f), on(0.093f, sg * 0.033f, 0.012f), 0.010f, 0.008f, dark, 4);   // eyes
        if (L.passenger && !L.woman && !child && (s0 >> 5) % 4 == 0) { Ring b[2] = {{0, 0.06f, 0.052f}, {1, 0.094f, 0.078f}}; body(hc + fw * 0.012f + V{0, 0, -0.122f}, hc + fw * 0.010f + V{0, 0, -0.045f}, fw, b, 2, 8, dim(L.hair, 1.1f)); }
        if (L.passenger && (s0 >> 7) % 5 == 0) for (float sg : {-1.0f, 1.0f}) limb(on(0.096f, sg * 0.034f, 0.012f), on(0.101f, sg * 0.034f, 0.012f), 0.024f, 0.024f, K(40, 60, 80, MAT_GLASS), 6);   // glasses
        // hair, a cap, a helmet
        if (L.hat == 2) { Ring h[3] = {{0, 0.125f, 0.112f}, {0.6f, 0.115f, 0.10f}, {1, 0.05f, 0.045f}}; body(hc + V{0, 0, 0.035f}, hc + V{0, 0, 0.16f}, fw, h, 3, 8, L.hatCol); }
        else if (L.hat == 1) {
            Ring h[3] = {{0, 0.103f, 0.088f}, {0.4f, 0.118f, 0.102f}, {1, 0.108f, 0.094f}};
            body(hc + V{0, 0, 0.055f}, hc + V{0, 0, 0.135f}, fw, h, 3, 8, L.hatCol);
            T(on(0.09f, 0.07f, 0.058f), on(0.09f, -0.07f, 0.058f), on(0.165f, 0, 0.045f), dark);
        } else if (!(cut == 4 && !L.woman)) {
            const float low = cut == 3 ? -0.035f : 0.0f, big = cut == 3 ? 1.16f : 1.07f;
            Ring h[4] = {{0, 0.090f * big, 0.080f * big}, {0.45f, 0.098f * big, 0.084f * big}, {0.8f, 0.082f * big, 0.070f * big}, {1, 0.035f, 0.030f}};
            body(hc + fw * -0.022f + V{0, 0, low}, hc + fw * -0.012f + V{0, 0, 0.133f + (cut == 3 ? 0.02f : 0.0f)}, fw, h, 4, 8, L.hair);
            if (L.woman && cut != 0) {   // long hair, or tied up
                if (cut == 2) limb(on(-0.105f, 0, 0.05f), on(-0.155f, 0, 0.04f), 0.045f, 0.035f, L.hair, 6);
                else { Ring g[3] = {{0, 0.055f, 0.088f}, {0.6f, 0.045f, 0.088f}, {1, 0.025f, 0.06f}}; body(on(-0.055f, 0, 0.04f), on(-0.075f, 0, cut == 3 ? -0.15f : -0.24f), fw, g, 3, 7, L.hair); }
            }
        } else { Ring h[2] = {{0, 0.100f, 0.083f}, {1, 0.097f, 0.081f}}; body(hc + fw * -0.012f + V{0, 0, -0.03f}, hc + fw * -0.012f + V{0, 0, 0.025f}, fw, h, 2, 8, L.hair); }
        if (L.muffs) for (float sg : {-1.0f, 1.0f}) limb(on(-0.01f, sg * 0.078f, 0), on(-0.01f, sg * 0.115f, 0), 0.040f, 0.034f, K(200, 44, 40), 6);
    }
    // what they have with them
    const Color cloth = K(46 + (s0 >> 5) % 150, 46 + (s0 >> 11) % 110, 56 + (s0 >> 17) % 130), steel = K(170, 174, 180, MAT_METAL);
    if (carry & 2) {   // a shopping bag in the left hand
        V h = hands[1];
        if (sit) h = {0.34f, 0.28f, 0.36f};
        block({h.f, h.s, h.h - 0.36f}, 0.28f, 0.12f, 0, 0.30f, (s0 >> 3) % 2 ? K(236, 190, 60, MAT_PAINT) : K(214, 60, 90, MAT_PAINT));
        for (float u : {-0.07f, 0.07f}) limb({h.f + u, h.s, h.h - 0.06f}, {h.f, h.s, h.h + 0.02f}, 0.006f, 0.006f, dark, 3);
    }
    if (L.backpack) {
        Ring r[3] = {{0, 0.085f, 0.13f}, {0.6f, 0.095f, 0.145f}, {1, 0.05f, 0.11f}};
        V b = sit ? V{0.30f, -0.30f, 0.02f} : V{back - 0.19f, 0, hip + 0.10f};
        body(b, b + V{0, 0, 0.43f}, {1, 0, 0}, r, 3, 8, cloth);
        if (!sit) for (float sg : {-1.0f, 1.0f}) limb({back + 0.115f, sg * 0.11f, hip + 0.22f}, {back + 0.02f, sg * 0.12f, sh + 0.02f}, 0.016f, 0.016f, dim(cloth, 0.7f), 4);
    }
    if (L.handbag && !sit) {
        block({0.0f, 0.25f * wide, hip - 0.16f}, 0.27f, 0.10f, 0, 0.19f, cloth);
        limb({0.05f, 0.24f * wide, hip + 0.02f}, {0, 0.16f * wide, sh + 0.02f}, 0.010f, 0.010f, dim(cloth, 0.7f), 4);
    }
    if (L.suitcase && !(carry & 4)) {
        // pulled along behind; standing or sitting it stands beside them
        const bool big = L.passenger && (s0 >> 15) % 2;
        const float hh = big ? 0.70f : 0.54f, w = big ? 0.46f : 0.36f;
        V h = walk ? hands[0] : sit ? V{0.30f, -0.34f, 0.92f} : V{0.10f, -0.36f, 0.92f};
        V c = walk ? V{h.f - 0.42f, h.s - 0.04f, 0.07f} : V{h.f, h.s, 0.07f}, lean = walk ? V{0.24f, 0, 0} : V{0, 0, 0};
        const Color k = L.passenger ? mt(cloth, MAT_PAINT) : K(28, 30, 36);
        V q[8];
        for (int i = 0; i < 8; i++) q[i] = c + (i & 4 ? lean + V{0, 0, hh} : V{0, 0, 0}) + V{(i & 1 ? 0.5f : -0.5f) * 0.25f, (i & 2 ? 0.5f : -0.5f) * w, 0};
        static const int f[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (auto& z : f) { T(q[z[0]], q[z[1]], q[z[2]], k); T(q[z[0]], q[z[2]], q[z[3]], k); }
        for (float u : {0.3f, 0.6f}) { V m = c + lean * u + V{0.128f, 0, hh * u}; block(m, 0.012f, w * 0.86f, 0, 0.02f, dim(k, 0.7f)); }   // ribs
        for (float sg : {-1.0f, 1.0f}) {
            limb(c + V{-0.05f, sg * (w * 0.4f - 0.02f), -0.03f}, c + V{-0.05f, sg * (w * 0.4f + 0.02f), -0.03f}, 0.04f, 0.04f, dark, 7);
            limb(c + lean + V{0, sg * w * 0.28f, hh}, h + V{0, sg * w * 0.28f, 0}, 0.009f, 0.009f, steel, 4);
        }
        limb(h + V{0, -w * 0.30f, 0}, h + V{0, w * 0.30f, 0}, 0.014f, 0.014f, dark, 5);
    }
    if (L.briefcase && !sit) {
        V h = hands[1];
        block({h.f, h.s, h.h - 0.33f}, 0.38f, 0.09f, 0, 0.27f, K(84, 58, 40));
        limb({h.f - 0.05f, h.s, h.h - 0.05f}, {h.f + 0.05f, h.s, h.h - 0.05f}, 0.014f, 0.014f, dark, 4);
    }
    if (child && (s0 >> 13) % 2) {   // a teddy bear
        const Color fur = K(150, 104, 64);
        V h = hands[1] + V{0.03f, 0, -0.10f};
        limb(h, h + V{0, 0, 0.13f}, 0.06f, 0.05f, fur);
        limb(h + V{0, 0, 0.13f}, h + V{0, 0, 0.23f}, 0.055f, 0.05f, fur);
    }
}
