// view3d_ui.h - the DOS-style widgets shared by the screens of the live 3D view.
#pragma once
#include "raylib.h"
#include "sim.h"
#include "ui.h"
#include <string>

namespace hud {

bool hit(Rectangle r, Vector2 p);
bool button(Rectangle r, const char* label, bool on, Vector2 mp);
void window(Rectangle r, const char* title);            // blue panel, double cyan frame, title bar
const char* fit(const std::string& s, float maxW);      // text cut to a pixel width
void bar(float x, float y, float w, float h, float v, Color c);
Color phaseColor(const Flight& f);
const char* money(double v);                            // 12,345 (rounded, with a sign)
void txtR(const char* s, float xRight, float y, Color c);   // right-aligned

}  // namespace hud
