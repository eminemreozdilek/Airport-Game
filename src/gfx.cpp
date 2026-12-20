// gfx.cpp - lettering, photographs and widgets of the menus (gfx.h). The icons are in gfx_icons.cpp.
#include "gfx.h"
#include "aircraft3d.h"
#include "economy.h"
#include "mobile.h"
#include "render3d.h"
#include "rlgl.h"
#include "sim.h"
#include "vehicles3d.h"
#include "view3d.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace gfx {

void unloadIcons();   // gfx_icons.cpp

// ---------------------------------------------------------------- lettering

namespace {

// The system's proportional face at one pixel size; where there is none, the lettering of the map.
const Font* face(int px) {
    if (px < 5 || px > 300) return nullptr;
    static std::map<int, Font> fonts;
    static std::set<int> tried;
    auto it = fonts.find(px);
    if (it != fonts.end()) return &it->second;
#ifndef __ANDROID__
    if (!gPixelFont && !tried.count(px)) {
        if (fonts.size() > 40) { for (auto& f : fonts) UnloadFont(f.second); fonts.clear(); tried.clear(); }
        tried.insert(px);
        for (const char* p : {"C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"}) {
            if (!FileExists(p)) continue;
            Font f = LoadFontEx(p, px, nullptr, 0);
            if (f.texture.id == 0 || f.glyphCount < 90) continue;
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            return &(fonts[px] = f);
        }
    }
#endif
    return uiFontPx(px);
}

int pxOf(float px) { return std::max(5, (int)lroundf(px * U * 1.18f)); }   // (a TrueType size includes the room above and below)

}  // namespace

void text(const std::string& s, float x, float y, float px, Color c) {
    if (s.empty()) return;
    int n = pxOf(px);
    if (const Font* f = face(n)) DrawTextEx(*f, s.c_str(), {(float)(int)x, (float)(int)(y - px * U * 0.16f)}, (float)f->baseSize, 0, c);
    else DrawText(s.c_str(), (int)x, (int)y, (int)(px * U * 0.9f), c);
}
float textW(const std::string& s, float px) {
    if (s.empty()) return 0;
    if (const Font* f = face(pxOf(px))) return MeasureTextEx(*f, s.c_str(), (float)f->baseSize, 0).x;
    return (float)MeasureText(s.c_str(), (int)(px * U * 0.9f));
}
void textR(const std::string& s, float xr, float y, float px, Color c) { text(s, xr - textW(s, px), y, px, c); }
void textC(const std::string& s, Rectangle r, float px, Color c) { text(s, r.x + (r.width - textW(s, px)) / 2, r.y + (r.height - px * U) / 2, px, c); }

std::string cut(const std::string& s, float w, float px) {
    if (textW(s, px) <= w) return s;
    size_t lo = 0, hi = s.size();
    while (lo < hi) {
        size_t m = (lo + hi + 1) / 2;
        if (textW(s.substr(0, m) + "...", px) <= w) lo = m;
        else hi = m - 1;
    }
    std::string r = s.substr(0, lo);
    while (!r.empty() && r.back() == ' ') r.pop_back();
    return r + "...";
}

std::vector<std::string> wrap(const std::string& s, float w, float px, int maxLines) {
    std::vector<std::string> out;
    std::string line;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string::npos) j = s.size();
        std::string word = s.substr(i, j - i), t = line.empty() ? word : line + " " + word;
        if (!line.empty() && textW(t, px) > w) {
            if ((int)out.size() == maxLines - 1) { out.push_back(cut(line + " " + s.substr(i), w, px)); return out; }
            out.push_back(line);
            line = word;
        } else line = t;
        i = j + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

std::string title(const std::string& s) {
    std::string r = s;
    bool first = true;
    for (char& c : r) {
        if (isalpha((unsigned char)c)) { c = (char)(first ? toupper((unsigned char)c) : tolower((unsigned char)c)); first = false; }
        else first = c != '\'';
    }
    return r;
}

std::string say(const std::string& s) {
    static std::map<std::string, std::string> seen;
    auto it = seen.find(s);
    if (it != seen.end()) return it->second;
    if (seen.size() > 4000) seen.clear();
    static std::vector<std::pair<std::string, std::string>> names;   // what is written with a capital, and how
    if (names.empty()) {
        for (int a = 0; a < kAirlineCount; a++) names.push_back({Sim::airline(a).name, title(Sim::airline(a).name)});
        for (const char* d : destinationNames()) names.push_back({d, title(d)});
        for (const char* m : {"AIRBUS", "BOEING", "EMBRAER", "BOMBARDIER", "SUKHOI", "TUPOLEV", "ANTONOV", "FOKKER", "BEECH", "KING AIR", "CITATION"}) names.push_back({m, title(m)});
        for (const char* k : {"COO", "CFO", "HR", "GA", "ATC", "VIP", "WC", "ICAO", "RWY", "ATR", "ID", "LINKSTANDS"}) names.push_back({k, k});
        for (auto& u : {std::pair<const char*, const char*>{"KM", "km"}, {"KT", "kt"}, {"KG", "kg"}, {"MIN", "min"}, {"M", "m"}, {"T", "t"}, {"H", "h"}}) names.push_back({u.first, u.second});
        std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    }
    auto letter = [](char c) { return isalpha((unsigned char)c) != 0; };
    std::string out;
    bool start = true;   // of a sentence
    size_t i = 0;
    while (i < s.size()) {
        if (!letter(s[i]) && !isdigit((unsigned char)s[i])) {
            if (s[i] == '.' || s[i] == '!' || s[i] == '?') start = i + 1 >= s.size() || s[i + 1] == ' ';
            else if (s[i] != ' ' && s[i] != '(' && s[i] != '"') start = false;
            out += s[i++];
            continue;
        }
        size_t j = i;   // one word, with the digits and dashes in it
        while (j < s.size() && (letter(s[j]) || isdigit((unsigned char)s[j]) || ((s[j] == '-' || s[j] == '\'') && j + 1 < s.size() && (letter(s[j + 1]) || isdigit((unsigned char)s[j + 1]))))) j++;
        std::string w = s.substr(i, j - i);
        bool lower = false, digit = false;
        for (char c : w) { lower |= islower((unsigned char)c) != 0; digit |= isdigit((unsigned char)c) != 0; }
        const std::pair<std::string, std::string>* hit = nullptr;
        for (auto& n : names)
            if (s.compare(i, n.first.size(), n.first) == 0 && (i + n.first.size() >= s.size() || !letter(s[i + n.first.size()]))) { hit = &n; break; }
        bool code = out.size() >= 5 && (out.compare(out.size() - 5, 5, "code ") == 0 || out.compare(out.size() - 5, 5, "Code ") == 0);
        bool reg = w.size() == 6 && w[2] == '-';
        if (code && w.size() == 1) out += w;
        else if (hit) { out += hit->second; j = i + hit->first.size(); }
        else if (lower || digit || reg) out += w;
        else {
            std::string x = w;
            for (char& c : x) c = (char)tolower((unsigned char)c);
            if (start) x[0] = (char)toupper((unsigned char)x[0]);
            out += x;
        }
        start = digit && !hit && s.compare(j, 2, "  ") == 0;   // ("1  THE SCHEDULE": the number of a heading)
        i = j;
    }
    return seen[s] = out;
}

std::string cash(double v, bool sign) { return (sign && v > 0.5 ? "+" : "") + moneyText(v); }

// ---------------------------------------------------------------- photographs

namespace {

const int kPicW = 400, kPicH = 225;
struct Photo { RenderTexture2D rt{}; unsigned used = 0; bool ready = false; const AircraftInfo* ac = nullptr; int livery = 0, vehicle = -1; };
std::map<std::string, Photo> photos;
std::vector<std::string> wanted;
RenderTexture2D big{};
unsigned frameNo = 1;
std::map<std::string, Texture2D> files;

void drawPhoto(const Photo& p) {
    float size, lift;
    if (p.ac) { size = std::max(p.ac->L, p.ac->span * 0.92f); lift = p.ac->L * 0.055f + 1.2f; }
    else { size = p.vehicle == V_BUS ? 13.5f : p.vehicle == V_BAGS ? 10.5f : p.vehicle == V_FUEL ? 11.0f : p.vehicle == V_STAIRS ? 9.5f : 7.6f; lift = 1.2f; }
    const float d = size * (p.ac ? 1.42f : 1.62f), yaw = 0.62f, up = p.ac ? 0.155f : 0.26f;
    Camera3D cam{};
    cam.up = {0, 1, 0};
    cam.fovy = 30;
    cam.target = {p.ac ? size * 0.02f : 0.0f, lift, 0};
    cam.position = {cam.target.x + d * cosf(yaw) * cosf(up), lift + d * sinf(up), d * sinf(yaw) * cosf(up)};
    r3dRender(cam, {0, 0}, size, [&]() {
        if (!r3dShadowPass()) {
            auto quad = [](float x0, float z0, float x1, float z1, float y, Color c) {
                rlBegin(RL_QUADS);
                rlColor4ub(c.r, c.g, c.b, c.a);
                rlNormal3f(0, 1, 0);
                rlVertex3f(x0, y, z0); rlVertex3f(x0, y, z1); rlVertex3f(x1, y, z1); rlVertex3f(x1, y, z0);
                rlEnd();
            };
            quad(-4000, -4000, 4000, -size * 1.6f, -0.02f, mt({96, 132, 70, 255}, MAT_GRASS));
            quad(-4000, -size * 1.6f, 4000, 4000, 0, mt({152, 155, 160, 255}, MAT_CONCRETE));
            if (p.ac) quad(-4000, -0.16f, 4000, 0.16f, 0.03f, mt({232, 190, 40, 255}, MAT_MATTE));
        }
        if (p.ac) {
            AircraftPose a;
            a.pos = {0, 0};
            a.propAngle = 0.4f;
            drawAircraftPose(p.ac, a, p.livery);
            return;
        }
        VehState st;
        st.seed = 7;
        st.lights = true;
        switch (p.vehicle) {
            case V_STAIRS: drawStairTruckDriving3D({0, 0}, 0, st); break;
            case V_BUS: drawApronBus3D({0, 0}, 0, 24, false, st); break;
            case V_FUEL: drawFuelTruck3D({0, 0}, 0, 0.8f, false, st); break;
            case V_BAGS:
                drawBaggageTractor3D({3.4f, 0}, 0, st);
                drawBaggageCart3D({-0.2f, 0}, 0, 1, st);
                drawBaggageCart3D({-3.6f, 0}, 0, 0.6f, st);
                break;
            default: drawPushbackTug3D({0, 0}, 0, st); break;
        }
    });
}

void picture(const std::string& key, const Photo& what, Rectangle r, float round) {
    auto it = photos.find(key);
    if (it == photos.end()) {
        it = photos.emplace(key, what).first;
        wanted.push_back(key);
    }
    it->second.used = frameNo;
    if (!it->second.ready) {
        box(r, round, {38, 52, 82, 255});
        iconIn(what.ac ? Ico::Plane : Ico::Bus, r, 26, {70, 92, 136, 255});
        return;
    }
    // the part of the picture with the shape of r, around its middle (a render texture is upside down)
    float k = std::min((float)kPicW / r.width, (float)kPicH / r.height), w = r.width * k, h = r.height * k;
    DrawTexturePro(it->second.rt.texture, {(kPicW - w) / 2, (kPicH - h) / 2, w, -h}, r, {0, 0}, 0, WHITE);
    frame({r.x - 1, r.y - 1, r.width + 2, r.height + 2}, round + 1, 1.6f, kLine);
}

}  // namespace

void planePicture(const AircraftInfo* ac, int livery, Rectangle r, float round) {
    if (!ac) { box(r, round, kCard); return; }
    Photo p;
    p.ac = ac;
    p.livery = livery;
    picture(std::string(ac->id) + "/" + std::to_string(livery), p, r, round);
}

void vehiclePicture(int kind, Rectangle r, float round) {
    Photo p;
    p.vehicle = kind;
    picture("vehicle/" + std::to_string(kind), p, r, round);
}

bool picturesWaiting() { return !wanted.empty(); }

void makePictures() {
    frameNo++;
    // what has not been looked at for long makes room
    if (photos.size() > 90)
        for (auto it = photos.begin(); it != photos.end();) {
            if (it->second.ready && frameNo - it->second.used > 240) { UnloadRenderTexture(it->second.rt); it = photos.erase(it); }
            else ++it;
        }
    if (wanted.empty()) return;
    std::string key = wanted.back();   // the ones asked for last are on the screen now
    wanted.pop_back();
    auto it = photos.find(key);
    if (it == photos.end() || it->second.ready) return;
    if (frameNo - it->second.used > 30) { photos.erase(it); return; }   // scrolled by
    Photo& p = it->second;
    if (!big.id) { big = LoadRenderTexture(2 * kPicW, 2 * kPicH); SetTextureFilter(big.texture, TEXTURE_FILTER_BILINEAR); }
    r3dTarget(&big);
    drawPhoto(p);
    r3dTarget(nullptr);
    p.rt = LoadRenderTexture(kPicW, kPicH);
    SetTextureFilter(p.rt.texture, TEXTURE_FILTER_BILINEAR);
    BeginTextureMode(p.rt);   // half the size: four pixels become one, which smooths the edges
    ClearBackground(BLACK);
    DrawTexturePro(big.texture, {0, 0, 2.0f * kPicW, -2.0f * kPicH}, {0, 0, (float)kPicW, (float)kPicH}, {0, 0}, 0, WHITE);
    EndTextureMode();
    p.ready = true;
}

std::vector<unsigned char> airportPicture(const Airport& ap, const Sim* sim, int w, int h) {
    Vec2 mn{-600, -600}, mx{600, 600}, at;
    ap.bounds(mn, mx);
    at = (mn + mx) * 0.5f;
    float dist = std::max(350.0f, std::max(mx.x - mn.x, mx.y - mn.y) * 0.62f);
    if (!ap.stands.empty()) {   // the apron and the terminal are what one knows it by
        Vec2 c{0, 0}, lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
        for (auto& s : ap.stands) { c += s.pos; lo.x = std::min(lo.x, s.pos.x); lo.y = std::min(lo.y, s.pos.y); hi.x = std::max(hi.x, s.pos.x); hi.y = std::max(hi.y, s.pos.y); }
        at = c / (float)ap.stands.size();
        dist = std::max(260.0f, std::max(hi.x - lo.x, hi.y - lo.y) * 0.95f + 120);
    }
    RenderTexture2D rt = LoadRenderTexture(2 * w, 2 * h);
    r3dTarget(&rt);
    renderAirport3D(ap, orbitCamera(at, 0.55f, 0.52f, dist), at, dist, -1, nullptr, sim);
    r3dTarget(nullptr);
    Image img = LoadImageFromTexture(rt.texture);
    UnloadRenderTexture(rt);
    std::vector<unsigned char> out;
    if (img.data && img.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 && img.width == 2 * w && img.height == 2 * h) {
        const unsigned char* p = (const unsigned char*)img.data;
        out.resize((size_t)w * (size_t)h * 3);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int k = 0; k < 3; k++) {
                    auto px = [&](int dx, int dy) { return (int)p[4 * ((size_t)(2 * (h - 1 - y) + dy) * 2 * w + 2 * x + dx) + k]; };   // (upside down)
                    out[3 * ((size_t)y * w + x) + k] = (unsigned char)((px(0, 0) + px(1, 0) + px(0, 1) + px(1, 1) + 2) / 4);
                }
    }
    UnloadImage(img);
    return out;
}

void filePicture(const std::string& key, int w, int h, const std::vector<unsigned char>& rgb, Rectangle r, float round) {
    if (w < 1 || h < 1 || rgb.size() != (size_t)w * (size_t)h * 3) {
        box(r, round, {34, 47, 76, 255});
        iconIn(Ico::Tower, r, 34, {70, 92, 136, 255});
        return;
    }
    Texture2D& t = files[key];
    if (!t.id) {
        Image img = {(void*)rgb.data(), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8};
        t = LoadTextureFromImage(img);
        SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    }
    float k = std::min(w / r.width, h / r.height), cw = r.width * k, ch = r.height * k;
    DrawTexturePro(t, {(w - cw) / 2, (h - ch) / 2, cw, ch}, r, {0, 0}, 0, WHITE);
    frame({r.x - 1, r.y - 1, r.width + 2, r.height + 2}, round + 1, 1.6f, kLine);
}

void forgetFilePictures() {
    for (auto& t : files) if (t.second.id) UnloadTexture(t.second);
    files.clear();
}

void unload() {
    for (auto& p : photos) if (p.second.ready) UnloadRenderTexture(p.second.rt);
    photos.clear();
    wanted.clear();
    if (big.id) UnloadRenderTexture(big);
    big = {};
    forgetFilePictures();
    unloadIcons();
}

// ---------------------------------------------------------------- widgets

namespace {
Vector2 gMouse{};
bool gActive = true, gClip = false;
Rectangle gClipR{}, tipR{};
std::string tipS;
}  // namespace

void begin(Vector2 m, bool active) { gMouse = m; gActive = active; gClip = false; tipS.clear(); }
Vector2 mouse() { return gMouse; }
bool hot(Rectangle r) { return gActive && CheckCollisionPointRec(gMouse, r) && (!gClip || CheckCollisionPointRec(gMouse, gClipR)); }
bool tapped(Rectangle r) { return hot(r) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT); }
void clip(Rectangle r) { gClip = true; gClipR = r; BeginScissorMode((int)r.x, (int)r.y, (int)r.width, (int)r.height); }
void unclip() { gClip = false; EndScissorMode(); }
void note(const std::string& name, Rectangle r) {
    if (gClip && !CheckCollisionPointRec({r.x + r.width / 2, r.y + r.height / 2}, gClipR)) return;
    uiNote(name.c_str(), r);
}
void tip(Rectangle r, const std::string& s) { if (!s.empty() && hot(r)) { tipR = r; tipS = s; } }

void box(Rectangle r, float round, Color c) {
    float m = std::min(r.width, r.height);
    if (m <= 0) return;
    if (round <= 0) { DrawRectangleRec(r, c); return; }
    DrawRectangleRounded(r, std::min(1.0f, 2 * round * U / m), 7, c);
}
void frame(Rectangle r, float round, float w, Color c) {
    float m = std::min(r.width, r.height);
    if (m > 0) DrawRectangleRoundedLinesEx(r, std::min(1.0f, 2 * round * U / m), 7, std::max(1.0f, w * U), c);
}

void end() {
    if (tipS.empty()) return;
    const float px = 12, pad = 9 * U;
    std::vector<std::string> l = wrap(tipS, 330 * U, px);
    float w = 0, lh = 16 * U, h = l.size() * lh + 2 * pad - 3 * U;
    for (auto& s : l) w = std::max(w, textW(s, px));
    w += 2 * pad;
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    float x = std::min(gMouse.x + 14 * U, W - w - 6 * U), y = gMouse.y + 20 * U;
    if (y + h > H - 6 * U) y = std::max(4 * U, gMouse.y - h - 8 * U);
    Rectangle r = {std::max(4 * U, x), y, w, h};
    box({r.x + 2 * U, r.y + 3 * U, r.width, r.height}, 7, {0, 0, 0, 110});
    box(r, 7, {244, 247, 252, 255});
    for (size_t i = 0; i < l.size(); i++) text(l[i], r.x + pad, r.y + pad + i * lh, px, {26, 36, 58, 255});
    tipS.clear();
}

bool button(Rectangle r, const std::string& label, Ico i, Kind k, const std::string& note, float px) {
    bool h = k != Off && hot(r);
    Color fill = kCardHi, ink = kText;
    switch (k) {
        case Primary: fill = h ? Color{102, 176, 255, 255} : kBlue; ink = {8, 18, 36, 255}; break;
        case Good: fill = h ? Color{104, 222, 156, 255} : kGreen; ink = {8, 30, 20, 255}; break;
        case Danger: fill = h ? Color{255, 120, 120, 255} : Color{190, 62, 70, 255}; break;
        case On: fill = h ? Color{102, 176, 255, 255} : kBlue; ink = {8, 18, 36, 255}; break;
        case Ghost: fill = h ? kCardHi : Color{0, 0, 0, 0}; ink = h ? kText : kDim; break;
        case Off: fill = {30, 40, 62, 255}; ink = kFaint; break;
        default: fill = h ? Color{58, 80, 124, 255} : kCardHi; break;
    }
    if (fill.a) box(r, 7, fill);
    float isz = i == Ico::None ? 0 : std::min(px + 5, r.height / U - 4), tw = label.empty() ? 0 : textW(label, px), gap = label.empty() || isz <= 0 ? 0 : 6 * U;
    float avail = r.width - 10 * U - isz * U - gap;
    std::string s = tw > avail && tw > 0 ? cut(label, avail, px) : label;
    if (tw > avail) tw = textW(s, px);
    float x = r.x + (r.width - isz * U - gap - tw) / 2;
    if (isz > 0) icon(i, x, r.y + (r.height - isz * U) / 2, isz, ink);
    if (!s.empty()) text(s, x + isz * U + gap, r.y + (r.height - px * U) / 2, px, ink);
    if (k != Off) gfx::note(note.empty() ? label : note, r);
    return k != Off && tapped(r);
}

float chip(float x, float y, Ico i, const std::string& s, Color c, float px) {
    float isz = (px + 3) * U;
    if (i != Ico::None) icon(i, x, y - 1.5f * U, px + 3, c);
    float tx = x + (i != Ico::None ? isz + 4 * U : 0);
    text(s, tx, y, px, kText);
    return tx - x + textW(s, px);
}

void meter(Rectangle r, float v, Color c) {
    v = std::max(0.0f, std::min(1.0f, v));
    box(r, r.height / U / 2, {14, 21, 37, 255});
    if (v > 0.005f) box({r.x, r.y, std::max(r.height, r.width * v), r.height}, r.height / U / 2, c);
}

void ring(Vector2 c, float r, float w, float v, Color col) {
    DrawRing(c, r - w, r, 0, 360, 48, {14, 21, 37, 255});
    v = std::max(0.0f, std::min(1.0f, v));
    if (v > 0) DrawRing(c, r - w, r, -90, -90 + 360 * v, 48, col);
}

bool toggle(Rectangle r, const std::string& label, bool on) {
    bool h = hot(r);
    float sh = 16 * U, sw = 30 * U, y = r.y + (r.height - sh) / 2;
    box({r.x, y, sw, sh}, 8, on ? kGreen : h ? kLine : Color{60, 74, 104, 255});
    DrawCircleV({r.x + (on ? sw - sh / 2 : sh / 2), y + sh / 2}, sh / 2 - 2.5f * U, WHITE);
    text(label, r.x + sw + 9 * U, r.y + (r.height - 13 * U) / 2, 13, h ? kText : kDim);
    gfx::note(label, r);
    return tapped(r);
}

int stepper(Rectangle r, const std::string& value) {
    float b = r.height;
    int d = 0;
    if (button({r.x, r.y, b, b}, "", Ico::Minus, Plain, "-")) d = -1;
    textC(value, {r.x + b, r.y, r.width - 2 * b, r.height}, 14, kText);
    if (button({r.x + r.width - b, r.y, b, b}, "", Ico::Plus, Plain, "+")) d = 1;
    return d;
}

void tile(Rectangle r, Ico i, Color c, const std::string& value, const std::string& label) {
    box(r, 9, kCard);
    float b = std::min(34 * U, r.height - 16 * U);
    Rectangle ib = {r.x + 10 * U, r.y + (r.height - b) / 2, b, b};
    box(ib, 8, {(unsigned char)(c.r / 4 + 12), (unsigned char)(c.g / 4 + 16), (unsigned char)(c.b / 4 + 24), 255});
    iconIn(i, ib, b / U * 0.6f, c);
    float tx = ib.x + b + 10 * U, tw = r.x + r.width - 8 * U - tx;
    float px = textW(value, 19) > tw ? 15 : 19;
    text(cut(value, tw, px), tx, r.y + r.height / 2 - (px - 3) * U, px, kText);
    text(cut(label, tw, 11.5f), tx, r.y + r.height / 2 + 7 * U, 11.5f, kDim);
}

float scrollbar(Rectangle a, float content, float& scroll) {
    float mx = std::max(0.0f, content - a.height);
    uiScrollArea(a);
    if (hot(a)) {
        scroll -= (GetMouseWheelMove() + mobileScroll()) * 70 * U;
        if (IsKeyPressed(KEY_PAGE_DOWN)) scroll += a.height * 0.9f;
        if (IsKeyPressed(KEY_PAGE_UP)) scroll -= a.height * 0.9f;
    }
    scroll = std::max(0.0f, std::min(scroll, mx));
    if (mx > 0) {
        Rectangle t = {a.x + a.width - 5 * U, a.y + 2 * U, 4 * U, a.height - 4 * U};
        float h = std::max(24 * U, t.height * a.height / content), y = t.y + (t.height - h) * scroll / mx;
        box(t, 2, {18, 26, 44, 255});
        Rectangle wide = {t.x - 4 * U, t.y, t.width + 8 * U, t.height};
        bool h2 = gActive && CheckCollisionPointRec(gMouse, wide);
        if (h2 && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) scroll = std::max(0.0f, std::min(mx, (gMouse.y - t.y - h / 2) / std::max(1.0f, t.height - h) * mx));
        box({t.x, y, t.width, h}, 2, h2 ? kDim : kLine);
    }
    return scroll;
}

}  // namespace gfx
