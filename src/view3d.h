// view3d.h - builds the 3D world from the 2D design data.
#pragma once
#include "airport.h"
#include "raylib.h"
#include "tutorial.h"
#include <string>
#include <vector>

class Sim;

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
    // The last part of TUTORIAL 2: contracts until every stand has flights, then watching it run.
    void startTutorial() { tut = 0; tutShown = -1; }
    bool tutorialOn() const { return tut >= 0; }
    int standsInUse() const;   // airline stands with flights in the day plan of the signed contracts
    int flightStands() const;  // airline stands with a flight today
    bool frame();  // returns true when the user wants to go back to the design map    // Self-test screenshots: put the camera somewhere specific (cutFloorIdx >= 0 opens the cutaway).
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
    int tab[4] = {0, 0, 0, 0};   // the tab shown in each office
    int sel = -1;         // selected flight id
    int selPax = -1;      // selected passenger (handle for Sim::paxInfo) ...
    unsigned selPaxSeed = 0;     // ... and the seed that tells whether it is still the same person
    bool follow = false;  // camera follows the selected flight or passenger
    float scroll[12] = {};
    int ofSel = -1;       // COO schedule: the flight being changed
    std::string ofMsg;    // ... and what the last change did
    Vector2 pressAt = {0, 0};
    bool pressed = false; // the left button went down over the 3D world (a click without a drag picks)
    Rectangle detailRect(float H) const;
    void pick(Camera3D cam, Vector2 mp);
    void officePage(float W, float H, Vector2 mp, bool click);
    void cooPage(Rectangle body, Vector2 mp, bool click);
    void cfoPage(Rectangle body, Vector2 mp, bool click);
    void hrPage(Rectangle body, Vector2 mp, bool click);
    void fleetTab(Rectangle body, Vector2 mp);      // COO 6: buy and sell vehicles
    void aircraftTab(Rectangle body, Vector2 mp);   // COO 7: every aircraft type and what it needs
    void runwaysTab(Rectangle body, Vector2 mp);    // COO 8: what each runway is used for, the tower
    void fuelTab(Rectangle body, Vector2 mp);       // CFO 3: the fuel depot
    void cashTab(Rectangle body, Vector2 mp);       // CFO 4: cash flow and the forecast
    void bankTab(Rectangle body, Vector2 mp);       // CFO 5: the fee levels and the bank
    std::string bankMsg;
    int offerFilter = 0;  // contracts: 0 all, 1 can be signed, 2 signed, 3 cannot come
    int offerCode = 0;    // ... by size: 0 all, 1 A-B, 2 C, 3 D-E, 4 F
    int offerKind = -1;   // ... by airline business (CarrierKind), -1 all
    int offerSort = 0;    // ... 0 by airline, 1 by income a visit, 2 by size
    int acFilter = 0;     // aircraft: 0 in service, 1 can come, 2 cannot come, 3 all
    std::string fleetMsg, fuelMsg;
    void flightPanels(float W, float H, Vector2 mp, bool click, Camera3D cam);
    void paxPanel(float W, float H, Vector2 mp, Camera3D cam);
    // phones and tablets: a bar of big buttons at the top; the offices are drawn larger into a
    // picture of their own (the lens) that one finger moves about
    float topY = 0;              // where the panels may start (below the button row / the bar)
    float lensX = 0, lensY = 0;  // the part of the office picture on the screen
    RenderTexture2D lens{};
    bool frameMain();
    bool phoneBar(float W, float H);   // true = back to the design map
    void phoneOffice(float W, float H, Vector2 mp, bool click);
    // tutorial (view3d_ui.cpp)
    int tut = -1, tutShown = -1;
    std::vector<TutStep> tutSteps();
    Rectangle tutRect(float W, float H) const;
    void tutFrame(float W, float H, Vector2 mp);
};
