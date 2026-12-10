// tutorial.h - the steps of the click-by-click tutorials, shared by the design map (cad_tutorial*.cpp),
// the 3D view (the last part of tutorial 2) and the demo player that clicks through them (demo.cpp).
#pragma once
#include "geom.h"
#include <functional>
#include <string>
#include <vector>

// One thing the demo player does in a tutorial step (demo.cpp): click a menu entry by its label,
// click mark number arg, press a key, wait.
// TA_SIGN: sign contracts until every stand is used. TA_FASTFWD: the clock jumps to minute arg of the day (for the video).
enum { TA_UI = 0, TA_MARK, TA_KEY, TA_CTRL_KEY, TA_WAIT, TA_CAPTION, TA_SIGN, TA_FASTFWD };
struct TutAct {
    int kind = TA_UI;
    int arg = 0;
    std::string label;
};

// One step of a click-by-click tutorial (cad_tutorial.cpp, cad_tutorial2.cpp, and the 3D part in view3d_ui.cpp).
struct TutStep {
    const char* title = "";
    std::vector<std::string> text;
    std::vector<Vec2> marks;          // numbered click targets on the map
    bool anyOrder = false;            // marks are independent spots, not a click sequence
    std::function<bool()> done;       // the airport now has what this step builds
    std::function<void()> setup;      // arms the tool for the step
    std::function<bool()> armed;      // the right tool is still active
    Vec2 vmn, vmx;                    // map area to show
    std::function<int()> progress;    // several click sequences in one step: how many marks are done
    // for the demo player: the menu entries the step uses (clicked before the marks), a key that
    // ends the clicks (Enter ends a wall or a path), or exactly what to do
    std::vector<std::string> ui;
    int keyAfter = 0;
    std::vector<TutAct> demo;
    bool to3D = false;                // the step is the way into the 3D view (the tutorial goes on there)
};
