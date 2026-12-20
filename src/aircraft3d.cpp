// aircraft3d.cpp - C++ port of the parametric aircraft builder in Airliner/src/plane3d.js.
// Model axes while building (as in the original): x forward (nose at +L/2), y to the side,
// z up, fuselage centreline at z = 0, metres. Converted to raylib axes (x, up, side) at the end.
#include "aircraft3d.h"
#include "render3d.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

// Part colours (the materials of plane3d.js). cSkin is the fuselage skin: its colour is not used,
// the shader paints it per pixel; it is told apart from white paint by its alpha.
const Color cBody = {240, 243, 246, 255}, cSkin = {240, 243, 246, 254}, cBelly = {198, 204, 212, 255}, cWing = {178, 188, 198, 255};
const Color cMetal = {206, 212, 218, 255}, cDark = {24, 28, 36, 255}, cTire = {34, 36, 40, 255};
const Color cStrut = {146, 154, 162, 255}, cHot = {112, 106, 102, 255}, cGlass = {28, 38, 54, 255};
const Color cFlap = {150, 160, 170, 255}, cProp = {36, 40, 46, 255}, cFan = {52, 60, 72, 255}, cSpin = {214, 219, 224, 255};
// Airline paint: tail colour, second colour, how the scheme divides the fuselage (see the
// fuselage painter in render3d.cpp), and whether the engines carry the tail colour.
struct Livery { Color tail, stripe; int scheme; bool colourEngines; };
const Livery kLiveryBase[] = {
    {{0, 70, 170, 255}, {0, 150, 220, 255}, 1, false},
    {{200, 30, 40, 255}, {120, 20, 30, 255}, 2, false},
    {{245, 130, 0, 255}, {60, 60, 70, 255}, 3, true},
    {{10, 120, 90, 255}, {200, 170, 40, 255}, 4, true},
    {{90, 40, 150, 255}, {220, 60, 140, 255}, 1, true},
    {{20, 40, 90, 255}, {200, 30, 40, 255}, 0, false},
    {{0, 160, 170, 255}, {240, 200, 40, 255}, 3, false},
    {{250, 200, 0, 255}, {30, 30, 30, 255}, 4, false},
};
// One livery per airline: the first eight drawn by hand, the others mixed from a palette - a tail
// colour, a second colour that stands out against it, the scheme and the engines.
const int kLiveryCount = 240;
const Livery* liveryTable() {
    static Livery t[kLiveryCount];
    static bool made = false;
    if (made) return t;
    made = true;
    const int nb = (int)(sizeof kLiveryBase / sizeof kLiveryBase[0]);
    for (int i = 0; i < kLiveryCount; i++) {
        if (i < nb) { t[i] = kLiveryBase[i]; continue; }
        float hue = fmodf((float)i * 47.0f, 360.0f);
        float sat = 0.55f + 0.4f * (float)((i * 7) % 5) / 4.0f, val = 0.45f + 0.5f * (float)((i * 3) % 4) / 3.0f;
        Color tail = ColorFromHSV(hue, sat, val);
        Color stripe = (i % 3 == 0) ? Color{40, 40, 48, 255} : ColorFromHSV(fmodf(hue + 150.0f + (float)(i % 4) * 25.0f, 360.0f), 0.8f, 0.85f);
        t[i] = {tail, stripe, i % 5, (i % 2) == 1};
    }
    return t;
}

const float D2R = 3.14159265f / 180.0f;

typedef std::vector<Vector3> Ring;

bool sameC(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool sameCA(Color a, Color b) { return sameC(a, b) && a.a == b.a; }
// the surface material that goes with a part colour
int matOf(Color c) {
    if (c.a == cSkin.a) return MAT_FUSELAGE;
    if (sameC(c, cTire)) return MAT_RUBBER;
    if (sameC(c, cMetal) || sameC(c, cStrut) || sameC(c, cHot) || sameC(c, cSpin)) return MAT_METAL;
    if (sameC(c, cGlass)) return MAT_GLASS;
    if (sameC(c, cDark) || sameC(c, cFan) || sameC(c, cProp)) return MAT_MATTE;
    return MAT_PAINT;
}

float sstep(float a, float b, float x) {
    x = (x - a) / (b - a);
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}
// a value of the outline table, or what the builder takes when it was not given (NAN)
float orDef(float v, float d) { return std::isnan(v) ? d : v; }
float orNZ(float v, float d) { return std::isnan(v) || v == 0 ? d : v; }

Vector3 centroid(const Ring& r) {
    Vector3 c = {0, 0, 0};
    for (auto& p : r) { c.x += p.x; c.y += p.y; c.z += p.z; }
    float k = r.empty() ? 1.0f : 1.0f / r.size();
    return {c.x * k, c.y * k, c.z * k};
}

// lathe profile point: distance along the axis, radius, and the colour of the skin from this
// point to the next (alpha 0: the colour the lathe was called with)
struct LP { float a, r; Color c = {0, 0, 0, 0}; };

// Small indexed mesh builder with per-vertex colours.
struct MB {
    std::vector<Vector3> v;
    std::vector<Color> col;
    std::vector<unsigned char> mat;   // surface material per vertex
    std::vector<int> ns;              // the vertex whose normal this one shares (itself as a rule)
    std::vector<int> t;
    int forceMat = -1;                // >= 0: every new vertex gets this material

    // share >= 0: a second vertex at the place of an earlier one, for another colour; the two are
    // shaded as one, so a change of colour does not show as a crease
    int vert(Vector3 p, Color c, int share = -1) {
        v.push_back(p);
        col.push_back(c);
        mat.push_back((unsigned char)(forceMat >= 0 ? forceMat : matOf(c)));
        ns.push_back(share >= 0 ? share : (int)v.size() - 1);
        return (int)v.size() - 1;
    }

    // a triangle, turned so that it faces away from ref (or towards it when inside is set)
    void tri(int a, int b, int c, const Vector3* ref, bool inside = false) {
        Vector3 A = v[a], U = Vector3Subtract(v[b], A), W = Vector3Subtract(v[c], A);
        Vector3 N = Vector3CrossProduct(U, W);
        if (Vector3LengthSqr(N) < 1e-12f) return;
        if (ref) {
            Vector3 cen = {A.x + (U.x + W.x) / 3, A.y + (U.y + W.y) / 3, A.z + (U.z + W.z) / 3};
            if ((Vector3DotProduct(N, Vector3Subtract(cen, *ref)) < 0) != inside) std::swap(b, c);
        }
        t.push_back(a); t.push_back(b); t.push_back(c);
    }

    // Skin over a list of rings. fc gives the colour of each face (i: between ring i and the next,
    // k: round the ring). Vertices are shared, so the skin shades smoothly. refs: the point each
    // band of the skin faces away from, in place of the middle of its two rings.
    void tube(const std::vector<Ring>& rings, const std::function<Color(int, int)>& fc, bool loop, bool inside = false,
              const std::vector<Vector3>* refs = nullptr) {
        int nr = (int)rings.size();
        if (nr < 2) return;
        int n = (int)rings[0].size(), kk = loop ? n : n - 1;
        struct Slot { int idx[4]; Color c[4]; int n; };
        std::vector<Slot> slots((size_t)nr * n, Slot{{0, 0, 0, 0}, {}, 0});
        auto at = [&](int i, int k, Color c) {
            Slot& s = slots[(size_t)i * n + k];
            for (int j = 0; j < s.n; j++) if (sameCA(s.c[j], c)) return s.idx[j];
            int id = vert(rings[i][k], c, s.n ? s.idx[0] : -1);
            if (s.n < 4) { s.idx[s.n] = id; s.c[s.n] = c; s.n++; }
            return id;
        };
        for (int i = 0; i + 1 < nr; i++) {
            Vector3 ref;
            if (refs) ref = (*refs)[i];
            else {
                Vector3 c0 = centroid(rings[i]), c1 = centroid(rings[i + 1]);
                ref = {(c0.x + c1.x) / 2, (c0.y + c1.y) / 2, (c0.z + c1.z) / 2};
            }
            for (int k = 0; k < kk; k++) {
                int k2 = (k + 1) % n;
                Color c = fc(i, k);
                int a = at(i, k, c), b = at(i, k2, c), d = at(i + 1, k2, c), e = at(i + 1, k, c);
                tri(a, b, d, &ref, inside);
                tri(a, d, e, &ref, inside);
            }
        }
    }
    void tube(const std::vector<Ring>& rings, Color c, bool loop) {
        tube(rings, [c](int, int) { return c; }, loop);
    }

    void cap(const Ring& ring, Color c, Vector3 dir) {
        Vector3 cn = centroid(ring);
        int ci = vert(cn, c);
        std::vector<int> id;
        for (auto& p : ring) id.push_back(vert(p, c));
        Vector3 ref = {cn.x - dir.x * 1000, cn.y - dir.y * 1000, cn.z - dir.z * 1000};
        int n = (int)ring.size();
        for (int k = 0; k < n; k++) tri(ci, id[k], id[(k + 1) % n], &ref);
    }

    // one ring of a body of revolution about direction d (a unit axis) from point c
    static Ring latheRing(Vector3 c, Vector3 d, float a, float r, int seg) {
        Vector3 u = fabsf(d.x) > 0.5f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
        Vector3 w = fabsf(d.z) > 0.5f ? Vector3{0, 1, 0} : Vector3{0, 0, 1};
        Ring out;
        for (int k = 0; k < seg; k++) {
            float th = k / (float)seg * 2 * PI, cu = sinf(th) * r, cw = cosf(th) * r;
            out.push_back({c.x + d.x * a + u.x * cu + w.x * cw, c.y + d.y * a + u.y * cu + w.y * cw,
                           c.z + d.z * a + u.z * cu + w.z * cw});
        }
        return out;
    }

    // body of revolution about an axis-aligned direction d from point c. A sharp corner in the
    // profile starts a new smoothing group; inside: seen from within (an intake duct)
    void lathe(Vector3 c, Vector3 d, const std::vector<LP>& prof, int seg, Color mat, bool inside = false) {
        if (prof.size() < 2) return;
        auto axp = [&](float a) { return Vector3{c.x + d.x * a, c.y + d.y * a, c.z + d.z * a}; };
        std::vector<Ring> grp;
        std::vector<Color> mats;
        std::vector<Vector3> refs;
        auto flush = [&]() {
            if (grp.size() > 1) tube(grp, [&](int i, int) { return mats[i]; }, true, inside, &refs);
        };
        grp.push_back(latheRing(c, d, prof[0].a, prof[0].r, seg));
        for (size_t i = 1; i < prof.size(); i++) {
            const LP &p0 = prof[i - 1], &p1 = prof[i];
            float da = p1.a - p0.a, dr = p1.r - p0.r;
            if (i > 1) {
                const LP& q = prof[i - 2];
                float da0 = p0.a - q.a, dr0 = p0.r - q.r, den = sqrtf((da * da + dr * dr) * (da0 * da0 + dr0 * dr0));
                if ((da * da0 + dr * dr0) / (den > 0 ? den : 1) < .7f) {
                    flush();
                    grp.clear(); mats.clear(); refs.clear();
                    grp.push_back(latheRing(c, d, p0.a, p0.r, seg));
                }
            }
            mats.push_back(p0.c.a ? p0.c : mat);
            // a flat face across the axis has the axis point in its own plane: it looks along the axis
            refs.push_back(fabsf(da) < 1e-4f ? axp(p0.a + (dr > 0 ? 1e3f : -1e3f)) : axp((p0.a + p1.a) / 2));
            grp.push_back(latheRing(c, d, p1.a, p1.r, seg));
        }
        flush();
    }

    void rod(Vector3 a, Vector3 b, float r, Color c, int seg = 6) {
        Vector3 d = Vector3Normalize(Vector3Subtract(b, a));
        Vector3 u = fabsf(d.x) > 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
        Vector3 w = Vector3Normalize(Vector3CrossProduct(d, u));
        u = Vector3CrossProduct(w, d);
        auto ring = [&](Vector3 p) {
            Ring out;
            for (int k = 0; k < seg; k++) {
                float th = k / (float)seg * 2 * PI, cu = sinf(th) * r, cw = cosf(th) * r;
                out.push_back({p.x + u.x * cu + w.x * cw, p.y + u.y * cu + w.y * cw, p.z + u.z * cu + w.z * cw});
            }
            return out;
        };
        tube({ring(a), ring(b)}, c, true);
    }

    // everything added since the mark is copied to the other side (y -> -y)
    void mirror(size_t v0, size_t t0) {
        size_t nv = v.size(), nt = t.size();
        int off = (int)(nv - v0);
        for (size_t i = v0; i < nv; i++) {
            v.push_back({v[i].x, -v[i].y, v[i].z});
            col.push_back(col[i]);
            mat.push_back(mat[i]);
            ns.push_back(ns[i] + off);
        }
        for (size_t i = t0; i + 2 < nt; i += 3) {
            int a = t[i] + off, b = t[i + 2] + off, c = t[i + 1] + off;  // winding flips with the mirror
            t.push_back(a); t.push_back(b); t.push_back(c);
        }
    }
};

// builder mesh -> GPU mesh. Builder axes (x fwd, y side, z up) become raylib (x fwd, y up, z side).
bool toMesh(const MB& M, float zOff, Mesh& outMesh) {
    size_t vc = M.v.size(), tc = M.t.size() / 3;
    if (vc == 0 || vc > 65000 || tc == 0) return false;   // the indices are 16 bits wide
    std::vector<Vector3> nrm(vc, Vector3{0, 0, 0});
    for (size_t i = 0; i < tc; i++) {
        int a = M.t[3 * i], b = M.t[3 * i + 1], c = M.t[3 * i + 2];
        Vector3 N = Vector3CrossProduct(Vector3Subtract(M.v[b], M.v[a]), Vector3Subtract(M.v[c], M.v[a]));
        int na = M.ns[a], nb = M.ns[b], nc = M.ns[c];
        nrm[na] = Vector3Add(nrm[na], N); nrm[nb] = Vector3Add(nrm[nb], N); nrm[nc] = Vector3Add(nrm[nc], N);
    }
    Mesh mesh{};
    mesh.vertexCount = (int)vc;
    mesh.triangleCount = (int)tc;
    mesh.vertices = (float*)MemAlloc((unsigned int)(vc * 3 * sizeof(float)));
    mesh.normals = (float*)MemAlloc((unsigned int)(vc * 3 * sizeof(float)));
    mesh.colors = (unsigned char*)MemAlloc((unsigned int)(vc * 4));
    mesh.texcoords = (float*)MemAlloc((unsigned int)(vc * 2 * sizeof(float)));
    mesh.indices = (unsigned short*)MemAlloc((unsigned int)(tc * 3 * sizeof(unsigned short)));
    for (size_t i = 0; i < vc; i++) {
        Vector3 N = Vector3Normalize(nrm[M.ns[i]]);
        mesh.vertices[3 * i] = M.v[i].x; mesh.vertices[3 * i + 1] = M.v[i].z - zOff; mesh.vertices[3 * i + 2] = M.v[i].y;
        mesh.normals[3 * i] = N.x; mesh.normals[3 * i + 1] = N.z; mesh.normals[3 * i + 2] = N.y;
        Color c = M.col[i];
        mesh.colors[4 * i] = c.r;
        mesh.colors[4 * i + 1] = c.g;
        mesh.colors[4 * i + 2] = c.b;
        mesh.colors[4 * i + 3] = 255;
        mesh.texcoords[2 * i] = (float)M.mat[i];   // material id for the shader
        mesh.texcoords[2 * i + 1] = 0;
    }
    for (size_t i = 0; i < tc * 3; i++) mesh.indices[i] = (unsigned short)M.t[i];
    // without a window (the tests run the operations headless; they only need the door position)
    // there is no GPU to send the mesh to
    if (IsWindowReady()) UploadMesh(&mesh, false);
    outMesh = mesh;
    return true;
}

// the same part for the other side of the aircraft (y -> -y)
MB mirrored(const MB& B) {
    MB out = B;
    for (auto& p : out.v) p.y = -p.y;
    for (size_t i = 0; i + 2 < out.t.size(); i += 3) std::swap(out.t[i + 1], out.t[i + 2]);
    return out;
}

// height of the wing section at chord fraction x (0 = leading edge), following the mesh facets exactly
float afH(float x, bool upper) {
    static const float xs[] = {0, .012f, .05f, .13f, .26f, .42f, .62f, .82f, 1};
    auto th = [](float x) { return 5 * (.2969f * sqrtf(x) - .126f * x - .3516f * x * x + .2843f * x * x * x - .1036f * x * x * x * x); };
    for (int i = 0; i < 8; i++)
        if (x <= xs[i + 1]) {
            float u = (x - xs[i]) / (xs[i + 1] - xs[i]), h = th(xs[i]) + (th(xs[i + 1]) - th(xs[i])) * u;
            return upper ? h * 1.15f : -h * .85f;
        }
    return 0;
}

// aerofoil section: upper surface from the trailing edge to the leading edge, then the lower surface back
struct AFPoint { float x, h; };
std::vector<AFPoint> makeAerofoil() {
    const float xs[] = {1, .82f, .62f, .42f, .26f, .13f, .05f, .012f};
    auto th = [](float x) { return 5 * (.2969f * sqrtf(x) - .126f * x - .3516f * x * x + .2843f * x * x * x - .1036f * x * x * x * x); };
    std::vector<AFPoint> out;
    for (float x : xs) out.push_back({x, th(x) * 1.15f});
    out.push_back({0, 0});
    for (int i = 7; i >= 0; i--) out.push_back({xs[i], -th(xs[i]) * .85f});
    return out;
}

// lifting-surface station: leading-edge point, chord, thickness direction in the y-z plane, thickness ratio
struct St { Vector3 p; float c; float ny, nz; float t; };

// A lifting surface through its stations. le: a bare-metal leading edge, and on a wing or a
// tailplane the flaps and control surfaces set off at the trailing edge. mats: a colour for each
// piece between two stations. cap: the last station is closed, cap0: the first one too. aft: how
// many pieces of the section, counted from the trailing edge, are flap (2 = the last 38% of the
// chord; a delta, whose chord is very long, takes 1).
void surf(MB& M, const std::vector<St>& st, Color mat, bool le = false, bool capTip = true, bool cap0 = false,
          const std::vector<Color>* mats = nullptr, int aft = 2) {
    static const std::vector<AFPoint> AF = makeAerofoil();
    int n = (int)st.size();
    if (n < 2) return;
    std::vector<Ring> rings;
    for (auto& s : st) {
        Ring r;
        for (auto& a : AF) {
            float h = a.h * s.t * s.c;
            r.push_back({s.p.x - a.x * s.c, s.p.y + s.ny * h, s.p.z + s.nz * h});
        }
        rings.push_back(r);
    }
    M.tube(rings, [&](int i, int k) -> Color {
        Color mt = mats ? (*mats)[i] : mat;
        if (!le) return mt;
        if (k >= 6 && k <= 9) return cMetal;
        return sameC(mt, cWing) && (k < aft || k > 15 - aft) ? cFlap : mt;
    }, false);
    if (capTip) M.cap(rings[n - 1], mats ? (*mats)[n - 2] : mat, Vector3Subtract(st[n - 1].p, st[n - 2].p));
    if (cap0) M.cap(rings[0], mat, Vector3Subtract(st[0].p, st[1].p));
}

// ---- the nose
// Each family of aircraft has a nose of its own (AcShape ns*, from shapes.js): how low its tip is,
// where the windscreen stands on its top line and how steep, how far back the top, the bottom and
// the sides reach the cabin's section, how pointed the radome is, and the panes of its flight
// deck. A type with none gets one by rule from its size and layout. Lengths in metres from the
// tip, heights in metres from the middle line of the fuselage.
struct Nose {
    float zn, x0, z0, x1, z1, Lt, Lb, Lw, rk, rb, brow, cq, wq, ng, d1, xr;   // ng, d1, xr: 0 = by rule
    bool fam;
    // the glass: style, sill, top and rear end of the side panes, and the measures of each style
    char s;
    float zs, zt, x2, ha, nh, nw, sl, sp, pw;
    int n, gn;
    bool mask, eb;
};

Nose noseOf(const AcShape& p, float W, float R, float Rz) {
    Nose o{};
    bool fam = p.hasNs && !std::isnan(p.nsTip) && !std::isnan(p.nsTop[4]) && p.nsTop[2] > p.nsTop[0];
    float sf = sqrtf(fmaxf(.5f, fminf(1.5f, R / 1.975f)));
    if (fam) {
        o.zn = p.nsTip; o.x0 = p.nsTop[0]; o.z0 = p.nsTop[1]; o.x1 = p.nsTop[2]; o.z1 = p.nsTop[3]; o.Lt = p.nsTop[4];
        o.Lb = orNZ(p.nsBot, o.Lt); o.Lw = orNZ(p.nsPlan, o.Lt);
        o.rk = orDef(p.nsRad[0], .45f); o.rb = orNZ(p.nsRad[1], p.nt);
        o.brow = orDef(p.nsBrow, .6f); o.cq = orNZ(p.nsChin, .5f); o.wq = orNZ(p.nsWq, .62f);
        o.ng = orNZ(p.nsNg, 0); o.d1 = orNZ(p.nsD1, 0); o.xr = orNZ(p.nsXr, 0);
        o.s = p.ckS ? p.ckS : 'r';
        o.zs = orDef(p.ckZs, o.z0 - .13f * sf); o.zt = orDef(p.ckZt, o.z1 - .03f); o.x2 = orDef(p.ckX2, o.x1 + 1.15f * sf);
        o.n = p.ckN ? p.ckN : 2;
    } else {
        float Ln0 = p.nf * W, zn = -p.nd * Rz, Lt = .84f * Ln0;
        bool wide = W > 4.6f;
        o.zn = zn;
        o.x0 = fmaxf(.45f, (wide ? .19f : .3f) * Lt);
        o.z0 = zn + (Rz - zn) * (wide ? .35f : .42f);
        o.x1 = o.x0 + .55f * sf;
        o.z1 = fminf(o.z0 + .5f * sf, Rz - .12f);
        o.Lt = fmaxf(Lt, o.x1 + .8f); o.Lb = 1.06f * Ln0; o.Lw = .9f * Ln0;
        o.rk = p.kind == 'd' ? .85f : .45f; o.rb = p.nt; o.brow = p.kind == 'd' ? 0 : .6f; o.cq = .5f; o.wq = .62f;
        o.s = 'r'; o.zs = o.z0 - .13f * sf; o.zt = o.z1 - .03f; o.x2 = o.x1 + 1.15f * sf;
        o.n = p.gp ? p.gp : 2;
    }
    o.fam = fam;
    o.ha = orNZ(p.ckHa, .3f); o.nh = orNZ(p.ckNh, .2f); o.nw = orNZ(p.ckNw, .2f);
    o.sl = orDef(p.ckSl, .14f); o.sp = orNZ(p.ckSp, .5f); o.pw = orNZ(p.ckPw, .07f);
    o.gn = fam ? p.ckGn : 0;
    o.mask = p.mask != 0; o.eb = p.eb != 0;
    return o;
}

typedef std::vector<float> Poly;   // an outline in the side view: x, z, x, z, ...

// the sides of an outline as lines: for each, the way out of the outline (x, z) and how far along it the side lies
Poly sides(const Poly& q) {
    int n = (int)q.size() / 2;
    float a = 0;
    Poly out;
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; a += q[2 * i] * q[2 * j + 1] - q[2 * j] * q[2 * i + 1]; }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float dx = q[2 * j] - q[2 * i], dz = q[2 * j + 1] - q[2 * i + 1], l = sqrtf(dx * dx + dz * dz);
        if (l < 1e-4f) continue;
        float nx = (a > 0 ? dz : -dz) / l, nz = (a > 0 ? -dx : dx) / l;
        out.push_back(nx); out.push_back(nz); out.push_back(nx * q[2 * i] + nz * q[2 * i + 1]);
    }
    return out;
}

// the outline drawn tight round a set of points
Poly hullOf(const Poly& q) {
    std::vector<Vector2> p, lo, up;
    for (size_t i = 0; i + 1 < q.size(); i += 2) p.push_back({q[i], q[i + 1]});
    std::sort(p.begin(), p.end(), [](Vector2 a, Vector2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    auto cr = [](Vector2 o, Vector2 a, Vector2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    for (size_t i = 0; i < p.size(); i++) {
        while (lo.size() >= 2 && cr(lo[lo.size() - 2], lo[lo.size() - 1], p[i]) <= 0) lo.pop_back();
        lo.push_back(p[i]);
    }
    for (size_t i = p.size(); i-- > 0;) {
        while (up.size() >= 2 && cr(up[up.size() - 2], up[up.size() - 1], p[i]) <= 0) up.pop_back();
        up.push_back(p[i]);
    }
    if (!lo.empty()) lo.pop_back();
    if (!up.empty()) up.pop_back();
    Poly out;
    for (auto& v : lo) { out.push_back(v.x); out.push_back(v.y); }
    for (auto& v : up) { out.push_back(v.x); out.push_back(v.y); }
    return out;
}

// The panes of the flight deck as outlines in the side view, each as its sides (see sides()).
// topAt: the top line of the fuselage at a distance from the nose.
struct Glass { std::vector<Poly> P; Poly mask; float x0, x1, z0, z1, zs, zh, x2; };
Glass glassOf(const Nose& NO, const std::function<float(float)>& topAt) {
    float x0 = NO.x0, z0 = NO.z0, x1 = NO.x1, z1 = NO.z1, pw = NO.pw, zs = NO.zs, zt = fminf(NO.zt, z1 - .01f), x2 = NO.x2, ha = NO.ha;
    char st = NO.s;
    float xa = x1 + .04f, xb = xa + .03f, xm = xa + pw + (x2 - xa - pw) * NO.sp, h = zt - zs;
    std::vector<Poly> P;
    // the sill: level, or on the early Boeings and the Douglas jets rising to the rear from its lowest point at the first post
    auto sill = [&](float x) { return st == 'b' ? zs + (h - ha) * fmaxf(0.0f, x - xb) / (x2 - xb) : zs; };
    // the windscreen: from its foot on the middle line up the nose to its head, down its rear post to the sill, and forward
    P.push_back({x0 - .03f, z0 + .09f, x1, z1 + .09f, xa, zt, xb, zs, x0 + .13f, z0 - .1f});
    if (NO.n > 1) {
        P.push_back({xa + pw, zt, xm - pw / 2, zt, xm - pw / 2, sill(xm - pw / 2), xb + pw, sill(xb + pw)});
        if (st == 'a') P.push_back({xm + pw / 2, zt, x2, zt, x2, zs + NO.nh, x2 - NO.nw, zs, xm + pw / 2, zs});                 // a corner cut off
        else if (st == 'b') P.push_back({xm + pw / 2, zt, x2, zt - .02f, x2, zt - ha, xm + pw / 2, sill(xm + pw / 2)});       // tapering
        else if (st == 'c') P.push_back({xm + pw / 2, zt, x2 - NO.sl, zt, x2, zs + .04f, x2 - .03f, zs, xm + pw / 2, zs});   // slanted at the rear
        else if (st == 'x' || st == 'd') P.push_back({xm + pw / 2, zt, x2 - .46f * (x2 - xm), zt, x2, zs + .56f * h, x2 - .16f, zs + .03f, xm + pw / 2, zs});   // drawn to a point
        else P.push_back({xm + pw / 2, zt, x2, zt, x2, zs, xm + pw / 2, zs});
    } else if (st == 'r') P.push_back({xa + pw, zt, x2, zt, x2, zs, xb + pw, zs});
    else P.push_back({xa + pw, zt, x2 - .42f * (x2 - xa), zt, x2, zs + .56f * h, x2 - .17f, zs + .03f, xb + pw, zs});          // one long pane drawn to a point
    if (NO.eb) {   // the small windows in the roof of the early jets, kept below the middle line
        auto ez = [&](float x, float z) { return fminf(z, topAt(x) - .13f); };
        float e0 = xa + pw + .05f, e1 = xm - .03f, e2 = xm + .1f, e3 = x2 - .28f;
        P.push_back({e0 + .1f, ez(e0 + .1f, zt + .4f), e1, ez(e1, zt + .4f), e1, zt + .19f, e0, zt + .19f});
        P.push_back({e2, ez(e2, zt + .4f), e3 - .14f, ez(e3 - .14f, zt + .38f), e3, zt + .19f, e2, zt + .19f});
    }
    Poly all;
    for (auto& q : P) all.insert(all.end(), q.begin(), q.end());
    // the glazed nose the navigator sat in, on the early Tupolevs (not part of the mask, not parted on the middle line)
    if (NO.gn) {
        P.push_back({.14f, NO.zn + .2f, .82f, NO.zn + .66f, .82f, NO.zn + .12f, .16f, NO.zn + .03f});
        P.push_back({.16f, NO.zn - .05f, .82f, NO.zn + .04f, .82f, NO.zn - .5f, .22f, NO.zn - .3f});
        all.insert(all.end(), P[P.size() - 1].begin(), P[P.size() - 1].end());
        all.insert(all.end(), P[P.size() - 2].begin(), P[P.size() - 2].end());
    }
    Glass G;
    float bx0 = 1e9f, bx1 = -1e9f, bz0 = 1e9f, bz1 = -1e9f;
    for (size_t i = 0; i + 1 < all.size(); i += 2) {
        bx0 = fminf(bx0, all[i]); bx1 = fmaxf(bx1, all[i]);
        bz0 = fminf(bz0, all[i + 1]); bz1 = fmaxf(bz1, all[i + 1]);
    }
    for (auto& q : P) G.P.push_back(sides(q));
    if (NO.mask) G.mask = sides(hullOf(all));
    G.x0 = bx0 - .12f; G.x1 = bx1 + .12f; G.z0 = bz0 - .12f; G.z1 = bz1 + .12f;
    G.zs = zs; G.zh = fmaxf(.1f, zt - zs); G.x2 = x2;
    return G;
}

// Moving parts are separate meshes drawn with their own transform.
enum { P_GEAR, P_PROP, P_SLEEVE, P_FLAP, P_SPOILER };
struct Part {
    int kind = P_GEAR;
    Mesh mesh{};
    bool owns = true;               // false: the mesh is shared with an earlier part
    Vector3 pos = {0, 0, 0};        // propellers and reverser sleeves: where the shared mesh sits
    Vector3 pivot = {0, 0, 0}, axis = {0, 0, 1}, slide = {0, 0, 0};   // hinged surfaces
    float maxAng = 0;               // hinged surfaces: the angle when fully out; propellers: where the blades stand
};
struct PartSrc { int kind; MB mb; Vector3 pivot, axis, slide; float maxAng; };

struct Built {
    Mesh mesh{};
    bool ok = false;
    unsigned long long used = 0;    // when it was last asked for
    float doorFwd = 0, doorSide = 2, sill = 3;
    std::vector<AcDoor> doors;
    AcPaint paint{};
    std::vector<Part> parts;
    float gearX = 0;                                   // main gear position: the aircraft pitches about it
    float sit = 0;                                     // a tail-wheel type stands nose up by this much (degrees)
    Vector3 tip = {0, 2, 10}, top = {0, 4, 0}, lamp = {3, 1, 2};   // wing tip (right), fuselage top, landing light (right)
};

std::map<std::string, Built> g_cache;
unsigned long long g_uses = 0;
void drop(Built& b) {
    if (!b.ok || !IsWindowReady()) return;
    UnloadMesh(b.mesh);
    for (auto& q : b.parts) if (q.owns) UnloadMesh(q.mesh);
}

// One aircraft, after build() in plane3d.js: the same outline from the same figures. What moves
// in the game (landing gear, propellers, reverser sleeves, flaps, spoilers) is built apart.
Built build(const AircraftInfo& A, int livery) {
    Built out;
    if (!A.shape) return out;
    const AcShape& p = *A.shape;
    const Livery& liv = liveryTable()[((livery % kLiveryCount) + kLiveryCount) % kLiveryCount];
    // the colours the livery fills in: tail, engines, wingtips, wing-root fairing, propeller nacelles
    const Color cLiv = liv.tail;
    const Color cNac = !p.modern ? cMetal : liv.colourEngines ? cLiv : cBody;
    const Color cTip = p.modern ? cLiv : cWing;
    const Color cFair = (liv.scheme == 3 || liv.scheme == 4) ? cLiv : cBelly;
    const Color nmat = p.modern ? cBody : cMetal;
    const char kind = p.kind;
    const std::string et = p.et ? p.et : "f";
    const bool prop = p.prop, delta = kind == 'd', rear = kind == 'r';
    const float L = A.L, span = A.span, W = A.W, R = W / 2, Rz = R * p.h, b2 = span / 2;

    MB M, G;                         // airframe, landing gear
    std::vector<PartSrc> srcs;       // flaps and spoilers of the right wing
    struct Hub { Vector3 c; float phase; };
    struct Rev { Vector3 c; float r, len; char type; int seg; };
    std::vector<Hub> hubs;           // propeller hubs of the right wing
    std::vector<Rev> revs;           // turbofan nacelles with a reverser sleeve (right side, or on the middle line)

    // ---- the nose (see noseOf): its top line is the radome, then the windscreen, a straight and steeper piece, then
    // the roof up to the height of the cabin; the bottom line and the sides reach the cabin's section in lengths of their own
    Nose NO = noseOf(p, W, R, Rz);
    float Ln = fmaxf(NO.Lt, fmaxf(NO.Lb, NO.Lw)), Lt = p.tf * W;
    if (Ln + Lt > .82f * L) {
        float f0 = .82f * L / (Ln + Lt);
        Lt *= f0; Ln *= f0; NO.x0 *= f0; NO.x1 *= f0; NO.Lt *= f0; NO.Lb *= f0; NO.Lw *= f0; NO.x2 *= f0; NO.d1 *= f0; NO.ng *= f0;
    }
    const float zn = NO.zn, tipH = p.tip * Rz, ztc = (2 * p.tu - 1) * (Rz - tipH);
    const bool hump = p.hump0 >= 0;
    const float hx[4] = {.02f * L, .09f * L, p.hump0 * L, p.hump1 * L};
    const float NX0 = NO.x0, NZ0 = NO.z0, NX1 = NO.x1, NZ1 = NO.z1, NLt = NO.Lt, NLb = NO.Lb, NLw = NO.Lw;
    const float ZT = hump ? 1.4f * Rz : Rz, wsl = (NZ1 - NZ0) / fmaxf(.01f, NX1 - NX0);
    // how the roof leaves the head of the windscreen: as steep as the glass (no brow), or flatter (a brow)
    const float rs = fminf(wsl * (1 - .45f * NO.brow), 2.6f * (ZT - NZ1) / fmaxf(.01f, NLt - NX1));
    // fuselage profile at a distance from the nose: half width, top, bottom, widest line, pear factor
    float pW = R, pT = Rz, pB = -Rz, pM = 0, pP = 0;
    auto prof = [&](float xn) {
        pP = 0;
        if (xn < Ln) {
            float t = xn < 0 ? 0 : xn, u;
            if (t < NX0) { u = t / NX0; pT = zn + (NZ0 - zn) * ((1 - NO.rk) * powf(1 - powf(1 - u, 1.8f), NO.rb) + NO.rk * u); }
            else if (t < NX1) pT = NZ0 + wsl * (t - NX0);
            else if (t < NLt) { u = (t - NX1) / (NLt - NX1); pT = NZ1 + (ZT - NZ1) * u * u * (3 - 2 * u) + rs * (NLt - NX1) * u * (1 - u) * (1 - u); }   // leaves the glass at slope rs, arrives level
            else pT = ZT;
            pB = t >= NLb ? -Rz : zn - (Rz + zn) * powf(1 - powf(1 - t / NLb, 2.4f), NO.cq);
            pW = t >= NLw ? R : R * powf(1 - powf(1 - t / NLw, 2.0f), NO.wq);
            pM = zn * (1 - pW / R);
            if (hump) pP = .3f * sstep(.3f * NLt, .95f * NLt, t);
        } else if (xn > L - Lt) {
            float t = (xn - (L - Lt)) / Lt;
            if (t > 1) t = 1;
            pW = R * (1 - (1 - p.tip) * powf(t, 1.7f));
            pT = Rz + (ztc + tipH - Rz) * t * t;
            pB = -Rz + (ztc - tipH + Rz) * powf(t, 1.5f);
            pM = (pT + pB) / 2;
        } else { pW = R; pT = Rz; pB = -Rz; pM = 0; }
        // the upper deck of a 747: as high as the nose brings it, down to the cabin's own roof behind
        if (hump && xn >= Ln) { float b = 1 - sstep(hx[2], hx[3], xn); pT += .4f * Rz * b; pP = .3f * b; }
    };

    // ---- fuselage
    const int NS = 28;
    std::vector<float> xs;
    {
        std::vector<float> first;
        for (float f : {.003f, .02f, .05f, .09f, .14f, .2f, .27f, .35f, .44f, .54f, .65f, .77f, .89f, 1.0f}) first.push_back(f * Ln);
        // and rings where the nose changes its line: at the foot and the head of the windscreen, where top, bottom and sides run out
        // (first the rings that must be there, then the others where they are not too close to one already chosen: a narrow
        // band of skin between two rings shows as a stripe in the light)
        std::vector<float> xk = {NX0, NX1};
        if (NX1 - NX0 > .5f) xk.push_back((NX0 + NX1) / 2);
        first.push_back(NLt); first.push_back(NLb); first.push_back(NLw);
        for (float x : first) {
            if (x > Ln - .02f || x < .003f) continue;
            bool close = false;
            for (float k : xk) if (fabsf(k - x) < (x < .6f ? .02f : .24f)) close = true;
            if (!close) xk.push_back(x);
        }
        xk.push_back(Ln);
        std::sort(xk.begin(), xk.end());
        xs = xk;
    }
    {
        float cab = L - Ln - Lt;
        int nc = std::max(3, (int)roundf(cab / (W * (hump ? .5f : .8f))));
        for (int i = 1; i <= nc; i++) xs.push_back(Ln + cab * i / nc);
        for (float f : {.1f, .22f, .36f, .5f, .64f, .78f, .9f, 1.0f}) xs.push_back(L - Lt + f * Lt);
    }
    // one ring of the fuselage. In the nose two things are done to its upper half. The break in the top line at the
    // windscreen is kept to the middle of the roof: down the sides the nose is smooth, as it is on the aircraft (Ts is
    // the top line with the break smoothed out, dv what the break adds on the middle line). And round the flight deck
    // the section is squarer than an ellipse: a flatter roof over the windscreen, steeper sides where the side panes are.
    auto fring = [&](float xn) {
        Ring out;
        float Ts, dv = 0, e = 1, w = fminf(.32f, xn * .5f), T0 = 0, T1 = 0;
        bool nose = xn < Ln && w > .02f;
        if (nose) { prof(xn - w); T0 = pT; prof(xn + w); T1 = pT; }
        prof(xn);
        Ts = pT;
        if (nose) {
            Ts = (T0 + 2 * pT + T1) / 4;
            dv = pT - Ts;
            e = 1 / (1 + .55f * sstep(NX0 - 1.2f, NX1 - .1f, xn) * (1 - sstep(NX1 + .5f, fmaxf(NX1 + 1.2f, NLt * .92f), xn)));
        }
        for (int k = 0; k < NS; k++) {
            float th = k / (float)NS * 2 * PI, sn = sinf(th), cs = cosf(th);
            if (cs > 0) {
                float c2 = e < 1 ? powf(cs, e) : cs, s2 = e < 1 ? (sn < 0 ? -1.0f : 1.0f) * powf(fabsf(sn), e) : sn;
                out.push_back({L / 2 - xn, pW * s2 * (1 - pP * cs), pM + (Ts - pM) * c2 + dv * cs * cs * cs * cs});
            } else out.push_back({L / 2 - xn, pW * sn, pM + (pM - pB) * cs});
        }
        return out;
    };
    {
        std::vector<Ring> fr;
        for (float xn : xs) fr.push_back(fring(xn));
        M.tube(fr, cSkin, true);
        M.cap(fr.front(), cSkin, {1, 0, 0});
        M.cap(fr.back(), p.tip > .2f ? cHot : cSkin, {-1, 0, 0});
    }

    // ---- wing planform
    const float cr0 = 2 * p.S / (span * (1 + p.tr)), ct = p.tr * cr0;
    const float tLE = tanf(p.sw * D2R) + (cr0 - ct) / (2 * span), tTE = tLE - (cr0 - ct) / b2;
    const float ymac = span / 6 * (1 + 2 * p.tr) / (1 + p.tr);
    float cmac = 2.0f / 3 * cr0 * (1 + p.tr + p.tr * p.tr) / (1 + p.tr), xac = L / 2 - p.xw * L;
    const float xle0 = xac + .25f * cmac + ymac * tLE, zw0 = p.high ? Rz * .8f : delta ? -Rz * .4f : -Rz * .5f;
    const float yr0 = R * .75f, tdh = tanf(p.dih * D2R), yk = p.kink * b2;
    // the delta's ogee: span position, leading edge and trailing edge as fractions of the length
    static const float OG[7][3] = {{0, .155f, .965f}, {.12f, .3f, .962f}, {.3f, .47f, .957f}, {.5f, .6f, .952f}, {.7f, .72f, .947f}, {.88f, .84f, .942f}, {1, .925f, .938f}};
    struct WS { float x, c, z; };    // leading-edge x, chord, z at a span position
    auto wing = [&](float y) {
        if (delta) {
            float e = y / b2;
            int j = 0;
            while (j < 5 && OG[j + 1][0] < e) j++;
            float f = (e - OG[j][0]) / (OG[j + 1][0] - OG[j][0]), xl = OG[j][1] + (OG[j + 1][1] - OG[j][1]) * f, xt = OG[j][2] + (OG[j + 1][2] - OG[j][2]) * f;
            return WS{L / 2 - xl * L, (xt - xl) * L, zw0 - e * e * .45f};
        }
        float c = cr0 + (ct - cr0) * y / b2;
        if (y < yk && tTE > 0) c += (yk - y) * tTE * p.ke;
        return WS{xle0 - y * tLE, c, zw0 + fmaxf(0.0f, y - yr0) * tdh};
    };
    auto tcAt = [&](float y) { float e = y / b2; return delta ? .03f : prop ? .17f - .05f * e : .135f - .04f * e; };
    auto wst = [&](float y) {
        WS w = wing(y);
        float dh = y > yr0 ? p.dih * D2R : 0;
        return St{{w.x, y, w.z}, w.c, -sinf(dh), cosf(dh), tcAt(y)};
    };
    if (delta) { xac = L / 2 - .64f * L; cmac = .2f * L; }

    // ---- belly (or, on a high wing, roof) fairing at the wing root
    if (p.fair > 0) {
        WS wr = wing(R);
        float cf = wr.c * (.6f + .12f * p.fair), xm = wr.x - wr.c * .55f;
        std::vector<Ring> frs;
        for (float u : {-1.0f, -.88f, -.66f, -.36f, 0.0f, .36f, .66f, .88f, 1.0f}) {
            float g = powf(1 - u * u, .6f), wf = R * (.5f + (p.high ? .42f : .52f + .06f * p.fair) * g);
            float za = p.high ? Rz * .35f : -Rz * (.8f + (.2f + .14f * p.fair) * g), zb = p.high ? Rz * (.8f + .3f * g) : -Rz * .25f;
            Ring r;
            for (int k = 0; k < 14; k++) {
                float th = k / 14.0f * 2 * PI;
                r.push_back({xm - u * cf, sinf(th) * wf, (za + zb) / 2 + cosf(th) * fabsf(zb - za) / 2});
            }
            frs.push_back(r);
        }
        M.tube(frs, p.high ? cBody : cFair, true);
    }

    // ---- engine nacelles by type. rev: a turbofan whose reverser sleeve the game slides back
    auto nacelle = [&](const std::string& type, float x, float y, float z, float d, float len, Color nm, int sg, bool rev) {
        float r = d / 2;
        Vector3 c = {x, y, z}, aft = {-1, 0, 0};
        auto P = [&](std::vector<LP> a) { for (auto& q : a) { q.a *= len; q.r *= r; } return a; };
        float fa;
        if (type == "f") {            // high-bypass fan: short cowl, the core standing out behind it
            M.lathe(c, aft, P({{0, .84f, cMetal}, {.035f, .93f}, {.2f, 1}, {.42f, .99f}, {.6f, .88f, cDark}, {.6f, .6f, cMetal}, {.83f, .4f, cDark}, {.83f, .3f, cHot}, {1, .05f}}), sg, nm);
            fa = .2f;
            if (rev) {
                M.lathe(c, aft, P({{.43f, .993f}, {.56f, .914f}}), sg, cDark);   // reverser cascades, seen when the sleeve slides back
                revs.push_back({c, r, len, 'f', sg});
            }
        } else if (type == "m") {     // long-duct fan
            M.lathe(c, aft, P({{0, .84f, cMetal}, {.03f, .93f}, {.16f, 1}, {.5f, .98f}, {.82f, .8f, cMetal}, {1, .62f, cDark}, {1, .46f, cHot}, {1.07f, .06f}}), sg, nm);
            fa = .16f;
            if (rev) {
                M.lathe(c, aft, P({{.53f, .972f}, {.64f, .91f}}), sg, cDark);
                revs.push_back({c, r, len, 'm', sg});
            }
        } else if (type == "j") {     // slim jet pod
            M.lathe(c, aft, P({{0, .78f, cMetal}, {.03f, .9f}, {.14f, 1}, {.6f, .97f}, {.86f, .8f, cMetal}, {1, .6f}}), sg, nm);
            M.cap(MB::latheRing(c, aft, len, .6f * r, sg), cDark, aft);
            fa = .1f;
        } else if (type == "c") {     // buried in the wing root: a duct through the wing
            M.lathe(c, aft, P({{0, .76f, cMetal}, {.03f, .93f}, {.12f, 1}, {.86f, 1, cMetal}, {1, .7f}}), sg, cWing);
            M.cap(MB::latheRing(c, aft, 0, .76f * r, sg), cDark, {1, 0, 0});
            M.cap(MB::latheRing(c, aft, len, .7f * r, sg), cDark, aft);
            return;
        } else if (type == "tp") {    // turboprop
            M.lathe(c, aft, P({{-.07f, .03f, cSpin}, {-.04f, .2f, cSpin}, {.01f, .3f, cSpin}, {.03f, .34f}, {.1f, .74f}, {.25f, 1}, {.6f, .92f}, {.85f, .6f}, {1, .1f}}), sg, nm);
            return;
        } else {                      // piston engine in a round cowling
            M.lathe(c, aft, P({{0, .72f, cMetal}, {.04f, .95f}, {.14f, 1}, {.34f, 1, cDark}, {.34f, .9f}, {.7f, .64f}, {1, .1f}}), sg, nm);
            M.lathe(c, aft, P({{0, .72f}, {.05f, .66f}}), sg, cDark, true);
            M.cap(MB::latheRing(c, aft, .05f * len, .66f * r, sg), cFan, {1, 0, 0});
            M.lathe(c, aft, P({{-.1f, .03f}, {-.07f, .14f}, {.05f, .14f}}), 8, cSpin);
            return;
        }
        float lip = type == "j" ? .78f : .84f;   // intake: lip, duct, fan face and spinner
        M.lathe(c, aft, P({{0, lip, cMetal}, {.04f, lip - .08f}, {fa, lip - .1f}}), sg, cDark, true);
        M.cap(MB::latheRing(c, aft, fa * len, (lip - .1f) * r, sg), cFan, {1, 0, 0});
        M.lathe(c, aft, P({{fa * .35f, .02f}, {fa * .65f, .17f}, {fa, .27f}}), 8, cSpin);
    };

    // ---- tail geometry
    const float Sv = p.sv * p.S * (p.fins == 3 ? .42f : 1.0f), bv = sqrtf(p.arv * Sv), cvr = 2 * Sv / (bv * (1 + p.lv)), cvt = p.lv * cvr, tv = tanf(p.swv * D2R);
    float xfte = -L / 2 + fmaxf(.03f * L, .5f), zfb;
    const bool banjo = kind == 't' && p.cs == 'b', sduct = (rear && p.n == 3) || (kind == 't' && p.cs == 's');
    if (banjo) {   // centre engine carried straight through the base of the fin
        float d2 = p.ed, l2 = orNZ(p.cl, d2 * 4.1f), x2 = -L / 2 + l2 + .2f;
        prof(L / 2 - (x2 - l2 / 2));
        float z2 = pT + d2 * .5f + .3f, ztop = pT;
        nacelle("m", x2, 0, z2, d2, l2, cSkin, 16, false);
        surf(M, {{{x2 - .12f * l2, 0, ztop - .5f}, l2 * .8f, 1, 0, .13f}, {{x2 - .22f * l2, 0, z2}, l2 * .7f, 1, 0, .13f}}, cSkin, false, false);
        zfb = z2 + d2 * .3f;
        xfte = x2 - l2 * .92f;
    } else { prof(L / 2 - (xfte + cvr * .5f)); zfb = pT - .12f * Rz; }
    const float xfle = xfte + cvr;
    surf(M, {{{xfle, 0, zfb}, cvr, 1, 0, .1f}, {{xfle - bv * tv, 0, zfb + bv}, cvt, 1, 0, .09f}}, cLiv, true);
    if (p.df > 0)   // dorsal fin
        surf(M, {{{xfle + p.df * cvr, 0, zfb - .05f}, (p.df + .4f) * cvr, 1, 0, .025f}, {{xfle - .3f * bv * tv, 0, zfb + .3f * bv}, .3f * cvr, 1, 0, .06f}}, cLiv, false, false);
    if (sduct) {   // intake of the centre engine on top of the fuselage, ahead of the fin
        float d3 = p.ed * .95f, l3 = d3 * .8f + cvr * .5f, x3 = xfle + d3 * .75f;
        prof(L / 2 - x3);
        Vector3 c3 = {x3, 0, pT + d3 * .36f}, aft = {-1, 0, 0};
        M.lathe(c3, aft, {{0, .84f * d3 / 2, cMetal}, {.05f * l3, .95f * d3 / 2}, {.25f * l3, d3 / 2}, {.6f * l3, .9f * d3 / 2}, {l3, .4f * d3 / 2}}, 14, cSkin);
        M.lathe(c3, aft, {{0, .84f * d3 / 2, cMetal}, {.05f * l3, .74f * d3 / 2}, {.16f * l3, .72f * d3 / 2}}, 14, cDark, true);
        M.cap(MB::latheRing(c3, aft, .16f * l3, .72f * d3 / 2, 14), cDark, {1, 0, 0});
    }
    const bool hasH = !delta;
    const float Sh = p.st * p.S, ARh = p.T ? 4.2f : prop ? 5.0f : 4.6f, lh = prop ? .5f : .36f;
    const float bh = sqrtf(ARh * Sh), chr = 2 * Sh / (bh * (1 + lh)), cht = lh * chr, tH = tanf((prop ? 7.0f : p.sw * .9f + 9) * D2R);
    float xh, zh;
    if (p.ht > 0) { float cfh = cvr + (cvt - cvr) * p.ht; zh = zfb + bv * p.ht; xh = xfle - bv * p.ht * tv - cfh / 2 + chr / 2 + .12f * cfh; }
    else { xh = -L / 2 + .045f * L + chr; prof(L / 2 - (xh - chr / 2)); zh = pM + .3f * (pT - pM); }
    if (p.T && hasH)   // the bullet where the tailplane sits on the fin
        M.lathe({xh + .35f * chr, 0, zh}, {-1, 0, 0}, {{0, .02f}, {.3f * chr, .2f}, {.9f * chr, .24f}, {1.5f * chr, .03f}}, 8, cLiv);

    // ---- engines: work out where they go first, the ground height depends on them
    struct Eng { float x, y, z, d, len, zl; WS w; };
    std::vector<Eng> engs;
    float zg = -Rz - p.gc;
    if (kind == 'w' || kind == 't' || prop) {
        std::vector<float> eys;
        if (p.ney > 0) for (int i = 0; i < p.ney && i < 3; i++) eys.push_back(p.ey[i] * b2);
        else if (prop) { eys.push_back(R + p.pd / 2 + .45f); if (p.n >= 4) eys.push_back(R + p.pd * 1.5f + .8f); }
        else if (p.n >= 4) eys = {.36f * b2, .63f * b2};
        else eys = {.33f * b2};
        for (float y : eys) {
            WS w = wing(y);
            float zl = w.z - .43f * tcAt(y) * w.c, d = p.ed;
            if (prop) {
                float fx = w.x + .58f * p.pd + .1f;
                engs.push_back({fx, y, p.high ? w.z - .32f * d - .08f : w.z + (et == "pr" ? -.04f : .1f) * d, d,
                                p.el > 0 ? p.el : fx - (w.x - (et == "pr" ? .62f : .85f) * w.c), zl, w});
            } else engs.push_back({w.x + p.ex * p.el, y, zl - p.eg * d - d / 2, d, p.el, zl, w});
        }
        for (auto& e : engs) {
            if (prop) zg = fminf(zg, e.z - p.pd / 2 - .28f);
            else e.z = fmaxf(e.z, zg + e.d / 2 + fmaxf(.42f, .15f * e.d));
        }
    }

    // ---- centreline gear. Gear that does not retract is part of the airframe.
    MB& GM = p.fixed ? M : G;
    const float rm = (p.wide ? .62f : (prop || rear) ? .46f : .54f) * (p.gw == 1 ? 1.15f : 1.0f) * fmaxf(.58f, fminf(1.0f, W / 2.7f));   // small wheels on the small ones
    auto wheel = [&](float x, float y, float z, float r, float w) {
        Vector3 c = {x, y - w / 2, z}, d = {0, 1, 0};
        GM.lathe(c, d, {{0, r * .6f}, {w * .2f, r}, {w * .8f, r}, {w, r * .6f}}, 9, cTire);
        GM.cap(MB::latheRing(c, d, 0, r * .6f, 9), cStrut, {0, -1, 0});
        GM.cap(MB::latheRing(c, d, w, r * .6f, 9), cStrut, {0, 1, 0});
    };
    // a leg from (x, y0, ztop) down to its wheels at y: nw wheels in pairs on one, two or three axles
    auto leg = [&](float x, float y, float ztop, int nw, float r, float y0) {
        float w = r * .8f, za = zg + r, gap = w * .5f + .1f;
        std::vector<float> ws = {0};
        if (nw >= 6) ws = {-2.1f * r - .1f, 0, 2.1f * r + .1f};
        else if (nw >= 4) ws = {-1.08f * r - .05f, 1.08f * r + .05f};
        GM.rod({x, y0, ztop}, {x, y, za}, fmaxf(.07f, r * .2f), cStrut);
        if (ws.size() > 1) GM.rod({x + ws.front(), y, za}, {x + ws.back(), y, za}, r * .16f, cStrut);
        for (float dx : ws) {
            if (nw == 1) wheel(x + dx, y, za, r, w);
            else { wheel(x + dx, y - gap, za, r, w); wheel(x + dx, y + gap, za, r, w); }
        }
    };
    const float xmg = delta ? L / 2 - .67f * L : p.td ? xac + .12f * cmac : xac - .3f * cmac;
    float xtw = 0, ztw = 0;
    if (p.td) {   // a tail wheel in place of the nose leg
        xtw = -L / 2 + .09f * L;
        prof(L / 2 - xtw);
        ztw = pB - .32f;
        GM.rod({xtw, 0, pB + .1f}, {xtw, 0, ztw}, .05f, cStrut);
        wheel(xtw, 0, ztw, .26f, .2f);
    } else {
        float xng = L / 2 - (NO.ng > 0 ? NO.ng : NO.fam ? .72f * NLb + .4f : .6f * Ln / 1.06f + .5f);
        prof(L / 2 - xng);
        leg(xng, 0, pB + .3f, 2, rm * .72f, 0);
    }
    if (p.gcn) leg(xmg - 1.6f, 0, -Rz * .9f, p.gcn, rm, 0);
    size_t gv = G.v.size(), gt = G.t.size();

    // ================= everything below is built for the right side and mirrored =================
    size_t mv = M.v.size(), mt0 = M.t.size();

    // ---- wing
    const char wo = p.wl;
    const bool wlet = wo == 'b' || wo == 's' || wo == 'c' || wo == 'x' || wo == 'y' || wo == 'm';
    const float wh = p.wh, cant = ((wo == 'c' || wo == 'm') ? 66 : 78) * D2R;
    const float wout = wlet ? .12f * wh + .9f * wh * cosf(cant) : wo == 'f' ? .1f * wh : 0.0f, ytip = b2 - wout;
    std::vector<St> st;
    bool hasKink = false;
    if (delta) for (auto& o : OG) st.push_back(wst(o[0] * b2));
    else {
        st.push_back(wst(R * .5f));
        if (yk > R + .6f && yk < ytip - 1) { st.push_back(wst(yk)); hasKink = true; }
        if (wo == 'r') {   // a raked tip: the last tenth of the span swept back sharply
            float yrk = b2 * .9f;
            St sr = wst(yrk);
            WS w9 = wing(yrk);
            st.push_back(sr);
            st.push_back({{w9.x - (b2 - yrk) * tanf(atanf(tLE) + 24 * D2R), b2, w9.z + (b2 - yrk) * tdh * 1.3f}, w9.c * .3f, sr.ny, sr.nz, .09f});
        } else st.push_back(wst(ytip));
    }
    surf(M, st, cWing, true, true, false, nullptr, delta ? 1 : 2);
    const St tp = st.back();
    const float x0 = tp.p.x, y0 = tp.p.y, z0 = tp.p.z, c0 = tp.c;
    auto fence = [&](float up, float hgt, Color mat) {
        surf(M, {{{x0 - .08f * c0, y0, z0}, .92f * c0, 1, 0, .05f},
                 {{x0 - .12f * c0 - hgt * tanf(58 * D2R), y0 + .12f * hgt, z0 + up * hgt}, .16f * c0 + .12f, 1, 0, .08f}}, mat);
    };
    if (wlet) {
        float swl = tanf((wo == 's' ? 54 : (wo == 'c' || wo == 'm') ? 48 : 44) * D2R), a1 = 38 * D2R;
        std::vector<Color> wm = {cWing, cTip};
        surf(M, {tp, {{x0 - .14f * c0, y0 + .12f * wh, z0 + .1f * wh}, .8f * c0, -sinf(a1), cosf(a1), .09f},
                 {{x0 - .14f * c0 - .9f * wh * swl, y0 + .12f * wh + .9f * wh * cosf(cant), z0 + .1f * wh + .9f * wh * sinf(cant)},
                  fmaxf(.3f, .3f * c0), -sinf(cant), cosf(cant), .08f}}, cTip, false, true, false, &wm);
        if (wo == 'x') fence(-1, .42f * wh, cTip);
        if (wo == 'm' || wo == 'y') fence(-1, .32f * wh, cTip);
    } else if (wo == 'f') { fence(1, .55f * wh, cTip); fence(-1, .45f * wh, cTip); }

    // ---- flaps and spoilers of the right wing, built stowed just inside the wing skin
    if (!delta) {
        auto spt = [&](const St& q, float xf, bool upper) {
            float h = afH(xf, upper) * q.t * q.c;
            return Vector3{q.p.x - xf * q.c, q.p.y + q.ny * h, q.p.z + q.nz * h};
        };
        auto wsurf = [&](float y, float xf, bool upper) {
            size_t i = 0;
            while (i + 2 < st.size() && y > st[i + 1].p.y) i++;
            float u = (y - st[i].p.y) / fmaxf(.01f, st[i + 1].p.y - st[i].p.y);
            return Vector3Lerp(spt(st[i], xf, upper), spt(st[i + 1], xf, upper), u);
        };
        auto panel = [&](int pk, float ya, float yb, float xa, float xb) {
            if (yb - ya < .8f) return;
            const float e = .018f;
            Vector3 q[8];
            float ys[2] = {ya, yb};
            for (int k = 0; k < 2; k++) {
                Vector3 tf = wsurf(ys[k], xa, true), bf = wsurf(ys[k], xa, false), tr2 = wsurf(ys[k], xb, true), br = wsurf(ys[k], xb, false);
                tf.z -= e; tr2.z -= e;
                if (pk == P_FLAP) { bf.z += e; br.z += e; if (br.z > tr2.z) br.z = tr2.z = (br.z + tr2.z) / 2; }
                else { bf = tf; bf.z -= .03f; br = tr2; br.z -= .03f; }
                q[k] = tf; q[3 - k] = tr2; q[4 + k] = bf; q[7 - k] = br;
            }
            Vector3 ref = {0, 0, 0};
            for (auto& v : q) ref = Vector3Add(ref, v);
            ref = Vector3Scale(ref, 1 / 8.0f);
            PartSrc ps;
            ps.kind = pk;
            static const int F[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 2, 6, 7}, {0, 3, 7, 4}, {1, 2, 6, 5}};
            for (auto& f : F) {
                int id[4];
                for (int k = 0; k < 4; k++) id[k] = ps.mb.vert(q[f[k]], pk == P_FLAP ? cFlap : cWing);
                ps.mb.tri(id[0], id[1], id[2], &ref);
                ps.mb.tri(id[0], id[2], id[3], &ref);
            }
            Vector3 ha = Vector3Lerp(q[0], q[4], .5f), hb = Vector3Lerp(q[1], q[5], .5f);
            ps.pivot = Vector3Lerp(ha, hb, .5f);
            ps.axis = Vector3Normalize(Vector3Subtract(hb, ha));
            float cf = Vector3Distance(q[0], q[3]);
            ps.slide = pk == P_FLAP ? Vector3{-.5f * cf, 0, -.08f * cf} : Vector3{0, 0, 0};
            ps.maxAng = pk == P_FLAP ? 34 * D2R : -48 * D2R;
            srcs.push_back(ps);
        };
        float fa = fmaxf(R + .5f, st.front().p.y + .1f), fb = .68f * ytip;
        // the flaps part at the kink, and leave room where a nacelle reaches back over the trailing edge
        std::vector<std::pair<float, float>> cuts;
        if (hasKink) cuts.push_back({yk - .06f, yk + .06f});
        if (prop)
            for (auto& e : engs)
                if (e.x - e.len < e.w.x - .7f * e.w.c) cuts.push_back({e.y - e.d * .5f - .08f, e.y + e.d * .5f + .08f});
        if (kind == 'c') fa = fmaxf(fa, (p.n >= 4 ? R + .8f + p.ed * 1.72f : R + .9f * p.ed) + .15f);
        std::sort(cuts.begin(), cuts.end());
        float a = fa;
        for (auto& c : cuts) {
            if (c.first > a) panel(P_FLAP, a, fminf(c.first, fb), .74f, .995f);
            a = fmaxf(a, c.second);
        }
        if (a < fb) panel(P_FLAP, a, fb, .74f, .995f);
        if (!prop) panel(P_SPOILER, fmaxf(hasKink ? yk + .3f : fa, .22f * b2), .62f * ytip, .58f, .72f);
    }

    // ---- tailplane, and the outer fins of a triple tail
    if (hasH) {
        float hdr = p.hd * D2R, hy = -sinf(hdr), hz = cosf(hdr), xht = xh - bh / 2 * tH, zht = zh + bh / 2 * tanf(hdr);
        surf(M, {{{xh, 0, zh}, chr, hy, hz, .1f}, {{xht, bh / 2, zht}, cht, hy, hz, .09f}}, cWing, true);
        if (p.fins == 3) {
            float cfn = cvr * .85f, xf3 = xht + (cfn - cht) / 2;
            surf(M, {{{xf3 - .25f * cfn, bh / 2, zht - .42f * bv}, .5f * cfn, 1, 0, .1f}, {{xf3, bh / 2, zht}, cfn, 1, 0, .1f},
                     {{xf3 - .3f * cfn, bh / 2, zht + .58f * bv}, .5f * cfn, 1, 0, .1f}}, cLiv, false, true, true);
        }
    }

    // ---- engines
    for (size_t j = 0; j < engs.size(); j++) {
        const Eng& e = engs[j];
        if (prop) {
            nacelle(et, e.x, e.y, e.z, e.d, e.len, nmat, 14, false);
            hubs.push_back({{e.x + (et == "pr" ? .07f : .02f) * e.len, e.y, e.z}, .4f + j * .5f});
            continue;
        }
        nacelle(et, e.x, e.y, e.z, e.d, e.len, cNac, e.d > 2.4f ? 18 : 14, true);
        float pc = e.len * (et == "f" ? .6f : .75f), xp = e.x - .16f * e.len, xw1 = e.w.x + .03f * e.w.c;   // the pylon
        surf(M, {{{xp, e.y, e.z + .25f * e.d}, pc, 1, 0, .3f / pc},
                 {{xw1, e.y, e.zl + .06f}, xw1 - fminf(xp - pc, e.w.x - .5f * e.w.c), 1, 0, .05f}}, cNac, false, false);
    }
    if (rear) {
        prof(p.rx * L);
        float dR = p.ed, lR = p.el, yR = pW + .22f * dR + dR / 2, zR = pM + .18f * Rz, xR = L / 2 - p.rx * L + lR / 2;
        nacelle(et, xR, yR, zR, dR, lR, cNac, 14, true);
        if (p.n == 4) { nacelle(et, xR - .25f, yR + dR * 1.03f, zR, dR, lR, cNac, 14, true); yR += dR * .5f; }   // a pair on each side
        surf(M, {{{xR - .28f * lR, pW * .6f, zR}, lR * .55f, 0, 1, .14f}, {{xR - .28f * lR, yR, zR}, lR * .55f, 0, 1, .14f}}, cNac, false, false);
    }
    // ---- flap track fairings: slim pods under the rear of the wing, between and outboard of the engines
    if (!prop && !delta && kind != 'c') {
        int nft = b2 > 26 ? 4 : b2 > 15 ? 3 : 2;
        float ft0 = rear ? .24f : .2f;
        for (int fi = 0; fi < nft; fi++) {
            float yft = (ft0 + (.82f - ft0) * (fi + .5f) / nft) * b2;
            bool clash = yft < R + .7f;
            for (auto& e : engs) if (fabsf(e.y - yft) < e.d * .75f) clash = true;
            if (clash) continue;
            WS wft = wing(yft);
            float lft = wft.c * .66f, rft = fmaxf(.15f, .03f * wft.c + .08f);
            M.lathe({wft.x - wft.c * .48f, yft, wft.z - .3f * tcAt(yft) * wft.c - rft * .3f}, {-1, 0, 0},
                    {{0, .03f}, {.2f * lft, rft * .8f}, {.5f * lft, rft}, {.8f * lft, rft * .7f}, {lft, .04f}}, 8, cWing);
        }
    }
    if (kind == 'c') {   // engines buried in the wing root
        std::vector<float> cys;
        if (p.n >= 4) cys = {R + .8f, R + .8f + p.ed * 1.22f};
        else cys = {R + .4f * p.ed};
        for (float y : cys) {
            WS w = wing(y);
            float fwd = p.n >= 4 ? .45f : 2.4f, len = p.n >= 4 ? w.c + fwd + .7f : p.el;
            nacelle("c", w.x + fwd, y, w.z + (p.n >= 4 ? 0.0f : -.1f), p.ed, len, cWing, 14, false);
        }
    }
    if (delta) {   // two engines to a box under each wing
        float ybx = .38f * b2, hwb = 1.42f, hbx = 1.35f;
        static const float bf[4] = {.6f, .64f, .9f, .945f}, bq[6][2] = {{-1, 0}, {-1, -.85f}, {-.85f, -1}, {.85f, -1}, {1, -.85f}, {1, 0}};
        std::vector<Ring> bxs;
        for (int j = 0; j < 4; j++) {
            float x = L / 2 - bf[j] * L, zt = wing(ybx).z - .1f, s = j == 3 ? .88f : 1.0f;
            Ring r;
            for (auto& q : bq) r.push_back({x, ybx + q[0] * hwb * s, zt + q[1] * hbx * s});
            bxs.push_back(r);
        }
        M.tube(bxs, cMetal, true);
        M.cap(bxs[0], cDark, {1, 0, 0});
        M.cap(bxs[3], cHot, {-1, 0, 0});
    }

    // ---- main gear
    {
        float ymg = p.gt > 0 ? p.gt : fmaxf(R + .45f, .18f * b2), zmt, ym0;
        bool slant = false;
        if (p.gm == 'n' && !engs.empty()) { ymg = engs[0].y; zmt = engs[0].z; }
        else if (p.gm == 'f') {
            ymg = p.fixed ? R + .95f : R * .82f + .3f;
            zmt = -Rz * .6f;
            if (p.fixed) slant = true;   // a fixed leg slanting out from the fuselage side
            else M.lathe({xmg + 2.3f, R * .8f, -Rz * .72f}, {-1, 0, 0}, {{0, .04f}, {.7f, .56f}, {1.9f, .8f}, {3.3f, .72f}, {4.8f, .06f}}, 10, cFair);   // the fairing the gear folds into
        } else zmt = wing(ymg).z;
        ym0 = slant ? R * .7f : ymg;
        leg(xmg, ymg, zmt, p.gw, rm, ym0);
        if (p.gb) leg(xmg - 3.1f, R * .58f, -Rz * .85f, p.gb, rm, R * .58f);   // body gear of the giants
        if (p.pods) {   // the pods the gear of a Tupolev folds back into
            WS wp = wing(ymg);
            float xp0 = wp.x - wp.c * .4f, lp = wp.c * .6f + 2.2f;
            M.lathe({xp0, ymg, wp.z - .1f}, {-1, 0, 0}, {{0, .04f}, {.12f * lp, .46f}, {.3f * lp, .66f}, {.65f * lp, .62f}, {lp, .05f}}, 10, cWing);
        }
    }
    M.mirror(mv, mt0);
    G.mirror(gv, gt);

    // ---- upload: the airframe, then every moving part as its own mesh
    if (!toMesh(M, zg, out.mesh)) return out;
    out.ok = true;
    auto mpt = [&](Vector3 b) { return Vector3{b.x, b.z - zg, b.y}; };
    auto mvec = [](Vector3 b) { return Vector3{b.x, b.z, b.y}; };
    {
        Part q;
        q.kind = P_GEAR;
        if (toMesh(G, zg, q.mesh)) out.parts.push_back(q);
    }
    if (!hubs.empty()) {
        MB PB;   // one propeller about its hub: twisted blades of a flat diamond section
        int nb = std::max(2, p.pb);
        for (int b = 0; b < nb; b++) {
            float an = b * 2 * PI / nb, cb = cosf(.6f), sb = sinf(.6f);
            Vector3 er = {0, sinf(an), cosf(an)}, tg = {0, cosf(an), -sinf(an)};
            Vector3 cd = {sb, tg.y * cb, tg.z * cb}, td = {cb, -tg.y * sb, -tg.z * sb};
            static const float bq[5][2] = {{.1f, .05f}, {.3f, .078f}, {.6f, .086f}, {.85f, .07f}, {.99f, .03f}};
            std::vector<Ring> rings;
            for (auto& q : bq) {
                float rr = q[0] * p.pd / 2, w = q[1] * p.pd / 2, th = w * .16f;
                Vector3 c = Vector3Scale(er, rr);
                rings.push_back({Vector3Add(c, Vector3Scale(cd, w)), Vector3Add(c, Vector3Scale(td, th)),
                                 Vector3Subtract(c, Vector3Scale(cd, w)), Vector3Subtract(c, Vector3Scale(td, th))});
            }
            PB.tube(rings, cProp, true);
            PB.cap(rings[4], cProp, er);
        }
        Mesh pm{};
        if (toMesh(PB, 0, pm)) {
            bool first = true;
            for (auto& h : hubs)
                for (float sg : {1.0f, -1.0f}) {
                    Part q;
                    q.kind = P_PROP;
                    q.mesh = pm;
                    q.owns = first;
                    first = false;
                    q.pos = mpt({h.c.x, sg * h.c.y, h.c.z});
                    q.maxAng = h.phase + (sg < 0 ? .7f : 0.0f);
                    out.parts.push_back(q);
                }
        }
    }
    {
        // the translating cowl of each thrust reverser; engines of one size share a mesh
        Mesh sm{};
        float mr = 0, ml = 0;
        char mty = 0;
        bool have = false;
        for (auto& h : revs) {
            bool fresh = !have || h.r != mr || h.len != ml || h.type != mty;
            if (fresh) {
                MB SB;
                if (h.type == 'f') SB.lathe({0, 0, 0}, {-1, 0, 0}, {{.40f * h.len, 1.011f * h.r}, {.42f * h.len, 1.010f * h.r}, {.60f * h.len, .898f * h.r, cDark}, {.60f * h.len, .85f * h.r}}, h.seg, cNac);
                else SB.lathe({0, 0, 0}, {-1, 0, 0}, {{.50f * h.len, 1.0f * h.r}, {.52f * h.len, .989f * h.r}, {.82f * h.len, .818f * h.r, cDark}, {.82f * h.len, .77f * h.r}}, h.seg, cNac);
                have = toMesh(SB, 0, sm);
                if (!have) continue;
                mr = h.r; ml = h.len; mty = h.type;
            }
            for (float sg : {1.0f, -1.0f}) {
                if (sg < 0 && fabsf(h.c.y) < .01f) continue;   // an engine on the middle line has no twin
                Part q;
                q.kind = P_SLEEVE;
                q.mesh = sm;
                q.owns = fresh;
                fresh = false;
                q.pos = mpt({h.c.x, sg * h.c.y, h.c.z});
                q.slide = {(h.type == 'f' ? -.15f : -.12f) * h.len, 0, 0};
                out.parts.push_back(q);
            }
        }
    }
    for (auto& ps : srcs) {
        Part q;
        q.kind = ps.kind;
        q.pivot = mpt(ps.pivot);
        q.axis = mvec(ps.axis);
        q.slide = mvec(ps.slide);
        q.maxAng = ps.maxAng;
        if (toMesh(ps.mb, zg, q.mesh)) out.parts.push_back(q);
        Part l = q;   // the left wing: mirrored mesh, mirrored hinge
        l.mesh = Mesh{};
        l.pivot.z = -q.pivot.z;
        l.axis = {-q.axis.x, -q.axis.y, q.axis.z};
        l.slide.z = -q.slide.z;
        if (toMesh(mirrored(ps.mb), zg, l.mesh)) out.parts.push_back(l);
    }
    out.gearX = xmg;
    // a tail-wheel type stands on its main wheels and its tail wheel, nose up
    if (p.td) out.sit = atan2f(ztw - .26f - zg, xmg - xtw) / D2R;
    // lights: at the front of the wingtip (below a winglet, where it joins the wing), the beacon on
    // the roof, the landing light in the wing root
    out.tip = mpt({x0 - .15f * c0, y0 + .05f, z0 + .04f});
    prof(.42f * L);
    out.top = mpt({L / 2 - .42f * L, 0, pT + .06f});
    {
        float yl = prop ? .5f * b2 : delta ? .22f * b2 : R * 1.25f + .25f;
        WS wl = wing(yl);
        out.lamp = mpt({wl.x + .1f, yl, wl.z - .02f});
    }

    // ---- what the fuselage painter needs (as in plane3d.js)
    const bool wide = p.wide;
    float zw = p.wz * Rz, zf = zw - .95f;
    const float dh = wide ? 1.93f : fminf(1.85f, Rz * 1.05f), x9 = L - Lt * .75f, dw = wide ? .54f : fminf(.43f, R * .42f);
    // the cabin starts where the roof of the nose is level: the first door, then the windows
    const float Lc = NO.fam ? NLt : Ln / 1.06f, d1 = NO.d1 > 0 ? NO.d1 : NO.fam ? Lc + dw + .1f : Lc + (wide ? .75f : .62f);
    const float x1 = NO.fam ? d1 + dw + .5f : Lc + (wide ? 1.5f : 1.25f);
    Glass GK = glassOf(NO, [&](float x) { prof(x); return pT; });
    AcPaint& P = out.paint;
    auto row = [&](float z, float a, float b) {
        if (P.rowCount >= 2 || b <= a) return;
        float* r = P.rows[P.rowCount++];
        r[0] = z; r[1] = a; r[2] = b;
    };
    if (p.h > 1.15f) {   // two full decks
        zw = .05f * Rz; zf = zw - .95f;
        row(zw, x1, x9);
        row(.6f * Rz, x1 + 1, x9 - 3);
    } else {
        row(zw, hump ? 3.5f : x1, x9);
        if (hump) row(Rz * 1.04f, fmaxf(.1f * L, GK.x2 + .9f), hx[2] + (hx[3] - hx[2]) * .25f);
    }
    // doors: middle, half width, foot, head, and the kind: 0 a door, 1 an exit over the wing, 2 a hold door (right side only)
    auto door = [&](float x, float hw, float z0d, float z1d, int kd) {
        if (P.doorCount >= 12) return;
        float* d = P.doors[P.doorCount];
        d[0] = x; d[1] = hw; d[2] = z0d; d[3] = z1d;
        P.doorKind[P.doorCount++] = (float)kd;
    };
    WS wr = delta ? WS{L / 2 - .5f * L, .3f * L, 0} : wing(R);
    const float xle = L / 2 - wr.x, xte = xle + wr.c, dN = x9 + .7f;
    const bool jet = !prop && !p.high;
    const int nd = wide ? (L > 69 ? 5 : L > 49 ? 4 : 3) : (p.modern && L > 43.5f && !rear) ? 4 : (prop && L < 24) ? 1 : 2;
    std::vector<float> dx;
    if (nd == 1) dx = {dN};
    else if (nd == 2) dx = {d1, dN};
    else if (nd == 3) dx = {d1, xte + 1.2f, dN};
    else if (nd == 4) dx = {d1, fmaxf(d1 + 4, xle - 2.3f), xte + 1.4f, dN};
    else dx = {d1, fmaxf(d1 + 4, xle - 2.3f), xte + 1.2f, (xte + 1.2f + dN) / 2, dN};
    for (float x : dx) door(x, dw, zf, zf + dh, 0);
    if (p.h > 1.15f) for (float x : {d1 + 3.6f, (xle + xte) / 2, dN - 5}) door(x, dw, .6f * Rz - .95f, .6f * Rz - .95f + 1.85f, 0);
    if (hump) door(hx[2] - 1.2f, .4f, Rz * 1.04f - .8f, Rz * 1.04f + .75f, 0);
    if (!wide && jet && nd == 2 && L > 27) {
        if (L < 34.5f) door((xle + xte) / 2, .26f, zw - .44f, zw + .5f, 1);
        else for (float o : {-.5f, .5f}) door((xle + xte) / 2 + o, .26f, zw - .44f, zw + .5f, 1);
    }
    if (!prop && Rz > 1.55f) {
        float chw = wide ? 1.35f : .9f, cz1 = fminf(zf - .14f, -.2f * Rz), cz0 = fmaxf(-.88f * Rz, cz1 - (wide ? 1.7f : 1.25f));
        door(fminf(xle - chw - .6f, (d1 + xle) / 2 + .6f), chw, cz0, cz1, 2);
        door(fmaxf(xte + chw + 1, (xte + dN) / 2), chw, cz0, cz1, 2);
    }
    P.A[0] = L; P.A[1] = Ln; P.A[2] = Lt; P.A[3] = Rz;
    P.B[0] = zg; P.B[1] = zw; P.B[2] = p.yr < 1958 ? .62f : .51f; P.B[3] = R;
    // the nose: where its sides reach the cabin's width and how full they are, the dark radome of
    // the early types, the seam of the radome
    P.N[0] = NLw; P.N[1] = NO.wq;
    P.N[2] = (!p.modern && p.yr < 1975) ? fminf(.15f * Ln, NX0 * .8f) : 0.0f;
    P.N[3] = NO.xr > 0 ? NO.xr : .62f * NX0;
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 5; j++) {
            float* g = P.panes[i * 5 + j];
            g[0] = 0; g[1] = 0; g[2] = 1000;   // a side that is not there: nothing lies outside it
            if (i < (int)GK.P.size() && 3 * j + 2 < (int)GK.P[i].size()) { g[0] = GK.P[i][3 * j]; g[1] = GK.P[i][3 * j + 1]; g[2] = GK.P[i][3 * j + 2]; }
        }
    P.paneCount = std::min(8, (int)GK.P.size());
    P.maskCount = std::min(16, (int)GK.mask.size() / 3);
    for (int j = 0; j < P.maskCount; j++) for (int k = 0; k < 3; k++) P.mask[j][k] = GK.mask[3 * j + k];
    P.G[0] = GK.x0; P.G[1] = GK.x1; P.G[2] = GK.z0; P.G[3] = GK.z1;
    P.Gz[0] = GK.zs; P.Gz[1] = GK.zh;
    auto rgb = [](float* o, Color c) { o[0] = c.r / 255.0f; o[1] = c.g / 255.0f; o[2] = c.b / 255.0f; };
    rgb(P.tail, liv.tail);
    rgb(P.stripe, liv.stripe);
    rgb(P.belly, cBelly);
    P.scheme = liv.scheme;

    // the jetway / stairs dock at the doors on the left side: where their sills meet the skin
    {
        auto sillAt = [&](float x, bool ahead) {
            prof(x);
            float hs = zf >= pM ? pT - pM : pM - pB, u = hs > .01f ? (zf - pM) / hs : 0;
            float side = pW * sqrtf(fmaxf(0.0f, 1 - u * u)), fwd = L / 2 - x, sill = zf - zg;
            if (out.sit > 0) {   // standing nose up, a door ahead of the wheels is higher, one behind them lower
                float sr = out.sit * D2R, rx = fwd - xmg;
                fwd = xmg + rx * cosf(sr) - sill * sinf(sr);
                sill = rx * sinf(sr) + sill * cosf(sr);
            }
            AcDoor d;
            d.fwd = fwd;
            d.side = fmaxf(side, .6f * R);
            d.sill = sill;
            d.ahead = ahead;
            return d;
        };
        out.doors.push_back(sillAt(dx[0], dx[0] < xle));
        if (nd >= 2) out.doors.push_back(sillAt(dN, false));            // front and rear
        if (nd >= 4) out.doors.push_back(sillAt(dx[1], true));          // the second one, ahead of the wing
        if (nd == 5) out.doors.push_back(sillAt(dx[3], false));         // between the wing and the rear door
        out.doorFwd = out.doors[0].fwd;
        out.doorSide = out.doors[0].side;
        out.sill = out.doors[0].sill;
    }
    return out;
}

Built& get(const AircraftInfo* ac, int livery) {
    int lv = ((livery % kLiveryCount) + kLiveryCount) % kLiveryCount;
    std::string key = std::string(ac->id) + "#" + std::to_string(lv);
    auto it = g_cache.find(key);
    if (it != g_cache.end()) { it->second.used = ++g_uses; return it->second; }
    // hundreds of airlines times a hundred types: the ones nobody has looked at for the longest time go
    if (g_cache.size() >= 260) {
        std::vector<std::pair<unsigned long long, std::string>> old;
        for (auto& kv : g_cache) old.push_back({kv.second.used, kv.first});
        std::sort(old.begin(), old.end());
        for (size_t i = 0; i < 60; i++) { drop(g_cache[old[i].second]); g_cache.erase(old[i].second); }
    }
    Built& b = g_cache[key] = build(*ac, lv);
    b.used = ++g_uses;
    return b;
}

}  // namespace

const AircraftInfo* aircraftById(const char* id) {
    static std::map<std::string, const AircraftInfo*> byId;
    if (byId.empty()) for (int i = 0; i < aircraftTypeCount(); i++) byId[aircraftType(i)->id] = aircraftType(i);
    auto it = byId.find(id ? id : "");
    return it == byId.end() ? nullptr : it->second;
}

const char* cabinName(int cfg) {
    static const char* n[CAB_COUNT] = {"ALL ECONOMY, TIGHT", "ALL ECONOMY", "TWO CLASSES", "THREE CLASSES"};
    return n[cfg < 0 || cfg >= CAB_COUNT ? 0 : cfg];
}

CabinSeats cabinSeats(const AircraftInfo* ac, int cfg) {
    CabinSeats s;
    if (!ac) return s;
    if (ac->kind == 'g' || cfg <= CAB_DENSE) { s.y = ac->seats; return s; }
    float U = ac->seats * 0.9f;
    bool wide = ac->kind == 'w' || ac->kind == 's';
    // share of the cabin given to business and to first class; the room a business seat takes
    float c = cfg == CAB_STANDARD ? 0 : cfg == CAB_TWO_CLASS ? (wide ? 0.20f : 0.15f) : 0.22f;
    float f = cfg == CAB_THREE_CLASS ? 0.06f : 0;
    float bizU = wide ? 2.9f : 2.0f;
    if (ac->seats < 60) { c = cfg == CAB_STANDARD ? 0 : 0.10f; f = 0; }   // small types: a few seats in front at most
    s.y = (int)floorf(U * (1 - c - f));
    s.c = (int)floorf(U * c / bizU);
    s.f = (int)floorf(U * f / 4);
    return s;
}

float runwayNeed(const AircraftInfo* ac, float distKm) {
    if (!ac) return 0;
    float x = ac->range > 0 ? distKm * 1.05f / (float)ac->range : 1;
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return roundf(ac->rwy * (0.68f + 0.32f * x) / 10) * 10;
}

float fuelUplift(const AircraftInfo* ac, float distKm) {
    if (!ac) return 0;
    // the trip, 45 minutes of reserve at cruise, and what the taxi and the engine start take
    return ac->burn * (distKm + 0.75f * (float)ac->cruise) * 1.03f + 40.0f * (float)ac->engines;
}

bool ownStairs(const AircraftInfo* ac) {
    if (!ac) return true;
    if (ac->kind == 'g') return true;
    return ac->L < 30.5f && ac->seats <= 80;   // commuter props and the small regional jets carry their own steps
}

std::string aircraftNiceName(const AircraftInfo* ac) {
    if (!ac) return "?";
    const char* mk = ac->maker;
    // the maker's name is part of some type names already ("Tu-104", "Il-18", "Fokker 100")
    if (strncmp(ac->name, mk, strlen(mk)) == 0 || !strcmp(mk, "Tupolev") || !strcmp(mk, "Ilyushin") || !strcmp(mk, "Antonov") ||
        !strcmp(mk, "Yakovlev") || !strcmp(mk, "ATR") || !strcmp(mk, "Let") || !strcmp(mk, "NAMC") || !strcmp(mk, "COMAC"))
        return ac->name;
    return std::string(mk) + " " + ac->name;
}

const char* aircraftFullName(const AircraftInfo* ac) {
    static char b[4][96];
    static int k = 0;
    char* o = b[k = (k + 1) & 3];
    snprintf(o, 96, "%s", aircraftNiceName(ac).c_str());
    for (char* c = o; *c; c++) *c = (char)toupper((unsigned char)*c);
    return o;
}

bool aircraftInService(const AircraftInfo* ac, int year) {
    if (!ac) return false;
    if (ac->kind == 'g') return true;
    return year >= ac->intro && (ac->last == 0 || year <= ac->last + 25);
}

float wingtipRoom(char code) { return code <= 'B' ? 3.0f : code == 'C' ? 4.5f : 7.0f; }
float standWidthNeed(const AircraftInfo* ac) { return ac->gspan + wingtipRoom(ac->code); }
float standLengthNeed(const AircraftInfo* ac) { return ac->L + 1.0f; }
bool aircraftFitsStand(const AircraftInfo* ac, float standW, float standL) {
    return standWidthNeed(ac) <= standW + 0.01f && standLengthNeed(ac) <= standL + 0.01f;
}

const AircraftInfo* aircraftForStand(char code, float standW, float standL, int seed) {
    // the biggest code letter that fits wins; the seed picks among the types of that letter
    for (char c = code; c >= 'A'; c--) {
        std::vector<const AircraftInfo*> fit;
        for (int i = 0; i < aircraftTypeCount(); i++) {
            const AircraftInfo& a = *aircraftType(i);
            // what stands on an empty design: the airliners of today, the small ones on a small stand
            if (a.code != c || !aircraftFitsStand(&a, standW, standL) || a.base[0]) continue;
            if (a.kind == 'g' ? c > 'B' : !aircraftInService(&a, 2026) || a.kind == 's') continue;
            fit.push_back(&a);
        }
        if (!fit.empty()) return fit[(size_t)(seed < 0 ? -seed : seed) % fit.size()];
    }
    return nullptr;
}

void liveryColours(int livery, Color& tail, Color& second) {
    const Livery& l = liveryTable()[((livery % kLiveryCount) + kLiveryCount) % kLiveryCount];
    tail = l.tail;
    second = l.stripe;
}

void drawAircraftPose(const AircraftInfo* ac, const AircraftPose& p, int livery) {
    if (!ac) return;
    Built& b = get(ac, livery);
    if (!b.ok) return;
    // a tail-wheel type rests on its tail wheel while it is on the ground, and lifts the tail as it flies off
    float pitch = p.pitch;
    if (b.sit > 0 && p.gear) pitch = fmaxf(pitch, b.sit * fminf(1.0f, fmaxf(0.0f, 1 - p.alt / 3)));
    // roll about the body axis, pitch about the main wheels, then heading and position
    Matrix A = MatrixRotateX(p.roll * DEG2RAD);
    A = MatrixMultiply(A, MatrixTranslate(-b.gearX, 0, 0));
    A = MatrixMultiply(A, MatrixRotateZ(pitch * DEG2RAD));
    A = MatrixMultiply(A, MatrixTranslate(b.gearX, 0, 0));
    A = MatrixMultiply(A, MatrixRotateY(p.rot));
    A = MatrixMultiply(A, MatrixTranslate(p.pos.x, p.alt, -p.pos.y));
    r3dDrawMesh(b.mesh, A, &b.paint);
    for (auto& q : b.parts) {
        Matrix m = A;
        switch (q.kind) {
            case P_GEAR:
                if (!p.gear) continue;
                break;
            case P_PROP:
                m = MatrixMultiply(MatrixMultiply(MatrixRotateX(p.propAngle + q.maxAng), MatrixTranslate(q.pos.x, q.pos.y, q.pos.z)), A);
                break;
            case P_SLEEVE:
                m = MatrixMultiply(MatrixTranslate(q.pos.x + q.slide.x * p.reversers, q.pos.y, q.pos.z), A);
                break;
            default: {
                float k = q.kind == P_FLAP ? p.flaps : p.spoilers;
                if (k <= 0.001f) continue;   // stowed inside the wing
                m = MatrixTranslate(-q.pivot.x, -q.pivot.y, -q.pivot.z);
                m = MatrixMultiply(m, MatrixRotate(q.axis, q.maxAng * k));
                m = MatrixMultiply(m, MatrixTranslate(q.pivot.x + q.slide.x * k, q.pivot.y + q.slide.y * k, q.pivot.z + q.slide.z * k));
                m = MatrixMultiply(m, A);
                break;
            }
        }
        r3dDrawMesh(q.mesh, m, nullptr);
    }
    // lights: red / green at the wing tips, white strobes, red beacon, landing lights
    if (p.lights && !r3dShadowPass()) {
        float t = r3dTime();
        auto lamp = [&](Vector3 l, float sz, Color c) {
            Vector3 w = Vector3Transform(l, A);
            DrawCube(w, sz, sz, sz, mt(c, MAT_EMISSIVE));
        };
        Vector3 tr = b.tip, tl = {b.tip.x, b.tip.y, -b.tip.z};
        lamp(tr, 0.22f, Color{40, 255, 90, 255});
        lamp(tl, 0.22f, Color{255, 40, 40, 255});
        if (p.strobe && fmodf(t, 1.2f) < 0.09f) { lamp(tr, 0.4f, WHITE); lamp(tl, 0.4f, WHITE); }
        if (p.beacon && fmodf(t, 1.0f) < 0.28f) lamp(b.top, 0.35f, Color{255, 50, 40, 255});
        if (p.landing) {
            lamp(b.lamp, 0.34f, Color{255, 250, 225, 255});
            lamp({b.lamp.x, b.lamp.y, -b.lamp.z}, 0.34f, Color{255, 250, 225, 255});
        }
    }
}

void drawAircraftModel(const AircraftInfo* ac, Vec2 pos2, float altitude, float rot, float pitchDeg, int livery) {
    AircraftPose p;
    p.pos = pos2;
    p.alt = altitude;
    p.rot = rot;
    p.pitch = pitchDeg;
    p.gear = altitude < 25;
    drawAircraftPose(ac, p, livery);
}


void aircraftDoor(const AircraftInfo* ac, float& fwd, float& side, float& sill) {
    fwd = 8; side = 2; sill = 3.4f;
    if (!ac) return;
    const AcDoor& d = aircraftDoors(ac)[0];
    fwd = d.fwd; side = d.side; sill = d.sill;
}

const std::vector<AcDoor>& aircraftDoors(const AircraftInfo* ac) {
    static const std::vector<AcDoor> none(1);
    static std::map<const AircraftInfo*, std::vector<AcDoor>> known;   // (the models themselves come and go)
    if (!ac) return none;
    auto it = known.find(ac);
    if (it != known.end()) return it->second;
    Built& b = get(ac, 0);
    if (!b.ok) return none;
    return known[ac] = b.doors.empty() ? none : b.doors;
}

void unloadAircraftModels() {
    for (auto& kv : g_cache) drop(kv.second);
    g_cache.clear();
}
