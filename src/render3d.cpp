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
uniform vec4 uAcC;
uniform vec4 uAcD;
uniform vec4 uAcDoors;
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

float sdBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// The fuselage paint, worked out per pixel in model space (after bodyCol in plane3d.js):
// livery scheme, door outlines, rounded cabin windows, flight-deck glazing.
vec3 paintFuselage(vec3 lp, float px, out float glassK) {
    float L = uAcA.x, Ln = uAcA.y, Lt = uAcA.z, Rz = uAcA.w;
    float xn = L * 0.5 - lp.x;
    float z = lp.y + uAcB.x;
    float zr = z / Rz, zw = uAcB.y;
    vec3 C = vec3(0.955, 0.962, 0.972);
    int sc = uAcScheme;
    float Ls = min(Lt, 5.2 * uAcD.x);
    if (sc == 1) {            // white, pale belly, the tail colour sweeps up the rear fuselage
        if (zr < -0.62) C = uAcBelly;
        float d = Ls * (0.26 + 0.7 * (z + Rz) / (2.0 * Rz)) - (L - xn);
        if (d > 0.0) C = uAcTail; else if (d > -0.34) C = uAcStripe;
    } else if (sc == 2) {     // a cheatline through the windows, the belly below it
        float bw = max(0.36, 0.24 * Rz);
        if (z < zw - bw) C = uAcBelly; else if (z < zw + bw) C = uAcStripe; else if (z < zw + bw * 1.22 && z > zw + bw * 1.1) C = uAcStripe;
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
    bool win = true;
    // ---- doors: a thin dark line round each, a small window in it
    float hw = uAcC.x, dh = uAcC.y, zf = zw - 0.95;
    float lineFade = clamp(0.07 / px, 0.0, 1.0);
    for (int i = 0; i < 4; i++) {
        float D = uAcDoors[i];
        if (D <= 0.0) continue;
        vec2 q = vec2(xn - D, z - (zf + dh * 0.5));
        float d = sdBox(q, vec2(hw, dh * 0.5), 0.14);
        if (d < 0.0) {
            win = false;
            float lw = max(0.035, px * 1.2);
            if (d > -lw) C *= 1.0 - 0.5 * lineFade;
            else if (abs(q.x) < 0.12 && z > zf + dh - 0.68 && z < zf + dh - 0.36) { C = mix(C, vec3(0.15, 0.20, 0.25), lineFade); glassK = lineFade; }
        } else if (abs(q.x) < hw + 0.06 && z < zf && z > zf - 0.1) {
            C = mix(C, C * 0.68 + 0.14, lineFade);   // the sill plate
        }
    }
    // ---- cabin windows: from far off a dark line, close to each window with its rounded corners
    if (win && xn > uAcB.z && xn < uAcB.w) {
        for (int r = 0; r < 2; r++) {
            float rz = (r == 0) ? zw : uAcC.w;
            if (r == 1 && uAcC.w == 0.0) break;
            float wz = z - rz;
            if (abs(wz) < 0.2) {
                float wp = uAcC.z;
                float wx = (fract((xn - uAcB.z) / wp) - 0.5) * wp;
                float t = wx / 0.118, e = wz / 0.168;
                t *= t; e *= e;
                float v = 1.0 - sqrt(sqrt(t * t + e * e));
                float a = clamp(v * 0.118 / px * 1.4 + 0.5, 0.0, 1.0);
                float farK = smoothstep(0.07, 0.16, px);
                a = mix(a, abs(wz) < 0.13 ? 0.5 : 0.0, farK);
                if (v > -0.25 && v < 0.0 && farK < 0.5) C *= 0.93;   // the frame
                C = mix(C, vec3(0.12, 0.165, 0.22), a);
                glassK = max(glassK, a * (1.0 - farK));
            }
        }
    }
    // ---- the flight deck: two windscreen panes meeting on the middle line, two side panes
    {
        float zn = uAcD.y, zs = uAcD.z;
        float x0 = 0.20 * Ln, xm = 0.38 * Ln, x1 = 0.52 * Ln;
        if (xn > x0 && xn < x1 && z > zs) {
            float t = clamp(xn / Ln, 0.0, 1.0);
            float pT = zn + (Rz - zn) * pow(1.0 - pow(1.0 - t, 1.9), 0.72);
            pT += uAcD.w * smoothstep(0.02 * L, 0.09 * L, xn) * (1.0 - smoothstep(0.22 * L, 0.32 * L, xn));   // upper-deck hump
            float ztop = zs + (xm - x0) * 0.6;
            bool glass;
            if (xn < xm) glass = z < zs + (xn - x0) * 0.6 + 0.04 && abs(lp.z) > 0.04 && xn < xm - 0.05;
            else glass = z < min(pT - 0.14, ztop) && xn > xm + 0.05 && abs(xn - (xm + x1) * 0.5) > 0.045 && xn < x1 - (z - zs) * 0.3;
            if (glass && z > zs + 0.03) {
                float k = clamp((z - zs) / max(ztop - zs, 0.05), 0.0, 1.0);
                C = mix(vec3(0.05, 0.075, 0.11), vec3(0.125, 0.18, 0.25), k * k);
                glassK = 1.0;
            } else {
                C *= 0.80;   // the dark frame round the panes
            }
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

const int kShadowSize = 4096;

Shader g_sh{};
bool g_tried = false, g_ok = false, g_shadowOk = false, g_pass = false;
unsigned int g_fbo = 0, g_depthTex = 0;
Material g_matLit{}, g_matPlain{};
Vector3 g_sun = {-0.42f, 0.74f, 0.52f};
int locModel, locLightVP, locSun, locEye, locMesh, locShadowOn, locShadowMap, locTexel, locBias, locTime;
int locAcA, locAcB, locAcC, locAcD, locAcDoors, locAcTail, locAcBelly, locAcStripe, locAcScheme;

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
    g_sh = LoadShaderFromMemory(kVS, kFS);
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
    locAcC = GetShaderLocation(g_sh, "uAcC");
    locAcD = GetShaderLocation(g_sh, "uAcD");
    locAcDoors = GetShaderLocation(g_sh, "uAcDoors");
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

void r3dRender(Camera3D cam, Vec2 focus, float focusDist, const std::function<void()>& scene) {
    init();
    rlDrawRenderBatchActive();

    if (!g_ok) {  // no shader: plain sky gradient and flat colours
        DrawRectangleGradientV(0, 0, GetScreenWidth(), GetScreenHeight(), {58, 118, 196, 255}, {196, 220, 238, 255});
        rlSetClipPlanes(2.0, 90000.0);
        BeginMode3D(cam);
        g_pass = false;
        scene();
        EndMode3D();
        return;
    }

    // ---- pass 1: depth of everything that stands up, seen from the sun
    Matrix lightVP = MatrixIdentity();
    float ext = std::max(180.0f, std::min(focusDist * 2.0f, 5000.0f));
    const float lnear = 100.0f, lfar = 4000.0f;
    if (g_shadowOk) {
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
        g_pass = false;
        EndMode3D();
        EndTextureMode();
        lightVP = MatrixMultiply(lightView, lightProj);
    }

    // ---- pass 2: the lit view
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
        SetShaderValue(g_sh, locAcC, paint->C, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcD, paint->D, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcDoors, paint->doors, SHADER_UNIFORM_VEC4);
        SetShaderValue(g_sh, locAcTail, paint->tail, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_sh, locAcBelly, paint->belly, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_sh, locAcStripe, paint->stripe, SHADER_UNIFORM_VEC3);
        setInt(locAcScheme, paint->scheme);
    }
    DrawMesh(mesh, g_matLit, model);
    setInt(locMesh, 0);
    SetShaderValueMatrix(g_sh, locModel, MatrixIdentity());
}

void r3dUnload() {
    if (!g_tried) return;
    if (g_ok) UnloadShader(g_sh);
    if (g_depthTex) rlUnloadTexture(g_depthTex);
    if (g_fbo) rlUnloadFramebuffer(g_fbo);
    g_tried = g_ok = g_shadowOk = false;
    g_fbo = g_depthTex = 0;
}
