// render3d.cpp - see render3d.h.
#include "render3d.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <string>

namespace {

const char* kVS = R"GLSL(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 uModel;
uniform mat4 uLightVP;
out vec3 fragPos;
out vec3 fragLocal;
out vec3 fragNormal;
out vec4 fragColor;
out vec2 fragTex;
out vec4 fragShadow;
void main() {
    vec4 wp = uModel * vec4(vertexPosition, 1.0);
    fragPos = wp.xyz;
    fragLocal = vertexPosition;
    fragNormal = mat3(uModel) * vertexNormal;
    fragColor = vertexColor;
    fragTex = vertexTexCoord;
    fragShadow = uLightVP * wp;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)GLSL";

const char* kFS = R"GLSL(#version 330
in vec3 fragPos;
in vec3 fragLocal;
in vec3 fragNormal;
in vec4 fragColor;
in vec2 fragTex;
in vec4 fragShadow;
uniform vec4 colDiffuse;
uniform sampler2D uShadowMap;
uniform vec3 uSun;
uniform vec3 uEye;
uniform int uMesh;
uniform int uShadowOn;
uniform float uShadowTexel;
uniform float uShadowBias;
uniform float uTime;
uniform vec4 uAcA;
uniform vec4 uAcB;
uniform vec4 uAcN;
uniform vec3 uAcRows[2];
uniform int uAcRowN;
uniform vec4 uAcDoors[12];
uniform float uAcDoorK[12];
uniform int uAcDoorN;
uniform vec3 uAcPanes[40];
uniform int uAcPaneN;
uniform vec3 uAcMask[16];
uniform int uAcMaskN;
uniform vec4 uAcGbox;
uniform vec2 uAcGz;
uniform vec3 uAcTail;
uniform vec3 uAcBelly;
uniform vec3 uAcStripe;
uniform int uAcScheme;
out vec4 finalColor;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
float fbm(vec2 p) { return 0.5 * noise(p) + 0.25 * noise(p * 2.03) + 0.125 * noise(p * 4.01) + 0.0625 * noise(p * 8.1); }

vec3 skyColor(vec3 d) {
    float h = clamp(d.y, -1.0, 1.0);
    vec3 zen = vec3(0.20, 0.42, 0.78), hor = vec3(0.74, 0.84, 0.93), gnd = vec3(0.42, 0.45, 0.42);
    vec3 c = h > 0.0 ? mix(hor, zen, pow(h, 0.55)) : mix(hor, gnd, min(1.0, -h * 6.0));
    float s = max(dot(d, uSun), 0.0);
    c += vec3(1.0, 0.9, 0.7) * (pow(s, 350.0) * 3.0 + pow(s, 12.0) * 0.18);
    return c;
}

float shadowAt(float ndl) {
    if (uShadowOn == 0) return 1.0;
    vec3 p = fragShadow.xyz / fragShadow.w;
    p = p * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
    float bias = uShadowBias * (1.0 + 2.0 * (1.0 - ndl));
    float s = 0.0;
    for (int x = -1; x <= 1; x++)
        for (int y = -1; y <= 1; y++) {
            float d = texture(uShadowMap, p.xy + vec2(float(x), float(y)) * uShadowTexel).r;
            s += (p.z - bias > d) ? 0.0 : 1.0;
        }
    return s / 9.0;
}

// The fuselage paint, worked out per pixel in model space (after bodyCol in plane3d.js):
// livery scheme, radome, door outlines, rounded cabin windows, the panes of the flight deck.
// lp: the point in the mesh, px: metres to the pixel there.
vec3 paintFuselage(vec3 lp, float px, out float glassK) {
    float L = uAcA.x, Lt = uAcA.z, Rz = uAcA.w, R = uAcB.w;
    float xn = L * 0.5 - lp.x;
    float z = lp.y + uAcB.x;
    float zr = z / Rz, zw = uAcB.y;
    float pxm = 1.0 / px;
    vec3 C = vec3(0.955, 0.962, 0.972);
    int sc = uAcScheme;
    float Ls = min(Lt, 5.2 * R);
    if (sc == 1) {            // white, pale belly, the tail colour sweeps up the rear fuselage
        if (zr < -0.62) C = uAcBelly;
        float d = Ls * (0.26 + 0.7 * (z + Rz) / (2.0 * Rz)) - (L - xn);
        if (d > 0.0) C = uAcTail; else if (d > -0.34) C = uAcStripe;
    } else if (sc == 2) {     // a cheatline through the windows, the belly below it; it narrows with the nose
        float bw = max(0.36, 0.24 * Rz);
        if (xn < uAcN.x) bw *= min(1.0, 1.15 * pow(1.0 - pow(1.0 - max(xn, 0.0) / uAcN.x, 2.0), uAcN.y));
        if (z < zw - bw) C = uAcBelly; else if (z < zw + bw) C = uAcStripe; else if (z < zw + bw * 1.22 && z > zw + bw * 1.1 && pxm > 8.0) C = uAcStripe;
    } else if (sc == 3) {     // the tail colour rises in a wave to the tail
        float t = clamp((xn / L - 0.3) / 0.7, 0.0, 1.0);
        float d = zr - (-0.5 + 1.62 * t * t * (3.0 - 2.0 * t) * (0.55 + 0.45 * t));
        if (d < 0.0) C = uAcTail; else if (d < 0.13) C = uAcStripe; else if (d > 0.2 && d < 0.245) C = uAcStripe;
    } else if (sc == 4) {     // two colours, parted below the windows
        float d = z - (zw - 0.52);
        if (d < 0.0) C = uAcTail; else if (d < 0.13) C = uAcStripe;
    } else {                  // all white with a grey belly
        if (zr < -0.62) C = uAcBelly;
    }
    glassK = 0.0;
    // ---- the radome: dark on the early types, else only its seam
    if (xn < uAcN.z) C = vec3(0.196, 0.212, 0.235);
    else if (pxm > 11.0 && xn < uAcN.w + 0.06 && abs(xn - uAcN.w) < max(0.012, 0.5 * px)) C *= 0.9;
    // ---- doors: a thin dark line round each, a small window in a cabin door
    bool win = true;
    if (pxm > 5.0) for (int i = 0; i < 12; i++) {
        if (i >= uAcDoorN) break;
        vec4 D = uAcDoors[i];
        float kd = uAcDoorK[i], hw = D.y, dx = abs(xn - D.x);
        if (kd < 0.5 && pxm > 10.0 && dx < hw + 0.06 && z < D.z && z > D.z - 0.12) { C = C * 0.68 + vec3(0.141, 0.149, 0.165); break; }   // the sill plate
        if (dx > hw || z < D.z || z > D.w) continue;
        if (kd > 1.5 && lp.z < 0.0) continue;
        float hh = (D.w - D.z) * 0.5, dz = abs(z - (D.z + D.w) * 0.5), rc = kd > 1.5 ? 0.1 : 0.14;
        float qx = dx - hw + rc, qz = dz - hh + rc, lw = pxm > 28.0 ? 0.04 : 1.1 * px;
        float d = (qx > 0.0 && qz > 0.0) ? rc - length(vec2(qx, qz)) : min(hw - dx, hh - dz);
        if (d < 0.0) continue;
        if (kd < 0.5 || kd > 1.5) win = false;
        if (d < lw) C *= 1.0 - min(0.5, 0.03 * pxm + 0.08) * (kd > 1.5 ? 0.8 : 1.0);
        else if (kd < 0.5 && pxm > 11.0 && dx < 0.12 && z > D.w - 0.68 && z < D.w - 0.36) { C = vec3(0.149, 0.196, 0.251); glassK = 1.0; }
        break;
    }
    // ---- cabin windows: from far off a dark line, close to each window with its rounded corners
    if (win) for (int i = 0; i < 2; i++) {
        if (i >= uAcRowN) break;
        vec3 rw = uAcRows[i];
        float wz = z - rw.x;
        if (wz > -0.2 && wz < 0.2 && xn > rw.y && xn < rw.z) {
            float wp = uAcB.z, wx = (fract((xn - rw.y) / wp) - 0.5) * wp;
            float farK = clamp((12.0 - pxm) / 5.0, 0.0, 1.0), a = 0.0, t = 0.0;
            if (farK < 1.0) {
                float e = wz / 0.168;
                t = wx / 0.118;
                t *= t; e *= e;
                t = 1.0 - sqrt(sqrt(t * t + e * e));
                a = clamp(t * 0.118 * pxm * 1.4 + 0.5, 0.0, 1.0);
            }
            if (farK > 0.0 && abs(wz) < 0.13) a = a * (1.0 - farK) + 0.5 * farK; else a *= 1.0 - farK;
            if (a > 0.0) {
                // the frame catches the light, the glass is dark
                if (pxm > 22.0 && t < 0.2) C += mix(vec3(0.118), vec3(-0.133, -0.133, -0.118), step(vec3(0.5), C)) * a;
                else { C = mix(C, vec3(0.118, 0.165, 0.22), a); if (a > 0.6) glassK = max(glassK, a * (1.0 - farK)); }
            }
            break;
        }
    }
    // ---- the flight deck: each pane an outline in the side view with its corners rounded; the two windscreen panes
    // meet on the middle line, where a post is left between them
    if (xn > uAcGbox.x && xn < uAcGbox.y && z > uAcGbox.z && z < uAcGbox.w) {
        float ga = 0.0;
        if (uAcMaskN > 0) {   // the black surround
            float m = -9.0;
            for (int j = 0; j < 16; j++) {
                if (j >= uAcMaskN) break;
                vec3 e = uAcMask[j];
                m = max(m, e.x * xn + e.y * z - e.z);
            }
            if (m < 0.09) C = vec3(0.086, 0.094, 0.11);
        }
        for (int i = 0; i < 8; i++) {
            if (i >= uAcPaneN) break;
            float m = -9.0, s = 0.0;
            for (int j = 0; j < 5; j++) {
                vec3 e = uAcPanes[i * 5 + j];
                float d = e.x * xn + e.y * z - e.z;
                m = max(m, d);
                d += 0.05;
                if (d > 0.0) s += d * d;
            }
            if (m >= 0.0 || (i == 0 && abs(lp.z) < 0.04)) continue;
            ga = max(ga, (0.05 - sqrt(s)) * pxm + 0.5);
        }
        if (ga > 0.0) {
            ga = min(ga, 1.0);
            float t = clamp((z - uAcGz.x) / uAcGz.y, 0.0, 1.0);
            t *= t;
            C = mix(C, vec3(0.047, 0.075, 0.11) + vec3(0.078, 0.106, 0.141) * t, ga);
            glassK = max(glassK, ga);
        }
    }
    return C;
}

void main() {
    // screen-space derivatives first, outside any branch
    vec2 g = fragPos.xz;
    float gw = max(fwidth(g.x), fwidth(g.y)) + 0.0001;                       // ground metres per pixel
    float lpx = max(fwidth(fragLocal.x), fwidth(fragLocal.y)) + 0.0001;     // model metres per pixel
    vec3 dN = cross(dFdx(fragPos), dFdy(fragPos));
    int mat = (uMesh == 1) ? int(fragTex.x + 0.5) : int((1.0 - fragColor.a) * 255.0 + 0.5);
    vec3 V = normalize(uEye - fragPos);
    if (mat == 11) { finalColor = vec4(skyColor(-V), 1.0); return; }
    vec3 base = fragColor.rgb * colDiffuse.rgb;
    float eyeDist = length(uEye - fragPos);
    float fog = 1.0 - exp(-eyeDist * 0.00006);
    vec3 fogCol = skyColor(normalize(vec3(-V.x, 0.03, -V.z)));
    if (mat == 4) { finalColor = vec4(mix(base * 1.2, fogCol, fog * 0.6), 1.0); return; }

    vec3 N;
    if (uMesh == 1) {
        N = normalize(fragNormal);
    } else {
        N = dot(dN, dN) > 0.0 ? normalize(dN) : vec3(0.0, 1.0, 0.0);
        if (dot(N, V) < 0.0) N = -N;
    }

    float gloss = 0.0, shin = 24.0, refl = 0.0, f0 = 0.04, specK = 0.6;
    if (mat == 1) { gloss = 0.55; shin = 90.0; refl = 0.30; }
    else if (mat == 2) { gloss = 1.0; shin = 220.0; refl = 0.9; f0 = 0.32; specK = 1.5; }
    else if (mat == 3) { gloss = 0.6; shin = 40.0; refl = 0.40; f0 = 0.30; }
    else if (mat == 5) {
        float n = fbm(g * 0.9), n2 = fbm(g * 0.07);
        base *= 0.82 + 0.25 * n + 0.14 * (n2 - 0.5);
        gloss = 0.08;
    } else if (mat == 6) {
        float n = fbm(g * 0.6), n2 = fbm(g * 0.05 + 7.0);
        base *= 0.86 + 0.16 * n + 0.14 * (n2 - 0.5);
        vec2 s = abs(fract(g / 6.0) - 0.5) * 6.0;
        float joint = min(3.0 - s.x, 3.0 - s.y);
        float jl = 1.0 - smoothstep(0.015, 0.015 + gw, joint);
        base *= 1.0 - 0.22 * jl * clamp(0.10 / gw, 0.0, 1.0);
        base *= 0.96 + 0.08 * hash(floor(g / 6.0));
    } else if (mat == 7) {
        float n = fbm(g * 0.35), n2 = fbm(g * 0.02), n3 = noise(g * 3.0);
        float nearK = clamp(60.0 / (eyeDist + 1.0), 0.0, 1.0);
        base *= 0.80 + 0.28 * n + 0.22 * (n2 - 0.5) + 0.10 * n3 * nearK;
        base = mix(base, base * vec3(1.10, 1.0, 0.72), smoothstep(0.55, 0.8, n2));
    } else if (mat == 8) {
        float gk;
        base = paintFuselage(fragLocal, lpx, gk);
        gloss = mix(0.55, 1.0, gk); shin = mix(90.0, 220.0, gk); refl = mix(0.30, 0.85, gk); f0 = mix(0.04, 0.10, gk);
    } else if (mat == 9) { gloss = 0.15; shin = 12.0; }
    else if (mat == 10) {
        vec2 s = abs(fract(g / 1.2) - 0.5);
        float jl = 1.0 - smoothstep(0.47, 0.5, max(s.x, s.y));
        base *= 1.0 - 0.14 * jl * clamp(0.06 / gw, 0.0, 1.0);
        base *= 0.97 + 0.06 * hash(floor(g / 1.2));
        gloss = 0.35; shin = 70.0; refl = 0.14;
    }

    float ndl = max(dot(N, uSun), 0.0);
    float sh = shadowAt(ndl);
    vec3 sunCol = vec3(1.0, 0.96, 0.88) * 0.86;
    vec3 amb = mix(vec3(0.30, 0.29, 0.27), vec3(0.44, 0.49, 0.58), N.y * 0.5 + 0.5);
    vec3 col = base * (amb + sunCol * ndl * sh);
    vec3 H = normalize(uSun + V);
    col += sunCol * gloss * specK * pow(max(dot(N, H), 0.0), shin) * sh;
    float fr = f0 + (1.0 - f0) * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    col = mix(col, skyColor(reflect(-V, N)), refl * fr);
    col = mix(col, fogCol, fog);
    finalColor = vec4(col, 1.0);
}
)GLSL";

#ifdef __ANDROID__
const int kShadowSize = 2048;   // phones: a quarter of the memory and the fill
#else
const int kShadowSize = 4096;
#endif

// OpenGL ES 3 (Android) takes the same shaders, declared as GLSL ES 3.00 with full precision.
std::string glslFor(const char* src) {
    std::string s = src;
#ifdef __ANDROID__
    const std::string from = "#version 330", to = "#version 300 es\nprecision highp float;\nprecision highp int;";
    if (s.compare(0, from.size(), from) == 0) s.replace(0, from.size(), to);
#endif
    return s;
}

Shader g_sh{};
bool g_tried = false, g_ok = false, g_shadowOk = false, g_pass = false;
unsigned int g_fbo = 0, g_depthTex = 0;
Material g_matLit{}, g_matPlain{};
Vector3 g_sun = {-0.42f, 0.74f, 0.52f};
int locModel, locLightVP, locSun, locEye, locMesh, locShadowOn, locShadowMap, locTexel, locBias, locTime;
int locAcA, locAcB, locAcN, locAcRows, locAcRowN, locAcDoors, locAcDoorK, locAcDoorN, locAcPanes, locAcPaneN, locAcMask, locAcMaskN, locAcGbox, locAcGz;
int locAcTail, locAcBelly, locAcStripe, locAcScheme;

// The game is a windowed program without a console, so the GPU driver's shader messages are
// collected here and written to a file the player can open.
std::string g_log, g_problem;
void logCapture(int level, const char* text, va_list args) {
    char buf[4096];
    vsnprintf(buf, sizeof buf, text, args);
    if (level >= LOG_WARNING) { g_log += buf; g_log += '\n'; }
}

void init() {
    if (g_tried) return;
    g_tried = true;
    g_sun = Vector3Normalize(g_sun);
    g_matPlain = LoadMaterialDefault();
    g_log.clear();
    SetTraceLogCallback(logCapture);
    g_sh = LoadShaderFromMemory(glslFor(kVS).c_str(), glslFor(kFS).c_str());
    SetTraceLogCallback(nullptr);
    g_ok = g_sh.id != 0 && g_sh.id != rlGetShaderIdDefault();
    if (!g_ok) {
        std::ofstream f(std::string(GetApplicationDirectory()) + "shader_error.txt");
        f << g_log;
        g_problem = "LIGHTING SHADER FAILED ON THIS GPU - FLAT COLOURS ONLY. DETAILS: bin/shader_error.txt";
        return;
    }
    locModel = GetShaderLocation(g_sh, "uModel");
    locLightVP = GetShaderLocation(g_sh, "uLightVP");
    locSun = GetShaderLocation(g_sh, "uSun");
    locEye = GetShaderLocation(g_sh, "uEye");
    locMesh = GetShaderLocation(g_sh, "uMesh");
    locShadowOn = GetShaderLocation(g_sh, "uShadowOn");
    locShadowMap = GetShaderLocation(g_sh, "uShadowMap");
    locTexel = GetShaderLocation(g_sh, "uShadowTexel");
    locBias = GetShaderLocation(g_sh, "uShadowBias");
    locTime = GetShaderLocation(g_sh, "uTime");
    locAcA = GetShaderLocation(g_sh, "uAcA");
    locAcB = GetShaderLocation(g_sh, "uAcB");
    locAcN = GetShaderLocation(g_sh, "uAcN");
    locAcRows = GetShaderLocation(g_sh, "uAcRows");
    locAcRowN = GetShaderLocation(g_sh, "uAcRowN");
    locAcDoors = GetShaderLocation(g_sh, "uAcDoors");
    locAcDoorK = GetShaderLocation(g_sh, "uAcDoorK");
    locAcDoorN = GetShaderLocation(g_sh, "uAcDoorN");
    locAcPanes = GetShaderLocation(g_sh, "uAcPanes");
    locAcPaneN = GetShaderLocation(g_sh, "uAcPaneN");
    locAcMask = GetShaderLocation(g_sh, "uAcMask");
    locAcMaskN = GetShaderLocation(g_sh, "uAcMaskN");
    locAcGbox = GetShaderLocation(g_sh, "uAcGbox");
    locAcGz = GetShaderLocation(g_sh, "uAcGz");
    locAcTail = GetShaderLocation(g_sh, "uAcTail");
    locAcBelly = GetShaderLocation(g_sh, "uAcBelly");
    locAcStripe = GetShaderLocation(g_sh, "uAcStripe");
    locAcScheme = GetShaderLocation(g_sh, "uAcScheme");
    g_matLit = LoadMaterialDefault();
    g_matLit.shader = g_sh;

    // depth-only framebuffer for the shadow map
    g_fbo = rlLoadFramebuffer();
    if (g_fbo > 0) {
        rlEnableFramebuffer(g_fbo);
        g_depthTex = rlLoadTextureDepth(kShadowSize, kShadowSize, false);
        rlFramebufferAttach(g_fbo, g_depthTex, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        g_shadowOk = g_depthTex > 0 && rlFramebufferComplete(g_fbo);
        rlDisableFramebuffer();
    }
    if (!g_shadowOk) g_problem = "SHADOW MAP NOT AVAILABLE ON THIS GPU - SHADOWS ARE OFF";
}

void setInt(int loc, int v) { SetShaderValue(g_sh, loc, &v, SHADER_UNIFORM_INT); }
void setFloat(int loc, float v) { SetShaderValue(g_sh, loc, &v, SHADER_UNIFORM_FLOAT); }

// A huge box round the camera; the shader turns every pixel of it into sky.
void drawSkyBox(Vector3 c) {
    const float S = 30000.0f;
    Color k = mt(WHITE, MAT_SKY);
    Vector3 v[8];
    for (int i = 0; i < 8; i++) v[i] = {c.x + ((i & 1) ? S : -S), c.y + ((i & 2) ? S : -S), c.z + ((i & 4) ? S : -S)};
    static const int f[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (auto& q : f) {
        DrawTriangle3D(v[q[0]], v[q[1]], v[q[2]], k);
        DrawTriangle3D(v[q[0]], v[q[2]], v[q[3]], k);
    }
}

}  // namespace

bool r3dShadowPass() { return g_pass; }
const char* r3dProblem() { return g_problem.c_str(); }
float r3dTime() { return (float)GetTime(); }

static const RenderTexture2D* g_target = nullptr;
void r3dTarget(const RenderTexture2D* t) { g_target = t; }

static void renderView(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene);

void r3dRender(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene) {
    renderView(cam, focus, focusDist, scene);
    if (g_target) EndTextureMode();
}

static void renderView(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene) {
    init();
    rlDrawRenderBatchActive();

    if (!g_ok) {  // no shader: plain sky gradient and flat colours
        if (g_target) BeginTextureMode(*g_target);
        DrawRectangleGradientV(0, 0, GetScreenWidth(), GetScreenHeight(), {58, 118, 196, 255}, {196, 220, 238, 255});
        rlSetClipPlanes(2.0, 90000.0);
        BeginMode3D(cam);
        g_pass = false;
        scene();
        r3dFlush();
        EndMode3D();
        return;
    }

    // ---- pass 1: depth of everything that stands up, seen from the sun
    Matrix lightVP = MatrixIdentity();
    float ext = std::max(180.0f, std::min(focusDist * 2.0f, 5000.0f));
    const float lnear = 100.0f, lfar = 4000.0f;
    // With the camera at rest every second picture keeps the shadows of the one before: nobody sees an aircraft's
    // shadow a sixtieth of a second late, and the scene is drawn once instead of twice.
    static Matrix keptVP;
    static Vec2 keptFocus;
    static float keptExt = -1;
    const bool keep = g_shadowOk && !g_target && keptExt == ext && dist(keptFocus, focus) < 1e-4f;
    if (keep) {
        lightVP = keptVP;
        keptExt = -1;
    } else if (g_shadowOk) {
        Vector3 c = {focus.x, 0, -focus.y};
        Camera3D lc{};
        lc.target = c;
        lc.position = {c.x + g_sun.x * 2000.0f, c.y + g_sun.y * 2000.0f, c.z + g_sun.z * 2000.0f};
        lc.up = {0, 1, 0};
        lc.fovy = ext;
        lc.projection = CAMERA_ORTHOGRAPHIC;
        rlSetClipPlanes(lnear, lfar);
        RenderTexture2D rt{};
        rt.id = g_fbo;
        rt.texture.width = kShadowSize;
        rt.texture.height = kShadowSize;
        rt.depth.id = g_depthTex;
        rt.depth.width = kShadowSize;
        rt.depth.height = kShadowSize;
        BeginTextureMode(rt);
        ClearBackground(WHITE);
        BeginMode3D(lc);
        Matrix lightView = rlGetMatrixModelview(), lightProj = rlGetMatrixProjection();
        g_pass = true;
        scene();
        r3dFlush();
        g_pass = false;
        EndMode3D();
        EndTextureMode();
        lightVP = MatrixMultiply(lightView, lightProj);
        keptVP = lightVP;
        keptFocus = focus;
        keptExt = g_target ? -1.0f : ext;
    }

    // ---- pass 2: the lit view
    if (g_target) { BeginTextureMode(*g_target); ClearBackground(BLACK); }
    rlSetClipPlanes(2.0, 90000.0);
    float sun[3] = {g_sun.x, g_sun.y, g_sun.z}, eye[3] = {cam.position.x, cam.position.y, cam.position.z};
    SetShaderValue(g_sh, locSun, sun, SHADER_UNIFORM_VEC3);
    SetShaderValue(g_sh, locEye, eye, SHADER_UNIFORM_VEC3);
    SetShaderValueMatrix(g_sh, locLightVP, lightVP);
    SetShaderValueMatrix(g_sh, locModel, MatrixIdentity());
    setInt(locMesh, 0);
    setInt(locShadowOn, g_shadowOk ? 1 : 0);
    setFloat(locTexel, 1.0f / kShadowSize);
    setFloat(locBias, std::max(0.12f, ext / kShadowSize * 1.8f) / (lfar - lnear));
    setFloat(locTime, r3dTime());
    if (g_shadowOk) {
        rlEnableShader(g_sh.id);
        int slot = 10;
        rlActiveTextureSlot(slot);
        rlEnableTexture(g_depthTex);
        rlSetUniform(locShadowMap, &slot, SHADER_UNIFORM_INT, 1);
        rlActiveTextureSlot(0);
    }
    BeginMode3D(cam);
    BeginShaderMode(g_sh);
    rlDisableDepthTest();
    drawSkyBox(cam.position);
    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    scene();
    r3dFlush();
    EndShaderMode();
    EndMode3D();
}

void r3dDrawMesh(const Mesh& mesh, Matrix model, const AcPaint* paint) {
    init();
    rlDrawRenderBatchActive();  // keep draw order with the batched immediate-mode geometry
    if (g_pass || !g_ok) {
        DrawMesh(mesh, g_matPlain, model);
        return;
    }
    SetShaderValueMatrix(g_sh, locModel, model);
    setInt(locMesh, 1);
    if (paint) {
        SetShaderValue(g_sh, locAcA, paint->A, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcB, paint->B, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcN, paint->N, SHADER_UNIFORM_VEC4);
        SetShaderValueV(g_sh, locAcRows, paint->rows, SHADER_UNIFORM_VEC3, 2);
        setInt(locAcRowN, paint->rowCount);
        SetShaderValueV(g_sh, locAcDoors, paint->doors, SHADER_UNIFORM_VEC4, 12);
        SetShaderValueV(g_sh, locAcDoorK, paint->doorKind, SHADER_UNIFORM_FLOAT, 12);
        setInt(locAcDoorN, paint->doorCount);
        SetShaderValueV(g_sh, locAcPanes, paint->panes, SHADER_UNIFORM_VEC3, 40);
        setInt(locAcPaneN, paint->paneCount);
        SetShaderValueV(g_sh, locAcMask, paint->mask, SHADER_UNIFORM_VEC3, 16);
        setInt(locAcMaskN, paint->maskCount);
        SetShaderValue(g_sh, locAcGbox, paint->G, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcGz, paint->Gz, SHADER_UNIFORM_VEC2);
        SetShaderValue(g_sh, locAcTail, paint->tail, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_sh, locAcBelly, paint->belly, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_sh, locAcStripe, paint->stripe, SHADER_UNIFORM_VEC3);
        setInt(locAcScheme, paint->scheme);
    }
    DrawMesh(mesh, g_matLit, model);
    setInt(locMesh, 0);
    SetShaderValueMatrix(g_sh, locModel, MatrixIdentity());
}

static std::vector<Vector3> g_tv;
static std::vector<Color> g_tc;
static Mesh g_tm{};
static int g_tcap = 0;

void r3dTri(Vector3 a, Vector3 b, Vector3 c, Color col) {
    g_tv.push_back(a); g_tv.push_back(b); g_tv.push_back(c);
    g_tc.push_back(col); g_tc.push_back(col); g_tc.push_back(col);
}

void r3dFlush() {
    if (g_tv.empty()) return;
    init();
    rlDrawRenderBatchActive();
    const int n = (int)g_tv.size();
    if (n > g_tcap) {   // a bigger buffer on the graphics card
        if (g_tcap) UnloadMesh(g_tm);
        g_tcap = std::max(60000, n + n / 2);
        g_tcap -= g_tcap % 3;
        g_tm = Mesh{};
        g_tm.vertexCount = g_tcap;
        g_tm.triangleCount = g_tcap / 3;
        g_tm.vertices = (float*)MemAlloc((unsigned)(g_tcap * 3 * sizeof(float)));
        g_tm.colors = (unsigned char*)MemAlloc((unsigned)(g_tcap * 4));
        UploadMesh(&g_tm, true);
    }
    UpdateMeshBuffer(g_tm, 0, g_tv.data(), n * (int)sizeof(Vector3), 0);
    UpdateMeshBuffer(g_tm, 3, g_tc.data(), n * (int)sizeof(Color), 0);
    g_tm.vertexCount = n;
    g_tm.triangleCount = n / 3;
    rlDisableBackfaceCulling();
    if (!g_pass && g_ok) { SetShaderValueMatrix(g_sh, locModel, MatrixIdentity()); setInt(locMesh, 0); }
    DrawMesh(g_tm, g_pass || !g_ok ? g_matPlain : g_matLit, MatrixIdentity());
    g_tv.clear();
    g_tc.clear();
}

void r3dUnload() {
    if (g_tcap) { UnloadMesh(g_tm); g_tcap = 0; }
    if (!g_tried) return;
    if (g_ok) UnloadShader(g_sh);
    if (g_depthTex) rlUnloadTexture(g_depthTex);
    if (g_fbo) rlUnloadFramebuffer(g_fbo);
    g_tried = g_ok = g_shadowOk = false;
    g_fbo = g_depthTex = 0;
}
