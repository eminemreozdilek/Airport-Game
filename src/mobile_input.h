// mobile_input.h - put in front of every source file of the touch build (g++ -include), see mobile.h.
// The game's keyboard and mouse calls go to mobile.cpp, which mixes the real keys (a tablet's
// keyboard) with the touch screen, its button strip and its on-screen keyboard.
#pragma once
#include "raylib.h"

namespace mob {
bool keyPressed(int key);
bool keyDown(int key);
bool keyPressedRepeat(int key);
int charPressed();
float wheel();
bool buttonPressed(int b);
bool buttonDown(int b);
bool buttonReleased(int b);
Vector2 mousePos();
Vector2 mouseDelta();
}  // namespace mob

#define IsKeyPressed(k) mob::keyPressed(k)
#define IsKeyDown(k) mob::keyDown(k)
#define IsKeyPressedRepeat(k) mob::keyPressedRepeat(k)
#define GetCharPressed() mob::charPressed()
#define GetMouseWheelMove() mob::wheel()
#define IsMouseButtonPressed(b) mob::buttonPressed(b)
#define IsMouseButtonDown(b) mob::buttonDown(b)
#define IsMouseButtonReleased(b) mob::buttonReleased(b)
#define GetMousePosition() mob::mousePos()
#define GetMouseDelta() mob::mouseDelta()
