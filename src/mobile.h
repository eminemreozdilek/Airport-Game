// mobile.h - playing on a touch screen (Android phones and tablets).
//
// The game was made for a mouse and a keyboard. In the touch build (AERO_MOBILE, see
// android/build_android.sh) every source file gets mobile_input.h put in front of it, which sends
// the game's keyboard and mouse calls through mobile.cpp:
//   - one finger is the left mouse button: a tap clicks, a drag drags (the press waits ~0.1 s, so
//     that a second finger can still make it a two-finger gesture instead of a click);
//   - two fingers pan (the middle button) and pinch to zoom (the mouse wheel); moved up or down
//     together they also scroll lists (mobileScroll);
//   - a strip of buttons at the left edge: the keys the game needs most (ESC, ENTER, UNDO, DEL,
//     3D / MAP, R, HELP) and the size of the lettering (A- / A+);
//   - an on-screen keyboard (KEYS) for commands, names and numbers, with F1-F9, Shift and Ctrl;
//   - the Android back button is Escape.
// Without AERO_MOBILE all of this is switched off and the functions do nothing.
#pragma once
#include <string>

bool mobileOn();               // the touch layer is in use
void mobileInit();             // after InitWindow: the UI size for the screen (or the one the player chose)
void mobileFrame();            // once a frame, before the game reads any input
void mobileDraw();             // once a frame, after the game has drawn: the buttons and the keyboard
float mobileScroll();          // this frame's two-finger drag up / down, in mouse-wheel notches (0 without touch)
float mobileLeft();           // the width the touch buttons take at the left edge (0 = none)
std::string mobileDataDir();   // where the saves go, ending in '/' ("" = next to the program)
// A file packed in the app (Android: the APK's assets folder); false when it is not there.
#include <vector>
bool mobileAsset(const char* name, std::vector<unsigned char>& out);
