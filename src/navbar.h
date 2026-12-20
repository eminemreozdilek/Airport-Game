// navbar.h - the bar along the top of every screen of a game: the way between the design map, the 3D
// view and the offices, the clock and its speed, the cash, saving and loading.
#pragma once
#include "raylib.h"
#include "sim.h"

enum class Nav { None, Menu, Design, View3D, Operations, Finance, Staff, Save, Load };
float navH();   // its height in pixels (0 on phones: they have a bar of their own)
// here = the screen that is shown. Draws the bar and says what was pressed; the clock and the open /
// close button work at once. unsaved: a dot beside the disk. active = false: only drawn.
Nav navBar(Sim* sim, const Airport* ap, Nav here, bool unsaved, bool active = true);
