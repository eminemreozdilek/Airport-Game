// ui.cpp - the registry of clickable things (ui.h).
#include "ui.h"
#include "mobile.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace {
struct Entry { std::string label; Rectangle r; };
std::vector<Entry> cur, last;   // this frame's, the frame before's
std::vector<Rectangle> scrollCur, scrollLast;
struct Canvas { Rectangle r; bool pans; bool (*dragHere)(Vector2); };
std::vector<Canvas> canvasCur, canvasLast;
bool inside(Vector2 p, Rectangle r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }
}  // namespace

static bool muted = false;   // drawing into a picture that is shown elsewhere (the 3D view's office lens)
void uiMute(bool on) { muted = on; }
void uiScrollArea(Rectangle r) { if (!muted) scrollCur.push_back(r); }
void uiCanvas(Rectangle r, bool dragPans, bool (*dragHere)(Vector2)) { if (!muted) canvasCur.push_back({r, dragPans, dragHere}); }

bool uiCanvasPans(Vector2 p) {
    for (auto& e : last) if (inside(p, e.r)) return false;   // a button over the map
    for (auto& c : canvasLast)
        if (inside(p, c.r)) return c.pans && !(c.dragHere && c.dragHere(p));
    return false;
}

int uiSmallTargets(Vector2 p, float reach, float fingerSize, Rectangle* out, int max) {
    for (auto& c : canvasLast) if (inside(p, c.r)) return 0;
    (void)fingerSize;
    for (auto& e : last) if (inside(p, e.r)) return 0;   // on one: that one
    std::vector<std::pair<float, Rectangle>> near;
    for (auto& e : last) {
        const Rectangle& r = e.r;
        if (r.width < 2 || r.height < 2) continue;
        float dx = std::max(0.0f, std::max(r.x - p.x, p.x - (r.x + r.width)));
        float dy = std::max(0.0f, std::max(r.y - p.y, p.y - (r.y + r.height)));
        float d = sqrtf(dx * dx + dy * dy);
        if (d > reach) continue;
        bool dup = false;   // the same rectangle noted twice
        for (auto& q : near) if (fabsf(q.second.x - r.x) < 1 && fabsf(q.second.y - r.y) < 1 && fabsf(q.second.width - r.width) < 1) dup = true;
        if (!dup) near.push_back({d, r});
    }
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    int n = std::min((int)near.size(), max);
    for (int i = 0; i < n; i++) out[i] = near[i].second;
    return n;
}

bool uiInScrollArea(Vector2 p) {
    for (auto& r : scrollLast) if (inside(p, r)) return true;
    return false;
}

bool uiTouchSnap(Vector2 p, float reach, float reachOnCanvas, Vector2* out) {
    for (auto& e : last) if (inside(p, e.r)) return false;   // on one already
    for (auto& c : canvasLast) if (inside(p, c.r)) reach = reachOnCanvas;
    float best = reach * reach;
    bool found = false;
    for (auto& e : last) {
        const Rectangle& r = e.r;
        if (r.width < 2 || r.height < 2) continue;
        // the nearest point of the rectangle, a little inside its edge
        float ix = std::min(2.0f, r.width * 0.25f), iy = std::min(2.0f, r.height * 0.25f);
        float x = std::max(r.x + ix, std::min(p.x, r.x + r.width - ix));
        float y = std::max(r.y + iy, std::min(p.y, r.y + r.height - iy));
        float d = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y);
        if (d < best) { best = d; *out = {x, y}; found = true; }
    }
    return found;
}

bool gPixelFont = false;

// The faces, one per pixel size, made the first time a size is asked for and kept (a phone's screens
// use sizes of their own, and the UI size can change: A- / A+).
const Font* uiFontPx(int px) {
    if (gPixelFont || px < 4 || px > 400 || !IsWindowReady()) return nullptr;
    static std::map<int, Font> fonts;
    static std::map<int, bool> ok;
    auto it = ok.find(px);
    if (it != ok.end()) return it->second ? &fonts[px] : nullptr;
    if (fonts.size() > 24) {   // many sizes came and went: start again
        for (auto& f : fonts) UnloadFont(f.second);
        fonts.clear();
        ok.clear();
    }
    ok[px] = false;
    // bold strokes read better on the dark blue panels than the regular weight
#ifdef __ANDROID__
    // packed in the app (its assets), read from the APK
    static std::vector<unsigned char> ttf;
    if (ttf.empty()) mobileAsset("DejaVuSansMono-Bold.ttf", ttf);
    if (!ttf.empty()) {
        Font f = LoadFontFromMemory(".ttf", ttf.data(), (int)ttf.size(), px, nullptr, 0);
        if (f.texture.id != 0 && f.glyphCount >= 90) {
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            fonts[px] = f;
            ok[px] = true;
        }
    }
#else
    for (const char* path : {"C:/Windows/Fonts/consolab.ttf", "C:/Windows/Fonts/consola.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"}) {
        if (!FileExists(path)) continue;
        Font f = LoadFontEx(path, px, nullptr, 0);
        if (f.texture.id == 0 || f.glyphCount < 90) continue;
        SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
        fonts[px] = f;
        ok[px] = true;
        break;
    }
#endif
    return ok[px] ? &fonts[px] : nullptr;
}

const Font* uiFont(int k) {
    if (k < 1 || k > 4) return nullptr;
    return uiFontPx((int)(12 * U * k + 0.5f));
}

void txtPx(const char* s, float x, float y, float px, Color c) {
    if (const Font* f = uiFontPx((int)(px + 0.5f))) DrawTextEx(*f, s, {(float)(int)x, (float)(int)(y - px / 12.0f)}, (float)f->baseSize, 0, c);
    else DrawText(s, (int)x, (int)y, (int)(px * 10.0f / 12.0f), c);
}

float txtPxW(const char* s, float px) {
    if (const Font* f = uiFontPx((int)(px + 0.5f))) return MeasureTextEx(*f, s, (float)f->baseSize, 0).x;
    return (float)MeasureText(s, (int)(px * 10.0f / 12.0f));
}

void uiNote(const char* label, Rectangle r) {
    if (label && *label && !muted) cur.push_back({label, r});
}

bool uiFind(const char* label, Rectangle* r) {
    for (auto* v : {&cur, &last})
        for (auto& e : *v)
            if (e.label == label) {
                if (r) *r = e.r;
                return true;
            }
    return false;
}

void uiNewFrame() {
    last.swap(cur);
    cur.clear();
    scrollLast.swap(scrollCur);
    scrollCur.clear();
    canvasLast.swap(canvasCur);
    canvasCur.clear();
}

Image grabScreen() {
    rlDrawRenderBatchActive();
    int w = GetRenderWidth(), h = GetRenderHeight();
    Image img = {rlReadScreenPixels(w, h), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    return img;
}
