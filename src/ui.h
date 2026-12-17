// ui.h - shared look & feel: the neon-on-black CAD palette and tiny draw helpers.
#pragma once
#include "raylib.h"
#include "airport.h"

extern float U;  // UI scale: 1 on normal displays, 2 on high-DPI ones, any value on phones and tablets

// Neon layer colours (thin bright lines on a black screen).
constexpr Color cRunway   = {0, 255, 255, 255};    // cyan
constexpr Color cTaxiway  = {0, 255, 110, 255};    // green
constexpr Color cPath     = {255, 235, 60, 255};   // yellow
constexpr Color cApron    = {205, 90, 255, 255};   // purple
constexpr Color cStand    = {255, 150, 30, 255};   // orange
constexpr Color cTerminal = {255, 45, 80, 255};    // red
constexpr Color cFree     = {90, 135, 255, 255};   // blue
constexpr Color cWarn     = {255, 40, 40, 255};
constexpr Color cOk       = {60, 255, 90, 255};

// Old DOS CAD chrome.
constexpr Color cDosBlue  = {0, 0, 168, 255};
constexpr Color cDosCyan  = {85, 255, 255, 255};
constexpr Color cDosYel   = {255, 255, 85, 255};
constexpr Color cDosGray  = {170, 170, 170, 255};

inline Color typeColor(EntType t) {
    switch (t) {
        case EntType::Runway: return cRunway;
        case EntType::Taxiway: return cTaxiway;
        case EntType::TaxiPath: return cPath;
        case EntType::Apron: return cApron;
        case EntType::Stand: return cStand;
        case EntType::Terminal: return cTerminal;
        case EntType::FreeZone: return cFree;
        case EntType::Road: return Color{215, 220, 235, 255};
        case EntType::VehiclePark: return Color{70, 225, 200, 255};
        case EntType::Tower: return Color{255, 150, 60, 255};
        default: return cDosGray;
    }
}

inline Color zoneColor(Zone z) {
    switch (z) {
        case Zone::Runway: return cRunway;
        case Zone::Apron: return cApron;
        case Zone::Terminal: return cTerminal;
        default: return cFree;
    }
}

inline Vector2 V(Vec2 v) { return {v.x, v.y}; }

// What can be clicked on the screen this frame, by its label: buttons, menu rows, palette entries.
// The demo player (demo.cpp) finds what a tutorial step asks for here, and clicks it like a player.
void uiNote(const char* label, Rectangle r);
bool uiFind(const char* label, Rectangle* r);   // the last frame's rectangle of that label
void uiNewFrame();                              // called once a frame, before anything is drawn
// For touch screens (mobile.cpp), noted every frame like the clickable things:
void uiScrollArea(Rectangle r);   // a list the mouse wheel scrolls: there one finger dragged up / down scrolls it
// A map or 3D world: a tap there means that very spot, it is not pulled to a button. dragPans: one finger
// dragged there moves the view (the middle button) - unless dragHere says the finger is on something to drag.
void uiCanvas(Rectangle r, bool dragPans = false, bool (*dragHere)(Vector2) = nullptr);
bool uiCanvasPans(Vector2 p);     // touch: does a one-finger drag from p pan?
// Touch: the small clickable things near p (their rectangles), nearest first; none when p is on a canvas or
// on one that is big enough for a finger.
int uiSmallTargets(Vector2 p, float reach, float fingerSize, Rectangle* out, int max);
// Touch: where a finger tap at p should click. Off every clickable thing, but within reach of one (radius in
// pixels; the smaller one on a canvas), it moves into the nearest one. False = stays where it is.
bool uiTouchSnap(Vector2 p, float reach, float reachOnCanvas, Vector2* out);
bool uiInScrollArea(Vector2 p);
void uiMute(bool on);   // true: nothing drawn now is noted (it is drawn into a picture shown elsewhere)

// What has been drawn this frame, exactly the size of the frame buffer. (raylib 5.5's
// LoadImageFromScreen multiplies by the Windows display scale and reads past the picture at 125 %.)
Image grabScreen();

// The interface lettering: a clear monospaced TrueType face (the system's Consolas) drawn at its
// own pixel size, so it is sharp; where it is missing (or with --pixelfont) raylib's small
// pixel font. k = size: 1 normal, 2 headings, up to 4.
extern bool gPixelFont;
const Font* uiFont(int k);   // nullptr = use the pixel font
const Font* uiFontPx(int px);   // the face at this pixel size
// Lettering of any pixel size (the touch screens' big buttons): y is the top of the letters.
void txtPx(const char* s, float x, float y, float px, Color c);
float txtPxW(const char* s, float px);
inline void txt(const char* s, float x, float y, Color c, int k = 1) {
    if (const Font* f = uiFont(k)) DrawTextEx(*f, s, {(float)(int)x, (float)(int)y - 1.0f * U * k}, (float)f->baseSize, 0, c);
    else DrawText(s, (int)x, (int)y, 10 * U * k, c);
}
inline int txtW(const char* s, int k = 1) {
    if (const Font* f = uiFont(k)) return (int)(MeasureTextEx(*f, s, (float)f->baseSize, 0).x + 0.5f);
    return MeasureText(s, 10 * U * k);
}

// A thin bright line with a soft halo: the "shiny neon" look.
inline void neonLine(Vector2 a, Vector2 b, Color c, float w = 1.0f) {
    DrawLineEx(a, b, (w + 2.5f) * U, Fade(c, 0.16f));
    DrawLineEx(a, b, w * U, c);
}
