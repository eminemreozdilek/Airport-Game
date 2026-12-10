// mobile.cpp - playing on a touch screen: see mobile.h.
#include "mobile.h"
#include "ui.h"

#ifndef AERO_MOBILE

bool mobileOn() { return false; }
void mobileInit() {}
void mobileFrame() {}
void mobileDraw() {}
float mobileScroll() { return 0; }
float mobileLeft() { return 0; }
std::string mobileDataDir() { return ""; }
bool mobileAsset(const char*, std::vector<unsigned char>&) { return false; }

#else

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#ifdef __ANDROID__
#include <android/asset_manager.h>
#include <android_native_app_glue.h>
extern "C" struct android_app* GetAndroidApp(void);   // raylib (rcore_android.c)
#endif

// This file reads the real input: the game's calls come in through the macros of mobile_input.h.
#undef IsKeyPressed
#undef IsKeyDown
#undef IsKeyPressedRepeat
#undef GetCharPressed
#undef GetMouseWheelMove
#undef IsMouseButtonPressed
#undef IsMouseButtonDown
#undef IsMouseButtonReleased
#undef GetMousePosition
#undef GetMouseDelta

namespace {

const int kKeys = 512;
bool vPressed[kKeys], vDown[kKeys], vRepeat[kKeys];   // the touch keys, this frame
std::vector<int> vChars;                              // characters typed on the touch keyboard, this frame
size_t vCharAt = 0;
bool mDown[3], mPrev[3];                              // the mouse the game sees: left, right, middle
Vector2 pos{}, prevPos{};
float wheelNow = 0, scrollNow = 0;
bool tapRelease = false;

bool kbOn = false, kbTop = false, barOn = true;
bool shiftLatch = false, ctrlLatch = false, clearMods = false;

// a finger on the game: a click waits a moment, so a second finger can make it a gesture
enum class G { Idle, Pending, One, Two, WaitUp };
G gs = G::Idle;
double t0 = 0;
Vector2 p0{}, midPrev{};
int idA = -1, idB = -1;
float pinchPrev = 0;

// what each finger is on: the game, a button of the strip, a key of the keyboard, or nothing
struct Finger { int id; int what; int index; double since; double nextRep; Vector2 p; };
enum { ON_GAME = 0, ON_BAR = 1, ON_KEY = 2, ON_NOTHING = 3 };
std::vector<Finger> fingers;

std::string dataDir;

struct Pt { int id; Vector2 p; };

std::vector<Pt> readTouches() {
    std::vector<Pt> v;
#ifdef __ANDROID__
    int n = GetTouchPointCount();
    for (int i = 0; i < n && i < 8; i++) v.push_back({GetTouchPointId(i), GetTouchPosition(i)});
#else
    // the desktop test of the touch build: the left mouse button is one finger
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) v.push_back({0, GetMousePosition()});
#endif
    return v;
}

float sw() { return (float)GetScreenWidth(); }
float sh() { return (float)GetScreenHeight(); }
float shortSide() { return std::min(sw(), sh()); }
bool inRect(Vector2 p, Rectangle r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }
float dist2(Vector2 a, Vector2 b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

// ---------------------------------------------------------------- the keyboard
struct KKey { const char* label; int key; int ch; float w; };
enum { K_SHIFT = -1, K_CTRL = -2, K_HIDE = -3, K_MOVE = -4 };
const std::vector<std::vector<KKey>>& kbRows() {
    static const std::vector<std::vector<KKey>> rows = {
        {{"ESC", KEY_ESCAPE, 0, 1.3f}, {"F1", KEY_F1, 0, 1}, {"F2", KEY_F2, 0, 1}, {"F3", KEY_F3, 0, 1}, {"F4", KEY_F4, 0, 1},
         {"F5", KEY_F5, 0, 1}, {"F6", KEY_F6, 0, 1}, {"F7", KEY_F7, 0, 1}, {"F8", KEY_F8, 0, 1}, {"F9", KEY_F9, 0, 1},
         {"TAB", KEY_TAB, 0, 1.2f}, {"DEL", KEY_DELETE, 0, 1.2f}, {"PG UP", KEY_PAGE_UP, 0, 1.4f}, {"PG DN", KEY_PAGE_DOWN, 0, 1.4f}},
        {{"1", KEY_ONE, '1', 1}, {"2", KEY_TWO, '2', 1}, {"3", KEY_THREE, '3', 1}, {"4", KEY_FOUR, '4', 1}, {"5", KEY_FIVE, '5', 1},
         {"6", KEY_SIX, '6', 1}, {"7", KEY_SEVEN, '7', 1}, {"8", KEY_EIGHT, '8', 1}, {"9", KEY_NINE, '9', 1}, {"0", KEY_ZERO, '0', 1},
         {"-", KEY_MINUS, '-', 1}, {"+", KEY_EQUAL, '+', 1}, {"BACK", KEY_BACKSPACE, 0, 2}},
        {{"Q", KEY_Q, 'Q', 1}, {"W", KEY_W, 'W', 1}, {"E", KEY_E, 'E', 1}, {"R", KEY_R, 'R', 1}, {"T", KEY_T, 'T', 1},
         {"Y", KEY_Y, 'Y', 1}, {"U", KEY_U, 'U', 1}, {"I", KEY_I, 'I', 1}, {"O", KEY_O, 'O', 1}, {"P", KEY_P, 'P', 1},
         {"@", 0, '@', 1}, {"ENTER", KEY_ENTER, 0, 2}},
        {{"SHIFT", K_SHIFT, 0, 1.5f}, {"A", KEY_A, 'A', 1}, {"S", KEY_S, 'S', 1}, {"D", KEY_D, 'D', 1}, {"F", KEY_F, 'F', 1},
         {"G", KEY_G, 'G', 1}, {"H", KEY_H, 'H', 1}, {"J", KEY_J, 'J', 1}, {"K", KEY_K, 'K', 1}, {"L", KEY_L, 'L', 1},
         {",", KEY_COMMA, ',', 1}, {".", KEY_PERIOD, '.', 1}, {"UP", KEY_UP, 0, 1.2f}},
        {{"CTRL", K_CTRL, 0, 1.5f}, {"Z", KEY_Z, 'Z', 1}, {"X", KEY_X, 'X', 1}, {"C", KEY_C, 'C', 1}, {"V", KEY_V, 'V', 1},
         {"B", KEY_B, 'B', 1}, {"N", KEY_N, 'N', 1}, {"M", KEY_M, 'M', 1}, {"SPACE", KEY_SPACE, ' ', 2.6f}, {"/", KEY_SLASH, '/', 1},
         {"LEFT", KEY_LEFT, 0, 1.2f}, {"DOWN", KEY_DOWN, 0, 1.2f}, {"RIGHT", KEY_RIGHT, 0, 1.2f}, {"TOP", K_MOVE, 0, 1.2f},
         {"HIDE", K_HIDE, 0, 1.2f}},
    };
    return rows;
}

float keyH() { return std::max(34.0f, shortSide() * 0.068f); }
// the keyboard sits above the design map's command line (so what is typed stays in view), or at the top
Rectangle kbRect() {
    float h = keyH() * kbRows().size() + 6;
    float y = kbTop ? 40.0f * U : sh() - 62.0f * U - h;
    return {0, y, sw() - 205.0f * U, h};   // the design map's properties panel (right) stays in view
}
// the rectangle of key j in row i
Rectangle keyRect(int i, int j) {
    Rectangle kb = kbRect();
    const auto& row = kbRows()[i];
    float total = 0;
    for (auto& k : row) total += k.w;
    float unit = (kb.width - 6) / total, x = kb.x + 3;
    for (int q = 0; q < j; q++) x += row[q].w * unit;
    return {x + 1, kb.y + 3 + i * keyH() + 1, row[j].w * unit - 2, keyH() - 2};
}

// ---------------------------------------------------------------- the button strip
struct BarItem { const char* label; int act; };
enum { B_KEYS, B_ESC, B_ENTER, B_UNDO, B_DEL, B_TAB, B_TURN, B_HELP, B_SMALLER, B_BIGGER, B_HIDE, B_SHOW };
const std::vector<BarItem>& barItems() {
    static const std::vector<BarItem> items = {{"KEYS", B_KEYS}, {"ESC", B_ESC}, {"ENTER", B_ENTER}, {"UNDO", B_UNDO}, {"DEL", B_DEL},
                                               {"3D/MAP", B_TAB}, {"R TURN", B_TURN}, {"HELP", B_HELP}, {"A-", B_SMALLER},
                                               {"A+", B_BIGGER}, {"<<", B_HIDE}};
    return items;
}
// The strip at the left edge, in the middle of the screen (above the keyboard when it is open).
// A- and A+ share a row. Hidden, only a small >> tab is left.
std::vector<Rectangle> barRects() {
    std::vector<Rectangle> r;
    float bh = std::max(34.0f, shortSide() * 0.072f), bw = bh * 1.7f;
    if (!barOn) {
        r.push_back({0, sh() * 0.5f - bh * 0.5f, bh * 0.8f, bh});
        return r;
    }
    int rows = (int)barItems().size() - 1;
    float top = 40.0f * U, bottom = kbOn && !kbTop ? kbRect().y - 4 : sh() - 64.0f * U;
    if (kbOn && kbTop) top = kbRect().y + kbRect().height + 4;
    bh = std::min(bh, (bottom - top) / rows);
    float y = std::max(top, (top + bottom) * 0.5f - rows * bh * 0.5f);
    for (int i = 0; i < (int)barItems().size(); i++) {
        int act = barItems()[i].act;
        if (act == B_BIGGER) { r.push_back({bw * 0.5f, y - bh, bw * 0.5f - 1, bh - 2}); continue; }   // beside A-
        r.push_back({0, y, act == B_SMALLER ? bw * 0.5f - 1 : bw, bh - 2});
        y += bh;
    }
    return r;
}

void saveSettings() {
    std::ofstream f(dataDir + "touch.txt");
    f << "U " << U << "\nBAR " << (barOn ? 1 : 0) << "\n";
}

void setU(float u) {
    U = std::max(0.8f, std::min(4.0f, roundf(u * 10.0f) / 10.0f));
    saveSettings();
}

// a key of the strip or the keyboard went down
void pressKey(int key, int ch) {
    if (key > 0 && key < kKeys) { vPressed[key] = true; vDown[key] = true; }
    if (ch) vChars.push_back(ch);
    if (shiftLatch || ctrlLatch) clearMods = true;
}

void barAction(int act) {
    switch (act) {
        case B_KEYS: kbOn = !kbOn; break;
        case B_ESC: pressKey(KEY_ESCAPE, 0); break;
        case B_ENTER: pressKey(KEY_ENTER, 0); break;
        case B_UNDO: vDown[KEY_LEFT_CONTROL] = true; pressKey(KEY_Z, 0); break;
        case B_DEL: pressKey(KEY_DELETE, 0); break;
        case B_TAB: pressKey(KEY_TAB, 0); break;
        case B_TURN: pressKey(KEY_R, 'R'); break;
        case B_HELP: pressKey(KEY_F1, 0); break;
        case B_SMALLER: setU(U - 0.1f); break;
        case B_BIGGER: setU(U + 0.1f); break;
        case B_HIDE: barOn = false; kbOn = false; saveSettings(); break;
        case B_SHOW: barOn = true; saveSettings(); break;
    }
}

// what a new finger at p lands on
Finger classify(const Pt& t) {
    Finger f{t.id, ON_GAME, -1, GetTime(), 0, t.p};
    std::vector<Rectangle> br = barRects();
    for (int i = 0; i < (int)br.size(); i++)
        if (inRect(t.p, br[i])) { f.what = ON_BAR; f.index = barOn ? barItems()[i].act : B_SHOW; return f; }
    if (kbOn && inRect(t.p, kbRect())) {
        f.what = ON_NOTHING;
        const auto& rows = kbRows();
        for (int i = 0; i < (int)rows.size(); i++)
            for (int j = 0; j < (int)rows[i].size(); j++)
                if (inRect(t.p, keyRect(i, j))) { f.what = ON_KEY; f.index = i * 100 + j; }
    }
    return f;
}

void keyDownOnce(const KKey& k) {
    if (k.key == K_SHIFT) { shiftLatch = !shiftLatch; return; }
    if (k.key == K_CTRL) { ctrlLatch = !ctrlLatch; return; }
    if (k.key == K_HIDE) { kbOn = false; return; }
    if (k.key == K_MOVE) { kbTop = !kbTop; return; }
    pressKey(k.key, k.ch);
}

void enterTwo(const std::vector<Pt>& g) {
    idA = g[0].id;
    idB = g[1].id;
    pinchPrev = dist2(g[0].p, g[1].p);
    midPrev = {(g[0].p.x + g[1].p.x) * 0.5f, (g[0].p.y + g[1].p.y) * 0.5f};
    pos = prevPos = midPrev;
    mDown[MOUSE_BUTTON_MIDDLE] = true;
    gs = G::Two;
}

const Pt* findPt(const std::vector<Pt>& g, int id) {
    for (auto& p : g) if (p.id == id) return &p;
    return nullptr;
}

void drawBox(Rectangle r, const char* label, bool on, bool lit) {
    DrawRectangleRec(r, on ? Color{255, 255, 85, 235} : lit ? Color{0, 90, 170, 225} : Color{0, 0, 70, 200});
    DrawRectangleLinesEx(r, 1.5f, Color{85, 255, 255, 230});
    int w = txtW(label);
    txt(label, r.x + (r.width - w) * 0.5f, r.y + (r.height - 12.0f * U) * 0.5f + 1.0f * U, on ? BLACK : Color{255, 255, 85, 255});
}

}  // namespace

// ---------------------------------------------------------------- what the game calls
namespace mob {
bool keyPressed(int key) {
    if (key == KEY_ESCAPE && IsKeyPressed(KEY_BACK)) return true;   // Android's back button
    return IsKeyPressed(key) || (key > 0 && key < kKeys && vPressed[key]);
}
bool keyDown(int key) { return IsKeyDown(key) || (key > 0 && key < kKeys && vDown[key]); }
bool keyPressedRepeat(int key) { return IsKeyPressedRepeat(key) || (key > 0 && key < kKeys && vRepeat[key]); }
int charPressed() {
    if (vCharAt < vChars.size()) return vChars[vCharAt++];
    return GetCharPressed();
}
float wheel() {
#ifdef __ANDROID__
    return wheelNow;
#else
    return wheelNow + GetMouseWheelMove();   // desktop test: the real wheel still zooms
#endif
}
bool buttonPressed(int b) { return b >= 0 && b < 3 && mDown[b] && !mPrev[b]; }
bool buttonDown(int b) { return b >= 0 && b < 3 && mDown[b]; }
bool buttonReleased(int b) { return b >= 0 && b < 3 && !mDown[b] && mPrev[b]; }
Vector2 mousePos() { return pos; }
Vector2 mouseDelta() { return {pos.x - prevPos.x, pos.y - prevPos.y}; }
}  // namespace mob

bool mobileOn() { return true; }
float mobileScroll() { return scrollNow; }
std::string mobileDataDir() { return dataDir; }
float mobileLeft() {
    if (!barOn) return 0;
    float x = 0;
    for (const Rectangle& r : barRects()) x = std::max(x, r.x + r.width);
    return x;
}

bool mobileAsset(const char* name, std::vector<unsigned char>& out) {
    out.clear();
#ifdef __ANDROID__
    struct android_app* app = GetAndroidApp();
    if (!app || !app->activity || !app->activity->assetManager) return false;
    AAsset* a = AAssetManager_open(app->activity->assetManager, name, AASSET_MODE_BUFFER);
    if (!a) { TraceLog(LOG_WARNING, "ASSET: %s not in the app", name); return false; }
    off_t n = AAsset_getLength(a);
    out.resize((size_t)n);
    int got = n > 0 ? AAsset_read(a, out.data(), (size_t)n) : 0;
    AAsset_close(a);
    if (got != (int)n) { out.clear(); return false; }
    return true;
#else
    std::ifstream f(std::string(GetApplicationDirectory()) + name, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
#endif
}

void mobileInit() {
#ifdef __ANDROID__
    if (struct android_app* app = GetAndroidApp())
        if (app->activity && app->activity->internalDataPath) dataDir = std::string(app->activity->internalDataPath) + "/";
#else
    dataDir = GetApplicationDirectory();
#endif
    // lettering about 2 mm high on a phone, larger on a tablet: the layout was made for ~900 rows
    U = std::max(1.0f, roundf(shortSide() / 800.0f * 10.0f) / 10.0f);
    barOn = true;
    std::ifstream f(dataDir + "touch.txt");
    std::string k;
    float v;
    while (f >> k >> v) {
        if (k == "U" && v >= 0.8f && v <= 4.0f) U = v;
        if (k == "BAR") barOn = v != 0;
        if (k == "KB") kbOn = v != 0;   // (screenshot tests: start with the keyboard open)
    }
    pos = prevPos = {sw() * 0.5f, sh() * 0.5f};
}

void mobileFrame() {
    for (int b = 0; b < 3; b++) mPrev[b] = mDown[b];
    prevPos = pos;
    std::fill(vPressed, vPressed + kKeys, false);
    std::fill(vDown, vDown + kKeys, false);
    std::fill(vRepeat, vRepeat + kKeys, false);
    vChars.clear();
    vCharAt = 0;
    wheelNow = scrollNow = 0;
    if (clearMods) { shiftLatch = ctrlLatch = false; clearMods = false; }
    if (tapRelease) { mDown[MOUSE_BUTTON_LEFT] = false; tapRelease = false; }
    if (shiftLatch) vDown[KEY_LEFT_SHIFT] = true;
    if (ctrlLatch) vDown[KEY_LEFT_CONTROL] = true;

    // fingers: forget the lifted ones, sort the new ones
    std::vector<Pt> touches = readTouches();
    fingers.erase(std::remove_if(fingers.begin(), fingers.end(), [&](const Finger& f) { return !findPt(touches, f.id); }), fingers.end());
    double now = GetTime();
    for (auto& t : touches) {
        Finger* f = nullptr;
        for (auto& q : fingers) if (q.id == t.id) f = &q;
        if (f) { f->p = t.p; continue; }
        Finger nf = classify(t);
        if (nf.what == ON_BAR) barAction(nf.index);
        if (nf.what == ON_KEY) {
            keyDownOnce(kbRows()[nf.index / 100][nf.index % 100]);
            nf.nextRep = now + 0.45;
        }
        fingers.push_back(nf);
    }
    // keys held down: down every frame, repeated after a moment (Backspace, the arrows)
    std::vector<Pt> game;
    for (auto& f : fingers) {
        if (f.what == ON_GAME) { if (const Pt* p = findPt(touches, f.id)) game.push_back(*p); continue; }
        if (f.what != ON_KEY) continue;
        const KKey& k = kbRows()[f.index / 100][f.index % 100];
        if (k.key <= 0) continue;
        vDown[k.key] = true;
        if (now >= f.nextRep) {
            vRepeat[k.key] = true;
            if (k.key == KEY_BACKSPACE || k.ch) pressKey(k.key, k.ch);
            f.nextRep = now + 0.06;
        }
    }

    // the game's fingers: a click, a drag, or a two-finger pan / pinch
    float slop = std::max(10.0f, shortSide() * 0.012f);
    switch (gs) {
        case G::Idle:
            if (game.size() >= 2) enterTwo(game);
            else if (game.size() == 1) { gs = G::Pending; t0 = now; p0 = game[0].p; idA = game[0].id; pos = prevPos = p0; }
            break;
        case G::Pending: {
            const Pt* a = findPt(game, idA);
            if (game.size() >= 2) enterTwo(game);
            else if (!a) { pos = prevPos = p0; mDown[MOUSE_BUTTON_LEFT] = true; tapRelease = true; gs = G::Idle; }   // a tap
            else if (dist2(a->p, p0) > slop || now - t0 > 0.12) { pos = prevPos = p0; mDown[MOUSE_BUTTON_LEFT] = true; gs = G::One; }
            break;
        }
        case G::One: {
            const Pt* a = findPt(game, idA);
            if (game.size() >= 2) { mDown[MOUSE_BUTTON_LEFT] = false; enterTwo(game); }
            else if (!a) { mDown[MOUSE_BUTTON_LEFT] = false; gs = game.empty() ? G::Idle : G::WaitUp; }
            else pos = a->p;
            break;
        }
        case G::Two: {
            const Pt* a = findPt(game, idA);
            const Pt* b = findPt(game, idB);
            if (!a || !b) { mDown[MOUSE_BUTTON_MIDDLE] = false; gs = game.empty() ? G::Idle : G::WaitUp; break; }
            Vector2 mid = {(a->p.x + b->p.x) * 0.5f, (a->p.y + b->p.y) * 0.5f};
            float d = dist2(a->p, b->p);
            if (pinchPrev > 1 && d > 1) wheelNow = logf(d / pinchPrev) / 0.15f;
            scrollNow = (mid.y - midPrev.y) / (20.0f * U);
            pinchPrev = d;
            midPrev = mid;
            pos = mid;
            break;
        }
        case G::WaitUp:
            if (game.empty()) gs = G::Idle;
            break;
    }
}

void mobileDraw() {
    // the keyboard
    if (kbOn) {
        Rectangle kb = kbRect();
        DrawRectangleRec(kb, Color{0, 0, 30, 215});
        DrawRectangleLinesEx(kb, 1.5f, Color{85, 255, 255, 200});
        const auto& rows = kbRows();
        for (int i = 0; i < (int)rows.size(); i++)
            for (int j = 0; j < (int)rows[i].size(); j++) {
                const KKey& k = rows[i][j];
                bool held = false;
                for (auto& f : fingers) if (f.what == ON_KEY && f.index == i * 100 + j) held = true;
                bool on = held || (k.key == K_SHIFT && shiftLatch) || (k.key == K_CTRL && ctrlLatch);
                drawBox(keyRect(i, j), k.key == K_MOVE ? (kbTop ? "BOTTOM" : "TOP") : k.label, on, false);
            }
    }
    // the strip
    std::vector<Rectangle> br = barRects();
    if (!barOn) { drawBox(br[0], ">>", false, false); return; }
    for (int i = 0; i < (int)br.size(); i++) {
        int act = barItems()[i].act;
        bool held = false;
        for (auto& f : fingers) if (f.what == ON_BAR && f.index == act) held = true;
        drawBox(br[i], barItems()[i].label, held, act == B_KEYS && kbOn);
    }
}

#endif
