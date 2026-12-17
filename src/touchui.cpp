// touchui.cpp - big finger-sized controls: see touchui.h.
#include "touchui.h"
#include "mobile.h"
#include "ui.h"
#include <algorithm>
#include <cmath>

namespace {
std::vector<Rectangle> drawnNow, drawnLast;   // the controls of this frame and of the one before
Vector2 pressAt{-1e9f, -1e9f};                // where the finger went down
bool hasClip = false;
Rectangle clip{};
float pxCap = 0;   // segments: one letter size for all their buttons
bool inside(Vector2 p, Rectangle r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }
}  // namespace

namespace tui {

float unit() {
    float sh = (float)std::min(GetScreenWidth(), GetScreenHeight());
    float u = mobileMM(8.5f) * mobileButtonScale();
    if (u <= 0) u = 34.0f * U;   // (no touch screen)
    return std::max(36.0f, std::min(u, sh / 5.2f));
}
float pad() { return std::max(3.0f, unit() * 0.07f); }
float textPx() { return std::max(13.0f, unit() * 0.36f); }
float smallPx() { return std::max(12.0f, unit() * 0.29f); }

void newFrame() {
    drawnLast.swap(drawnNow);
    drawnNow.clear();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) pressAt = GetMousePosition();
}

bool over(Vector2 p) {
    for (auto& r : drawnLast) if (inside(p, r)) return true;
    return false;
}

void block(Rectangle r) { drawnNow.push_back(r); }

bool inClip(Vector2 p) { return !hasClip || inside(p, clip); }

namespace {
bool same(Rectangle a, Rectangle b) {
    return fabsf(a.x - b.x) < 0.5f && fabsf(a.y - b.y) < 0.5f && fabsf(a.width - b.width) < 0.5f && fabsf(a.height - b.height) < 0.5f;
}
// is the spot p of the control r hidden under something drawn after it last frame (a bar, a sheet, a card on top)?
bool covered(Rectangle r, Vector2 p) {
    for (size_t j = 0; j < drawnLast.size(); j++) {
        if (!same(drawnLast[j], r)) continue;
        for (size_t k = j + 1; k < drawnLast.size(); k++)
            if (inside(p, drawnLast[k])) return true;
        return false;
    }
    return false;
}
}  // namespace

float fitPx(const char* s, float px, float w) {
    float tw = txtPxW(s, px);
    if (tw <= w || tw < 1) return px;
    return std::max(8.0f, floorf(px * w / tw));
}

void text(const char* s, float x, float y, float px, Color c) { txtPx(s, x, y, px, c); }

void textCentred(const char* s, Rectangle r, float px, Color c) {
    px = fitPx(s, px, r.width - 6);
    float w = txtPxW(s, px);
    txtPx(s, r.x + (r.width - w) * 0.5f, r.y + (r.height - px) * 0.5f, px, c);
}

std::vector<std::string> wrap(const std::string& s, float px, float w) {
    std::vector<std::string> out;
    std::string line;
    size_t i = 0;
    while (i <= s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string::npos) j = s.size();
        std::string word = s.substr(i, j - i);
        std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && txtPxW(trial.c_str(), px) > w) { out.push_back(line); line = word; }
        else line = trial;
        i = j + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

void panel(Rectangle r, Color fill) {
    DrawRectangleRec(r, fill);
    DrawRectangleLinesEx(r, std::max(2.0f, unit() * 0.02f), cDosCyan);
}

bool button(Rectangle r, const char* label, int style, const char* sub, Color tc) {
    drawnNow.push_back(r);
    uiNote(label, r);
    Vector2 m = GetMousePosition();
    bool live = inside(m, r) && inside(pressAt, r) && inClip(m) && inClip(pressAt) && !covered(r, m) && !covered(r, pressAt);
    bool held = IsMouseButtonDown(MOUSE_BUTTON_LEFT) && live;
    Color fill, edge = cDosCyan, ink;
    switch (style) {
        case On: fill = cDosCyan; ink = BLACK; break;
        case Accent: fill = Color{0, 150, 60, 255}; ink = WHITE; edge = Color{120, 255, 140, 255}; break;
        case Danger: fill = Color{150, 20, 30, 255}; ink = WHITE; edge = Color{255, 120, 120, 255}; break;
        case Dim: fill = Color{0, 0, 70, 220}; ink = Color{110, 110, 190, 255}; edge = Color{60, 60, 160, 255}; break;
        case Flat: fill = Color{0, 0, 0, 0}; ink = cDosYel; edge = Color{0, 0, 0, 0}; break;
        default: fill = Color{0, 0, 120, 245}; ink = cDosYel; break;
    }
    if (tc.a) ink = tc;
    if (held) { fill = cDosYel; ink = BLACK; }
    DrawRectangleRec(r, fill);
    if (edge.a) DrawRectangleLinesEx(r, std::max(2.0f, unit() * 0.025f), edge);
    float px = std::min(textPx(), r.height * 0.42f);
    if (pxCap > 0) px = std::min(px, pxCap);
    if (sub && *sub) {
        float spx = std::min(smallPx(), r.height * 0.3f);
        float lpx = fitPx(label, px, r.width - unit() * 0.2f);
        float total = lpx + spx * 1.15f;
        float y = r.y + (r.height - total) * 0.5f;
        txtPx(label, r.x + (r.width - txtPxW(label, lpx)) * 0.5f, y, lpx, ink);
        spx = fitPx(sub, spx, r.width - unit() * 0.2f);
        txtPx(sub, r.x + (r.width - txtPxW(sub, spx)) * 0.5f, y + lpx * 1.15f, spx, held ? BLACK : Fade(ink, 0.8f));
    } else {
        float lpx = fitPx(label, px, r.width - unit() * 0.2f);
        txtPx(label, r.x + (r.width - txtPxW(label, lpx)) * 0.5f, r.y + (r.height - lpx) * 0.5f, lpx, ink);
    }
    if (style == Dim) return false;
    return IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && live;
}

int segments(Rectangle r, const std::vector<std::string>& labels, int active) {
    int n = (int)labels.size(), hit = -1;
    if (!n) return -1;
    float g = pad(), w = (r.width - g * (n - 1)) / n;
    float px = std::min(textPx(), r.height * 0.42f);
    for (auto& l : labels) px = std::min(px, fitPx(l.c_str(), px, w - unit() * 0.2f));
    pxCap = px;
    for (int i = 0; i < n; i++)
        if (button({r.x + i * (w + g), r.y, w, r.height}, labels[i].c_str(), i == active ? On : Normal)) hit = i;
    pxCap = 0;
    return hit;
}

int stepper(Rectangle r, const char* value) {
    float bw = std::min(r.height * 1.25f, r.width * 0.3f);
    int d = 0;
    if (button({r.x, r.y, bw, r.height}, "-")) d = -1;
    if (button({r.x + r.width - bw, r.y, bw, r.height}, "+")) d = 1;
    Rectangle mid = {r.x + bw, r.y, r.width - 2 * bw, r.height};
    DrawRectangleRec(mid, Color{0, 0, 40, 230});
    textCentred(value, mid, std::min(textPx(), r.height * 0.42f), WHITE);
    return d;
}

void sheetBegin(Sheet& s, Rectangle r) {
    s.r = r;
    panel(r);
    drawnNow.push_back(r);   // the map under it takes no taps
    uiScrollArea(r);         // one finger dragged on it scrolls it
    Vector2 m = GetMousePosition();
    if (inside(m, r)) s.scroll -= mobileScroll() * 44.0f * U + GetMouseWheelMove() * unit() * 0.8f;
    float maxS = std::max(0.0f, s.contentH - r.height);
    s.scroll = std::max(0.0f, std::min(s.scroll, maxS));
    float p = pad() * 2;
    s.x = r.x + p;
    s.w = r.width - 2 * p;
    s.y = r.y + p - s.scroll;
    BeginScissorMode((int)r.x, (int)r.y, (int)r.width, (int)r.height);
    hasClip = true;
    clip = r;
}

void sheetEnd(Sheet& s) {
    EndScissorMode();
    hasClip = false;
    s.contentH = s.y + s.scroll - s.r.y + pad() * 2;
    if (s.contentH > s.r.height + 1) {   // how far down the list is: a bar at the right edge
        float h = s.r.height * s.r.height / s.contentH;
        float y = s.r.y + (s.r.height - h) * (s.scroll / (s.contentH - s.r.height));
        DrawRectangleRec({s.r.x + s.r.width - pad() * 1.2f, y, pad(), h}, Fade(cDosCyan, 0.7f));
    }
}

}  // namespace tui
