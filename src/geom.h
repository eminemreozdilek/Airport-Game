// geom.h - small 2D geometry toolkit used by the design map and the 3D builder.
// World units are metres. X = east, Y = north (CAD convention, Y up).
#pragma once
#include <cmath>
#include <vector>

constexpr float kPi = 3.14159265358979f;

struct Vec2 {
    float x = 0, y = 0;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
};

inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
inline float len(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline float dist(Vec2 a, Vec2 b) { return len(a - b); }
inline Vec2 normalize(Vec2 a) { float l = len(a); return l > 1e-6f ? a / l : Vec2{1, 0}; }
inline Vec2 perp(Vec2 a) { return {-a.y, a.x}; }  // rotate +90 deg (left)
inline Vec2 lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }
inline float rad(float deg) { return deg * kPi / 180.0f; }
inline float deg(float r) { return r * 180.0f / kPi; }
inline float wrap360(float d) { d = std::fmod(d, 360.0f); if (d < 0) d += 360.0f; return d; }

// Compass heading (0 = north, clockwise) of a direction vector.
inline float headingOf(Vec2 d) { return wrap360(90.0f - deg(std::atan2(d.y, d.x))); }
// Direction vector of a compass heading.
inline Vec2 dirOfHeading(float h) { float r = rad(90.0f - h); return {std::cos(r), std::sin(r)}; }

// Distance from p to segment ab. tOut receives the clamped parameter along ab.
inline float distPointSeg(Vec2 p, Vec2 a, Vec2 b, float* tOut = nullptr) {
    Vec2 ab = b - a;
    float l2 = dot(ab, ab);
    float t = l2 > 1e-9f ? dot(p - a, ab) / l2 : 0.0f;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    if (tOut) *tOut = t;
    return dist(p, a + ab * t);
}

// Distance between segments ab and cd (0 when they cross); pOut / qOut receive the nearest points
// on ab and on cd.
inline float segSegDist(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Vec2* pOut = nullptr, Vec2* qOut = nullptr) {
    Vec2 e = b - a, f = d - c;
    float den = cross(e, f);
    if (std::fabs(den) > 1e-6f) {
        float t = cross(c - a, f) / den, u = cross(c - a, e) / den;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1) {
            if (pOut) *pOut = a + e * t;
            if (qOut) *qOut = a + e * t;
            return 0;
        }
    }
    float best = 1e30f, t = 0;
    Vec2 p, q;
    auto take = [&](float dd, Vec2 pp, Vec2 qq) { if (dd < best) { best = dd; p = pp; q = qq; } };
    take(distPointSeg(a, c, d, &t), a, c + f * t);
    take(distPointSeg(b, c, d, &t), b, c + f * t);
    take(distPointSeg(c, a, b, &t), a + e * t, c);
    take(distPointSeg(d, a, b, &t), a + e * t, d);
    if (pOut) *pOut = p;
    if (qOut) *qOut = q;
    return best;
}

inline bool pointInPoly(Vec2 p, const std::vector<Vec2>& poly) {
    bool in = false;
    size_t n = poly.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        Vec2 a = poly[i], b = poly[j];
        if (((a.y > p.y) != (b.y > p.y)) && (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) in = !in;
    }
    return in;
}

// Signed area: positive when the polygon is counter-clockwise.
inline float polyArea(const std::vector<Vec2>& p) {
    float a = 0;
    size_t n = p.size();
    for (size_t i = 0; i < n; i++) a += cross(p[i], p[(i + 1) % n]);
    return a * 0.5f;
}

inline Vec2 polyCentroid(const std::vector<Vec2>& p) {
    float a = 0;
    Vec2 c;
    size_t n = p.size();
    for (size_t i = 0; i < n; i++) {
        float k = cross(p[i], p[(i + 1) % n]);
        a += k;
        c += (p[i] + p[(i + 1) % n]) * k;
    }
    if (std::fabs(a) < 1e-6f) {
        Vec2 s;
        for (auto& v : p) s += v;
        return n ? s / (float)n : s;
    }
    return c / (3.0f * a);
}

inline bool pointInTri(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
    float d1 = cross(b - a, p - a), d2 = cross(c - b, p - b), d3 = cross(a - c, p - c);
    bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
    bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
    return !(neg && pos);
}

// Ear-clipping triangulation of a simple polygon. Returns index triples.
inline std::vector<int> triangulate(const std::vector<Vec2>& p) {
    std::vector<int> out;
    int n = (int)p.size();
    if (n < 3) return out;
    std::vector<int> idx(n);
    bool ccw = polyArea(p) > 0;
    for (int i = 0; i < n; i++) idx[i] = ccw ? i : n - 1 - i;
    int guard = 0;
    while (idx.size() > 3 && guard++ < 5000) {
        int m = (int)idx.size();
        bool clipped = false;
        for (int i = 0; i < m; i++) {
            int i0 = idx[(i + m - 1) % m], i1 = idx[i], i2 = idx[(i + 1) % m];
            Vec2 a = p[i0], b = p[i1], c = p[i2];
            if (cross(b - a, c - b) <= 1e-6f) continue;  // reflex or flat corner
            bool blocked = false;
            for (int j = 0; j < m && !blocked; j++) {
                int k = idx[j];
                if (k == i0 || k == i1 || k == i2) continue;
                if (pointInTri(p[k], a, b, c)) blocked = true;
            }
            if (blocked) continue;
            out.push_back(i0); out.push_back(i1); out.push_back(i2);
            idx.erase(idx.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped) {  // degenerate / self-intersecting input: force progress
            out.push_back(idx[0]); out.push_back(idx[1]); out.push_back(idx[2]);
            idx.erase(idx.begin() + 1);
        }
    }
    if (idx.size() == 3) { out.push_back(idx[0]); out.push_back(idx[1]); out.push_back(idx[2]); }
    return out;
}
