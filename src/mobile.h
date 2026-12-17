// mobile.h - playing on a touch screen (Android phones and tablets).
//
// The game was made for a mouse and a keyboard. In the touch build (AERO_MOBILE, see
// android/build_android.sh) every source file gets mobile_input.h put in front of it, which sends
// the game's keyboard and mouse calls through mobile.cpp:
//   - one finger is the left mouse button: a tap clicks (when lifted); dragged on a map it moves
//     the view (the middle button), on a list it scrolls it (mobileScroll), elsewhere it drags;
//   - two fingers pan (the middle button) and pinch to zoom (the mouse wheel);
//   - a big on-screen keyboard across the bottom of the screen (mobileKeyboard);
//   - the Android back button is Escape.
// The screens themselves have phone layouts made of big buttons (touchui.h): the menu, the design
// map (cad_touch.cpp) and the 3D view's bar.
// Without AERO_MOBILE all of this is switched off and the functions do nothing.
#pragma once
#include <string>
#include <vector>

bool mobileOn();               // the touch layer is in use
void mobileInit();             // after InitWindow: the UI size for the screen (or the one the player chose)
void mobileFrame();            // once a frame, before the game reads any input
void mobileDraw();             // once a frame, after the game has drawn: the keyboard
void mobileAddScroll(float notches);   // more of that, this frame (a page that could not move further)
float mobileScroll();          // this frame's finger drag up / down on a list, in mouse-wheel notches (0 without touch)
float mobileFinger();          // a fingertip in pixels (about 9 mm; 0 = no touch screen)
float mobileLeft();            // (was: the width of a button strip at the left edge; now always 0)
float mobileMM(float mm);      // millimetres on the glass, in pixels (0 = no touch screen)
void mobileKeyboard(bool on);  // show / hide the on-screen keyboard
bool mobileKeyboardOn();
float mobileKeyboardTop();     // the top edge of the keyboard (the screen height when it is hidden)
void mobilePressKey(int key);  // a key press the game sees next frame (a touch button standing for a key)
float mobileButtonScale();     // the player's size of the touch buttons, 0.7 - 1.5
void mobileSetButtonScale(float s);
void mobileSetU(float u);      // the small lettering's size (U), kept for the next start
std::string mobileDataDir();   // where the saves go, ending in '/' ("" = next to the program)
// A file packed in the app (Android: the APK's assets folder); false when it is not there.
bool mobileAsset(const char* name, std::vector<unsigned char>& out);
