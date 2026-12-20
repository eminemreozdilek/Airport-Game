// cad.h - the 2D design map: an old-school CAD style editor for the airport layout.
#pragma once
#include "airport.h"
#include "landside.h"
#include "raylib.h"
#include "touchui.h"
#include "tutorial.h"
#include <string>
#include <vector>

enum class Tool { Select, Runway, Taxiway, TaxiPath, Apron, Stand, Terminal, FreeZone, Road, VehiclePark, Tower };

struct Sel {
    EntType type = EntType::None;
    int id = -1;
    bool valid() const { return type != EntType::None; }
};

// Result of snapping a cursor position.
// Tools of the terminal-interior mode.
// Room = give a wall-enclosed space a use, Link = say which stands a gate serves.
// Plan = join an area to the floor's own outline, or cut one out of it (upper floors).
enum class TTool { Select, Secured, Intl, Wall, Item, Jetway, Room, Plan };

struct TSel {
    int kind = 0;  // 0 none, 1 zone, 2 wall, 3 item, 4 the outline of the floor
    int id = -1;
};

struct Snap {
    Vec2 p;
    int kind = 0;  // 0 none, 1 grid, 2 vertex, 3 runway centreline, 4 stand entry, 5 path node, 6 on path, 7 angle, 8 extension
    Anchor anchor; // filled when the point attaches to something a taxi path can anchor to
    // a taxi path from point A meeting the middle of another path: where each kind of join
    // would meet it (1 square, 2 middle, 3 at 45 deg, 4 at 30 deg) and which one was taken
    int join = 0;
    Vec2 jc[5];
    bool jcOk[5] = {false, false, false, false, false};
};
const char* joinName(int j);

enum GripKind { G_VERTEX, G_MID, G_MOVE, G_WIDTH, G_LENGTH, G_ROTATE };

struct Grip {
    Vec2 pos;
    int kind = G_VERTEX;
    int index = 0;
};

class Sim;
class CadEditor {
public:
    friend class DemoPlayer;
    enum class Result { Stay, Menu, View3D, Operations, Finance, Staff, Save, Load };

    void open(Airport* airport);
    // The operations: the cash the editor shows, and what may be built with it (nullptr = no money).
    void setSim(Sim* s) { sim = s; navSim = s; }
    void say1(const std::string& s);         // a line for the command area
    void joinStands();                       // LINKSTANDS: a taxi path for every stand that has none
    Result frame();  // update + draw, call between BeginDrawing/EndDrawing

    bool dirty = false;

    // Starts a click-by-click tutorial: 1 builds a small airport (cad_tutorial.cpp), 2 a full one
    // with two runways, a three-floor terminal and remote stands (cad_tutorial2.cpp).
    void startTutorial(int which = 1);
    // The tutorial has reached the step that goes on in the 3D view (tutorial 2): it ends here.
    bool tutWants3D();
    void endTutorial() { tutStep = -1; }

    // Used by the screenshot/self-test mode.
    void debugSelect(EntType t, int index);
    void debugView(Vec2 centre, float pxPerMetre);

    bool touchDragAt(Vector2 px) const;   // touch: does a finger there grab something to drag?
private:
    Airport* ap = nullptr;
    const Sim* sim = nullptr;
    Sim* navSim = nullptr;                   // (the bar at the top: the cash, open and closed)
    Rectangle linkBtn{};                     // JOIN THE STANDS, in the design guide

    // view
    Vec2 cam{0, 0};
    float zoom = 0.4f;  // pixels per metre
    bool needFit = true;
    Rectangle canvas{}, side{}, topbar{}, cmdbar{};

    // settings
    Tool tool = Tool::Select;
    Tool lastTool = Tool::Select;
    bool rectMode = true;
    bool gridOn = true, snapOn = true, osnapOn = true, helpOn = false;
    int angleStep = 0;     // 0 = free, 90 or 45 = lock new segments to global angles
    bool trackOn = true;   // snap to the extension / perpendicular of the previous segment
    std::vector<Vec2> trackDirs;
    int joinMode = 0;      // taxi path meeting the middle of another: 0 free (the choices pull), 1 square, 2 middle, 3 45 deg, 4 30 deg

    // terminal-interior mode (termId >= 0 while a terminal's floors are being edited)
    int termId = -1;
    int floorIdx = 0;
    TTool ttool = TTool::Select;
    ItemType itemType = ItemType::Gate;
    float itemRot = 0;
    TSel tsel;
    int jetGate = -1;
    bool planCut = false;    // TTool::Plan: cut the area out instead of adding it
    bool dragRefused = false;   // this drag led somewhere it cannot go, and that was said
    float snapStep = 5;
    float rwyWidth = 45, pathWidth = 23, roadWidth = 8;
    int vparkKind = VP_GSE;  // kind given to the next vehicle park
    int freeType = FK_PLAIN;   // what the next free zone is: plain ground, a car park, a station ... (landside.h)
    void pickFreeKind(int kind);               // the tool for it, and what it does
    bool freeKindTiles(float& y, int active, int* picked);   // their pictures in the side panel; true = one was clicked
    int wallKind = 0;        // terminal mode: 0 = wall, 1 = conveyor belt, 2 = queue line
    TZoneType roomType = TZoneType::Office;  // use given by the ROOM tool
    bool guideOn = true;     // step-by-step design guide panel (F2)
    void drawGuide();
    // HINTS (cad_hints.cpp, F10): the rules of what is being built - the tool in hand or the selected
    // thing - in a panel over the map (phones: the RULES sheet, and the first live line under the
    // prompt). Live lines are worked out for what is being drawn now (this width takes code E, the
    // runway beside is 400 m away ...); the others are the rules the game plays by.
    struct Hint {
        std::string text;
        Color c;
        bool live;
    };
    bool hintsOn = true;
    Rectangle hintRect{};    // where the panel was drawn (it takes the mouse clicks there)
    std::vector<Hint> hints(std::string* title = nullptr) const;
    void drawHints();
    void drawWingCorridor(); // the wing room beside a taxi path being drawn or selected
    void phoneHintsPage();
    float snapOuter = 5;     // airport-map snap step, restored when leaving the terminal interior
    int palCat = IC_CHECKIN; // open group of the terminal OBJECTS palette
    Rectangle palRect{}, tutRect{};  // floating panels over the canvas (they swallow mouse clicks)
    void drawPalette();

    // tutorial (cad_tutorial.cpp, cad_tutorial2.cpp)
    int tutStep = -1, tutShown = -1;  // -1 = tutorial off
    int tutWhich = 1;
    std::vector<TutStep> tutSteps() { return tutWhich == 2 ? tutSteps2() : tutSteps1(); }
    std::vector<TutStep> tutSteps1();
    std::vector<TutStep> tutSteps2();
    void tutUpdate();
    void tutView(Vec2 mn, Vec2 mx);
    void drawTutorialMarks();
    void drawTutorial();
    char standCode = 'C';
    float lastStandRot = kPi / 2;
    int standAngle = 15;          // with snap on, a stand's heading goes in steps of this (deg)...
    mutable std::string rotWhy;   // ...unless it locks to a terminal / apron edge or a nearby stand: what it locked to
    bool standRow = false;        // the STAND tool lays out a whole row: noses on a line, then the side
    float rowGap = 3;             // metres left between the stands of a row
    bool layerVis[4] = {true, true, true, true};

    // drawing-in-progress
    std::vector<Vec2> pend;
    Anchor pendStart;

    // selection + grips
    Sel sel;
    std::vector<Grip> grips;
    int hotGrip = -1;
    bool dragging = false, dragMoved = false;
    Grip dragGrip;
    Vec2 dragStart;
    Vector2 dragStartPx{};
    Airport dragBase;

    // navigation
    bool panning = false, rDown = false, rMoved = false;
    bool touchPan = false;   // touch screens: a finger dragged from empty map moves the view
    Vector2 rStart{}, lastMouse{};

    // command line + property editing
    std::string cmdBuf;
    std::vector<std::string> log;
    std::string editKey, editBuf;
    bool editCommit = false;
    float propY = 0;

    std::vector<Airport> undoStack, redoStack;

    // per-frame
    Vec2 mouseWorld;
    bool mouseInCanvas = false;
    Snap curSnap;
    Result result = Result::Stay;

    // Phones and tablets (cad_touch.cpp): a screen of big buttons - a bar of commands at the top, a bar
    // of what can be done now at the bottom, sheets that slide in at the right (tools, options, the
    // selection's properties, terminal objects, help) - and an AIM in the middle of the map: the map
    // is dragged under it, and PLACE puts the next point there; a selection or one of its points
    // follows it while the map is dragged (MOVE / POINTS), until OK or CANCEL.
    enum { SH_NONE, SH_TOOLS, SH_OPTIONS, SH_PROPS, SH_OBJECTS, SH_HELP, SH_HINTS, SH_COUNT };
    int sheet = SH_NONE;
    tui::Sheet sheets[SH_COUNT];
    bool carrying = false;       // the selection, or one of its points, follows the aim
    int carryGrip = -1;          // which point (its index in grips); -1 = the whole thing
    bool gliding = false;        // the view slides to put glideTo under the aim
    Vec2 glideTo{};
    bool carryGlide = false;     // the view slides to the point to carry: it follows the aim after that
    float infoBottom = 0;        // the lower edge of the instructions band over the map
    bool tapInCanvas = false;    // this frame's finger is on the map, not on a button
    bool escTaken = false;       // the Back button closed a sheet: it cancels nothing else
    bool kbForEdit = false, kbCmd = false;   // the keyboard is up for a value / for a command
    std::string editLabel;
    bool tutOpen = true;         // the tutorial card shows its text
    int sayCount = 0;            // messages so far, and when the last one came
    double sayTime = -100;
    bool phone() const;
    Result phoneFrame();
    void phoneLayout();
    void phoneInput();
    void phoneTap(Vector2 m);
    void phoneTopBar();
    void phoneBottomBar();
    void phoneInfo();
    void phoneSheet();
    void phoneToolsPage();
    void phoneObjectsPage();
    void phoneHelpPage();
    void phoneOptionsExtra();
    void phoneAim();
    void phoneZoom();
    void phoneTutorial();
    void phoneEditBar();
    void openSheet(int page);
    void carryStart(int grip);
    void carryEnd(bool keep);
    Vec2 selCentre() const;
    bool canFinish() const;
    std::string phonePrompt() const;
    bool phoneField(const char* label, std::string& val, const char* key);
    void phoneInfoLine(const char* text, Color c);
    bool phonePropButton(const char* label);
    int phonePropButtons(const std::vector<std::string>& labels, int active);
    bool phoneSideItem(float& y, const char* label, bool active, Color tc);
    void updateSnap();   // curSnap for the cursor (the aim on a phone) and the tracking directions

    // helpers
    void layout();
    Vector2 w2s(Vec2 w) const;
    Vec2 s2w(Vector2 s) const;
    void say(const char* fmt, ...);
    void pushUndo();
    void undo();
    void redo();
    void setTool(Tool t);
    void zoomExtents();
    bool visible(EntType t) const { return layerVis[(int)zoneOf(t)]; }
    bool isSel(EntType t, int id) const { return sel.type == t && sel.id == id; }
    std::string newName(EntType t) const;

    Snap snapPoint(Vec2 raw, bool pathMode, const Vec2* orthoBase, Sel exclude) const;
    Sel pick(Vec2 w) const;
    std::vector<Sel> pickAll(Vec2 w) const;
    void buildGrips();
    int gripAt(Vector2 px) const;
    void applyDrag(Vec2 w);
    float standRotFromMouse(Vec2 centre, int excludeId = -1) const;
    // A stand heading (nose angle, radians) snapped: square to / along the nearest terminal or apron
    // edge, or the same as a stand nearby, when close to one; else to standAngle steps (snap on).
    float snapStandRot(Vec2 centre, float a, int excludeId = -1) const;
    // The stands a row would get: noses on the line a-b, parked on the side of `sidePt`.
    // ok[i] = false where one would lie outside the aprons or on a stand that is there.
    std::vector<Stand> rowStands(Vec2 a, Vec2 b, Vec2 sidePt, std::vector<bool>& ok) const;
    Vec2 rowEnd(Vec2 a, Vec2 raw) const;           // the second point of a row: its direction and length snapped
    void createRow(Vec2 a, Vec2 b, Vec2 sidePt);
    int copyStand(int standId, int dir, bool fill); // copies beside it (dir +1 left, -1 right); fill = to the apron's end
    bool standClash(const Stand& s, int ignoreId) const;
    void addStandNamed(Stand s);                    // names it after its apron and adds it (no undo, no resolve)
    void setStandLength(Stand& s, float length);   // keeps the front edge where it is; the code follows the size

    // input
    void handleKeyboard();
    void handleCanvasMouse();
    void beginSelectPress();
    void onCanvasClick(const Snap& s);
    void onEnter();
    void onCancel();
    void onNumber(float v);
    void execCommand(std::string s);
    void deleteSelection();
    void createArea(std::vector<Vec2> pts);
    void createStand(Vec2 centre, float rot);
    void finishPath(const Anchor& endAnchor);
    std::string promptText() const;

    // drawing
    void drawGrid();
    void drawEntities();
    void drawPoly(const PolyArea& p, EntType t);
    void drawRunwayShape(Vec2 a, Vec2 b, float width, Color c, bool selected, const char* name);
    void drawStandShape(const Stand& s, Color c, bool selected, bool label);
    // dir: 0 = both-way arrows, 1 = start->end, 2 = end->start, 3 = no arrows
    void drawPathShape(const std::vector<Vec2>& pts, float width, Color c, bool selected, int dir = 3);
    void drawPending();
    void drawGrips();
    void drawOverlays();
    void drawCrosshair();
    void drawTopBar();
    void drawSide();
    void drawProps();
    void drawCmd();
    void drawHelp();
    bool field(const char* label, std::string& val, const char* key);
    void infoLine(const char* text, Color c);
    bool propButton(const char* label);
    int propButtons(const std::vector<std::string>& labels, int active = -1);   // a row of small buttons: the one clicked, or -1
    void pathCodeLines(float width, int pathId);   // the size codes a taxi path's width takes, and what its stands need
    void drawSnapMarker(const std::string& readout);
    void drawJetways();
    void drawSettingsItems(float& y);
    bool sideItem(float& y, const char* label, bool active, Color tc);

    // terminal-interior mode (cad_terminal.cpp)
    PolyArea* term();
    const PolyArea* term() const;
    Floor* curFloor();
    const Floor* curFloor() const;
    void enterTerminal(int id);
    void leaveTerminal();
    void setTTool(TTool t, ItemType it = ItemType::Gate);
    TSel termPick(Vec2 w) const;
    void termBuildGrips();
    void termSelectPress();
    void termClick(const Snap& s);
    void termEnter();
    void termCancel();
    void termDelete();
    void termApplyDrag(Vec2 w);
    void termCreateZone(std::vector<Vec2> pts);
    void termFinishWall();
    void termCreatePlan(std::vector<Vec2> pts);  // joins the area to the floor's outline / cuts it out
    void termResetPlan();                        // the floor gets the ground floor's outline again
    bool refuseUnder(const std::string& what, const std::string& floor);   // says that it cannot lie under that floor (floor "" = it does not)
    void pavePaths(int pathId);                  // PAVE: taxiways under a taxi path (-1: under all) where it runs over grass
    void termLinkStand(int gateId, int standId);  // gate of this floor <-> stand: bridge, walk or bus
    void termMoveLinkEnds(const TermItem& before, const TermItem& now);   // the other ends of a stair follow it
    void linkFloors();                           // LINKFLOORS: every stair / escalator / lift gets its missing other end
    void longerStands(float m, bool all = false);   // STANDS+ [m]: the selected stand, else all, m metres longer at the tail
    void autoLinkGates();                        // AUTOGATES: free jetway gates to the stand in front, gates named after their stands
    void gateKitCmd(bool all);                   // GATEKIT / GATEKITS: the standard desks, queue lines and seats of a gate
    bool termRotate(float step);                 // turns the armed / selected object; false = nothing to turn
    // Puts a door / checkpoint into the nearest interior wall. autoFace: security faces the secured side.
    bool termSnapOpening(TermItem& it, bool autoFace) const;
    void drawTermNav(int pass);                  // 0 = rooms (under the walls), 1 = lines, gate links, problems
public:
    void debugTerminal(int floor, Vec2 centre, float pxPerMetre, int selItem = -1);
    void debugPlace(int rotDeg);
    void debugHelp() { helpOn = true; }
    // Screenshots: the STAND tool armed; row = laying a row with these points clicked so far, the
    // cursor at `mouse`.
    void debugStandTool(bool row, std::vector<Vec2> clicked, Vec2 mouse) {
        setTool(Tool::Stand);
        standRow = row;
        pend = clicked;
        dbgMouse = true;
        dbgMouseAt = mouse;
    }
    void debugPathTool(Vec2 from, Vec2 mouse, int join) {
        setTool(Tool::TaxiPath);
        pend = {from};
        pendStart = {};
        joinMode = join;
        dbgMouse = true;
        dbgMouseAt = mouse;
    }
    // Any airport-map tool (Tool as a number) with the clicks so far and a fixed cursor.
    void debugTool(int t, std::vector<Vec2> clicked, Vec2 mouse) {
        setTool((Tool)t);
        pend = clicked;
        pendStart = {};
        dbgMouse = true;
        dbgMouseAt = mouse;
    }
    void debugFinish() { onEnter(); }              // Enter: what is being drawn is finished
    void debugRulesSheet() { sheet = SH_HINTS; }   // phones: the RULES sheet open
    // tests: a typed command, and what it said
    std::string debugCommand(const std::string& c) { execCommand(c); return log.empty() ? std::string() : log.back(); }
    float debugPathWidth() const { return pathWidth; }   // the width the next taxi path gets
    bool dbgMouse = false;   // screenshots: the cursor is taken to stand at dbgMouseAt
    Vec2 dbgMouseAt{0, 0};
private:
    bool termCommand(const std::string& cmd, const std::string& arg);
    std::string termPrompt() const;
    void drawTerminalMode();
    void drawTermSide();
    void drawTermProps();
};
