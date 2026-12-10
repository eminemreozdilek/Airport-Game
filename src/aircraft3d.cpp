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
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

const AircraftInfo kTypes[] = {
    {"BE20", 13.4f, 16.6f, 1.5f, "p2T", 'A', 8, 800, 50},
    {"C25B", 15.6f, 15.9f, 1.6f, "r2T", 'A', 7, 1000, 55},
    {"DHC6", 15.8f, 19.8f, 1.75f, "hp2", 'A', 19, 500, 40},
    {"SF340", 19.7f, 21.4f, 2.3f, "p2", 'B', 34, 1200, 55},
    {"CRJ2", 26.8f, 21.2f, 2.7f, "r2TW", 'B', 50, 1700, 68},
    {"A320", 37.6f, 34.1f, 3.95f, "w2", 'C', 180, 1900, 70},
    {"B738", 39.5f, 35.8f, 3.76f, "w2W", 'C', 189, 2100, 73},
    {"A20N", 37.6f, 35.8f, 3.95f, "w2W", 'C', 186, 1900, 70},
    {"AT72", 27.2f, 27.0f, 2.87f, "hp2T", 'C', 70, 1200, 58},
    {"E190", 36.2f, 28.7f, 3.0f, "w2W", 'C', 100, 1700, 66},
    {"B717", 37.8f, 28.4f, 3.34f, "r2T", 'C', 110, 1800, 68},
    {"DH8D", 32.8f, 28.4f, 2.69f, "hp2T", 'C', 78, 1300, 60},
    {"A321", 44.5f, 34.1f, 3.95f, "w2", 'C', 220, 2200, 74},
    {"B752", 47.3f, 38.0f, 3.76f, "w2", 'D', 200, 2000, 70},
    {"B763", 54.9f, 47.6f, 5.03f, "w2", 'D', 260, 2400, 72},
    {"A310", 46.7f, 43.9f, 5.64f, "w2", 'D', 240, 2200, 70},
    {"B77W", 73.9f, 64.8f, 6.2f, "w2", 'E', 365, 2900, 76},
    {"A333", 63.7f, 60.3f, 5.64f, "w2W", 'E', 300, 2600, 72},
    {"B789", 62.8f, 60.1f, 5.77f, "w2", 'E', 290, 2700, 73},
    {"A359", 66.8f, 64.8f, 5.96f, "w2W", 'E', 315, 2700, 72},
    {"B744", 70.7f, 64.4f, 6.5f, "w4HW", 'E', 416, 3000, 78},
    {"A388", 72.7f, 79.8f, 7.1f, "w4DW", 'F', 525, 2950, 72},
    {"B748", 76.3f, 68.4f, 6.5f, "w4H", 'F', 410, 3000, 78},
};
const int kTypeCount = (int)(sizeof kTypes / sizeof kTypes[0]);

const Color cBody = {240, 243, 246, 255}, cBelly = {198, 204, 212, 255}, cWing = {178, 188, 198, 255};
const Color cMetal = {206, 212, 218, 255}, cDark = {24, 28, 36, 255}, cTire = {34, 36, 40, 255};
const Color cStrut = {146, 154, 162, 255}, cHot = {112, 106, 102, 255}, cGlass = {28, 38, 54, 255};
const Color cFlap = {150, 160, 170, 255};
// Airline paint: tail colour, second colour, how the scheme divides the fuselage (see the
// fuselage painter in render3d.cpp), and whether the engines carry the tail colour.
struct Livery { Color tail, stripe; int scheme; bool colourEngines; };
const Livery kLivery[] = {
    {{0, 70, 170, 255}, {0, 150, 220, 255}, 1, false},
    {{200, 30, 40, 255}, {120, 20, 30, 255}, 2, false},
    {{245, 130, 0, 255}, {60, 60, 70, 255}, 3, true},
    {{10, 120, 90, 255}, {200, 170, 40, 255}, 4, true},
    {{90, 40, 150, 255}, {220, 60, 140, 255}, 1, true},
    {{20, 40, 90, 255}, {200, 30, 40, 255}, 0, false},
    {{0, 160, 170, 255}, {240, 200, 40, 255}, 3, false},
    {{250, 200, 0, 255}, {30, 30, 30, 255}, 4, false},
};
const int kLiveryCount = (int)(sizeof kLivery / sizeof kLivery[0]);

const float D2R = 3.14159265f / 180.0f;

typedef std::vector<Vector3> Ring;

bool sameC(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
// the surface material that goes with a part colour
int matOf(Color c) {
    if (sameC(c, cTire)) return MAT_RUBBER;
    if (sameC(c, cMetal) || sameC(c, cStrut) || sameC(c, cHot)) return MAT_METAL;
    if (sameC(c, cGlass)) return MAT_GLASS;
    if (sameC(c, cDark)) return MAT_MATTE;
    return MAT_PAINT;
}

float sstep(float a, float b, float x) {
    x = (x - a) / (b - a);
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}

Vector3 centroid(const Ring& r) {
    Vector3 c = {0, 0, 0};
    for (auto& p : r) { c.x += p.x; c.y += p.y; c.z += p.z; }
    float k = r.empty() ? 1.0f : 1.0f / r.size();
    return {c.x * k, c.y * k, c.z * k};
}

struct LP { float a, r; Color c; };  // lathe profile point: distance along the axis, radius, colour

// Small indexed mesh builder with per-vertex colours.
struct MB {
    std::vector<Vector3> v;
    std::vector<Color> col;
    std::vector<unsigned char> mat;   // surface material per vertex
    std::vector<int> t;
    int forceMat = -1;                // >= 0: every new vertex gets this material

    int vert(Vector3 p, Color c) {
        v.push_back(p);
        col.push_back(c);
        mat.push_back((unsigned char)(forceMat >= 0 ? forceMat : matOf(c)));
        return (int)v.size() - 1;
    }

    // a triangle, turned so that it faces away from ref
    void tri(int a, int b, int c, const Vector3* ref) {
        Vector3 A = v[a], U = Vector3Subtract(v[b], A), W = Vector3Subtract(v[c], A);
        Vector3 N = Vector3CrossProduct(U, W);
        if (Vector3LengthSqr(N) < 1e-12f) return;
        if (ref) {
            Vector3 cen = {A.x + (U.x + W.x) / 3, A.y + (U.y + W.y) / 3, A.z + (U.z + W.z) / 3};
            if (Vector3DotProduct(N, Vector3Subtract(cen, *ref)) < 0) std::swap(b, c);
        }
        t.push_back(a); t.push_back(b); t.push_back(c);
    }

    // skin over a list of rings; vertices are shared so the skin shades smoothly
    void tube(const std::vector<Ring>& rings, const std::function<Color(int, int)>& cf, bool loop) {
        if (rings.size() < 2) return;
        int n = (int)rings[0].size(), kk = loop ? n : n - 1;
        std::vector<std::vector<int>> idx(rings.size());
        for (size_t i = 0; i < rings.size(); i++)
            for (int k = 0; k < n; k++) idx[i].push_back(vert(rings[i][k], cf((int)i, k)));
        for (size_t i = 0; i + 1 < rings.size(); i++) {
            Vector3 c0 = centroid(rings[i]), c1 = centroid(rings[i + 1]);
            Vector3 ref = {(c0.x + c1.x) / 2, (c0.y + c1.y) / 2, (c0.z + c1.z) / 2};
            for (int k = 0; k < kk; k++) {
                int k2 = (k + 1) % n;
                tri(idx[i][k], idx[i][k2], idx[i + 1][k2], &ref);
                tri(idx[i][k], idx[i + 1][k2], idx[i + 1][k], &ref);
            }
        }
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

    void lathe(Vector3 c, Vector3 d, const std::vector<LP>& prof, int seg) {
        std::vector<Ring> rings;
        for (auto& p : prof) rings.push_back(latheRing(c, d, p.a, p.r, seg));
        tube(rings, [&](int i, int) { return prof[i].c; }, true);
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
        tube({ring(a), ring(b)}, [&](int, int) { return c; }, true);
    }

    // everything added since the mark is copied to the other side (y -> -y)
    void mirror(size_t v0, size_t t0) {
        size_t nv = v.size(), nt = t.size();
        int off = (int)(nv - v0);
        for (size_t i = v0; i < nv; i++) { v.push_back({v[i].x, -v[i].y, v[i].z}); col.push_back(col[i]); mat.push_back(mat[i]); }
        for (size_t i = t0; i + 2 < nt; i += 3) {
            int a = t[i] + off, b = t[i + 2] + off, c = t[i + 1] + off;  // winding flips with the mirror
            t.push_back(a); t.push_back(b); t.push_back(c);
        }
    }
};

// builder mesh -> GPU mesh. Builder axes (x fwd, y side, z up) become raylib (x fwd, y up, z side).
bool toMesh(const MB& M, float zOff, Mesh& outMesh) {
    size_t vc = M.v.size(), tc = M.t.size() / 3;
    if (vc == 0 || vc > 65000 || tc == 0) return false;
    std::vector<Vector3> nrm(vc, Vector3{0, 0, 0});
    for (size_t i = 0; i < tc; i++) {
        int a = M.t[3 * i], b = M.t[3 * i + 1], c = M.t[3 * i + 2];
        Vector3 N = Vector3CrossProduct(Vector3Subtract(M.v[b], M.v[a]), Vector3Subtract(M.v[c], M.v[a]));
        nrm[a] = Vector3Add(nrm[a], N); nrm[b] = Vector3Add(nrm[b], N); nrm[c] = Vector3Add(nrm[c], N);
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
        Vector3 N = Vector3Normalize(nrm[i]);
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

void surf(MB& M, const std::vector<St>& st, Color c, bool capTip = true, Color tipC = {0, 0, 0, 0}) {
    static const std::vector<AFPoint> AF = makeAerofoil();
    std::vector<Ring> rings;
    for (auto& s : st) {
        Ring r;
        for (auto& a : AF) {
            float h = a.h * s.t * s.c;
            r.push_back({s.p.x - a.x * s.c, s.p.y + s.ny * h, s.p.z + s.nz * h});
        }
        rings.push_back(r);
    }
    int last = (int)st.size() - 1;
    // wings and tailplanes: bare-metal leading edge, darker flaps / control surfaces at the trailing edge
    bool zones = sameC(c, cWing);
    M.tube(rings, [&](int i, int k) -> Color {
        if (tipC.a && i == last) return tipC;
        if (zones) {
            if (k >= 6 && k <= 10) return cMetal;
            if (k < 2 || k > 14) return cFlap;
        }
        return c;
    }, false);
    if (capTip && last >= 1) {
        Vector3 d = Vector3Subtract(st[last].p, st[last - 1].p);
        M.cap(rings[last], tipC.a ? tipC : c, d);
    }
}

// Moving parts are separate meshes drawn with their own transform.
enum { P_GEAR, P_PROP, P_SLEEVE, P_FLAP, P_SPOILER };
struct Part {
    int kind = P_GEAR;
    Mesh mesh{};
    bool owns = true;               // false: the mesh is shared with an earlier part
    Vector3 pos = {0, 0, 0};        // propellers and reverser sleeves: where the shared mesh sits
    Vector3 pivot = {0, 0, 0}, axis = {0, 0, 1}, slide = {0, 0, 0};   // hinged surfaces
    float maxAng = 0;
};
struct PartSrc { int kind; MB mb; Vector3 pivot, axis, slide; float maxAng; };

struct Built {
    Mesh mesh{};
    bool ok = false;
    float doorFwd = 0, doorSide = 2, sill = 3;
    AcPaint paint{};
    std::vector<Part> parts;
    float gearX = 0;                                   // main gear position: the aircraft pitches about it
    Vector3 tip = {0, 2, 10}, top = {0, 4, 0}, lamp = {3, 1, 2};   // wing tip (right), fuselage top, landing light (right)
};

std::map<std::string, Built> g_cache;

Built build(const AircraftInfo& A, int livery) {
    Built out;
    const Livery& liv = kLivery[((livery % kLiveryCount) + kLiveryCount) % kLiveryCount];
    const Color accent = liv.tail;
    const Color engC = liv.colourEngines ? accent : cBody;
    std::string lay = A.layout;
    bool high = lay[0] == 'h';
    std::string core = high ? lay.substr(1) : lay;
    char kind = core[0];
    int n = core.size() > 1 && isdigit((unsigned char)core[1]) ? core[1] - '0' : 2;
    bool T = core.find('T', 1) != std::string::npos, WL = core.find('W', 1) != std::string::npos;
    bool hump = core.find('H', 1) != std::string::npos, dd = core.find('D', 1) != std::string::npos;
    bool prop = kind == 'p', rear = kind == 'r';
    float L = A.L, span = A.span, W = A.W, R = W / 2, Rz = R * (dd ? 1.18f : 1.0f), b2 = span / 2;
    bool wide = W > 4.6f;

    MB M, G;                         // airframe, landing gear
    std::vector<PartSrc> srcs;       // flaps and spoilers of the right wing
    std::vector<Vector3> hubs, revs; // propeller hubs and turbofan nacelles of the right wing
    float revR = 1, revLen = 1;
    // ---- fuselage profile at a distance from the nose: half width, top, bottom, widest line
    float Ln = (prop ? 1.45f : wide ? 1.35f : 1.6f) * W, Lt = (prop ? 3.0f : rear ? 2.6f : wide ? 2.5f : 2.8f) * W;
    if (Ln + Lt > .82f * L) { float f = .82f * L / (Ln + Lt); Ln *= f; Lt *= f; }
    float zn = -(prop ? .15f : .3f) * Rz, tip = .1f, tu = rear ? .55f : prop ? .7f : .82f;
    float tipH = tip * Rz, ztc = (2 * tu - 1) * (Rz - tipH);
    float pW = R, pT = Rz, pB = -Rz, pM = 0;
    auto prof = [&](float xn) {
        if (xn < Ln) {
            float t = xn < 0 ? 0 : xn / Ln;
            pT = zn + (Rz - zn) * powf(1 - powf(1 - t, 1.9f), .72f);
            pB = zn - (Rz + zn) * powf(1 - powf(1 - t, 2.4f), .5f);
            pW = R * powf(1 - powf(1 - t, 2.0f), .62f);
            pM = zn * (1 - pW / R);
        } else if (xn > L - Lt) {
            float t = (xn - (L - Lt)) / Lt;
            if (t > 1) t = 1;
            pW = R * (1 - (1 - tip) * powf(t, 1.7f));
            pT = Rz + (ztc + tipH - Rz) * t * t;
            pB = -Rz + (ztc - tipH + Rz) * powf(t, 1.5f);
            pM = (pT + pB) / 2;
        } else { pW = R; pT = Rz; pB = -Rz; pM = 0; }
        if (hump) pT += .42f * Rz * sstep(.02f * L, .09f * L, xn) * (1 - sstep(.22f * L, .32f * L, xn));  // 747 upper deck
    };

    const int NS = 24;
    std::vector<float> xs;
    for (float f : {.003f, .02f, .05f, .09f, .14f, .2f, .27f, .35f, .44f, .54f, .65f, .77f, .89f, 1.0f}) xs.push_back(f * Ln);
    float cab = L - Ln - Lt;
    int nc = std::max(3, (int)roundf(cab / (W * .8f)));
    for (int i = 1; i <= nc; i++) xs.push_back(Ln + cab * i / nc);
    for (float f : {.1f, .22f, .36f, .5f, .64f, .78f, .9f, 1.0f}) xs.push_back(L - Lt + f * Lt);
    std::vector<Ring> fr;
    std::vector<std::vector<Color>> fc;
    for (float xn : xs) {
        prof(xn);
        Ring r;
        std::vector<Color> cc;
        for (int k = 0; k < NS; k++) {
            float th = k / (float)NS * 2 * PI, sn = sinf(th), cs = cosf(th);
            float z = cs > 0 ? pM + (pT - pM) * cs : pM + (pM - pB) * cs;
            r.push_back({L / 2 - xn, pW * sn, z});
            cc.push_back(cBody);  // the livery, windows and doors are painted per pixel by the shader
        }
        fr.push_back(r);
        fc.push_back(cc);
    }
    M.forceMat = MAT_FUSELAGE;
    M.tube(fr, [&](int i, int k) { return fc[i][k]; }, true);
    M.cap(fr.front(), cBody, {1, 0, 0});
    M.forceMat = -1;
    M.cap(fr.back(), cHot, {-1, 0, 0});

    // ---- wing planform
    float S = span * span / (prop ? 11.0f : 9.0f);
    float sw = prop ? (high ? 0.0f : 3.0f) : 26.0f, tr = prop ? .45f : .24f;
    float dih = high ? (prop ? 1.0f : -3.0f) : prop ? 6.0f : rear ? 3.0f : 5.5f;
    float kink = kind == 'w' ? (n >= 4 ? .37f : .34f) : rear ? .27f : 0.0f, ke = rear ? .55f : 1.0f;
    float xw = prop ? .41f : rear ? .54f : n >= 4 ? .45f : .44f;
    float cr0 = 2 * S / (span * (1 + tr)), ct = tr * cr0;
    float tLE = tanf(sw * D2R) + (cr0 - ct) / (2 * span), tTE = tLE - (cr0 - ct) / b2;
    float ymac = span / 6 * (1 + 2 * tr) / (1 + tr), cmac = 2.0f / 3 * cr0 * (1 + tr + tr * tr) / (1 + tr);
    float xac = L / 2 - xw * L, xle0 = xac + .25f * cmac + ymac * tLE;
    float zw0 = high ? Rz * .8f : -Rz * .5f, yr0 = R * .75f, tdh = tanf(dih * D2R), yk = kink * b2;
    struct WS { float x, c, z; };
    auto wing = [&](float y) {
        float c = cr0 + (ct - cr0) * y / b2;
        if (y < yk && tTE > 0) c += (yk - y) * tTE * ke;
        return WS{xle0 - y * tLE, c, zw0 + fmaxf(0.0f, y - yr0) * tdh};
    };
    auto tcAt = [&](float y) { float e = y / b2; return prop ? .17f - .05f * e : .135f - .04f * e; };
    auto wst = [&](float y) {
        WS w = wing(y);
        float dh = y > yr0 ? dih * D2R : 0;
        return St{{w.x, y, w.z}, w.c, -sinf(dh), cosf(dh), tcAt(y)};
    };

    // ---- belly fairing at the wing root
    if (!prop || high) {
        WS wr = wing(R);
        float cf = wr.c * .72f, xm = wr.x - wr.c * .55f;
        std::vector<Ring> frs;
        for (float u : {-1.0f, -.88f, -.66f, -.36f, 0.0f, .36f, .66f, .88f, 1.0f}) {
            float g = powf(1 - u * u, .6f), wf = R * (.5f + (high ? .42f : .58f) * g);
            float za = high ? Rz * .35f : -Rz * (.8f + .34f * g), zb = high ? Rz * (.8f + .3f * g) : -Rz * .25f;
            Ring r;
            for (int k = 0; k < 14; k++) {
                float th = k / 14.0f * 2 * PI;
                r.push_back({xm - u * cf, sinf(th) * wf, (za + zb) / 2 + cosf(th) * fabsf(zb - za) / 2});
            }
            frs.push_back(r);
        }
        Color fairC = high ? cBody : (liv.scheme == 3 || liv.scheme == 4) ? accent : cBelly;
        M.tube(frs, [&](int, int) { return fairC; }, true);
    }

    // ---- fin
    float Sv = (T ? .17f : prop ? .16f : n >= 4 ? .16f : wide ? .135f : .2f) * S;
    float arv = T ? 1.05f : prop ? 1.5f : 1.7f, lv = T ? .75f : prop ? .42f : .3f, swv = T ? 40.0f : prop ? 26.0f : 41.0f;
    float bv = sqrtf(arv * Sv), cvr = 2 * Sv / (bv * (1 + lv)), cvt = lv * cvr, tv = tanf(swv * D2R);
    float xfte = -L / 2 + fmaxf(.03f * L, .5f);
    prof(L / 2 - (xfte + cvr * .5f));
    float zfb = pT - .12f * Rz, xfle = xfte + cvr;
    surf(M, {{{xfle, 0, zfb}, cvr, 1, 0, .1f}, {{xfle - bv * tv, 0, zfb + bv}, cvt, 1, 0, .09f}}, accent);

    // ---- tailplane geometry
    float Sh = (T ? .22f : prop ? .2f : wide ? .23f : .26f) * S, ARh = T ? 4.2f : prop ? 5.0f : 4.6f, lh = prop ? .5f : .36f;
    float bh = sqrtf(ARh * Sh), chr = 2 * Sh / (bh * (1 + lh)), cht = lh * chr, tH = tanf((prop ? 7.0f : sw * .9f + 9) * D2R);
    float hd = (!T && !prop) ? 7.0f : 0.0f, xh, zh;
    if (T) { zh = zfb + bv; xh = xfle - bv * tv - cvt / 2 + chr / 2 + .12f * cvt; }
    else { xh = -L / 2 + .045f * L + chr; prof(L / 2 - (xh - chr / 2)); zh = pM + .3f * (pT - pM); }

    // ---- engines: work out where they go first, the ground height depends on them
    float gc = prop ? (high ? .85f : 1.5f) : rear ? 1.05f : wide ? 2.1f : 1.5f, zg = -Rz - gc;
    float ed = prop ? .95f : rear ? 1.6f : .3f * W + 1, el = rear ? 3.1f * ed : 2 * ed, pd = fminf(4.2f, span * .135f);
    struct Eng { float x, y, z, d, len, zl; WS w; };
    std::vector<Eng> engs;
    if (kind == 'w' || prop) {
        std::vector<float> eys;
        if (prop) eys = {R + pd / 2 + .45f};
        else if (n >= 4) eys = {.36f * b2, .63f * b2};
        else eys = {.33f * b2};
        for (float y : eys) {
            WS w = wing(y);
            float zl = w.z - .43f * tcAt(y) * w.c;
            if (prop) {
                float fx = w.x + .58f * pd + .1f;
                engs.push_back({fx, y, high ? w.z - .32f * ed - .08f : w.z + .1f * ed, ed, fx - (w.x - .85f * w.c), zl, w});
            } else {
                engs.push_back({w.x + .7f * el, y, zl - .08f * ed - ed / 2, ed, el, zl, w});
            }
        }
        for (auto& e : engs) {
            if (prop) zg = fminf(zg, e.z - pd / 2 - .28f);
            else e.z = fmaxf(e.z, zg + e.d / 2 + fmaxf(.42f, .15f * e.d));
        }
    }
    auto nacelle = [&](char type, float x, float y, float z, float d, float len, Color nm) {
        float r = d / 2;
        Vector3 c = {x, y, z}, aft = {-1, 0, 0};
        auto P = [&](std::vector<LP> a) { for (auto& q : a) { q.a *= len; q.r *= r; } return a; };
        if (type == 'f') {         // high-bypass turbofan
            M.lathe(c, aft, P({{0, .84f, cMetal}, {.035f, .93f, cMetal}, {.2f, 1, nm}, {.42f, .99f, nm}, {.6f, .88f, nm},
                               {.6f, .6f, cDark}, {.83f, .4f, cMetal}, {.83f, .3f, cHot}, {1, .05f, cHot}}), 16);
            M.cap(MB::latheRing(c, aft, .06f * len, .8f * r, 16), cDark, {1, 0, 0});  // fan face
            M.lathe(c, aft, P({{.0f, .02f, cMetal}, {.05f, .2f, cMetal}, {.08f, .27f, cMetal}}), 8);
            M.lathe(c, aft, P({{.43f, .993f, cDark}, {.56f, .914f, cDark}}), 16);   // reverser cascades, seen when the sleeve slides back
            revs.push_back(c);
            revR = r; revLen = len;
        } else if (type == 'm') {  // long-duct engine at the tail
            M.lathe(c, aft, P({{0, .84f, cMetal}, {.03f, .93f, cMetal}, {.16f, 1, nm}, {.5f, .98f, nm}, {.82f, .8f, cMetal},
                               {1, .62f, cDark}, {1, .46f, cHot}, {1.07f, .06f, cHot}}), 14);
            M.cap(MB::latheRing(c, aft, .05f * len, .8f * r, 14), cDark, {1, 0, 0});
        } else {                   // turboprop
            M.lathe(c, aft, P({{-.07f, .03f, cMetal}, {-.04f, .2f, cMetal}, {.01f, .3f, cMetal}, {.03f, .34f, nm}, {.1f, .74f, nm},
                               {.25f, 1, nm}, {.6f, .92f, nm}, {.85f, .6f, nm}, {1, .1f, nm}}), 12);
        }
    };

    // ---- gear
    float rm = (wide ? .62f : (prop || rear) ? .46f : .54f) * fmaxf(.58f, fminf(1.0f, W / 2.7f));
    auto wheel = [&](float x, float y, float z, float r, float w) {
        Vector3 c = {x, y - w / 2, z}, d = {0, 1, 0};
        G.lathe(c, d, {{0, r * .6f, cStrut}, {w * .2f, r, cTire}, {w * .8f, r, cTire}, {w, r * .6f, cStrut}}, 10);
        G.cap(MB::latheRing(c, d, 0, r * .6f, 10), cStrut, {0, -1, 0});
        G.cap(MB::latheRing(c, d, w, r * .6f, 10), cStrut, {0, 1, 0});
    };
    auto leg = [&](float x, float y, float ztop, int nw, float r) {
        float w = r * .8f, za = zg + r, gap = w * .5f + .1f;
        std::vector<float> ws = {0};
        if (nw >= 6) ws = {-2.1f * r - .1f, 0, 2.1f * r + .1f};
        else if (nw >= 4) ws = {-1.08f * r - .05f, 1.08f * r + .05f};
        G.rod({x, y, ztop}, {x, y, za}, fmaxf(.07f, r * .2f), cStrut);
        if (ws.size() > 1) G.rod({x + ws.front(), y, za}, {x + ws.back(), y, za}, r * .16f, cStrut);
        for (float dx : ws) { wheel(x + dx, y - gap, za, r, w); wheel(x + dx, y + gap, za, r, w); }
    };
    float xmg = xac - .3f * cmac, xng = L / 2 - (.6f * Ln / 1.06f + .5f);
    // (ground height zg is final from here on)
    prof(L / 2 - xng);
    leg(xng, 0, pB + .3f, 2, rm * .72f);
    size_t gv = G.v.size(), gt = G.t.size();

    // ================= everything below is built for the right side and mirrored =================
    size_t mv = M.v.size(), mt0 = M.t.size();

    // ---- wing, with a blended winglet when the type has one
    float wh = fmaxf(1.1f, .068f * span), cant = 78 * D2R;
    float wout = WL ? .12f * wh + .9f * wh * cosf(cant) : 0, ytip = b2 - wout;
    std::vector<St> st;
    st.push_back(wst(R * .5f));
    if (yk > R + .6f && yk < ytip - 1) st.push_back(wst(yk));
    st.push_back(wst(ytip));
    surf(M, st, cWing, !WL);
    // ---- flaps and spoilers of the right wing, built stowed just inside the wing skin
    {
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
        auto panel = [&](int pk, float ya, float yb, float x0, float x1) {
            if (yb - ya < .8f) return;
            const float e = .018f;
            Vector3 q[8];
            float ys[2] = {ya, yb};
            for (int k = 0; k < 2; k++) {
                Vector3 tf = wsurf(ys[k], x0, true), bf = wsurf(ys[k], x0, false), tr2 = wsurf(ys[k], x1, true), br = wsurf(ys[k], x1, false);
                tf.z -= e; tr2.z -= e;
                if (pk == P_FLAP) { bf.z += e; br.z += e; if (br.z > tr2.z) br.z = tr2.z = (br.z + tr2.z) / 2; }
                else { bf = tf; bf.z -= .03f; br = tr2; br.z -= .03f; }
                q[k] = tf; q[3 - k] = tr2; q[4 + k] = bf; q[7 - k] = br;
            }
            Vector3 ref = {0, 0, 0};
            for (auto& p : q) ref = Vector3Add(ref, p);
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
        if (st.size() > 2 && yk > fa + 1 && yk < fb - 1) { panel(P_FLAP, fa, yk - .06f, .74f, .995f); panel(P_FLAP, yk + .06f, fb, .74f, .995f); }
        else panel(P_FLAP, fa, fb, .74f, .995f);
        if (!prop) panel(P_SPOILER, fmaxf(st.size() > 2 ? yk + .3f : fa, .22f * b2), .62f * ytip, .58f, .72f);
    }
    if (WL) {
        St tp = st.back();
        float x0 = tp.p.x, y0 = tp.p.y, z0 = tp.p.z, c0 = tp.c, a1 = 38 * D2R, swl = tanf(44 * D2R);
        surf(M, {tp, {{x0 - .14f * c0, y0 + .12f * wh, z0 + .1f * wh}, .8f * c0, -sinf(a1), cosf(a1), .09f},
                 {{x0 - .14f * c0 - .9f * wh * swl, y0 + .12f * wh + .9f * wh * cosf(cant), z0 + .1f * wh + .9f * wh * sinf(cant)},
                  fmaxf(.3f, .3f * c0), -sinf(cant), cosf(cant), .08f}}, cWing, true, accent);
    }

    // ---- flap track fairings under the wing
    if (!prop) {
        for (float fy : {.26f, .48f, .70f}) {
            float y = fy * b2;
            if (y < R + .8f || y > ytip - .8f) continue;
            bool clash = false;
            for (auto& e : engs) if (fabsf(e.y - y) < e.d * .75f) clash = true;
            if (clash) continue;
            WS w = wing(y);
            float fl = w.c * .5f, frad = fmaxf(.16f, .045f * W);
            M.lathe({w.x - w.c * .58f, y, w.z - .3f * tcAt(y) * w.c - frad * .6f}, {-1, 0, 0},
                    {{0, .02f, cWing}, {.2f * fl, frad, cWing}, {.6f * fl, frad * 1.05f, cWing}, {fl, .03f, cWing}}, 8);
        }
    }

    // ---- tailplane
    {
        float hdr = hd * D2R, hy = -sinf(hdr), hz = cosf(hdr);
        surf(M, {{{xh, 0, zh}, chr, hy, hz, .1f}, {{xh - bh / 2 * tH, bh / 2, zh + bh / 2 * tanf(hdr)}, cht, hy, hz, .09f}}, cWing);
    }

    // ---- engines, pylons and propellers
    for (auto& e : engs) {
        if (prop) {
            nacelle('p', e.x, e.y, e.z, e.d, e.len, cBody);
            hubs.push_back({e.x + .02f * e.len, e.y, e.z});
        } else {
            nacelle('f', e.x, e.y, e.z, e.d, e.len, engC);
            float pc = e.len * .6f, xp = e.x - .16f * e.len, xw1 = e.w.x + .03f * e.w.c;
            surf(M, {{{xp, e.y, e.z + .25f * e.d}, pc, 1, 0, .3f / pc},
                     {{xw1, e.y, e.zl + .06f}, xw1 - fminf(xp - pc, e.w.x - .5f * e.w.c), 1, 0, .05f}}, cWing, false);
        }
    }
    if (rear) {
        prof(.755f * L);
        float yR = pW + .22f * ed + ed / 2, zR = pM + .18f * Rz, xR = L / 2 - .755f * L + el / 2;
        nacelle('m', xR, yR, zR, ed, el, engC);
        surf(M, {{{xR - .28f * el, pW * .6f, zR}, el * .55f, 0, 1, .14f}, {{xR - .28f * el, yR, zR}, el * .55f, 0, 1, .14f}}, cWing, false);
    }

    // ---- main gear
    {
        float ymg = fmaxf(R + .45f, .18f * b2), zmt;
        if (prop && !high && !engs.empty()) { ymg = engs[0].y; zmt = engs[0].z; }
        else if (high) { ymg = R * .82f + .3f; zmt = -Rz * .6f; }
        else zmt = wing(ymg).z;
        leg(xmg, ymg, zmt, wide ? 4 : 2, rm);
        if (n >= 4 && wide) leg(xmg - 3.1f, R * .58f, -Rz * .85f, 4, rm);  // body gear of the four-engined giants
    }
    M.mirror(mv, mt0);
    G.mirror(gv, gt);

    // ---- upload: the airframe, then every moving part as its own mesh
    if (!toMesh(M, zg, out.mesh)) return out;
    out.ok = true;
    auto mpt = [&](Vector3 b) { return Vector3{b.x, b.z - zg, b.y}; };
    auto mvec = [](Vector3 b) { return Vector3{b.x, b.z, b.y}; };
    {
        Part p;
        p.kind = P_GEAR;
        if (toMesh(G, zg, p.mesh)) out.parts.push_back(p);
    }
    if (!hubs.empty()) {
        MB PB;
        for (int b = 0; b < 4; b++) {  // four flat blades round the hub
            float an = .4f + b * PI / 2, ry = sinf(an), rz = cosf(an), ty = cosf(an), tz = -sinf(an), bw = .09f * pd;
            int a = PB.vert({0, ry * .1f * pd - ty * bw * .4f, rz * .1f * pd - tz * bw * .4f}, cDark);
            int c2 = PB.vert({0, ry * .1f * pd + ty * bw * .4f, rz * .1f * pd + tz * bw * .4f}, cDark);
            int d2 = PB.vert({.08f, ry * .5f * pd + ty * bw * .5f, rz * .5f * pd + tz * bw * .5f}, cDark);
            int f2 = PB.vert({.08f, ry * .5f * pd - ty * bw * .5f, rz * .5f * pd - tz * bw * .5f}, cDark);
            PB.tri(a, c2, d2, nullptr);
            PB.tri(a, d2, f2, nullptr);
        }
        Mesh pm{};
        if (toMesh(PB, 0, pm)) {
            bool first = true;
            for (auto& h : hubs)
                for (float sg : {1.0f, -1.0f}) {
                    Part p;
                    p.kind = P_PROP;
                    p.mesh = pm;
                    p.owns = first;
                    first = false;
                    p.pos = mpt({h.x, sg * h.y, h.z});
                    out.parts.push_back(p);
                }
        }
    }
    if (!revs.empty()) {
        MB SB;   // the translating cowl of the thrust reverser
        SB.lathe({0, 0, 0}, {-1, 0, 0}, {{.40f * revLen, 1.011f * revR, engC}, {.42f * revLen, 1.010f * revR, engC},
                                         {.60f * revLen, .898f * revR, engC}, {.60f * revLen, .85f * revR, cDark}}, 16);
        Mesh sm{};
        if (toMesh(SB, 0, sm)) {
            bool first = true;
            for (auto& h : revs)
                for (float sg : {1.0f, -1.0f}) {
                    Part p;
                    p.kind = P_SLEEVE;
                    p.mesh = sm;
                    p.owns = first;
                    first = false;
                    p.pos = mpt({h.x, sg * h.y, h.z});
                    p.slide = {-.15f * revLen, 0, 0};
                    out.parts.push_back(p);
                }
        }
    }
    for (auto& ps : srcs) {
        Part p;
        p.kind = ps.kind;
        p.pivot = mpt(ps.pivot);
        p.axis = mvec(ps.axis);
        p.slide = mvec(ps.slide);
        p.maxAng = ps.maxAng;
        if (toMesh(ps.mb, zg, p.mesh)) out.parts.push_back(p);
        Part q = p;   // the left wing: mirrored mesh, mirrored hinge
        q.mesh = Mesh{};
        q.pivot.z = -p.pivot.z;
        q.axis = {-p.axis.x, -p.axis.y, p.axis.z};
        q.slide.z = -p.slide.z;
        if (toMesh(mirrored(ps.mb), zg, q.mesh)) out.parts.push_back(q);
    }
    out.gearX = xmg;
    out.tip = mpt({st.back().p.x - .5f * st.back().c, b2, st.back().p.z + (WL ? .9f * wh : 0.0f)});
    out.top = {0, Rz - zg + .12f, 0};
    out.lamp = mpt({xle0 - R * tLE, R + .4f, zw0});
    // ---- what the fuselage painter needs: window line, window run, doors (as in plane3d.js)
    float zw = dd ? .05f * Rz : .22f * Rz;
    float Lc = Ln / 1.06f, dw = wide ? .54f : fminf(.43f, R * .42f), dh = wide ? 1.93f : fminf(1.85f, Rz * 1.05f);
    float d1 = Lc + (wide ? .75f : .62f), x1 = Lc + (wide ? 1.5f : 1.25f), x9 = L - Lt * .75f, dN = x9 + .7f;
    WS wr = wing(R);
    float xle = L / 2 - wr.x, xte = xle + wr.c;
    int nd = wide ? (L > 49 ? 4 : 3) : (L > 43.5f && !rear) ? 4 : (prop && L < 24) ? 1 : 2;
    float dx[4] = {0, 0, 0, 0};
    if (nd == 1) dx[0] = dN;
    else if (nd == 2) { dx[0] = d1; dx[1] = dN; }
    else if (nd == 3) { dx[0] = d1; dx[1] = xte + 1.2f; dx[2] = dN; }
    else { dx[0] = d1; dx[1] = fmaxf(d1 + 4, xle - 2.3f); dx[2] = xte + 1.4f; dx[3] = dN; }
    AcPaint& P = out.paint;
    P.A[0] = L; P.A[1] = Ln; P.A[2] = Lt; P.A[3] = Rz;
    P.B[0] = zg; P.B[1] = zw; P.B[2] = x1; P.B[3] = x9;
    P.C[0] = dw; P.C[1] = dh; P.C[2] = .51f; P.C[3] = dd ? .6f * Rz : 0.0f;
    P.D[0] = R; P.D[1] = zn; P.D[2] = hump ? Rz * .98f : zw + .2f; P.D[3] = hump ? .42f * Rz : 0.0f;
    for (int i = 0; i < 4; i++) P.doors[i] = dx[i];
    auto rgb = [](float* o, Color c) { o[0] = c.r / 255.0f; o[1] = c.g / 255.0f; o[2] = c.b / 255.0f; };
    rgb(P.tail, liv.tail);
    rgb(P.stripe, liv.stripe);
    rgb(P.belly, cBelly);
    P.scheme = liv.scheme;

    // the jetway / stairs dock at the first door on the left side
    out.doorFwd = L / 2 - dx[0];
    out.doorSide = R;
    out.sill = (zw - .95f) - zg;
    return out;
}

Built& get(const AircraftInfo* ac, int livery) {
    int lv = ((livery % kLiveryCount) + kLiveryCount) % kLiveryCount;
    std::string key = std::string(ac->id) + "#" + std::to_string(lv);
    auto it = g_cache.find(key);
    if (it != g_cache.end()) return it->second;
    return g_cache[key] = build(*ac, lv);
}

}  // namespace

const AircraftInfo* aircraftById(const char* id) {
    for (int i = 0; i < kTypeCount; i++) if (strcmp(kTypes[i].id, id) == 0) return &kTypes[i];
    return nullptr;
}

const AircraftInfo* aircraftForStand(char code, float standW, float standL, int seed) {
    // the biggest code letter that fits wins; the seed picks among the types of that letter
    for (char c = code; c >= 'A'; c--) {
        std::vector<const AircraftInfo*> fit;
        for (int i = 0; i < kTypeCount; i++) {
            const AircraftInfo& a = kTypes[i];
            if (a.code == c && a.span <= standW - 0.1f && a.L <= standL - 1.0f) fit.push_back(&a);
        }
        if (!fit.empty()) return fit[(size_t)(seed < 0 ? -seed : seed) % fit.size()];
    }
    return nullptr;
}

void drawAircraftPose(const AircraftInfo* ac, const AircraftPose& p, int livery) {
    if (!ac) return;
    Built& b = get(ac, livery);
    if (!b.ok) return;
    // roll about the body axis, pitch about the main wheels, then heading and position
    Matrix A = MatrixRotateX(p.roll * DEG2RAD);
    A = MatrixMultiply(A, MatrixTranslate(-b.gearX, 0, 0));
    A = MatrixMultiply(A, MatrixRotateZ(p.pitch * DEG2RAD));
    A = MatrixMultiply(A, MatrixTranslate(b.gearX, 0, 0));
    A = MatrixMultiply(A, MatrixRotateY(p.rot));
    A = MatrixMultiply(A, MatrixTranslate(p.pos.x, p.alt, -p.pos.y));
    r3dDrawMesh(b.mesh, A, &b.paint);
    int propNo = 0;
    for (auto& q : b.parts) {
        Matrix m = A;
        switch (q.kind) {
            case P_GEAR:
                if (!p.gear) continue;
                break;
            case P_PROP:
                m = MatrixMultiply(MatrixMultiply(MatrixRotateX(p.propAngle + propNo++ * 0.7f), MatrixTranslate(q.pos.x, q.pos.y, q.pos.z)), A);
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

int aircraftTypeCount() { return kTypeCount; }
const AircraftInfo* aircraftType(int i) { return i >= 0 && i < kTypeCount ? &kTypes[i] : nullptr; }

void aircraftDoor(const AircraftInfo* ac, float& fwd, float& side, float& sill) {
    fwd = 8; side = 2; sill = 3.4f;
    if (!ac) return;
    Built& b = get(ac, 0);
    if (!b.ok) return;
    fwd = b.doorFwd; side = b.doorSide; sill = b.sill;
}

void unloadAircraftModels() {
    for (auto& kv : g_cache) {
        if (!kv.second.ok) continue;
        UnloadMesh(kv.second.mesh);
        for (auto& q : kv.second.parts) if (q.owns) UnloadMesh(q.mesh);
    }
    g_cache.clear();
}
