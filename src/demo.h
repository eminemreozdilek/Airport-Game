// demo.h - plays TUTORIAL 2 by itself, with the mouse and the keyboard, like a player: raylib's input
// events (PlayAutomationEvent) put the mouse on the next mark or menu entry and press the buttons, so
// every click goes through the same code as a real one. Started from the command line:
//   --video <file.mp4>   records it with a drawn mouse pointer, click rings and captions (uses ffmpeg)
//   --autoplay test      as fast as it can, then checks the airport it built and runs it for hours
//   --autoplay watch     at the pace of the video, without recording
// The demo modes keep their airport in a folder of their own (demo_saves), never in saves.
#pragma once
#include "raylib.h"
#include <cstdio>
#include <string>
#include <vector>

class CadEditor;
class View3D;
class Sim;
struct Airport;
struct TutStep;

class DemoPlayer {
public:
    enum Mode { Off, Test, Watch, Video };
    Mode mode = Off;
    // false: the input events do not reach the game here (the reason is in `report`)
    bool begin(Mode m, const std::string& videoFile);
    // state: 0 main menu, 1 design map, 2 3D view. Called each frame before the game reads its input.
    void beforeFrame(int state, CadEditor& cad, View3D& v3, Sim& sim, Airport& ap);
    // After the frame is drawn: pointer, captions, and the frame into the video.
    void afterFrame(int state);
    double savedNow = 0;
    int savedHandled = 0;
    bool finished() const { return done; }
    int exitCode() const { return failed ? 1 : 0; }
    std::string report;

private:
    enum OpKind { OP_MOVE_UI, OP_MOVE_MARK, OP_PRESS, OP_KEY, OP_CTRL_KEY, OP_WAIT, OP_CAPTION, OP_SIGN, OP_FASTFWD };
    struct Op {
        int kind = OP_WAIT;
        int arg = 0;
        std::string label;
    };
    int phase = 0;                 // 0 title, 1 menu, 2 design map, 3 3D view, 4 the end
    int phaseFrames = 0;
    int stepSeen = -1, stepFrames = 0;
    std::vector<Op> ops;
    size_t opi = 0;
    int opFrames = 0;              // frames spent on the current op
    int waitFrames = 0;            // ... waiting for its target to appear on the screen
    int idleFrames = 0;            // every op of the step done, the step not yet
    std::string outFile;
    Vector2 pos = {800, 450}, from = {800, 450};
    bool down = false;
    int releaseIn = -1, keyUpIn = -1, keyHeld = 0, ctrlHeld = 0;
    int upFrames = 99, keyUpFrames = 99;   // frames the game has seen the button / the keys up: a new press needs one
    int ripple = -1;               // frames since the last click (for the ring)
    Vector2 ripplePos = {0, 0};
    std::string caption, keyBadge;
    int keyBadgeFrames = 0;
    std::string stepTitle;
    int stepNo = 0, stepCount = 0;
    bool done = false, failed = false;
    int signRounds = 0;
    FILE* pipe = nullptr;
    int frameW = 0, frameH = 0, frames = 0;
    // pacing: frames for a mouse move, after a click, before a step's first action
    int moveFrames(float distPx) const;
    int afterClick() const { return mode == Test ? 2 : 9; }
    int readPause() const { return mode == Test ? 3 : 34; }

    void planStep(const TutStep& s, bool cad, int progress);
    bool resolve(const Op& op, CadEditor& cad, Vector2& out);
    void runOps(CadEditor& cad, View3D& v3, Sim& sim, Airport& ap, bool cad3d);
    void check(View3D& v3, Sim& sim, Airport& ap);
    void fail(const std::string& why);
    void inject();
};
