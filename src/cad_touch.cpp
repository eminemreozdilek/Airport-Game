// cad_touch.cpp - the design map on a phone or a tablet.
//
// A screen of its own, made for fingers (see cad.h, "Phones and tablets"):
//   - the top bar: MENU, the tool (TOOLS sheet), UNDO, REDO, FIT, 3D, SAVE, KEYS, OPTIONS, HELP;
//   - the bottom bar: what can be done now - while drawing PLACE, FINISH, BACK, the tool's settings;
//     with something selected MOVE, POINTS, INFO, DELETE; while moving OK and CANCEL;
//   - an AIM in the middle of the map: one finger drags the map under it, two fingers pinch to zoom
//     (the aim stays on its spot). PLACE puts the next point where the aim is (snapped as with the
//     mouse). A tap on the map brings that spot under the aim - or, with SELECT, picks what is there.
//   - MOVE / POINTS: the selection, or one of its corners and handles, follows the aim while the
//     map is dragged; OK keeps it, CANCEL puts it back. < and > go to the next point.
//   - sheets at the right edge, one finger scrolls them: TOOLS, OPTIONS, INFO (the properties: the
//     same fields as on a big screen, a tap on a value opens the keyboard), OBJECTS, HELP.
// Nothing here is drawn on a big screen: CadEditor::frame() comes here only when mobileOn().
#include "cad.h"
#include "mobile.h"
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstring>

Color itemColor(ItemType t);    // cad_terminal.cpp
Color roomColor(TZoneType t);

namespace {
float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// (as in cad.cpp)
bool isAreaTool(Tool t) {
    return t == Tool::Taxiway || t == Tool::Apron || t == Tool::Terminal || t == Tool::FreeZone || t == Tool::VehiclePark || t == Tool::Tower;
}
EntType toolEnt(Tool t) {
    switch (t) {
        case Tool::Runway: return EntType::Runway;
        case Tool::Taxiway: return EntType::Taxiway;
        case Tool::TaxiPath: return EntType::TaxiPath;
        case Tool::Apron: return EntType::Apron;
        case Tool::Stand: return EntType::Stand;
        case Tool::Terminal: return EntType::Terminal;
        case Tool::FreeZone: return EntType::FreeZone;
        case Tool::Road: return EntType::Road;
        case Tool::VehiclePark: return EntType::VehiclePark;
        case Tool::Tower: return EntType::Tower;
        default: return EntType::None;
    }
}
const char* toolName(Tool t) { return t == Tool::Select ? "SELECT" : typeName(toolEnt(t)); }

// "  SECURED ZONE:" -> "SECURED ZONE": the big screen's menu rows, as button labels
std::string buttonLabel(const char* s) {
    std::string l = s;
    while (!l.empty() && l[0] == ' ') l.erase(0, 1);
    while (!l.empty() && (l.back() == ':' || l.back() == ' ')) l.pop_back();
    return l;
}

const char* gripName(int kind) {
    switch (kind) {
        case G_VERTEX: return "A CORNER";
        case G_MID: return "A NEW CORNER";
        case G_WIDTH: return "THE WIDTH";
        case G_LENGTH: return "THE LENGTH";
        case G_ROTATE: return "THE HEADING";
        default: return "IT";
    }
}
}  // namespace

bool CadEditor::phone() const { return mobileOn(); }

void CadEditor::openSheet(int page) { sheet = sheet == page ? SH_NONE : page; }

// ---------------------------------------------------------------- layout

void CadEditor::phoneLayout() {
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    float T = tui::unit(), g = tui::pad();
    float barH = T + 2 * g;
    topbar = {0, 0, W, barH};
    cmdbar = {0, H - barH, W, barH};   // (the bottom bar)
    float sw = W > H ? std::min(W * 0.46f, T * 7.5f) : W;
    bool open = sheet != SH_NONE;
    side = {W - sw, barH, sw, H - 2 * barH};
    canvas = {0, barH, open && W > H ? W - sw : W, H - 2 * barH};
}

CadEditor::Result CadEditor::phoneFrame() {
    result = Result::Stay;
    helpOn = false;   // (help is a sheet here)
    phoneLayout();
    if (needFit) { zoomExtents(); needFit = false; }
    if (termId >= 0 && !term()) leaveTerminal();
    Vector2 m = GetMousePosition();
    uiCanvas(canvas, true);   // one finger dragged on the map moves it
    tapInCanvas = CheckCollisionPointRec(m, canvas) && !tui::over(m) && !(sheet != SH_NONE && CheckCollisionPointRec(m, side));
    mouseInCanvas = true;     // the aim is always on the map
    palRect = tutRect = {};

    // Back: closes the keyboard, a sheet, a move - then it cancels as Esc does
    escTaken = false;
    if (IsKeyPressed(KEY_ESCAPE) && editKey.empty()) {
        if (mobileKeyboardOn()) { mobileKeyboard(false); kbCmd = false; escTaken = true; }
        else if (sheet != SH_NONE) { sheet = SH_NONE; escTaken = true; }
        else if (carrying) { carryEnd(false); escTaken = true; }
    }
    handleKeyboard();
    phoneInput();
    tutUpdate();

    ClearBackground(BLACK);
    BeginScissorMode((int)canvas.x, (int)canvas.y, (int)canvas.width, (int)canvas.height);
    drawGrid();
    drawEntities();
    if (termId >= 0) drawTerminalMode();
    else { drawWingCorridor(); drawPending(); }
    drawGrips();
    drawOverlays();
    if (tutStep >= 0) drawTutorialMarks();
    else if (guideOn) drawGuide();
    phoneAim();
    EndScissorMode();
    phoneInfo();
    phoneZoom();
    if (tutStep >= 0) phoneTutorial();
    phoneTopBar();
    phoneBottomBar();
    if (sheet != SH_NONE) phoneSheet();
    phoneEditBar();
    if (result != Result::Stay) {
        if (carrying) carryEnd(true);
        mobileKeyboard(false);
        kbCmd = kbForEdit = false;
        editKey.clear();
    }
    return result;
}

// ---------------------------------------------------------------- input

void CadEditor::phoneInput() {
    Vector2 m = GetMousePosition();
    if (gliding) {   // a tap: the view slides until that spot is under the aim
        Vec2 d = glideTo - cam;
        if (len(d) * zoom < 1.0f) { cam = glideTo; gliding = false; carryGlide = false; }
        else cam += d * std::min(1.0f, GetFrameTime() * 12.0f);
    }
    // one finger dragged on the map (the touch layer's middle button), or two fingers: the map moves under the aim
    if (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) && tapInCanvas) { panning = true; gliding = carryGlide = false; }
    if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) panning = false;
    if (panning) {
        cam.x -= (m.x - lastMouse.x) / zoom;
        cam.y += (m.y - lastMouse.y) / zoom;
    }
    // pinch: the zoom keeps the aim on its spot
    float wheel = GetMouseWheelMove();
    if (wheel != 0 && (panning || tapInCanvas)) zoom = clampf(zoom * powf(1.18f, wheel), 0.01f, 60.0f);
    lastMouse = m;

    mouseWorld = cam;   // everything is placed at the aim
    if (dbgMouse) mouseWorld = dbgMouseAt;
    updateSnap();
    if (carrying && !carryGlide) applyDrag(mouseWorld);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && tapInCanvas) phoneTap(m);
    buildGrips();
    hotGrip = carrying ? carryGrip : -1;
}

void CadEditor::phoneTap(Vector2 m) {
    Vec2 w = s2w(m);
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    if (carrying || !selecting) {   // the spot comes under the aim (what is carried comes with it)
        glideTo = w;
        gliding = true;
        return;
    }
    // SELECT: a handle of what is selected (when the handles are far enough apart for a finger to tell
    // them apart - else POINTS and < > reach them), else what is under the finger
    buildGrips();
    bool apart = true;
    for (size_t i = 0; i < grips.size() && apart; i++)
        for (size_t j = i + 1; j < grips.size(); j++)
            if (Vector2 a = w2s(grips[i].pos), b = w2s(grips[j].pos); hypotf(a.x - b.x, a.y - b.y) < mobileFinger() * 0.8f) { apart = false; break; }
    int g = apart ? gripAt(m) : -1;
    if (g >= 0) { carryStart(g); return; }
    if (termId >= 0) tsel = termPick(w);
    else {
        // a finger covers several things: a tap again on what is selected takes the next one under it
        std::vector<Sel> hits = pickAll(w);
        Sel next = hits.empty() ? Sel{} : hits[0];
        for (size_t i = 0; i < hits.size(); i++)
            if (hits.size() > 1 && hits[i].type == sel.type && hits[i].id == sel.id) { next = hits[(i + 1) % hits.size()]; break; }
        sel = next;
        if (hits.size() > 1) say(TextFormat("%d THINGS ARE UNDER YOUR FINGER HERE - TAP AGAIN FOR THE NEXT ONE", (int)hits.size()));
    }
    buildGrips();
}

Vec2 CadEditor::selCentre() const {
    if (termId < 0) {
        switch (sel.type) {
            case EntType::Runway:
                if (const Runway* r = ap->findRunway(sel.id)) return (r->a + r->b) * 0.5f;
                break;
            case EntType::Stand:
                if (const Stand* s = ap->findStand(sel.id)) return s->pos;
                break;
            case EntType::TaxiPath:
            case EntType::Road: {
                const TaxiPath* p = sel.type == EntType::Road ? ap->findRoad(sel.id) : ap->findPath(sel.id);
                if (p && p->pts.size() >= 2) {
                    size_t i = (p->pts.size() - 1) / 2;
                    return (p->pts[i] + p->pts[i + 1]) * 0.5f;
                }
                break;
            }
            default:
                if (const PolyArea* a = ap->findPoly(sel.type, sel.id)) return polyCentroid(a->pts);
                break;
        }
    }
    if (grips.empty()) return cam;
    Vec2 c{0, 0};
    for (auto& g : grips) c += g.pos;
    return c * (1.0f / grips.size());
}

void CadEditor::carryStart(int g) {
    buildGrips();
    if (termId >= 0 ? !tsel.kind : !sel.valid()) return;
    if (carrying) carryEnd(true);
    buildGrips();
    dragBase = *ap;
    if (g >= 0 && g < (int)grips.size()) dragGrip = grips[g];
    else { g = -1; dragGrip = {selCentre(), G_MOVE, -1}; }
    dragStart = dragGrip.pos;
    carrying = true;
    carryGrip = g;
    dragging = dragMoved = true;
    glideTo = dragGrip.pos;   // the view slides to it first: from then on it follows the aim
    gliding = carryGlide = true;
}

void CadEditor::carryEnd(bool keep) {
    if (!carrying) return;
    if (keep) {
        undoStack.push_back(dragBase);
        if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
        redoStack.clear();
        dirty = true;
        ap->resolve();
    } else {
        *ap = dragBase;
    }
    carrying = carryGlide = false;
    dragging = dragMoved = false;
    carryGrip = -1;
    buildGrips();
}

bool CadEditor::canFinish() const {
    if (termId >= 0) return pend.size() >= 2;
    if (isAreaTool(tool)) return !rectMode && pend.size() >= 3;
    if (tool == Tool::TaxiPath || tool == Tool::Road) return pend.size() >= 2;
    return false;
}

// ---------------------------------------------------------------- the map's own marks

void CadEditor::phoneAim() {
    Vector2 c = {canvas.x + canvas.width * 0.5f, canvas.y + canvas.height * 0.5f};
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    if (selecting && !carrying) {   // nothing is placed: only a small mark where the middle is
        float a = mobileMM(1.5f);
        DrawLineEx({c.x - a, c.y}, {c.x + a, c.y}, 2, Fade(WHITE, 0.35f));
        DrawLineEx({c.x, c.y - a}, {c.x, c.y + a}, 2, Fade(WHITE, 0.35f));
        return;
    }
    float r = mobileMM(3.0f), gap = mobileMM(1.2f), arm = mobileMM(7.0f);
    Color col = carrying ? Color{255, 150, 30, 255} : WHITE;
    for (int pass = 0; pass < 2; pass++) {
        float w = pass == 0 ? 6.0f : 2.5f;
        Color k = pass == 0 ? Color{0, 0, 0, 200} : col;
        DrawRing(c, r - w * 0.5f, r + w * 0.5f, 0, 360, 40, k);
        DrawLineEx({c.x - arm, c.y}, {c.x - gap, c.y}, w, k);
        DrawLineEx({c.x + gap, c.y}, {c.x + arm, c.y}, w, k);
        DrawLineEx({c.x, c.y - arm}, {c.x, c.y - gap}, w, k);
        DrawLineEx({c.x, c.y + gap}, {c.x, c.y + arm}, w, k);
    }
    // where the point really goes (snapped), when that is not exactly the middle
    Vector2 s = w2s(curSnap.p);
    if (!carrying && fabsf(s.x - c.x) + fabsf(s.y - c.y) > 2) {
        DrawLineEx(c, s, 2, Fade(cDosYel, 0.8f));
        DrawCircleV(s, mobileMM(0.8f), cDosYel);
    }
}

void CadEditor::phoneZoom() {
    float T = tui::unit(), g = tui::pad();
    float x = canvas.x + canvas.width - T - 2 * g, y = canvas.y + canvas.height * 0.5f - T - g;
    if (tui::button({x, y, T, T}, "+")) zoom = clampf(zoom * 1.5f, 0.01f, 60.0f);
    if (tui::button({x, y + T + 2 * g, T, T}, "-")) zoom = clampf(zoom / 1.5f, 0.01f, 60.0f);
}

// ---------------------------------------------------------------- what to do now, in words

std::string CadEditor::phonePrompt() const {
    if (carrying) {
        std::string what = carryGrip < 0 ? "THE WHOLE THING" : gripName(dragGrip.kind);
        return "MOVING " + what + ": DRAG THE MAP - IT FOLLOWS THE CROSS.   OK = KEEP IT THERE, CANCEL = PUT IT BACK";
    }
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    if (selecting) {
        if (termId < 0 && sel.valid()) {
            std::string name;
            if (const Runway* r = ap->findRunway(sel.id); r && sel.type == EntType::Runway) name = r->name;
            else if (const Stand* s = ap->findStand(sel.id); s && sel.type == EntType::Stand) name = s->name;
            else if (const TaxiPath* p = ap->findPath(sel.id); p && sel.type == EntType::TaxiPath) name = p->name;
            else if (const TaxiPath* q = ap->findRoad(sel.id); q && sel.type == EntType::Road) name = q->name;
            else if (sel.type != EntType::Runway && sel.type != EntType::Stand && sel.type != EntType::TaxiPath && sel.type != EntType::Road)
                if (const PolyArea* a = ap->findPoly(sel.type, sel.id)) name = a->name;
            return std::string(typeName(sel.type)) + " " + name + " SELECTED:  MOVE IT, POINTS = ITS CORNERS AND HANDLES, INFO = SIZES AND SETTINGS";
        }
        if (termId >= 0 && tsel.kind) return "SELECTED:  MOVE IT, POINTS = ITS CORNERS, INFO = ITS SETTINGS, DELETE";
        if (termId >= 0) return "INSIDE THE TERMINAL:  TAP SOMETHING TO CHANGE IT - OR TOOLS: WALLS, ROOMS, DESKS, GATES ...";
        return "TAP SOMETHING ON THE MAP TO CHANGE IT  -  OR TOOLS TO DRAW: RUNWAY, APRON, STAND, TAXI PATH ...";
    }
    std::string s = promptText();
    size_t k = s.find("  [");
    if (k != std::string::npos) s = s.substr(0, k);
    while (!s.empty() && (s.back() == ':' || s.back() == ' ')) s.pop_back();
    for (const char* w : {"Specify ", "specify "}) {
        size_t p;
        while ((p = s.find(w)) != std::string::npos) s.erase(p, strlen(w));
    }
    for (const char* w : {"Click ", "click "}) {
        size_t p;
        while ((p = s.find(w)) != std::string::npos) s.replace(p, strlen(w), "aim at ");
    }
    return s + "   ->  PUT THE CROSS THERE, PRESS PLACE";
}

void CadEditor::phoneInfo() {
    float g = tui::pad(), px = tui::smallPx() * 1.05f, mpx = tui::smallPx() * 0.92f;
    float w = canvas.width - 4 * g - tui::unit() * 1.2f;
    std::vector<std::string> a = tui::wrap(phonePrompt(), px, w);
    if (a.size() > 2) a.resize(2);
    std::vector<std::string> b;
    if (!log.empty() && GetTime() - sayTime < 7.0) {
        b = tui::wrap(log.back(), mpx, w);
        if (b.size() > 2) b.resize(2);
    }
    // the rule that matters for what is under the cross now (RULES shows them all)
    std::vector<std::string> hl;
    Color hc = cDosCyan;
    if (hintsOn && !carrying) {
        // a warning if there is one, else the first live line
        const Hint* pick = nullptr;
        std::vector<Hint> hs = hints();
        for (auto& o : hs) {
            if (!o.live) continue;
            bool warn = o.c.r == cWarn.r && o.c.g == cWarn.g && o.c.b == cWarn.b;
            if (!pick || warn) pick = &o;
            if (warn) break;
        }
        if (pick) {
            hl = tui::wrap("> " + pick->text, mpx, w);
            hc = pick->c;
        }
        if (hl.size() > 2) hl.resize(2);
    }
    float h = 2 * g + a.size() * px * 1.25f + (b.size() + hl.size()) * mpx * 1.25f;
    Rectangle r = {canvas.x, canvas.y, canvas.width, h};
    DrawRectangleRec(r, Fade(BLACK, 0.75f));
    tui::block(r);
    float y = r.y + g;
    for (auto& l : a) { tui::text(l.c_str(), r.x + 2 * g, y, px, cDosYel); y += px * 1.25f; }
    for (auto& l : hl) { tui::text(l.c_str(), r.x + 2 * g, y, mpx, hc); y += mpx * 1.25f; }
    for (auto& l : b) { tui::text(l.c_str(), r.x + 2 * g, y, mpx, cDosGray); y += mpx * 1.25f; }
    infoBottom = r.y + h;
}

// ---------------------------------------------------------------- the bars

void CadEditor::phoneTopBar() {
    float W = topbar.width, T = tui::unit(), g = tui::pad();
    DrawRectangleRec(topbar, cDosBlue);
    DrawLineEx({0, topbar.height}, {W, topbar.height}, 2, cDosCyan);
    struct B { std::string label, sub; float w; int id; bool on; };
    enum { MENU, TOOLS, FLOOR, UNDO, REDO, FIT, V3D, SAVE, KEYS, OPTS, HELP };
    std::vector<B> bs;
    bs.push_back({"MENU", "", 1, MENU, false});
    std::string tl;
    if (termId >= 0) {
        static const char* tn[] = {"SELECT", "SECURED ZONE", "INTL ZONE", "WALL", "OBJECT", "JETWAY", "ROOM", "FLOOR AREA"};
        tl = tn[(int)ttool];
        if (ttool == TTool::Wall) tl = wallKind == WK_QUEUE ? "QUEUE LINE" : wallKind == WK_CONVEYOR ? "CONVEYOR" : "WALL";
        if (ttool == TTool::Plan) tl = planCut ? "CUT AREA" : "ADD AREA";
        if (ttool == TTool::Item) tl = itemName(itemType);
    } else {
        tl = tool == Tool::Select ? "SELECT" : toolName(tool);
        if (tool == Tool::Stand && standRow) tl = "STAND ROW";
    }
    bs.push_back({tl, "TOOLS", 2.2f, TOOLS, sheet == SH_TOOLS});
    if (termId >= 0)
        if (const PolyArea* t = term()) {
            int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
            bs.push_back({TextFormat("FLOOR %d", fi), t->floors.empty() ? "" : t->floors[fi].label, 1.4f, FLOOR, false});
        }
    bs.push_back({"UNDO", "", 1, UNDO, false});
    bs.push_back({"REDO", "", 1, REDO, false});
    bs.push_back({"FIT", "ALL", 1, FIT, false});
    bs.push_back({"3D", "VIEW", 1, V3D, false});
    bs.push_back({"SAVE", dirty ? "NOT SAVED" : "", 1.2f, SAVE, false});
    bs.push_back({"KEYS", "", 1, KEYS, kbCmd});
    bs.push_back({"OPTIONS", "", 1.4f, OPTS, sheet == SH_OPTIONS});
    bs.push_back({"HELP", "", 1, HELP, sheet == SH_HELP});
    float sum = 0;
    for (auto& b : bs) sum += b.w;
    float uw = std::min(T * 1.6f, (W - g * (bs.size() + 1)) / sum);
    float x = g;
    for (auto& b : bs) {
        Rectangle r = {x, g, uw * b.w, T};
        x += r.width + g;
        if (!tui::button(r, b.label.c_str(), b.on ? tui::On : tui::Normal, b.sub.c_str())) continue;
        switch (b.id) {
            case MENU: result = Result::Menu; break;
            case TOOLS: openSheet(SH_TOOLS); break;
            case FLOOR: sheet = SH_TOOLS; break;
            case UNDO: if (carrying) carryEnd(false); else undo(); break;
            case REDO: if (!carrying) redo(); break;
            case FIT: zoomExtents(); gliding = false; break;
            case V3D: result = Result::View3D; break;
            case SAVE: if (carrying) carryEnd(true); result = Result::Save; break;
            case KEYS:
                kbCmd = !kbCmd;
                mobileKeyboard(kbCmd);
                break;
            case OPTS: openSheet(SH_OPTIONS); break;
            case HELP: openSheet(SH_HELP); break;
        }
    }
}

void CadEditor::phoneBottomBar() {
    float W = cmdbar.width, T = tui::unit(), g = tui::pad();
    DrawRectangleRec(cmdbar, cDosBlue);
    DrawLineEx({0, cmdbar.y}, {W, cmdbar.y}, 2, cDosCyan);
    // the buttons: some at the left, the main ones at the right (under the thumb)
    enum {
        PLACE, FINISH, BACKPT, STOP, SHAPE, STANDKIND, STANDOPTS, WIDTH, TURNITEM, OBJECTS, NEXTGATE,
        DESELECT, DEL, INFO, TURNL, TURNR, INSIDE, POINTS, MOVE, PREV, NEXT, REMOVEPT, CANCEL, OK, TOOLS, AIRPORT, JOIN, RULES
    };
    struct B { std::string label, sub; int style; int id; float w; bool right; };
    std::vector<B> bs;
    auto add = [&](const std::string& l, const std::string& s, int style, int id, float w, bool right) { bs.push_back({l, s, style, id, w, right}); };
    bool inTerm = termId >= 0;
    bool selecting = inTerm ? ttool == TTool::Select : tool == Tool::Select;
    // the points one can go through with < and >: corners and handles (not the + that add a corner)
    std::vector<int> pts;
    for (int i = 0; i < (int)grips.size(); i++) if (grips[i].kind != G_MID) pts.push_back(i);
    std::string widthText;
    bool hasRules = !carrying && hintsOn && !hints().empty();

    if (carrying) {
        if (carryGrip >= 0 && pts.size() > 1) {
            add("<", "POINT", tui::Normal, PREV, 0.8f, false);
            add(">", "POINT", tui::Normal, NEXT, 0.8f, false);
        }
        int corners = 0;
        for (auto& gr : grips) corners += gr.kind == G_VERTEX;
        bool line = sel.type == EntType::TaxiPath || sel.type == EntType::Road;
        bool canRemove = sel.type != EntType::Runway && sel.type != EntType::Stand && corners > (line ? 2 : 3);
        if (!inTerm && carryGrip >= 0 && dragGrip.kind == G_VERTEX && canRemove) add("REMOVE", "THIS CORNER", tui::Normal, REMOVEPT, 1.3f, false);
        add("CANCEL", "PUT IT BACK", tui::Danger, CANCEL, 1.3f, true);
        add("OK", "KEEP IT THERE", tui::Accent, OK, 1.8f, true);
    } else if (!selecting) {
        add("STOP", "THIS TOOL", tui::Normal, STOP, 1, false);
        if (!pend.empty()) add("BACK", "LAST POINT", tui::Normal, BACKPT, 1, false);
        if (hasRules) add("RULES", "HINTS", sheet == SH_HINTS ? tui::On : tui::Normal, RULES, 1, false);
        bool zoneTool = inTerm && (ttool == TTool::Secured || ttool == TTool::Intl || ttool == TTool::Plan);
        if ((!inTerm && isAreaTool(tool)) || zoneTool) add(rectMode ? "RECTANGLE" : "POLYGON", "SHAPE (CHANGE)", tui::Normal, SHAPE, 1.5f, false);
        if (!inTerm && tool == Tool::Stand) {
            add(standRow ? "A ROW" : "ONE STAND", "(CHANGE)", tui::Normal, STANDKIND, 1.3f, false);
            add(TextFormat("CODE %c", standCode), "SIZE, ANGLE ...", tui::Normal, STANDOPTS, 1.4f, false);
        }
        if (!inTerm && (tool == Tool::Runway || tool == Tool::TaxiPath || tool == Tool::Road)) {
            float wv = tool == Tool::Runway ? rwyWidth : tool == Tool::TaxiPath ? pathWidth : roadWidth;
            char wc = codeForTaxiWidth(wv);
            widthText = tool == Tool::TaxiPath ? TextFormat("CODE %c  %.4g m", wc ? wc : '-', wv) : TextFormat("WIDTH %.0f m", wv);
            add("", "", tui::Normal, WIDTH, 2.6f, false);
        }
        if (!inTerm && tool == Tool::TaxiPath && !pend.empty())
            add(TextFormat("JOIN %s", joinName(joinMode)), "MIDDLE OF A PATH", tui::Normal, JOIN, 1.6f, false);
        if (inTerm && ttool == TTool::Item) {
            add("TURN", "90 DEG", tui::Normal, TURNITEM, 1, false);
            add("OBJECTS", "OTHER ONE", tui::Normal, OBJECTS, 1.3f, false);
        }
        if (canFinish()) add("FINISH", "", tui::Normal, FINISH, 1.3f, true);
        add("PLACE", "AT THE CROSS", tui::Accent, PLACE, 2.0f, true);
    } else if (inTerm ? tsel.kind != 0 : sel.valid()) {
        add("DONE", "UNSELECT", tui::Normal, DESELECT, 1.1f, false);
        add("DELETE", "", tui::Danger, DEL, 1.1f, false);
        add("INFO", "SIZES, NAME ...", tui::Normal, INFO, 1.3f, false);
        if (hasRules) add("RULES", "HINTS", sheet == SH_HINTS ? tui::On : tui::Normal, RULES, 1, false);
        if (!inTerm && sel.type == EntType::Stand) {
            add("TURN", "LEFT", tui::Normal, TURNL, 1, false);
            add("TURN", "RIGHT", tui::Normal, TURNR, 1, false);
        }
        if (inTerm && tsel.kind == 3) add("TURN", "90 DEG", tui::Normal, TURNITEM, 1, false);
        if (!inTerm && sel.type == EntType::Terminal) add("INSIDE", "FLOORS, ROOMS", tui::Normal, INSIDE, 1.4f, true);
        if (!pts.empty()) add("POINTS", "CORNERS, HANDLES", tui::Normal, POINTS, 1.6f, true);
        add("MOVE", "ALL OF IT", tui::Accent, MOVE, 1.6f, true);
    } else {
        if (inTerm) add("< AIRPORT", "LEAVE THE INSIDE", tui::Normal, AIRPORT, 1.8f, false);
        add("TOOLS", "DRAW SOMETHING", tui::Accent, TOOLS, 2.0f, true);
    }

    float sum = 0;
    for (auto& b : bs) sum += b.w;
    float uw = std::min(T * 1.7f, (W - g * (bs.size() + 2)) / std::max(1.0f, sum));
    float xl = g, xr = W - g;
    for (auto& b : bs) if (b.right) xr -= uw * b.w + g;
    xr += g;
    for (auto& b : bs) {
        float w = uw * b.w;
        Rectangle r;
        if (b.right) { r = {xr, cmdbar.y + g, w, T}; xr += w + g; }
        else { r = {xl, cmdbar.y + g, w, T}; xl += w + g; }
        bool hit = false;
        int d = 0;
        if (b.id == WIDTH) d = tui::stepper(r, widthText.c_str());
        else hit = tui::button(r, b.label.c_str(), b.style, b.sub.c_str());
        if (d) {
            float& v = tool == Tool::Runway ? rwyWidth : tool == Tool::TaxiPath ? pathWidth : roadWidth;
            float step = tool == Tool::Runway ? 5 : 1;
            float lo = tool == Tool::Runway ? 10 : tool == Tool::TaxiPath ? 5 : 3, hi = tool == Tool::Runway ? 120 : tool == Tool::TaxiPath ? 80 : 30;
            if (tool == Tool::TaxiPath) {   // a taxi path steps from one size code's width to the next
                float to = v;
                for (char c = 'A'; c <= 'F'; c++) {
                    float w = taxiWidthNeed(c);
                    if (d > 0 && w > v + 0.01f) { to = w; break; }
                    if (d < 0 && w < v - 0.01f) to = w;
                }
                v = to;
            } else v = clampf(v + d * step, lo, hi);
        }
        if (!hit) continue;
        auto goPoint = [&](int dir) {   // the next corner or handle
            int at = 0;
            for (int i = 0; i < (int)pts.size(); i++) if (pts[i] == carryGrip) at = i;
            int next = pts[(at + dir + (int)pts.size()) % (int)pts.size()];
            Grip want = grips[next];
            carryEnd(true);
            buildGrips();
            for (int i = 0; i < (int)grips.size(); i++)
                if (grips[i].kind == want.kind && grips[i].index == want.index) { carryStart(i); return; }
        };
        switch (b.id) {
            case PLACE:
                if (inTerm) termClick(curSnap);
                else onCanvasClick(curSnap);
                break;
            case FINISH: onEnter(); break;
            case BACKPT: if (!pend.empty()) { pend.pop_back(); say("Last point removed."); } break;
            case STOP:
                if (inTerm) setTTool(TTool::Select);
                else setTool(Tool::Select);
                break;
            case SHAPE: rectMode = !rectMode; pend.clear(); break;
            case JOIN:
                joinMode = (joinMode + 1) % 5;
                say(joinMode == 0 ? "JOIN FREE: SQUARE, MIDDLE, 45 AND 30 DEG POINTS PULL THE CROSS WHEN IT IS ON A PATH"
                                  : "JOIN %s: ON A PATH THE CROSS JUMPS TO THE %s POINT", joinName(joinMode), joinName(joinMode));
                break;
            case STANDKIND: standRow = !standRow; pend.clear(); break;
            case STANDOPTS: openSheet(SH_PROPS); break;
            case TURNITEM: termRotate(kPi * 0.5f); break;
            case OBJECTS: openSheet(SH_OBJECTS); break;
            case DESELECT: sel = {}; tsel = {}; break;
            case DEL: deleteSelection(); break;
            case INFO: openSheet(SH_PROPS); break;
            case TURNL:
            case TURNR:
                if (Stand* s = ap->findStand(sel.id)) {
                    pushUndo();
                    s = ap->findStand(sel.id);
                    s->rot += rad((float)standAngle) * (b.id == TURNL ? 1.0f : -1.0f);
                    lastStandRot = s->rot;
                    ap->resolve();
                    say("STAND %s: heading %.0f", s->name.c_str(), s->heading());
                }
                break;
            case INSIDE: enterTerminal(sel.id); break;
            case POINTS: if (!pts.empty()) carryStart(pts[0]); break;
            case MOVE: carryStart(-1); break;
            case PREV: goPoint(-1); break;
            case NEXT: goPoint(1); break;
            case REMOVEPT: {
                int gi = carryGrip;
                carryEnd(false);
                buildGrips();
                hotGrip = gi;
                deleteSelection();
                hotGrip = -1;
                break;
            }
            case CANCEL: carryEnd(false); break;
            case OK: carryEnd(true); break;
            case TOOLS: sheet = SH_TOOLS; break;
            case AIRPORT: leaveTerminal(); break;
            case RULES: openSheet(SH_HINTS); break;
        }
    }
    if (selecting && !carrying && !(inTerm ? tsel.kind != 0 : sel.valid())) {   // a word on what to do, beside the buttons
        const char* t = "TAP A THING ON THE MAP TO CHANGE IT";
        float px = tui::smallPx();
        tui::text(t, xl + g, cmdbar.y + (cmdbar.height - px) * 0.5f, tui::fitPx(t, px, W * 0.5f), cDosGray);
    }
}

// ---------------------------------------------------------------- the sheets

void CadEditor::phoneSheet() {
    int page = sheet;
    tui::Sheet& s = sheets[page];
    tui::sheetBegin(s, side);
    float T = tui::unit(), g = tui::pad(), rowH = T * 0.85f;
    static const char* titles[] = {"", "TOOLS", "OPTIONS", "INFO", "OBJECTS", "HELP", "RULES"};
    const char* title = titles[page];
    std::string hintTitle;
    if (page == SH_HINTS) {
        hints(&hintTitle);
        if (!hintTitle.empty()) { hintTitle += ": RULES"; title = hintTitle.c_str(); }
    }
    if (page == SH_PROPS && tool == Tool::Stand && termId < 0) title = "NEXT STAND";
    if (page == SH_TOOLS && termId >= 0) title = "INSIDE THE TERMINAL";
    float px = tui::textPx();
    tui::text(title, s.x, s.y + (rowH - px) * 0.5f, px, cDosYel);
    bool close = tui::button({s.x + s.w - T * 1.7f, s.y, T * 1.7f, rowH}, "CLOSE");
    s.y += rowH + 2 * g;

    Rectangle keep = side;
    side = {s.x, s.r.y, s.w, s.r.height};
    propY = s.y;
    TTool tt = ttool;
    int wk = wallKind, tid = termId;
    switch (page) {
        case SH_TOOLS:
            if (termId >= 0) {
                drawTermSide();
                propY = s.y;
                if (sheet == SH_TOOLS && (ttool != tt || wallKind != wk || termId != tid)) sheet = SH_NONE;   // a tool was picked
            } else phoneToolsPage();
            break;
        case SH_OPTIONS: {
            float y = propY;
            drawSettingsItems(y);
            propY = y;
            phoneOptionsExtra();
            break;
        }
        case SH_PROPS:
            if (termId >= 0) drawTermProps();
            else drawProps();
            break;
        case SH_OBJECTS: phoneObjectsPage(); break;
        case SH_HELP: phoneHelpPage(); break;
        case SH_HINTS: phoneHintsPage(); break;
    }
    s.y = propY;
    side = keep;
    tui::sheetEnd(s);
    if (close && sheet == page) sheet = SH_NONE;
}

void CadEditor::phoneToolsPage() {
    struct TI { const char* name; const char* sub; Tool t; int row; };
    static const TI items[] = {
        {"SELECT / EDIT", "CHANGE WHAT IS THERE", Tool::Select, -1},
        {"RUNWAY", "2 HEAD POINTS", Tool::Runway, -1},
        {"TAXIWAY", "AN AREA AIRCRAFT CROSS", Tool::Taxiway, -1},
        {"TAXI PATH", "THE LINES THEY FOLLOW", Tool::TaxiPath, -1},
        {"APRON", "WHERE AIRCRAFT PARK", Tool::Apron, -1},
        {"STAND", "ONE PARKING PLACE", Tool::Stand, 0},
        {"STAND ROW", "MANY IN A LINE", Tool::Stand, 1},
        {"SERVICE ROAD", "FOR THE VEHICLES", Tool::Road, -1},
        {"VEHICLE PARK", "OR A FUEL DEPOT", Tool::VehiclePark, -1},
        {"TERMINAL", "THE BUILDING", Tool::Terminal, -1},
        {"FREE ZONE", "PLAIN GROUND", Tool::FreeZone, -1},
        {"ATC TOWER", "SEES THE RUNWAYS", Tool::Tower, -1},
    };
    float T = tui::unit(), g = tui::pad();
    float w = (side.width - g) * 0.5f, h = T * 1.15f;
    int n = (int)(sizeof items / sizeof items[0]);
    for (int i = 0; i < n; i++) {
        const TI& it = items[i];
        Rectangle r = {side.x + (i % 2) * (w + g), propY, w, h};
        bool on = tool == it.t && (it.row < 0 || (it.row == 1) == standRow);
        Color c = it.t == Tool::Select ? WHITE : typeColor(toolEnt(it.t));
        if (tui::button(r, it.name, on ? tui::On : tui::Normal, it.sub, on ? BLANK : c)) {
            setTool(it.t);
            if (it.t == Tool::FreeZone) freeType = FK_PLAIN;
            if (it.row >= 0) standRow = it.row == 1;
            if (it.t == Tool::Stand && standRow) say("STAND ROW: PLACE both ends of the line the noses stand on, then the side the aircraft park on.");
            else if (it.t != Tool::Select) say("%s", toolName(it.t));
            sheet = SH_NONE;
        }
        if (i % 2 == 1 || i == n - 1) propY += h + g;
    }
    int k = -1;   // how passengers get here: car parks, stations
    if (freeKindTiles(propY, tool == Tool::FreeZone ? freeType : -1, &k)) { pickFreeKind(k); sheet = SH_NONE; }
}

void CadEditor::phoneOptionsExtra() {
    float T = tui::unit(), g = tui::pad(), h = T * 0.85f;
    propY += g * 2;
    for (Zone z : {Zone::Runway, Zone::Apron, Zone::Terminal, Zone::Free}) {
        bool& vis = layerVis[(int)z];
        if (phoneSideItem(propY, TextFormat("%s LAYER: %s", zoneName(z), vis ? "SHOWN" : "HIDDEN"), false, zoneColor(z))) vis = !vis;
    }
    propY += g * 2;
    auto stepRow = [&](const char* label, const char* value) {
        float px = tui::smallPx();
        tui::text(label, side.x, propY + (h - px) * 0.5f, tui::fitPx(label, px, side.width * 0.45f), cDosCyan);
        int d = tui::stepper({side.x + side.width * 0.47f, propY, side.width * 0.53f, h}, value);
        propY += h + g;
        return d;
    };
    if (int d = stepRow("BUTTON SIZE", TextFormat("%d %%", (int)roundf(mobileButtonScale() * 100)))) mobileSetButtonScale(mobileButtonScale() + d * 0.1f);
    if (int d = stepRow("MAP LETTERING", TextFormat("%.1f", U))) mobileSetU(U + d * 0.1f);
    propY += g * 2;
    if (phoneSideItem(propY, "LOAD A SAVED GAME", false, WHITE)) result = Result::Load;
    if (phoneSideItem(propY, "MAIN MENU", false, WHITE)) result = Result::Menu;
}

void CadEditor::phoneObjectsPage() {
    float T = tui::unit(), g = tui::pad(), h = T * 0.95f;
    auto chip = [&](Rectangle r, Color c) {
        float k = h * 0.36f;
        Rectangle q = {r.x + g * 2, r.y + (r.height - k) * 0.5f, k, k};
        DrawRectangleRec(q, Fade(c, 0.6f));
        DrawRectangleLinesEx(q, 2, c);
    };
    for (int c = 0; c < IC_COUNT; c++) {
        bool any = false;   // groups whose objects all became rooms are not shown
        for (int i = 0; i < (int)ItemType::Count; i++)
            if (itemCat((ItemType)i) == c && !itemLegacy((ItemType)i)) any = true;
        if (!any) continue;
        if (phoneSideItem(propY, TextFormat("%s %s", c == palCat ? "-" : "+", itemCatName(c)), false, c == palCat ? WHITE : cDosCyan))
            palCat = palCat == c ? -1 : c;
        if (c != palCat) continue;
        for (int i = 0; i < (int)ItemType::Count; i++) {
            ItemType ty = (ItemType)i;
            if (itemCat(ty) != c || itemLegacy(ty)) continue;
            float w, d;
            itemSize(ty, w, d);
            Rectangle r = {side.x + T * 0.3f, propY, side.width - T * 0.3f, h};
            bool on = ttool == TTool::Item && itemType == ty;
            if (tui::button(r, itemName(ty), on ? tui::On : tui::Normal, TextFormat("%g x %g m", w, d))) {
                setTTool(TTool::Item, ty);
                if (itemOnWall(ty)) say("%s: put the cross near the outer wall, PLACE - it snaps into the wall.", itemName(ty));
                else if (itemOpening(ty)) say("%s: put the cross on an interior wall, PLACE - it makes the opening. TURN turns it round.", itemName(ty));
                else say("%s (%g x %g m): put the cross on the floor, PLACE (it keeps placing). TURN turns it 90 deg.", itemName(ty), w, d);
                sheet = SH_NONE;
            }
            chip(r, itemColor(ty));
            propY += h + g;
        }
    }
    // rooms are not objects: a space closed by walls is given a use
    bool open = palCat == IC_COUNT;
    if (phoneSideItem(propY, TextFormat("%s ROOMS (A USE FOR A WALLED SPACE)", open ? "-" : "+"), false, open ? WHITE : cDosCyan)) palCat = open ? -1 : IC_COUNT;
    if (open)
        for (int i = (int)TZoneType::Office; i < (int)TZoneType::Count; i++) {
            TZoneType ty = (TZoneType)i;
            Rectangle r = {side.x + T * 0.3f, propY, side.width - T * 0.3f, h};
            bool on = ttool == TTool::Room && roomType == ty;
            const char* rt = roomRent(ty) > 0 ? TextFormat("RENT %g / m2", roomRent(ty)) : "OWN USE";
            if (tui::button(r, roomName(ty), on ? tui::On : tui::Normal, rt)) {
                setTTool(TTool::Room);
                roomType = ty;
                say("%s: put the cross inside a room closed by walls (with a DOOR), PLACE.", roomName(ty));
                sheet = SH_NONE;
            }
            chip(r, roomColor(ty));
            propY += h + g;
        }
}

void CadEditor::phoneHelpPage() {
    static const char* lines[] = {
        "THE MAP: drag one finger to move it. Pinch with two fingers to zoom, or + and -. FIT shows everything.",
        "THE CROSS in the middle of the map is where things go. Drag the map until the cross is on the spot (a tap on the map slides that spot under the cross), then press PLACE.",
        "The cross snaps like a mouse would: to the grid, to corners, runway centrelines, stand entrances and paths. A yellow dot shows where the point really goes.",
        "DRAWING: pick a TOOL, PLACE each point. FINISH ends a polygon, a taxi path or a road. BACK takes the last point away. STOP leaves the tool.",
        "CHANGING: with SELECT, tap a thing. MOVE: it follows the cross while you drag the map. POINTS: its corners and handles (size, heading) one after the other - < and > go to the next one. OK keeps it, CANCEL puts it back.",
        "INFO: the selection's sizes, name and settings. Tap a value to type a new one (OK or ENTER). Stands: CODE A-F, copies beside it (+1 LEFT / RIGHT, FILL ROW).",
        "AN AIRPORT: a RUNWAY (two head points); APRONS beside it; STANDS on the aprons (one by one or a STAND ROW); TAXI PATHS from the runway to the stand entrances; a TERMINAL; SERVICE ROADS and a VEHICLE PARK for the ground vehicles; an ATC TOWER that sees every runway end.",
        "THE TERMINAL: select it, INSIDE. Each floor gets zones (SECURED, INTL), WALLS, ROOMS, and OBJECTS (check-in, security, gates, seats ...). JETWAY joins a gate to a stand.",
        "3D: the live airport. Open it there; the offices are there too (operations, finance, staff).",
        "KEYS: the keyboard, for commands like SNAP 2, CODE E, STANDANGLE 30, ROW, LINKFLOORS.",
        "The BACK button of the phone closes the keyboard or a sheet, and cancels.",
    };
    float px = tui::smallPx(), g = tui::pad();
    for (auto* l : lines) {
        bool first = true;
        for (auto& w : tui::wrap(l, px, side.width)) {
            // the words before the first ':' are the heading of the paragraph
            size_t k = first ? w.find(':') : std::string::npos;
            if (k != std::string::npos) {
                std::string head = w.substr(0, k + 1);
                tui::text(head.c_str(), side.x, propY, px, cDosYel);
                tui::text(w.c_str() + k + 1, side.x + txtPxW(head.c_str(), px), propY, px, WHITE);
            } else tui::text(w.c_str(), side.x, propY, px, WHITE);
            first = false;
            propY += px * 1.3f;
        }
        propY += g * 3;
    }
}

// ---------------------------------------------------------------- rows of the sheets (the big screen's panel widgets)

bool CadEditor::phoneField(const char* label, std::string& val, const char* key) {
    float T = tui::unit(), g = tui::pad(), h = T * 0.85f, px = tui::smallPx();
    float lw = side.width * 0.46f;
    float lpx = tui::fitPx(label, px, lw - g);
    tui::text(label, side.x, propY + (h - lpx) * 0.5f, lpx, cDosCyan);
    Rectangle vr = {side.x + lw, propY, side.width - lw, h};
    bool committed = false;
    if (key) {
        if (editKey == key) {
            DrawRectangleRec(vr, BLACK);
            DrawRectangleLinesEx(vr, 3, cDosYel);
            bool blink = fmod(GetTime(), 1.0) < 0.5;
            tui::textCentred((editBuf + (blink ? "_" : " ")).c_str(), vr, tui::textPx(), cDosYel);
            if (editCommit) { val = editBuf; committed = true; editKey.clear(); editCommit = false; }
        } else if (tui::button(vr, val.c_str(), tui::Normal, nullptr, WHITE)) {
            editKey = key;
            editBuf = val;
            editLabel = label;
            kbForEdit = true;
            kbCmd = false;
            mobileKeyboard(true);
        }
    } else {
        DrawRectangleRec(vr, Color{0, 0, 60, 200});
        tui::textCentred(val.c_str(), vr, px, cDosGray);
    }
    propY += h + g;
    return committed;
}

void CadEditor::phoneInfoLine(const char* text, Color c) {
    float px = tui::smallPx() * 0.95f;
    for (auto& l : tui::wrap(text, px, side.width)) {
        tui::text(l.c_str(), side.x, propY, px, c);
        propY += px * 1.3f;
    }
    propY += tui::pad();
}

bool CadEditor::phonePropButton(const char* label) {
    float T = tui::unit(), h = T * 0.85f;
    bool hit = tui::button({side.x, propY, side.width, h}, label);
    propY += h + tui::pad();
    return hit;
}

int CadEditor::phonePropButtons(const std::vector<std::string>& labels, int active) {
    float T = tui::unit(), h = T * 0.85f;
    int hit = tui::segments({side.x, propY, side.width, h}, labels, active);
    propY += h + tui::pad();
    return hit;
}

bool CadEditor::phoneSideItem(float& y, const char* label, bool active, Color tc) {
    float T = tui::unit(), h = T * 0.85f;
    std::string l = buttonLabel(label);
    bool hit = tui::button({side.x, y, side.width, h}, l.c_str(), active ? tui::On : tui::Normal, nullptr, active ? BLANK : tc);
    y += h + tui::pad();
    return hit;
}

// ---------------------------------------------------------------- typing

void CadEditor::phoneEditBar() {
    if (kbForEdit && editKey.empty()) { mobileKeyboard(false); kbForEdit = false; }   // typed in (or Back)
    if (!editKey.empty() && !mobileKeyboardOn()) { editKey.clear(); kbForEdit = false; }   // HIDE: never mind
    if (kbCmd && !mobileKeyboardOn()) kbCmd = false;
    bool editing = !editKey.empty();
    if (!editing && !kbCmd) return;
    float W = (float)GetScreenWidth(), T = tui::unit(), g = tui::pad();
    float top = mobileKeyboardTop();
    Rectangle bar = {0, top - T - 2 * g, W, T + 2 * g};
    tui::panel(bar, Color{0, 0, 60, 250});
    tui::block(bar);
    std::string label = editing ? editLabel : std::string("COMMAND");
    bool blink = fmod(GetTime(), 1.0) < 0.5;
    std::string val = (editing ? editBuf : cmdBuf) + (blink ? "_" : " ");
    float px = tui::textPx();
    float lw = std::min(W * 0.3f, txtPxW(label.c_str(), px) + 4 * g);
    tui::text(label.c_str(), g * 2, bar.y + (bar.height - px) * 0.5f, tui::fitPx(label.c_str(), px, lw - 2 * g), cDosCyan);
    float bw = T * 1.8f;
    Rectangle box = {lw, bar.y + g, W - lw - 2 * bw - 4 * g, T};
    DrawRectangleRec(box, BLACK);
    DrawRectangleLinesEx(box, 3, cDosYel);
    tui::text(val.c_str(), box.x + 2 * g, box.y + (T - px) * 0.5f, tui::fitPx(val.c_str(), px, box.width - 4 * g), cDosYel);
    if (tui::button({W - 2 * bw - 2 * g, bar.y + g, bw, T}, "CANCEL", tui::Danger)) {
        if (editing) editKey.clear();
        else cmdBuf.clear();
        mobileKeyboard(false);
        kbCmd = kbForEdit = false;
    }
    if (tui::button({W - bw - g, bar.y + g, bw, T}, "OK", tui::Accent)) {
        if (editing) editCommit = true;
        else {
            if (!cmdBuf.empty()) { std::string c = cmdBuf; cmdBuf.clear(); execCommand(c); }
            mobileKeyboard(false);
            kbCmd = false;
        }
    }
}

// ---------------------------------------------------------------- the tutorial

void CadEditor::phoneTutorial() {
    std::vector<TutStep> st = tutSteps();
    if (tutStep < 0 || tutStep >= (int)st.size()) return;
    const TutStep& s = st[tutStep];
    float T = tui::unit(), g = tui::pad(), px = tui::smallPx() * 0.85f;
    // at the left, clear of the aim in the middle
    float w = std::min(canvas.width * 0.5f - mobileMM(9.0f), mobileMM(85.0f));
    float x = canvas.x + 2 * g, y = infoBottom + 2 * g;
    std::vector<std::string> body;
    bool open = tutOpen && sheet == SH_NONE;   // (folded while a sheet is open: the map is narrow then)
    if (open) {
        std::string all;
        for (auto& l : s.text) all += (all.empty() ? "" : " ") + l;
        body = tui::wrap(all, px, w - 4 * g);
        if (tutStep < 3)
            for (auto& l : tui::wrap("ON A PHONE: \"click\" = put the cross on the blinking mark (AIM AT THE MARK slides it there) and PLACE; with SELECT a tap picks a thing.", px, w - 4 * g))
                body.push_back("@" + l);
        if (tutShown == tutStep && s.armed && !s.armed()) body.push_back("!TOOL IS NOT ACTIVE - PRESS RE-ARM");
    }
    float hh = T * 0.85f;
    float h = hh + g + body.size() * px * 1.28f + (open ? hh + 3 * g : 0) + 2 * g;
    Rectangle card = {x, y, w, h};
    tui::panel(card, Color{0, 0, 140, 240});
    tui::block(card);
    if (tui::button({x + g, y + g, w - 2 * g, hh}, TextFormat("TUTORIAL %d / %d:  %s", tutStep + 1, (int)st.size(), s.title), tui::Flat,
                    tutOpen ? "TAP TO FOLD" : "TAP TO OPEN"))
        tutOpen = !tutOpen;
    float ty = y + g + hh + g;
    for (auto& l : body) {
        Color c = WHITE;
        std::string t = l;
        if (!t.empty() && t[0] == '@') { c = cDosCyan; t.erase(0, 1); }
        if (!t.empty() && t[0] == '!') { c = cWarn; t.erase(0, 1); }
        tui::text(t.c_str(), x + 2 * g, ty, px, c);
        ty += px * 1.28f;
    }
    if (!open) return;
    ty += g;
    int n = (int)s.marks.size();
    int base = s.progress ? s.progress() : 0;
    int cur = std::min(base + (int)pend.size(), n - 1);
    if (termId >= 0 && ttool == TTool::Jetway) cur = std::min(base + (jetGate < 0 ? 0 : 1), n - 1);
    bool last = tutStep + 1 >= (int)st.size();
    float bw = (w - 5 * g) / 4;
    if (n > 0 && cur >= 0) {
        if (tui::button({x + g, ty, bw * 1.6f, hh}, "AIM AT", tui::Accent, TextFormat("THE MARK %d", cur + 1))) {
            glideTo = s.marks[cur];
            gliding = true;
        }
    }
    float bx = x + g + bw * 1.6f + g;
    if (tui::button({bx, ty, bw * 0.8f, hh}, "RE-ARM", tui::Normal)) tutShown = -1;
    bx += bw * 0.8f + g;
    if (tui::button({bx, ty, bw * 0.8f, hh}, last ? "FINISH" : "SKIP", tui::Normal)) tutStep++;
    bx += bw * 0.8f + g;
    if (!last && tui::button({bx, ty, bw * 0.8f, hh}, "CLOSE", tui::Normal)) { tutStep = -1; say("Tutorial closed. Type TUTORIAL (KEYS) to start it again."); }
}
