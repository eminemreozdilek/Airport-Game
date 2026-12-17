// touchui.h - big finger-sized controls for the phone and tablet screens (the touch build).
//
// Everything is sized in millimetres on the glass, not in pixels: a button is about 8.5 mm high
// (times the player's BUTTON SIZE), its lettering about 3 mm. A button acts when the finger is
// lifted on it, after it went down on it, so a finger that slides off (or scrolls a list) does not
// press anything. A Sheet is a panel of such rows that one finger scrolls.
#pragma once
#include "raylib.h"
#include <string>
#include <vector>

namespace tui {
float unit();      // the height of a button
float pad();       // the space between buttons
float textPx();    // the lettering on a button
float smallPx();   // the lettering of notes
void newFrame();   // once a frame, before anything reads the mouse (uiNewFrame calls it)
bool over(Vector2 p);   // was a touch control there last frame? (the map must not take that tap)
void block(Rectangle r);   // a panel drawn over a map: taps there are not the map's

enum Style { Normal, On, Accent, Danger, Dim, Flat };
// A button; true on the frame it is pressed. sub = a second, smaller line.
bool button(Rectangle r, const char* label, int style = Normal, const char* sub = nullptr, Color text = BLANK);
// A row of buttons side by side in r: the one pressed, or -1. active = shown pressed in.
int segments(Rectangle r, const std::vector<std::string>& labels, int active);
// [-] value [+] in r: -1 / +1 when pressed, else 0.
int stepper(Rectangle r, const char* value);
void panel(Rectangle r, Color fill = {0, 0, 120, 238});
// Lettering that fits the width w: px, or smaller.
float fitPx(const char* s, float px, float w);
void text(const char* s, float x, float y, float px, Color c);
void textCentred(const char* s, Rectangle r, float px, Color c);
// Lines of text broken at spaces to fit the width w.
std::vector<std::string> wrap(const std::string& s, float px, float w);

// A scrolling panel of rows: rows are laid out from s.y down, and Sheet keeps where it is scrolled to.
struct Sheet {
    float scroll = 0;     // how far it is scrolled
    float contentH = 0;   // how tall the rows were last frame
    Rectangle r{};        // the panel
    float y = 0;          // where the next row goes
    float x = 0, w = 0;   // the rows' left edge and width
};
void sheetBegin(Sheet& s, Rectangle r);
void sheetEnd(Sheet& s);
bool inClip(Vector2 p);   // inside the sheet being drawn (or no sheet): a button there can be pressed
}  // namespace tui
