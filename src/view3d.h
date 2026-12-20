// view3d.h - builds the 3D world from the 2D design data.
#pragma once
#include "airport.h"
#include "navbar.h"
#include "office.h"
#include "raylib.h"
#include "tutorial.h"
#include <string>
#include <vector>

// An aircraft in the air (main menu fly-past). pos is the design-map position.
struct FlyingAircraft {
    bool on = false;
    Vec2 pos;
    float alt = 0, rot = 0, pitch = 0;   // metres, radians CCW from +X, degrees nose-up
};

// Renders the whole airport, lit and shadowed, into the current frame (call between BeginDrawing
// and EndDrawing, outside any BeginMode3D). focus / focusDist say where the camera is looking and
// from how far: the shadow map is centred there.
// cutFloor >= 0 draws every terminal as a cutaway section through that floor (roof and upper
// floors removed, walls cut low) so the interior layout is visible.
// sim != nullptr draws the running operations (aircraft, vehicles, people) instead of the still life.
void renderAirport3D(const Airport& ap, Camera3D cam, Vec2 focus, float focusDist, int cutFloor = -1,
                     const FlyingAircraft* fly = nullptr, const Sim* sim = nullptr);

Camera3D orbitCamera(Vec2 target, float yaw, float pitch, float distance);

class View3D {
public:
    friend class DemoPlayer;
    void open(const Airport* airport, Sim* operations = nullptr, const std::string& savePath = "");
    // One of the offices at once (1 operations, 2 finance, 3 staff), asked for on the design map:
    // closing it leads back there.
    void showOffice(int p) { page = p; fromMap = true; }
    bool unsaved = false;      // (for the bar at the top)
    bool wantLinkStands() { bool w = office.linkStands; office.linkStands = false; return w; }
    // The last part of TUTORIAL 2: contracts until every stand has flights, then watching it run.
    void startTutorial() { tut = 0; tutShown = -1; }
    bool tutorialOn() const { return tut >= 0; }
    int standsInUse() const;   // airline stands with flights in the day plan of the signed contracts
    int flightStands() const;  // airline stands with a flight today
    Nav frame();   // where the player wants to go: Nav::None = nowhere, Design, Menu, Save, Load
    // Self-test screenshots: put the camera somewhere specific (cutFloorIdx >= 0 opens the cutaway).
    void debugView(Vec2 tgt, float yawRad, float pitchRad, float dist, int cutFloorIdx = -1);
    // Self-test: runs the operations forward until the named situation happens and looks at it.
    void debugSim(const std::string& what);

private:
    const Airport* ap = nullptr;
    Vec2 target;
    float yaw = 0.6f, pitch = 0.5f, distance = 1500;
    bool cut = false;     // cutaway section view of the terminals
    int cutFloor = 0;     // floor the section is cut through
    bool labels = true;   // name tags over the objects of the cut floor
    // operations
    Sim* sim = nullptr;
    bool board = true;    // flight board panel
    int page = 0;         // the office that is open: 0 = none, 1 = COO, 2 = CFO, 3 = HR
    Office office;
    bool fromMap = false;        // the office was opened on the design map
    int sel = -1;         // selected flight id
    int askAway = -1;     // the flight whose REMOVE button was clicked once, and when
    double askAwayAt = 0;
    int selPax = -1;      // selected passenger (handle for Sim::paxInfo) ...
    unsigned selPaxSeed = 0;     // ... and the seed that tells whether it is still the same person
    bool follow = false;  // camera follows the selected flight or passenger
    float scroll[2] = {};
    struct Toast { News n; double at; };
    std::vector<Toast> toasts;   // the news of the last seconds
    unsigned newsSeen = 0;
    Vector2 pressAt = {0, 0};
    bool pressed = false; // the left button went down over the 3D world (a click without a drag picks)
    Rectangle detailRect(float H) const;
    void pick(Camera3D cam, Vector2 mp);
    void officePage(float W, float H, Vector2 mp);
    // what lies over the 3D world (view3d_hud.cpp)
    void toggleCut(const PolyArea* firstTerm);
    void toolRow(float W, const PolyArea* firstTerm);
    float noticeColumn(float H);
    void newsToasts(float W, float H);
    void closedPanel(Rectangle r, const std::vector<std::string>& list, const std::vector<int>& state);
    Rectangle boardRect(float W, float H) const;
    void chipRow(float x, float y, const Flight& f);
    void flightPanels(float W, float H, Vector2 mp, bool click, Camera3D cam);
    void paxPanel(Camera3D cam);
    // phones and tablets: a bar of big buttons at the top; the offices are drawn larger into a
    // picture of their own (the lens) that one finger moves about
    float topY = 0;              // where the panels may start (below the button row / the bar)
    float lensX = 0, lensY = 0;  // the part of the office picture on the screen
    RenderTexture2D lens{};
    Nav frameMain();
    Nav phoneBar(float W, float H);    // Design = back to the map, Save, or None
    void phoneOffice(float W, float H, Vector2 mp);
    // tutorial (view3d_ui.cpp)
    int tut = -1, tutShown = -1;
    std::vector<TutStep> tutSteps();
    Rectangle tutRect(float W, float H) const;
    void tutFrame(float W, float H);
    float notesH = 0;            // how far the notices reached down last frame
};
