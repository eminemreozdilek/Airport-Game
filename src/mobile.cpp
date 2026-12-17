// mobile.cpp - playing on a touch screen: see mobile.h.
#include "mobile.h"
#include "ui.h"

#ifndef AERO_MOBILE

bool mobileOn() { return false; }
void mobileInit() {}
void mobileFrame() {}
void mobileDraw() {}
float mobileScroll() { return 0; }
void mobileAddScroll(float) {}
float mobileLeft() { return 0; }
float mobileFinger() { return 0; }
float mobileMM(float) { return 0; }
void mobileKeyboard(bool) {}
bool mobileKeyboardOn() { return false; }
float mobileKeyboardTop() { return (float)GetScreenHeight(); }
void mobilePressKey(int) {}
float mobileButtonScale() { return 1; }
void mobileSetButtonScale(float) {}
void mobileSetU(float) {}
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
#include <android/configuration.h>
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
std::vector<int> queued;                              // keys the game's own touch buttons pressed: seen next frame
bool mDown[3], mPrev[3];                              // the mouse the game sees: left, right, middle
Vector2 pos{}, prevPos{};
float wheelNow = 0, scrollNow = 0;
bool tapRelease = false;

bool kbOn = false, shiftLatch = false, clearMods = false;
float btnScale = 1;   // the player's size of the touch buttons

// a finger on the game: a click waits a moment, so a second finger can make it a gesture
// Idle -> Pending (a finger is down, nothing sent yet) -> a tap (lifted), One (moved: a drag with the left button),
// Scroll (moved on a list), Pan (moved on a map: the middle button), Two (a second finger: pan / pinch).
enum class G { Idle, Pending, One, Two, WaitUp, Scroll, Pan };
G gs = G::Idle;
double t0 = 0;
Vector2 p0{}, midPrev{};
int idA = -1, idB = -1;
float pinchPrev = 0;

// what each finger is on: the game, a key of the keyboard, or nothing
struct Finger { int id; int what; int index; double since; double nextRep; Vector2 p; };
enum { ON_GAME = 0, ON_KEY = 2, ON_NOTHING = 3 };
std::vector<Finger> fingers;

std::string dataDir;
float dpi = 160;                 // pixels per inch of the screen
Vector2 tapAt{};                 // where the last tap clicked (a ring shows it)
double tapTime = -10;
float scrollY = 0, lastScroll = 0, flingV = 0;   // one-finger scrolling of a list
int twoFrames = 0;               // frames since a second finger came

float mm(float v) { return v * dpi / 25.4f; }   // millimetres on the glass -> pixels

#ifdef __ANDROID__
// A tap so quick that the finger went down and up between two frames: raylib reads both at once and
// the game never sees a finger. The app's input events are seen here first, so such a tap is not lost.
int32_t (*raylibInput)(struct android_app*, AInputEvent*) = nullptr;
int downs = 0, ups = 0;
Vector2 downAt{};
int32_t seeInput(struct android_app* app, AInputEvent* e) {
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_MOTION) {
        int a = AMotionEvent_getAction(e) & AMOTION_EVENT_ACTION_MASK;
        if (a == AMOTION_EVENT_ACTION_DOWN) { downs++; downAt = {AMotionEvent_getX(e, 0), AMotionEvent_getY(e, 0)}; }
        if (a == AMOTION_EVENT_ACTION_UP) ups++;
    }
    return raylibInput ? raylibInput(app, e) : 0;
}
#endif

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
// Four rows of big keys across the whole width of the screen, at the bottom.
struct KKey { const char* label; int key; int ch; float w; };
enum { K_SHIFT = -1, K_HIDE = -3 };
const std::vector<std::vector<KKey>>& kbRows() {
    static const std::vector<std::vector<KKey>> rows = {
        {{"1", KEY_ONE, '1', 1}, {"2", KEY_TWO, '2', 1}, {"3", KEY_THREE, '3', 1}, {"4", KEY_FOUR, '4', 1}, {"5", KEY_FIVE, '5', 1},
         {"6", KEY_SIX, '6', 1}, {"7", KEY_SEVEN, '7', 1}, {"8", KEY_EIGHT, '8', 1}, {"9", KEY_NINE, '9', 1}, {"0", KEY_ZERO, '0', 1},
         {"-", KEY_MINUS, '-', 1}, {"<- DEL", KEY_BACKSPACE, 0, 2}},
        {{"Q", KEY_Q, 'Q', 1}, {"W", KEY_W, 'W', 1}, {"E", KEY_E, 'E', 1}, {"R", KEY_R, 'R', 1}, {"T", KEY_T, 'T', 1},
         {"Y", KEY_Y, 'Y', 1}, {"U", KEY_U, 'U', 1}, {"I", KEY_I, 'I', 1}, {"O", KEY_O, 'O', 1}, {"P", KEY_P, 'P', 1},
         {".", KEY_PERIOD, '.', 1}, {",", KEY_COMMA, ',', 1}, {"@", 0, '@', 1}},
        {{"A", KEY_A, 'A', 1}, {"S", KEY_S, 'S', 1}, {"D", KEY_D, 'D', 1}, {"F", KEY_F, 'F', 1}, {"G", KEY_G, 'G', 1},
         {"H", KEY_H, 'H', 1}, {"J", KEY_J, 'J', 1}, {"K", KEY_K, 'K', 1}, {"L", KEY_L, 'L', 1}, {"/", KEY_SLASH, '/', 1},
         {"ENTER", KEY_ENTER, 0, 3}},
        {{"SHIFT", K_SHIFT, 0, 1.6f}, {"Z", KEY_Z, 'Z', 1}, {"X", KEY_X, 'X', 1}, {"C", KEY_C, 'C', 1}, {"V", KEY_V, 'V', 1},
         {"B", KEY_B, 'B', 1}, {"N", KEY_N, 'N', 1}, {"M", KEY_M, 'M', 1}, {"SPACE", KEY_SPACE, ' ', 2.4f}, {"ESC", KEY_ESCAPE, 0, 1.3f},
         {"HIDE", K_HIDE, 0, 1.5f}},
    };
    return rows;
}

float keyH() { return std::max(34.0f, std::min(mm(8.0f) * btnScale, sh() * 0.115f)); }
Rectangle kbRect() {
    float h = keyH() * kbRows().size() + 8;
    return {0, sh() - h, sw(), h};
}
// the rectangle of key j in row i
Rectangle keyRect(int i, int j) {
    Rectangle kb = kbRect();
    const auto& row = kbRows()[i];
    float total = 0;
    for (auto& k : row) total += k.w;
    float unit = (kb.width - 8) / total, x = kb.x + 4;
    for (int q = 0; q < j; q++) x += row[q].w * unit;
    return {x + 2, kb.y + 4 + i * keyH() + 2, row[j].w * unit - 4, keyH() - 4};
}

void saveSettings() {
    std::ofstream f(dataDir + "touch.txt");
    f << "V 3\nU " << U << "\nBTN " << btnScale << "\n";
}

// a key of the keyboard went down
void pressKey(int key, int ch) {
    if (key > 0 && key < kKeys) { vPressed[key] = true; vDown[key] = true; }
    if (ch) vChars.push_back(ch);
    if (shiftLatch) clearMods = true;
}

// what a new finger at p lands on
Finger classify(const Pt& t) {
    Finger f{t.id, ON_GAME, -1, GetTime(), 0, t.p};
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
    if (k.key == K_HIDE) { kbOn = false; return; }
    pressKey(k.key, k.ch);
}

void enterTwo(const std::vector<Pt>& g) {
    idA = g[0].id;
    idB = g[1].id;
    pinchPrev = dist2(g[0].p, g[1].p);
    midPrev = {(g[0].p.x + g[1].p.x) * 0.5f, (g[0].p.y + g[1].p.y) * 0.5f};
    mDown[MOUSE_BUTTON_LEFT] = mDown[MOUSE_BUTTON_MIDDLE] = false;   // whatever one finger did ends here
    twoFrames = 0;
    gs = G::Two;
}

const Pt* findPt(const std::vector<Pt>& g, int id) {
    for (auto& p : g) if (p.id == id) return &p;
    return nullptr;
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
void mobileAddScroll(float v) { scrollNow += v; }
std::string mobileDataDir() { return dataDir; }
float mobileFinger() { return mm(9.0f); }
float mobileLeft() { return 0; }
float mobileMM(float v) { return mm(v); }
void mobileKeyboard(bool on) { kbOn = on; }
bool mobileKeyboardOn() { return kbOn; }
float mobileKeyboardTop() { return kbOn ? kbRect().y : sh(); }
void mobilePressKey(int key) { queued.push_back(key); }
float mobileButtonScale() { return btnScale; }
void mobileSetButtonScale(float s) {
    btnScale = std::max(0.7f, std::min(1.5f, roundf(s * 10.0f) / 10.0f));
    saveSettings();
}
void mobileSetU(float u) {
    U = std::max(0.8f, std::min(4.0f, roundf(u * 10.0f) / 10.0f));
    saveSettings();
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
#ifdef __ANDROID__
    if (struct android_app* app = GetAndroidApp())
        if (app->onInputEvent && app->onInputEvent != seeInput) { raylibInput = app->onInputEvent; app->onInputEvent = seeInput; }
    if (struct android_app* app = GetAndroidApp())
        if (app->config) {
            int d = AConfiguration_getDensity(app->config);
            if (d > 0 && d != ACONFIGURATION_DENSITY_ANY && d != ACONFIGURATION_DENSITY_NONE) dpi = (float)d;
        }
#else
    dpi = std::max(96.0f * GetWindowScaleDPI().x, shortSide() / 2.8f);   // a window of phone size acts like a phone
#endif
    // The small lettering (the map's labels, the 3D view's panels): about 1.9 mm, but not so large that a
    // panel of the 3D view (made for a screen 1000 wide at U = 1) is wider than the screen. The phone
    // screens (the menu, the design map's bars and sheets) are sized in millimetres instead (touchui.h),
    // and the offices are drawn larger into a picture of their own (view3d_touch.cpp).
    float longSide = std::max(sw(), sh());   // the app turns to landscape, maybe only after this
    float fit = longSide / 800.0f, readable = mm(1.9f) / 12.0f;
    U = std::max(1.0f, floorf(std::min(fit, readable) * 10.0f) / 10.0f);
    std::ifstream f(dataDir + "touch.txt");
    std::string k;
    float v, ver = 1;
    while (f >> k >> v) {
        if (k == "V") ver = v;
        if (k == "U" && v >= 0.8f && v <= 4.0f && ver >= 3) U = v;   // (older versions sized it for the strip)
        if (k == "BTN" && v >= 0.7f && v <= 1.5f) btnScale = v;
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
    for (int k : queued) if (k > 0 && k < kKeys) vPressed[k] = vDown[k] = true;
    queued.clear();
    wheelNow = scrollNow = 0;
    if (clearMods) { shiftLatch = false; clearMods = false; }
    if (tapRelease) { mDown[MOUSE_BUTTON_LEFT] = false; tapRelease = false; }
    if (shiftLatch) vDown[KEY_LEFT_SHIFT] = true;

    // fingers: forget the lifted ones, sort the new ones
    std::vector<Pt> touches = readTouches();
    fingers.erase(std::remove_if(fingers.begin(), fingers.end(), [&](const Finger& f) { return !findPt(touches, f.id); }), fingers.end());
    double now = GetTime();
    for (auto& t : touches) {
        Finger* f = nullptr;
        for (auto& q : fingers) if (q.id == t.id) f = &q;
        if (f) { f->p = t.p; continue; }
        Finger nf = classify(t);
        if (nf.what == ON_KEY) {
            keyDownOnce(kbRows()[nf.index / 100][nf.index % 100]);
            nf.nextRep = now + 0.45;
        }
        fingers.push_back(nf);
    }
    // keys held down: down every frame, repeated after a moment (Backspace)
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

    // the game's fingers: a tap, a drag, a pan, a scroll, or a two-finger pan / pinch
    float slop = std::max(10.0f, mm(1.8f));
    auto click = [&](Vector2 p) {
        Vector2 s;
        if (uiTouchSnap(p, mm(2.5f), mm(0.8f), &s)) p = s;   // a fingertip just beside a button hits it
        pos = prevPos = p;
        mDown[MOUSE_BUTTON_LEFT] = true;
        tapRelease = true;
        tapAt = p;
        tapTime = now;
    };
    if (gs != G::Idle || !game.empty()) flingV = 0;
    if (flingV != 0) {   // a list goes on a little after the finger left it
        scrollNow = flingV;
        flingV *= 0.9f;
        if (fabsf(flingV) < 0.02f) flingV = 0;
    }
    switch (gs) {
        case G::Idle:
            if (game.size() >= 2) enterTwo(game);
            else if (game.size() == 1) { gs = G::Pending; t0 = now; p0 = game[0].p; idA = game[0].id; pos = prevPos = p0; }
            break;
        case G::Pending: {
            const Pt* a = findPt(game, idA);
            if (game.size() >= 2) enterTwo(game);
            else if (!a) { gs = G::Idle; click(p0); }   // a tap (held as long as it likes: still a tap)
            else if (dist2(a->p, p0) > slop) {
                if (uiInScrollArea(p0)) {   // on a list: it scrolls, nothing in it is pressed
                    gs = G::Scroll;
                    scrollY = a->p.y;
                } else if (uiCanvasPans(p0)) {   // on a map: the view moves, nothing on it does
                    mDown[MOUSE_BUTTON_MIDDLE] = true;
                    gs = G::Pan;
                } else {   // a drag, from where the finger went down
                    mDown[MOUSE_BUTTON_LEFT] = true;
                    gs = G::One;
                }
            }
            break;
        }
        case G::Scroll: {
            const Pt* a = findPt(game, idA);
            if (game.size() >= 2) enterTwo(game);
            else if (!a) { gs = G::Idle; flingV = lastScroll; }
            else {
                scrollNow = lastScroll = (a->p.y - scrollY) / (44.0f * U);   // the list follows the finger
                scrollY = a->p.y;
            }
            break;
        }
        case G::Pan:
        case G::One: {
            int b = gs == G::Pan ? MOUSE_BUTTON_MIDDLE : MOUSE_BUTTON_LEFT;
            const Pt* a = findPt(game, idA);
            if (game.size() >= 2) { mDown[b] = false; enterTwo(game); }
            else if (!a) { mDown[b] = false; gs = game.empty() ? G::Idle : G::WaitUp; }
            else pos = a->p;
            break;
        }
        case G::Two: {
            const Pt* a = findPt(game, idA);
            const Pt* b = findPt(game, idB);
            if (!a || !b) { mDown[MOUSE_BUTTON_MIDDLE] = false; gs = game.empty() ? G::Idle : G::WaitUp; break; }
            Vector2 mid = {(a->p.x + b->p.x) * 0.5f, (a->p.y + b->p.y) * 0.5f};
            float d = dist2(a->p, b->p);
            // the first frames only move the pointer to between the fingers, then the button goes down:
            // otherwise the game sees a jump from the old pointer to the middle and the view leaps
            if (twoFrames == 0) { pos = mid; }
            else {
                if (twoFrames == 1) mDown[MOUSE_BUTTON_MIDDLE] = true;
                if (pinchPrev > 1 && d > 1) wheelNow = logf(d / pinchPrev) / 0.15f;
                if (uiInScrollArea(mid)) scrollNow = (mid.y - midPrev.y) / (20.0f * U);
                pos = mid;
            }
            twoFrames++;
            pinchPrev = d;
            midPrev = mid;
            break;
        }
        case G::WaitUp:
            if (game.empty()) gs = G::Idle;
            break;
    }
#ifdef __ANDROID__
    // a finger that came and went between two frames: a tap all the same
    if (downs > 0 && ups > 0 && touches.empty() && gs == G::Idle && fingers.empty()) {
        Finger f = classify({-1, downAt});
        if (f.what == ON_KEY) keyDownOnce(kbRows()[f.index / 100][f.index % 100]);
        else if (f.what == ON_GAME) click(downAt);
    }
    downs = ups = 0;
#endif
}

void mobileDraw() {
    // where a tap clicked: a ring that fades (so a near miss shows)
    float age = (float)(GetTime() - tapTime);
    if (age < 0.35f) {
        float k = age / 0.35f;
        DrawRing(tapAt, mm(2.0f) + mm(3.0f) * k, mm(2.0f) + mm(3.0f) * k + 3, 0, 360, 32, Fade(Color{255, 255, 85, 255}, 1 - k));
    }
    // the keyboard
    if (kbOn) {
        Rectangle kb = kbRect();
        DrawRectangleRec(kb, Color{0, 0, 30, 240});
        DrawRectangleLinesEx(kb, 2, Color{85, 255, 255, 220});
        const auto& rows = kbRows();
        float px = std::min(keyH() * 0.42f, mm(3.6f));
        for (int i = 0; i < (int)rows.size(); i++)
            for (int j = 0; j < (int)rows[i].size(); j++) {
                const KKey& k = rows[i][j];
                bool held = false;
                for (auto& f : fingers) if (f.what == ON_KEY && f.index == i * 100 + j) held = true;
                bool on = held || (k.key == K_SHIFT && shiftLatch);
                Rectangle r = keyRect(i, j);
                bool special = k.ch == 0 || k.key == KEY_SPACE;
                DrawRectangleRec(r, on ? Color{255, 255, 85, 255} : special ? Color{0, 60, 140, 255} : Color{0, 0, 110, 255});
                DrawRectangleLinesEx(r, 2, Color{85, 255, 255, 200});
                float w = txtPxW(k.label, px);
                txtPx(k.label, r.x + (r.width - w) * 0.5f, r.y + (r.height - px) * 0.5f, px, on ? BLACK : Color{255, 255, 85, 255});
            }
    }
}

#endif
