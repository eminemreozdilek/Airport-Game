// cad_terminal.cpp - terminal-interior mode of the design map.
// The terminal polygon drawn on the airport map is the outside boundary. In this mode each
// floor gets its passenger zones (Free = everything not zoned, Secured, International inside
// Secured), walls, gates and service points, and gates are linked to stands with jetways.
// Walls are what really stops people; rooms (office, WC, shop, cafe ...) are spaces closed by
// walls that are given a use; queue lines say where a line forms. The walking grid (termnav)
// checks the design: closed rooms, leaks into the secured zone, gates that cannot be reached.
#include "cad.h"
#include "sim.h"
#include "termnav.h"
#include "ui.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

static const float kPickPx = 8.0f;
constexpr Color cZoneFree = {60, 255, 90, 255};
constexpr Color cZoneSecured = {255, 200, 40, 255};
constexpr Color cZoneIntl = {205, 90, 255, 255};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static std::string num(float v, int dec = 1) {
    char b[32];
    snprintf(b, sizeof b, "%.*f", dec, v);
    return b;
}

static void centredText(const char* s, float cx, float cy, Color c) {
    txt(s, cx - txtW(s) * 0.5f, cy - 5.0f * U, c);
}

static void dashLine(Vector2 a, Vector2 b, float dash, float gap, Color c, float th) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float L = sqrtf(dx * dx + dy * dy);
    if (L < 1) return;
    if (L / (dash + gap) > 1500) { DrawLineEx(a, b, th, c); return; }
    dx /= L; dy /= L;
    for (float s = 0; s < L; s += dash + gap) {
        float e = fminf(L, s + dash);
        DrawLineEx({a.x + dx * s, a.y + dy * s}, {a.x + dx * e, a.y + dy * e}, th, c);
    }
}

// Neon colour of an object on the floor plan, by palette group.
Color itemColor(ItemType t) {   // (cad_touch.cpp too)
    switch (itemCat(t)) {
        case IC_ACCESS: return cZoneFree;
        case IC_CHECKIN: return cDosYel;
        case IC_SECURITY: return cStand;
        case IC_GATES: return cRunway;
        case IC_BAGGAGE: return cFree;
        case IC_SEATING: return Color{120, 200, 255, 255};
        case IC_SHOPS: return Color{255, 120, 200, 255};
        case IC_SERVICES: return Color{200, 200, 220, 255};
        default: return Color{150, 170, 255, 255};
    }
}

static Color zoneColor(TZoneType t) { return t == TZoneType::Intl ? cZoneIntl : cZoneSecured; }

// The headline of a design problem: what is wrong, without the why and the advice.
static std::string issueHeadline(const std::string& text) {
    std::string s = text;
    size_t cut = s.find(':');
    if (cut != std::string::npos && cut < 12 && s.find(':', cut + 1) != std::string::npos) cut = s.find(':', cut + 1);   // "CAFE: NO DOOR"
    if (cut == std::string::npos && s.size() > 30) cut = s.find(' ', 24);
    return cut == std::string::npos ? s : s.substr(0, cut);
}

// Labels on the plan that would cover one another: the later one is left out.
static bool labelFree(std::vector<Rectangle>& taken, Rectangle r) {
    for (auto& o : taken) if (CheckCollisionRecs(o, r)) return false;
    taken.push_back(r);
    return true;
}

constexpr Color cQueue = {190, 255, 90, 255};

// The room colour of the 3D view, pushed to full brightness for the black plan.
Color roomColor(TZoneType t) {   // (cad_touch.cpp too)
    unsigned char r, g, b;
    roomRGB(t, r, g, b);
    float m = 255.0f / (float)std::max(std::max((int)r, (int)g), std::max((int)b, 1));
    return Color{(unsigned char)(r * m), (unsigned char)(g * m), (unsigned char)(b * m), 255};
}

static const char* wallKindName(int k) { return k == WK_CONVEYOR ? "CONVEYOR BELT" : k == WK_QUEUE ? "QUEUE LINE" : "WALL"; }

template <class V> static auto byId(V& v, int id) -> decltype(&v[0]) {
    for (auto& e : v) if (e.id == id) return &e;
    return nullptr;
}

// ---------------------------------------------------------------- state

PolyArea* CadEditor::term() { return termId >= 0 ? ap->findPoly(EntType::Terminal, termId) : nullptr; }
const PolyArea* CadEditor::term() const { return termId >= 0 ? ap->findPoly(EntType::Terminal, termId) : nullptr; }

Floor* CadEditor::curFloor() {
    PolyArea* t = term();
    if (!t || t->floors.empty()) return nullptr;
    int i = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    return &t->floors[i];
}

const Floor* CadEditor::curFloor() const {
    const PolyArea* t = term();
    if (!t || t->floors.empty()) return nullptr;
    int i = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    return &t->floors[i];
}

void CadEditor::enterTerminal(int id) {
    PolyArea* t = ap->findPoly(EntType::Terminal, id);
    if (!t || t->pts.empty()) return;
    if (t->floors.empty()) {
        Floor f;
        f.label = "GROUND";
        f.height = 6;
        t->floors.push_back(f);
        ap->resolve();
        dirty = true;
    }
    tool = Tool::Select;
    sel = {};
    pend.clear();
    termId = id;
    floorIdx = 0;
    ttool = TTool::Select;
    tsel = {};
    jetGate = -1;
    dragging = false;
    snapOuter = snapStep;
    snapStep = 1;  // furniture needs a finer grid than the airfield

    Vec2 mn = t->pts[0], mx = mn;
    for (auto& p : t->pts) {
        mn.x = fminf(mn.x, p.x); mn.y = fminf(mn.y, p.y);
        mx.x = fmaxf(mx.x, p.x); mx.y = fmaxf(mx.y, p.y);
    }
    cam = (mn + mx) * 0.5f;
    zoom = fminf(canvas.width / (fmaxf(mx.x - mn.x, 20.0f) * 1.45f), canvas.height / (fmaxf(mx.y - mn.y, 20.0f) * 1.7f));
    say("TERMINAL %s interior. The red outline is the outside boundary; everything not zoned is the FREE zone.", t->name.c_str());
    if (phone()) say("Zones name the areas, WALLS keep people out. Objects (desks, seats, shops ...): TOOLS - OBJECTS, then PLACE at the cross; TURN turns it.");
    else say("Zones name the areas, WALLS keep people out. Objects: pick from the palette, click to place. R (or right-click) turns an object, Shift+R by 15 deg. Esc = back.");
}

void CadEditor::debugTerminal(int floor, Vec2 centre, float pxPerMetre, int selItem) {
    if (ap->terminals.empty()) return;
    int tid = ap->terminals[0].id;   // the terminal around the centre, else the first one
    for (const PolyArea& t : ap->terminals)
        if (pointInPoly(centre, t.pts)) { tid = t.id; break; }
    enterTerminal(tid);
    floorIdx = floor;
    cam = centre;
    zoom = pxPerMetre;
    needFit = false;
    guideOn = false;
    if (Floor* f = curFloor()) {
        if (selItem >= 0 && selItem < (int)f->items.size()) tsel = {3, f->items[selItem].id};
        else if (selItem <= -2 && -selItem - 2 < (int)f->zones.size()) tsel = {1, f->zones[-selItem - 2].id};
    }
}

// Screenshots: the item tool armed with a gate desk turned rotDeg, the cursor on the middle of the view.
void CadEditor::debugPlace(int rotDeg) {
    ttool = TTool::Item;
    itemType = ItemType::GateDesk;
    itemRot = rad((float)rotDeg);
    dbgMouse = true;
    dbgMouseAt = cam;
}

void CadEditor::leaveTerminal() {
    if (termId >= 0) snapStep = snapOuter;
    termId = -1;
    tsel = {};
    jetGate = -1;
    ttool = TTool::Select;
    pend.clear();
    dragging = false;
    sel = {};
    say("Back on the airport map.");
}

void CadEditor::setTTool(TTool t, ItemType it) {
    ttool = t;
    itemType = it;
    pend.clear();
    tsel = {};
    jetGate = -1;
    dragging = false;
}

// ---------------------------------------------------------------- picking / editing

TSel CadEditor::termPick(Vec2 w) const {
    const Floor* f = curFloor();
    if (!f) return {};
    float tol = kPickPx * U / zoom;
    for (auto& it : f->items) {
        Vec2 c[4];
        it.corners(c);
        std::vector<Vec2> q(c, c + 4);
        if (insideOrOn(w, q, tol)) return {3, it.id};
    }
    for (auto& wl : f->walls)
        for (size_t i = 0; i + 1 < wl.pts.size(); i++)
            if (distPointSeg(w, wl.pts[i], wl.pts[i + 1]) <= tol) return {2, wl.id};
    for (auto& z : f->zones) {
        size_t n = z.pts.size();
        if (isRoom(z.type)) {   // a room is picked at its marker or anywhere inside it (below)
            if (n && dist(w, z.pts[0]) <= tol * 1.6f) return {1, z.id};
            continue;
        }
        for (size_t i = 0; i < n; i++)
            if (distPointSeg(w, z.pts[i], z.pts[(i + 1) % n]) <= tol) return {1, z.id};
    }
    if (const PolyArea* t = term()) {
        int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        if (const NavRoom* r = navFor(*t, true).roomAt(fi, w))
            if (byId(f->zones, r->zone)) return {1, r->zone};
    }
    for (auto ty : {TZoneType::Intl, TZoneType::Secured})
        for (auto& z : f->zones)
            if (z.type == ty && pointInPoly(w, z.pts)) return {1, z.id};
    if (const PolyArea* t = term(); t && floorIdx > 0) {   // the outer wall of an upper floor: its outline
        const std::vector<Vec2>& op = floorPts(*t, std::min(floorIdx, (int)t->floors.size() - 1));
        for (size_t i = 0; i < op.size(); i++) if (distPointSeg(w, op[i], op[(i + 1) % op.size()]) <= tol) return {4, 0};
    }
    return {};
}

void CadEditor::termBuildGrips() {
    Floor* f = curFloor();
    if (!f || !tsel.kind) return;
    if (tsel.kind == 1) {
        TermZone* z = byId(f->zones, tsel.id);
        if (!z) { tsel = {}; return; }
        int n = (int)z->pts.size();
        if (isRoom(z->type)) {   // a room is its marker only: the walls are its shape
            if (n) grips.push_back({z->pts[0], G_VERTEX, 0});
            return;
        }
        for (int i = 0; i < n; i++) grips.push_back({z->pts[i], G_VERTEX, i});
        for (int i = 0; i < n; i++) grips.push_back({(z->pts[i] + z->pts[(i + 1) % n]) * 0.5f, G_MID, i});
    } else if (tsel.kind == 2) {
        TermWall* w = byId(f->walls, tsel.id);
        if (!w) { tsel = {}; return; }
        int n = (int)w->pts.size();
        for (int i = 0; i < n; i++) grips.push_back({w->pts[i], G_VERTEX, i});
        for (int i = 0; i + 1 < n; i++) grips.push_back({(w->pts[i] + w->pts[i + 1]) * 0.5f, G_MID, i});
    } else if (tsel.kind == 4) {   // the outline: its corners, and each wall by its middle
        const PolyArea* t = term();
        if (!t || floorIdx < 1) { tsel = {}; return; }
        const std::vector<Vec2>& op = floorPts(*t, std::min(floorIdx, (int)t->floors.size() - 1));
        int n = (int)op.size();
        for (int i = 0; i < n; i++) grips.push_back({op[i], G_VERTEX, i});
        for (int i = 0; i < n; i++) grips.push_back({(op[i] + op[(i + 1) % n]) * 0.5f, G_MID, i});
    } else {
        TermItem* it = byId(f->items, tsel.id);
        if (!it) { tsel = {}; return; }
        float w, d;
        itemSize(*it, w, d);
        Vec2 dir = {cosf(it->rot), sinf(it->rot)};
        grips.push_back({it->pos + dir * (d * 0.5f + 14.0f * U / zoom), G_ROTATE, 0});
    }
}

void CadEditor::termSelectPress() {
    Vector2 m = GetMousePosition();
    buildGrips();
    int g = gripAt(m);
    if (g < 0) {
        tsel = termPick(mouseWorld);
        buildGrips();
        g = gripAt(m);
        if (!tsel.kind) return;
    }
    dragBase = *ap;
    dragStart = mouseWorld;
    dragStartPx = m;
    dragMoved = false;
    dragRefused = false;
    dragging = true;
    if (g >= 0) dragGrip = grips[g];
    else dragGrip = {mouseWorld, G_MOVE, -1};
}

void CadEditor::termApplyDrag(Vec2 w) {
    *ap = dragBase;
    Floor* f = curFloor();
    if (!f) return;
    Vec2 d = w - dragStart;
    if (snapOn) { d.x = roundf(d.x / snapStep) * snapStep; d.y = roundf(d.y / snapStep) * snapStep; }
    Sel ex{EntType::None, tsel.id};
    int gi = dragGrip.index;
    auto editPts = [&](std::vector<Vec2>& pts) {
        int n = (int)pts.size();
        if (dragGrip.kind == G_VERTEX && gi >= 0 && gi < n) pts[gi] = snapPoint(w, false, nullptr, ex).p;
        else if (dragGrip.kind == G_MID && gi >= 0 && gi < n) pts.insert(pts.begin() + gi + 1, snapPoint(w, false, nullptr, ex).p);
        else if (dragGrip.kind == G_MOVE) for (auto& q : pts) q += d;
    };
    if (tsel.kind == 1) {
        if (TermZone* z = byId(f->zones, tsel.id)) {
            if (!isRoom(z->type)) editPts(z->pts);
            else if (!z->pts.empty()) z->pts[0] = dragGrip.kind == G_VERTEX ? w : z->pts[0] + (w - dragStart);   // not snapped: grid points lie on walls
        }
    } else if (tsel.kind == 2) {
        if (TermWall* wl = byId(f->walls, tsel.id)) {
            Vec2 head = wl->pts.empty() ? Vec2{0, 0} : wl->pts[0];
            editPts(wl->pts);
            if (!wl->pts.empty() && dist(head, wl->pts[0]) > 3.0f) wl->svc = -1;   // led to other desks: it serves those
        }
    } else if (tsel.kind == 3) {
        if (TermItem* it = byId(f->items, tsel.id)) {
            TermItem before = *it;
            if (itemOnWall(it->type)) {   // slides along the outer wall, always facing out
                it->pos += w - dragStart;
                Vec2 q, o;
                if (PolyArea* tm = term())
                    if (nearestWall(*tm, it->pos, q, o, std::max(0, std::min(floorIdx, (int)tm->floors.size() - 1)))) { it->pos = q; it->rot = atan2f(o.y, o.x); }
            } else if (dragGrip.kind == G_ROTATE) {
                Vec2 v = w - it->pos;
                if (len(v) > 0.2f) {
                    float a = atan2f(v.y, v.x);
                    if (snapOn) a = roundf(a / rad(15)) * rad(15);
                    it->rot = a;
                    itemRot = a;
                }
            } else {
                it->pos += d;
                termSnapOpening(*it, false);   // doors and checkpoints stay in their wall
            }
            if (isFloorLink(it->type)) termMoveLinkEnds(before, *it);   // the other ends of a stair go along
        }
    } else if (tsel.kind == 4 && dragGrip.kind != G_MOVE) {   // the outline of an upper floor
        PolyArea* t = term();
        int fi = t ? std::min(floorIdx, (int)t->floors.size() - 1) : 0;
        if (t && fi >= 1) {
            std::vector<Vec2> op = floorPts(*t, fi);
            int n = (int)op.size();
            if (dragGrip.kind == G_VERTEX && gi >= 0 && gi < n) op[gi] = snapPoint(w, false, nullptr, ex).p;
            else if (dragGrip.kind == G_MID && gi >= 0 && gi < n) {   // a whole wall, in or out
                Vec2 a = op[gi], b = op[(gi + 1) % n], nrm = perp(normalize(b - a));
                float m = dot(w - dragStart, nrm);
                if (snapOn) m = roundf(m / snapStep) * snapStep;
                op[gi] += nrm * m;
                op[(gi + 1) % n] += nrm * m;
            }
            std::string why = setFloorOutline(*ap, *t, fi, op);
            if (!why.empty() && !dragRefused) { dragRefused = true; say("%s", why.c_str()); }
        }
    }
    ap->resolve();
}

// The other ends of the stair, escalator or lift `before` (as it was) follow it to where `now` is.
void CadEditor::termMoveLinkEnds(const TermItem& before, const TermItem& now) {
    PolyArea* t = term();
    if (!t) return;
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    // the stack as it was: find it in a copy of the terminal where the moved end still stands where it stood
    PolyArea old = *t;
    for (auto& o : old.floors[fi].items) if (o.id == before.id) o = before;
    Vec2 move = now.pos - before.pos;
    float turn = now.rot - before.rot;
    for (auto& e : floorLinkStack(old, fi, before.id)) {
        if (e.first == fi && e.second == before.id) continue;
        if (TermItem* o = byId(t->floors[e.first].items, e.second)) {
            o->pos += move;
            o->rot += turn;
        }
    }
}

bool CadEditor::termSnapOpening(TermItem& it, bool autoFace) const {
    const Floor* f = curFloor();
    return f && snapOpening(*f, it, autoFace);
}

bool CadEditor::termRotate(float step) {
    Floor* f = curFloor();
    if (!f) return false;
    auto turned = [&](float rot, bool inWall) { return fmodf(rot + (inWall ? kPi : step) + 4 * kPi, 2 * kPi); };
    if (ttool == TTool::Item) {
        if (itemOnWall(itemType)) { say("%s always faces out of the wall it is in.", itemName(itemType)); return true; }
        TermItem probe;
        probe.type = itemType;
        probe.pos = curSnap.p;
        probe.rot = itemRot;
        itemRot = turned(itemRot, termSnapOpening(probe, false));
        return true;
    }
    if (ttool == TTool::Select && tsel.kind == 3) {
        TermItem* it = byId(f->items, tsel.id);
        if (!it) return false;
        if (itemOnWall(it->type)) { say("%s always faces out of the wall it is in.", itemName(it->type)); return true; }
        TermItem probe = *it;
        bool inWall = termSnapOpening(probe, false) && dist(probe.pos, it->pos) < 0.8f;
        pushUndo();
        it = byId(curFloor()->items, tsel.id);
        TermItem before = *it;
        it->rot = turned(it->rot, inWall);
        itemRot = it->rot;
        if (isFloorLink(it->type)) termMoveLinkEnds(before, *it);
        say("%s %s: %.0f deg%s", itemName(it->type), it->name.c_str(), deg(it->rot), inWall ? " (turned round in its wall)" : "");
        return true;
    }
    return false;
}

void CadEditor::termFinishWall() {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f || pend.size() < 2) return;
    std::vector<Vec2> pts = pend;
    if (wallKind == WK_WALL && dist(pts.front(), pts.back()) > 0.05f)
        for (Vec2* e : {&pts.front(), &pts.back()}) {   // an end that stops just short of a wall is pulled onto it, so rooms close
            Vec2 q, o;
            if (nearestWall(*t, *e, q, o, std::max(0, std::min(floorIdx, (int)t->floors.size() - 1))) && dist(q, *e) < 1.5f) *e = q;
            else if (nearestInnerWall(*f, *e, q, o) && dist(q, *e) < 1.5f) *e = q;
        }
    pushUndo();
    TermWall w;
    w.id = ap->newId();
    w.kind = wallKind;
    w.pts = pts;
    f->walls.push_back(w);
    float L = 0;
    for (size_t i = 0; i + 1 < pts.size(); i++) L += dist(pts[i], pts[i + 1]);
    pend.clear();
    if (wallKind == WK_QUEUE) {
        bindQueueLines(*t);   // it is for the desks its head is at now, and stays theirs
        const NavQueue* q = nullptr;
        for (auto& e : navFor(*t).queues) if (e.wall == w.id) q = &e;
        if (q && !q->services.empty())
            say("QUEUE LINE created: %.0f m = room for %d people, in front of %d %s position(s).", L, (int)(L / kQueuePitch),
                (int)q->services.size(), svcName(q->kind));
        else say("QUEUE LINE created, but it REACHES NO DESK: its first point must be where the first person waits, in front of a desk or checkpoint.");
    } else say("%s created: %.1f m.", wallKindName(wallKind), L);
}

void CadEditor::termCreateZone(std::vector<Vec2> pts) {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) return;
    if (pts.size() < 3 || fabsf(polyArea(pts)) < 1.0f) { say("Zone is too small - ignored."); pend.clear(); return; }
    pushUndo();
    TermZone z;
    z.id = ap->newId();
    z.type = ttool == TTool::Intl ? TZoneType::Intl : TZoneType::Secured;
    z.pts = std::move(pts);
    f->zones.push_back(z);
    std::string problem = zoneProblem(*t, *f, f->zones.back());
    say("%s ZONE created: %.0f m2.%s%s", z.type == TZoneType::Intl ? "INTERNATIONAL" : "SECURED", fabsf(polyArea(z.pts)),
        problem.empty() ? "" : "  WARNING: ", problem.c_str());
    pend.clear();
}

void CadEditor::termCreatePlan(std::vector<Vec2> pts) {
    PolyArea* t = term();
    pend.clear();
    if (!t) return;
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    if (pts.size() < 3 || fabsf(polyArea(pts)) < 1.0f) { say("The area is too small - ignored."); return; }
    std::vector<Vec2> out;
    if (!polyCombine(floorPts(*t, fi), pts, !planCut, out)) {
        say(planCut ? "CUT AREA: nothing of the floor lies in that area." : "ADD AREA: it must touch the floor and reach out over its edge - this changes nothing.");
        return;
    }
    Airport before = *ap;
    float was = floorArea(*t, fi);
    std::string why = setFloorOutline(*ap, *t, fi, out);
    if (!why.empty()) { *ap = before; say("NOT POSSIBLE: %s.", why.c_str()); return; }
    ap->resolve();
    undoStack.push_back(before);
    if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
    redoStack.clear();
    dirty = true;
    t = term();
    say("F%d is %.0f m2 now (it was %.0f).%s", fi, floorArea(*t, fi), was, hasOverhang(*t, fi)
        ? " It reaches out over the ground floor on columns: an apron and service roads may lie under it, no parking area, vehicle park or taxi path." : "");
    if (hasOverhang(*t, fi) && t->floors[0].height < kOverhangClear) say("WARNING: the ground floor is %.1f m high - a bus needs %.1f m to pass under it. Make F0 higher.", t->floors[0].height, kOverhangClear);
}

void CadEditor::termResetPlan() {
    PolyArea* t = term();
    int fi = t ? std::max(0, std::min(floorIdx, (int)t->floors.size() - 1)) : 0;
    if (!t || fi < 1 || t->floors[fi].outline.empty()) { say("This floor has the outline of the ground floor already."); return; }
    pushUndo();
    t = term();
    setFloorOutline(*ap, *t, fi, {});
    ap->resolve();
    tsel = {};
    say("F%d has the same outline as the ground floor again (UNDO takes it back).", fi);
}

void CadEditor::termClick(const Snap& s) {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) return;
    switch (ttool) {
        case TTool::Secured:
        case TTool::Intl:
        case TTool::Plan: {
            auto create = [&](std::vector<Vec2> pts) { if (ttool == TTool::Plan) termCreatePlan(std::move(pts)); else termCreateZone(std::move(pts)); };
            if (rectMode) {
                if (pend.size() < 2) {
                    if (pend.size() == 1 && dist(pend[0], s.p) < 0.2f) break;
                    pend.push_back(s.p);
                } else {
                    Vec2 a = pend[0], b = pend[1];
                    Vec2 n = perp(normalize(b - a));
                    float d = dot(s.p - a, n);
                    create({a, b, b + n * d, a + n * d});
                }
            } else {
                if (pend.size() >= 3 && dist(pend[0], s.p) * zoom < kPickPx * U) create(pend);
                else if (pend.empty() || dist(pend.back(), s.p) > 0.2f) pend.push_back(s.p);
            }
            break;
        }
        case TTool::Wall:
            if (wallKind == WK_WALL && pend.size() >= 3 && dist(pend[0], s.p) * zoom < kPickPx * U) {   // back on the first point: a closed room
                pend.push_back(pend[0]);
                termFinishWall();
            } else if (pend.empty() || dist(pend.back(), s.p) > 0.2f) pend.push_back(s.p);
            break;
        case TTool::Room: {
            Vec2 w = s.kind ? mouseWorld : s.p;   // any point of the room will do: not snapped (grid points lie on walls)
            int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
            if (!pointInPoly(w, floorPts(*t, fi))) { say("Click inside a room of the terminal."); break; }
            if (const NavRoom* r = navFor(*t).roomAt(fi, w)) {
                TermZone* z = byId(f->zones, r->zone);
                if (z && z->type != roomType) {
                    pushUndo();
                    z->type = roomType;
                    say("This room is now a %s.", roomName(roomType));
                } else say("This room already is a %s.", roomName(roomType));
                break;
            }
            pushUndo();
            TermZone z;
            z.id = ap->newId();
            z.type = roomType;
            z.pts = {w};
            f->zones.push_back(z);
            const NavRoom* nr = nullptr;
            for (auto& e : navFor(*t).rooms) if (e.zone == z.id) nr = &e;
            if (nr && nr->problem.empty()) {
                float rent = roomRent(roomType) * nr->area;
                if (rent > 0) say("%s: %.0f m2, %d door(s). A tenant fits it out and pays %.0f a day in rent.", roomName(roomType), nr->area, nr->doors, rent);
                else say("%s: %.0f m2, %d door(s). It is furnished by its use.", roomName(roomType), nr->area, nr->doors);
            } else say("%s marked, but: %s.", roomName(roomType), nr ? nr->problem.c_str() : "?");
            break;
        }
        case TTool::Item: {
            int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
            Airport before = *ap;
            std::string why;
            std::vector<std::string> notes;
            int id = placeItem(*ap, *t, fi, itemType, s.p, itemRot, &why, &notes);
            if (id < 0) { say("%s", why.c_str()); break; }
            undoStack.push_back(before);
            if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
            redoStack.clear();
            dirty = true;
            f = curFloor();
            const TermItem* it = byId(f->items, id);
            if (!it) break;
            std::string problem = itemProblem(*t, *f, *it);
            say("%s %s placed in the %s zone.%s%s", itemName(it->type), it->name.c_str(), paxZoneName(zoneAt(*f, it->pos)),
                problem.empty() ? "" : "  WARNING: ", problem.c_str());
            for (auto& n : notes) say("%s", n.c_str());
            break;
        }
        case TTool::Jetway: {
            Vec2 w = mouseInCanvas ? mouseWorld : s.p;
            if (jetGate < 0) {
                float tol = kPickPx * U / zoom;
                for (auto& it : f->items) {
                    if (it.type != ItemType::Gate) continue;
                    Vec2 c[4];
                    it.corners(c);
                    std::vector<Vec2> q(c, c + 4);
                    if (insideOrOn(w, q, tol)) { jetGate = it.id; say("Gate %s selected. Now click the stand to connect.", it.name.c_str()); break; }
                }
                if (jetGate < 0) say("Click a JETWAY GATE on this floor first (floor 1 or 2).");
            } else {
                Stand* st = nullptr;
                for (auto& sd : ap->stands) {
                    Vec2 dv = w - sd.pos;
                    if (fabsf(dot(dv, sd.nose())) <= sd.length * 0.5f && fabsf(dot(dv, sd.side())) <= sd.width * 0.5f) { st = &sd; break; }
                }
                if (!st) { say("Click a stand (parking area)."); break; }
                termLinkStand(jetGate, st->id);
                jetGate = -1;
            }
            break;
        }
        default: break;
    }
}

// Links a stand to a gate of the floor being edited. A jetway gate gets a bridge to the stand; a
// stand that already has a bridge to another floor keeps it, and the bridge then serves both
// floors.
void CadEditor::termLinkStand(int gid, int sid) {
    PolyArea* t = ap->findPoly(EntType::Terminal, termId);
    if (!t) return;
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    Airport before = *ap;
    bool changed = false;
    std::string msg = linkStandToGate(*ap, *t, fi, gid, sid, &changed);
    if (changed) {
        undoStack.push_back(before);
        if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
        redoStack.clear();
        dirty = true;
    }
    say("%s", msg.c_str());
}

// LINKFLOORS: every stair, escalator and lift that joins no floor gets its other end at the same
// spot (inside a terminal: that terminal, on the airport map: all of them).
void CadEditor::linkFloors() {
    std::vector<int> ids;
    if (const PolyArea* t = term()) ids.push_back(t->id);
    else for (auto& t : ap->terminals) ids.push_back(t.id);
    int need = 0;
    for (int id : ids)
        if (const PolyArea* t = ap->findPoly(EntType::Terminal, id))
            for (size_t f = 0; f < t->floors.size(); f++)
                for (auto& it : t->floors[f].items) if (floorLinkOrphan(*t, (int)f, it)) need++;
    if (!need) { say("LINKFLOORS: every stair, escalator and lift already joins two floors."); return; }
    pushUndo();
    int n = 0;
    for (int id : ids)
        if (PolyArea* t = ap->findPoly(EntType::Terminal, id)) n += addMissingFloorLinkEnds(*ap, *t);
    ap->resolve();
    say("LINKFLOORS: %d stair / escalator / lift end(s) added on the next floor at the same spot (%d joined nothing). UNDO takes them away.", n, need);
}

void CadEditor::autoLinkGates() {
    std::vector<int> ids;
    if (const PolyArea* t = term()) ids.push_back(t->id);
    else for (auto& t : ap->terminals) ids.push_back(t.id);
    if (ids.empty()) { say("AUTOGATES: there is no terminal yet."); return; }
    pushUndo();
    int linked = 0, renamed = 0;
    std::string msg;
    for (int id : ids)
        if (PolyArea* t = ap->findPoly(EntType::Terminal, id)) {
            int l = 0, r = 0;
            msg = autoGates(*ap, *t, &l, &r);
            linked += l;
            renamed += r;
        }
    if (ids.size() > 1) msg = TextFormat("AUTOGATES: %d jetway gate(s) linked to the stand in front, %d gate(s) renamed after their stand.", linked, renamed);
    say("%s UNDO takes it back.", msg.c_str());
}

// GATEKIT: the selected gate gets the standard desks, lines and seats; with no gate selected (or
// all = true) every gate of this floor does.
void CadEditor::gateKitCmd(bool all) {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) { say("GATEKIT works inside a terminal: open it first (double-click it)."); return; }
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    const TermItem* g = tsel.kind == 3 ? byId(f->items, tsel.id) : nullptr;
    if (g && !isGate(g->type)) g = nullptr;
    pushUndo();
    if (g && !all) say("%s UNDO takes it back.", gateKit(*ap, *t, fi, g->id).c_str());
    else say("%s UNDO takes it back.", gateKits(*ap, *t, fi).c_str());
}

void CadEditor::termEnter() {
    Floor* f = curFloor();
    if (!f) return;
    // Right-click / Enter / Space turns the object being placed (or the selected one) by 90 degrees, like R.
    if (termRotate(kPi * 0.5f)) return;
    if ((ttool == TTool::Secured || ttool == TTool::Intl) && !rectMode && pend.size() >= 3) { termCreateZone(pend); return; }
    if (ttool == TTool::Plan && !rectMode && pend.size() >= 3) { termCreatePlan(pend); return; }
    if (ttool == TTool::Wall && pend.size() >= 2) { termFinishWall(); return; }
    if (!pend.empty()) { pend.clear(); say("*Cancel*"); }
}

void CadEditor::termCancel() {
    if (!pend.empty()) { pend.clear(); say("*Cancel*"); return; }
    if (jetGate >= 0) { jetGate = -1; return; }
    if (ttool != TTool::Select) { setTTool(TTool::Select); return; }
    if (tsel.kind) { tsel = {}; return; }
    leaveTerminal();
}

void CadEditor::termDelete() {
    Floor* f = curFloor();
    if (!f || !tsel.kind) { say("Nothing selected."); return; }
    bool onVertex = hotGrip >= 0 && hotGrip < (int)grips.size() && grips[hotGrip].kind == G_VERTEX;
    int vi = onVertex ? grips[hotGrip].index : -1;
    int id = tsel.id;
    if (tsel.kind == 4) {   // a corner of the outline, or the whole of it: the ground floor's again
        PolyArea* t = term();
        std::vector<Vec2> op = floorPts(*t, floorIdx);
        if (onVertex && op.size() > 3 && vi < (int)op.size()) {
            op.erase(op.begin() + vi);
            Airport before = *ap;
            std::string why = setFloorOutline(*ap, *t, floorIdx, op);
            if (!why.empty()) { *ap = before; say("NOT POSSIBLE: %s.", why.c_str()); return; }
            ap->resolve();
            undoStack.push_back(before);
            redoStack.clear();
            dirty = true;
            say("Corner removed.");
        } else termResetPlan();
        return;
    }
    if (tsel.kind == 1) {
        TermZone* z = byId(f->zones, id);
        if (!z) return;
        pushUndo();
        bool room = isRoom(z->type);
        if (!room && onVertex && z->pts.size() > 3) { z->pts.erase(z->pts.begin() + vi); say("Corner removed."); return; }
        f->zones.erase(std::remove_if(f->zones.begin(), f->zones.end(), [id](const TermZone& e) { return e.id == id; }), f->zones.end());
        say(room ? "Room use removed (its walls stay)." : "Zone erased.");
    } else if (tsel.kind == 2) {
        TermWall* w = byId(f->walls, id);
        if (!w) return;
        pushUndo();
        if (onVertex && w->pts.size() > 2) { w->pts.erase(w->pts.begin() + vi); say("Point removed."); return; }
        int kind = w->kind;
        f->walls.erase(std::remove_if(f->walls.begin(), f->walls.end(), [id](const TermWall& e) { return e.id == id; }), f->walls.end());
        say("%s erased.", wallKindName(kind));
    } else {
        PolyArea* t = term();
        const TermItem* it = byId(f->items, id);
        int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        // a stair, escalator or lift goes with all its ends
        std::vector<std::pair<int, int>> stack = it && isFloorLink(it->type) ? floorLinkStack(*t, fi, id) : std::vector<std::pair<int, int>>{{fi, id}};
        pushUndo();
        std::string others;
        for (auto& e : stack) {
            std::vector<TermItem>& v = t->floors[e.first].items;
            int eid = e.second;
            v.erase(std::remove_if(v.begin(), v.end(), [eid](const TermItem& x) { return x.id == eid; }), v.end());
            if (e.first != fi) others += (others.empty() ? "" : ", ") + floorTitle(*t, e.first);
        }
        ap->resolve();  // drops a jetway whose gate is gone
        if (others.empty()) say("Item erased.");
        else say("Erased, with its other end(s) on %s (UNDO brings them back).", others.c_str());
    }
    tsel = {};
}

bool CadEditor::termCommand(const std::string& cmd, const std::string& arg) {
    auto is = [&](std::initializer_list<const char*> names) {
        for (auto n : names) if (cmd == n) return true;
        return false;
    };
    if (is({"BACK", "AIRPORT"})) { leaveTerminal(); return true; }
    if (is({"SELECT", "S"})) { setTTool(TTool::Select); return true; }
    if (is({"SECURED", "SZ"})) { setTTool(TTool::Secured); return true; }
    if (is({"INTL", "INTERNATIONAL", "IZ"})) { setTTool(TTool::Intl); return true; }
    if (is({"WALL", "WA"})) { setTTool(TTool::Wall); wallKind = WK_WALL; return true; }
    if (is({"ADDAREA", "CUTAREA", "FLOORAREA", "OUTLINE"})) {
        if (floorIdx < 1) { say("The ground floor has the outline of the terminal: change it on the airport map. Pick an upper floor here."); return true; }
        planCut = cmd == "CUTAREA";
        setTTool(TTool::Plan);
        return true;
    }
    if (is({"SAMEAREA", "RESETAREA"})) { termResetPlan(); return true; }
    if (is({"CONVEYOR", "BELT", "CV"})) { setTTool(TTool::Wall); wallKind = WK_CONVEYOR; return true; }
    if (is({"QUEUE", "QL", "LINE"})) { setTTool(TTool::Wall); wallKind = WK_QUEUE; return true; }
    // rooms: ROOM <use>, or the use itself (OFFICE, WC, SHOP, CAFE ...)
    {
        std::string want = cmd == "ROOM" ? arg : cmd;
        if (want == "RAMP" || want == "RAMPOFFICE") want = "RAMP OFFICE";
        if (want == "DUTYFREE") want = "DUTY FREE";
        if (want == "VIP" || want == "LOUNGE") want = "VIP LOUNGE";
        if (want == "STAFFROOM" || want == "BREAK") want = "STAFF ROOM";
        for (int i = (int)TZoneType::Office; i < (int)TZoneType::Count; i++)
            if (!want.empty() && want == roomName((TZoneType)i)) {
                setTTool(TTool::Room);
                roomType = (TZoneType)i;
                return true;
            }
        if (cmd == "ROOM") {
            if (!arg.empty()) say("Room uses: OFFICE WC SHOP CAFE RESTAURANT DUTYFREE LOUNGE STAFFROOM STORAGE POLICE RAMP");
            setTTool(TTool::Room);
            return true;
        }
    }
    if (is({"LINK", "GS", "STANDS"})) {
        setTTool(TTool::Jetway);
        say("JETWAY: click a jetway gate, then its stand. Ground gates need no link: every flight on a remote stand is given the one that is free.");
        return true;
    }
    if (is({"DOOR", "DR"})) { setTTool(TTool::Item, ItemType::Door); return true; }
    if (is({"EXIT", "EXITDOOR", "ONEWAY"})) { setTTool(TTool::Item, ItemType::ExitDoor); return true; }
    if (is({"CUSTOMS"})) { setTTool(TTool::Item, ItemType::Customs); return true; }
    if (is({"SEATS", "SEAT"})) { setTTool(TTool::Item, ItemType::Seats); return true; }
    if (is({"GATEDESK", "GD"})) { setTTool(TTool::Item, ItemType::GateDesk); return true; }
    if (is({"KIOSK"})) { setTTool(TTool::Item, ItemType::Kiosk); return true; }
    if (is({"EGATE"})) { setTTool(TTool::Item, ItemType::EGate); return true; }
    if (is({"BUSGATE", "BG", "GROUNDGATE", "GG"})) { setTTool(TTool::Item, ItemType::BusGate); return true; }
    if (is({"JETWAY", "JW"})) { setTTool(TTool::Jetway); return true; }
    if (is({"GATE", "G", "JETGATE", "JG"})) { setTTool(TTool::Item, floorIdx == 0 ? ItemType::BusGate : ItemType::Gate); return true; }
    if (is({"ENTRANCE"})) { setTTool(TTool::Item, ItemType::Entrance); return true; }
    if (is({"CHECKIN", "CHECK-IN"})) { setTTool(TTool::Item, ItemType::CheckIn); return true; }
    if (is({"SECURITY"})) { setTTool(TTool::Item, ItemType::Security); return true; }
    if (is({"PASSPORT"})) { setTTool(TTool::Item, ItemType::Passport); return true; }
    if (is({"BAGGAGE"})) { setTTool(TTool::Item, ItemType::Baggage); return true; }
    if (is({"STAIRS"})) { setTTool(TTool::Item, ItemType::Stairs); return true; }
    if (is({"ESCALATOR", "ESC"})) { setTTool(TTool::Item, ItemType::Escalator); return true; }
    if (is({"LIFT", "ELEVATOR"})) { setTTool(TTool::Item, ItemType::Elevator); return true; }
    if (is({"WALKWAY", "MOVINGWALK", "TRAVELATOR", "MW"})) { setTTool(TTool::Item, ItemType::MovingWalk); return true; }
    if (is({"CONNECTOR", "PEOPLEMOVER", "APM", "SATELLITE"})) { setTTool(TTool::Item, ItemType::Connector); return true; }
    if (is({"LINKFLOORS", "JOINFLOORS", "LF"})) { linkFloors(); return true; }
    if (is({"AUTOGATES", "AUTOLINK", "GATENAMES", "AG"})) { autoLinkGates(); return true; }
    if (is({"GATEKIT", "STANDARDGATE", "GK"})) { gateKitCmd(false); return true; }
    if (is({"GATEKITS", "STANDARDGATES", "GKS"})) { gateKitCmd(true); return true; }
    if (is({"FLOOR", "F"})) {
        PolyArea* t = term();
        int n = atoi(arg.c_str());
        if (t && !arg.empty() && n >= 0 && n < (int)t->floors.size()) { floorIdx = n; tsel = {}; pend.clear(); jetGate = -1; }
        else say("Usage: FLOOR <0..%d>", t ? (int)t->floors.size() - 1 : 0);
        return true;
    }
    if (is({"ROT", "ROTATE", "TURN", "ANGLE"})) {
        if (arg.empty()) { say("Usage: TURN <degrees>  (R turns by 90, Shift+R by 15)"); return true; }
        itemRot = rad((float)atof(arg.c_str()));
        Floor* f = curFloor();
        if (f && tsel.kind == 3)
            if (TermItem* it = byId(f->items, tsel.id)) { pushUndo(); it->rot = itemRot; }
        say("Item rotation = %.0f deg", deg(itemRot));
        return true;
    }
    return false;
}

std::string CadEditor::termPrompt() const {
    const PolyArea* t = term();
    const Floor* f = curFloor();
    if (!t || !f) return "Command:";
    switch (ttool) {
        case TTool::Secured:
        case TTool::Intl:
        case TTool::Plan: {
            const char* n = ttool == TTool::Plan ? (planCut ? "CUT FLOOR AREA" : "ADD FLOOR AREA") : ttool == TTool::Intl ? "INTL ZONE" : "SECURED ZONE";
            if (rectMode) {
                if (pend.empty()) return TextFormat("%s (RECT)  First corner  [SHAPE switches to polygon]:", n);
                if (pend.size() == 1) return TextFormat("%s (RECT)  Second corner (sets edge direction):", n);
                return TextFormat("%s (RECT)  Third point:", n);
            }
            if (pend.size() < 3) return TextFormat("%s (POLY)  Specify corner %d:", n, (int)pend.size() + 1);
            return TextFormat("%s (POLY)  Next corner  [Enter / right-click = close]:", n);
        }
        case TTool::Wall:
            if (wallKind == WK_CONVEYOR)
                return pend.empty() ? "CONVEYOR BELT  First point (e.g. behind the check-in desks):"
                                    : "CONVEYOR BELT  Next point  [Enter / right-click = finish]:";
            if (wallKind == WK_QUEUE)
                return pend.empty() ? "QUEUE LINE  First point = the HEAD: where the first person waits, in front of the desk or checkpoint:"
                                    : "QUEUE LINE  Next point, back towards where people join  [Enter / right-click = finish]:";
            return pend.empty() ? "WALL  First point (ends near another wall join it):"
                                : "WALL  Next point  [click the first point = closed room, Enter / right-click = finish]:";
        case TTool::Item:
            if (itemOnWall(itemType)) return TextFormat("%s  Click near the outer wall - it snaps into the wall and faces out  [Esc = stop]:", itemName(itemType));
            if (itemOpening(itemType)) return TextFormat("%s  Click on an interior wall - it makes the opening  [R = turn it round, Esc = stop]:", itemName(itemType));
            return TextFormat("%s  Click to place (keeps placing)  [R / right-click = turn 90, Shift+R = 15, TURN <deg> = %.0f, Esc = stop]:", itemName(itemType), deg(itemRot));
        case TTool::Jetway:
            return jetGate < 0 ? "JETWAY  Click a gate on this floor:" : "JETWAY  Click the stand (must be within 10 m of the terminal):";
        case TTool::Room:
            return TextFormat("ROOM: %s  Click inside a space closed by walls (it needs a door)  [other uses: palette, ROOMS]:", roomName(roomType));
        case TTool::Select:
            if (tsel.kind == 3) return TextFormat("TERMINAL %s / %s   R = turn the selected object, drag = move, Del = erase   Command:", t->name.c_str(), f->label.c_str());
            return TextFormat("TERMINAL %s / %s   Command:", t->name.c_str(), f->label.c_str());
        default:
            return TextFormat("TERMINAL %s / %s   Command:", t->name.c_str(), f->label.c_str());
    }
}

// ---------------------------------------------------------------- drawing

void CadEditor::drawTerminalMode() {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) return;

    // push the airport into the background, keep stands readable (jetways need them)
    DrawRectangleRec(canvas, Fade(BLACK, 0.66f));
    for (auto& s : ap->stands) drawStandShape(s, s.apronId < 0 ? cWarn : cStand, false, true);

    // outside boundary; its interior is the free zone until zoned otherwise
    {
        int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        const std::vector<Vec2>& op = floorPts(*t, fi);
        int n = (int)op.size();
        std::vector<Vector2> sp(n);
        for (int i = 0; i < n; i++) sp[i] = w2s(op[i]);
        std::vector<int> tris = triangulate(op);
        for (size_t k = 0; k + 2 < tris.size(); k += 3) DrawTriangle(sp[tris[k]], sp[tris[k + 1]], sp[tris[k + 2]], Fade(cZoneFree, 0.07f));
        // the floors with another outline: the ground floor under this one, and what reaches out above it
        for (int l = 0; l < (int)t->floors.size(); l++) {
            if (l == fi || (l > 0 && t->floors[l].outline.empty()) || &floorPts(*t, l) == &op) continue;
            const std::vector<Vec2>& o = floorPts(*t, l);
            for (size_t i = 0; i < o.size(); i++) dashLine(w2s(o[i]), w2s(o[(i + 1) % o.size()]), 5.0f * U, 5.0f * U, Fade(cTerminal, 0.55f), (float)U);
            Vector2 lp = w2s(o[0]);
            txt(TextFormat("F%d %s", l, l < fi ? "BELOW" : "ABOVE"), lp.x + 5.0f * U, lp.y - 12.0f * U, Fade(cTerminal, 0.8f));
        }
        if (hasOverhang(*t, fi))
            for (Vec2 c : overhangColumns(*ap, *t)) DrawCircleLines((int)w2s(c).x, (int)w2s(c).y, fmaxf(2.0f * U, 0.5f * zoom), Fade(cTerminal, 0.8f));
        for (int i = 0; i < n; i++) neonLine(sp[i], sp[(i + 1) % n], tsel.kind == 4 ? cDosYel : cTerminal, 2.0f);
    }

    // zones: secured first, international on top
    for (auto ty : {TZoneType::Secured, TZoneType::Intl})
        for (auto& z : f->zones) {
            if (z.type != ty) continue;
            int n = (int)z.pts.size();
            if (n < 3) continue;
            std::string problem = zoneProblem(*t, *f, z);
            bool selected = tsel.kind == 1 && tsel.id == z.id;
            Color c = problem.empty() ? zoneColor(z.type) : cWarn;
            std::vector<Vector2> sp(n);
            for (int i = 0; i < n; i++) sp[i] = w2s(z.pts[i]);
            std::vector<int> tris = triangulate(z.pts);
            Color fill = Fade(c, selected ? 0.24f : 0.12f);
            for (size_t k = 0; k + 2 < tris.size(); k += 3) DrawTriangle(sp[tris[k]], sp[tris[k + 1]], sp[tris[k + 2]], fill);
            for (int i = 0; i < n; i++) {
                if (problem.empty()) neonLine(sp[i], sp[(i + 1) % n], c, selected ? 1.8f : 1.0f);
                else dashLine(sp[i], sp[(i + 1) % n], 6.0f * U, 4.0f * U, c, 1.5f * U);
                DrawRectangleLinesEx({sp[i].x - 2.5f * U, sp[i].y - 2.5f * U, 5.0f * U, 5.0f * U}, (float)U, c);
            }
            // label near the first corner so nested zones do not overlap their labels
            Vector2 lp = w2s(polyCentroid(z.pts));
            float off = z.type == TZoneType::Intl ? 7.0f * U : -7.0f * U;
            centredText(z.type == TZoneType::Intl ? "INTERNATIONAL ZONE" : "SECURED ZONE", lp.x, lp.y + off, c);
            if (!problem.empty()) centredText(problem.c_str(), lp.x, lp.y + off + 12.0f * U, cWarn);
        }

    drawTermNav(0);   // rooms, under the walls

    // walls
    for (auto& w : f->walls) {
        bool selected = tsel.kind == 2 && tsel.id == w.id;
        if (w.kind == WK_QUEUE && !w.pts.empty()) {   // the head of a queue line: where the first person waits
            Vector2 h = w2s(w.pts[0]);
            DrawCircleV(h, 3.5f * U, selected ? cDosYel : cQueue);
            if (zoom > 3.0f) txt("HEAD", h.x + 6.0f * U, h.y - 12.0f * U, cQueue);
        }
        for (size_t i = 0; i + 1 < w.pts.size(); i++) {
            if (w.kind == WK_QUEUE) {   // queue line: dashes with arrows towards the head
                Color c = selected ? cDosYel : cQueue;
                Vec2 a = w.pts[i], b = w.pts[i + 1];
                float L = dist(a, b);
                dashLine(w2s(a), w2s(b), 5.0f * U, 3.0f * U, c, (selected ? 2.5f : 1.5f) * U);
                if (L > 0.5f && zoom > 1.5f) {
                    Vec2 d = (a - b) / L, n = perp(d) * 0.4f;
                    for (float s = fminf(1.5f, L * 0.5f); s < L; s += 3.0f) {
                        Vec2 p = a - d * s;
                        DrawLineEx(w2s(p + d * 0.4f), w2s(p - d * 0.3f + n), (float)U, c);
                        DrawLineEx(w2s(p + d * 0.4f), w2s(p - d * 0.3f - n), (float)U, c);
                    }
                }
            } else if (w.kind == 1) {  // conveyor belt: two rails 1.2 m apart with flow ticks
                Color c = selected ? cDosYel : cStand;
                Vec2 a = w.pts[i], b = w.pts[i + 1];
                Vec2 n = perp(normalize(b - a)) * 0.6f;
                neonLine(w2s(a + n), w2s(b + n), c);
                neonLine(w2s(a - n), w2s(b - n), c);
                dashLine(w2s(a), w2s(b), 2.0f * U, 6.0f * U, c, 2.0f * U);
            } else {
                DrawLineEx(w2s(w.pts[i]), w2s(w.pts[i + 1]), (selected ? 3.0f : 2.0f) * U, selected ? cDosYel : WHITE);
            }
        }
    }

    // items
    for (auto& it : f->items) {
        std::string problem = itemProblem(*t, *f, it);
        bool selected = tsel.kind == 3 && tsel.id == it.id;
        bool armed = ttool == TTool::Jetway && jetGate == it.id;
        Color c = problem.empty() ? itemColor(it.type) : cWarn;
        Vec2 k[4];
        it.corners(k);
        Vector2 p[4];
        for (int i = 0; i < 4; i++) p[i] = w2s(k[i]);
        Color fill = Fade(c, selected || armed ? 0.45f : 0.18f);
        DrawTriangle(p[0], p[1], p[2], fill);
        DrawTriangle(p[0], p[2], p[3], fill);
        for (int i = 0; i < 4; i++) neonLine(p[i], p[(i + 1) % 4], c, selected || armed ? 1.8f : 1.0f);
        neonLine(p[1], p[2], c, 2.2f);  // thick edge = the front (facing side)
        Vector2 cc = w2s(it.pos);
        float wpx = dist(k[0], k[3]) * zoom;
        // a plan symbol inside the outline, so an object reads as what it is
        {
            float iw, id;
            itemSize(it, iw, id);
            Vec2 fd = {cosf(it.rot), sinf(it.rot)}, sd = {-sinf(it.rot), cosf(it.rot)};
            Color gc = Fade(c, 0.85f);
            auto at = [&](float u, float v) { return w2s(it.pos + fd * u + sd * v); };   // u = to the front, v = sideways
            auto ln = [&](float u0, float v0, float u1, float v1) { DrawLineEx(at(u0, v0), at(u1, v1), (float)U, gc); };
            auto rc = [&](float u, float v, float lu, float wv, bool fill) {
                Vector2 q0 = at(u - lu / 2, v - wv / 2), q1 = at(u + lu / 2, v - wv / 2), q2 = at(u + lu / 2, v + wv / 2), q3 = at(u - lu / 2, v + wv / 2);
                if (fill) { DrawTriangle(q0, q1, q2, Fade(c, 0.5f)); DrawTriangle(q0, q2, q3, Fade(c, 0.5f)); DrawTriangle(q0, q2, q1, Fade(c, 0.5f)); DrawTriangle(q0, q3, q2, Fade(c, 0.5f)); }
                DrawLineEx(q0, q1, (float)U, gc); DrawLineEx(q1, q2, (float)U, gc); DrawLineEx(q2, q3, (float)U, gc); DrawLineEx(q3, q0, (float)U, gc);
            };
            auto dot2 = [&](float u, float v, float r) { DrawCircleV(at(u, v), fmaxf(1.5f * U, r * zoom), gc); };
            float pxm = zoom;  // pixels per metre
            if (id * pxm > 5.0f * U || iw * pxm > 10.0f * U) switch (itemShape(it.type)) {
                case 's': {  // seats: rows of little squares, a spine between back-to-back rows
                    int rows = std::max(1, (int)(id / 2.0f));
                    float pitch = id / rows;
                    for (int r = 0; r < rows; r++) {
                        float u0 = -id / 2 + (r + 0.5f) * pitch;
                        ln(u0, -iw / 2, u0, iw / 2);
                        if (pxm * 0.6f > 3.0f * U) {
                            int ns = std::max(1, (int)(iw / 0.6f));
                            for (int q = 0; q < ns; q++) {
                                float v = -iw / 2 + (q + 0.5f) * iw / ns;
                                rc(u0 + 0.38f, v, 0.5f, 0.5f, false);
                                if (pitch >= 1.5f) rc(u0 - 0.38f, v, 0.5f, 0.5f, false);
                            }
                        }
                    }
                    break;
                }
                case 'k':  // one check-in desk: counter with its agent, scale belt beside it, collector belt at the back
                    rc(0.75f, -0.25f, 0.9f, 1.5f, true);
                    dot2(-0.15f, -0.2f, 0.28f);
                    rc(0.25f, 0.9f, id * 0.72f, 0.6f, false);
                    rc(-id / 2 + 0.45f, 0, 0.9f, iw, false);
                    break;
                case 'd':  // desk with its agent(s)
                    rc(id * 0.15f, 0, id * 0.4f, iw, true);
                    if (it.type == ItemType::GateDesk && it.staff == 2) { dot2(-id * 0.25f, -1.0f, 0.28f); dot2(-id * 0.25f, 1.0f, 0.28f); }
                    else dot2(-id * 0.25f, 0, 0.28f);
                    break;
                case 'o':  // passport booth / customs: the officer in the booth, the lane beside it
                    rc(0, -0.95f, 1.7f, 1.5f, false);
                    dot2(0, -0.75f, 0.28f);
                    ln(-id / 2, 1.0f, id / 2, 1.0f);
                    ln(id / 2, 1.0f, id / 2 - 0.5f, 1.35f);
                    ln(id / 2, 1.0f, id / 2 - 0.5f, 0.65f);
                    break;
                case 'D':  // door in an interior wall: jambs and open leaves; the one-way exit shows its direction
                    for (float sg : {-1.0f, 1.0f}) {
                        ln(-0.3f, sg * iw / 2, 0.3f, sg * iw / 2);
                        ln(0, sg * iw / 2, 0.9f, sg * (iw / 2 - 0.1f));
                    }
                    if (it.type == ItemType::ExitDoor) {
                        ln(-1.4f, 0, 1.4f, 0);
                        ln(1.4f, 0, 0.9f, 0.4f);
                        ln(1.4f, 0, 0.9f, -0.4f);
                    }
                    break;
                case 'b':  // reclaim carousel: belt ring
                    rc(0, 0, id, iw, false);
                    rc(0, 0, id - 2.2f, iw - 2.2f, true);
                    break;
                case 'g':
                case 'n':  // door in the wall: opening with two leaves swung outwards
                    ln(0, -iw / 2, id * 0.5f, -iw / 2 + iw * 0.25f);
                    ln(0, iw / 2, id * 0.5f, iw / 2 - iw * 0.25f);
                    ln(-id * 0.5f, -iw / 2, id * 0.5f, -iw / 2);
                    ln(-id * 0.5f, iw / 2, id * 0.5f, iw / 2);
                    break;
                case 'a':  // one security lane: x-ray belt, the walk-through arch beside it, the two officers
                    rc(0, -0.7f, id - 0.6f, 0.9f, false);
                    rc(0.3f, -0.7f, 1.7f, 1.15f, true);
                    rc(0, 0.9f, 0.45f, 1.1f, true);
                    ln(-id / 2, 0.9f, id / 2, 0.9f);
                    ln(id / 2, 0.9f, id / 2 - 0.5f, 1.25f);
                    ln(id / 2, 0.9f, id / 2 - 0.5f, 0.55f);
                    rc(id / 2 - 0.9f, 2.25f, 1.4f, 0.5f, false);
                    dot2(0.3f, 1.9f, 0.25f);
                    dot2(0.2f, -2.05f, 0.25f);
                    break;
                case 'x': {  // stairs: treads and an arrow up
                    for (int q = 1; q < 8; q++) ln(-id / 2 + q * id / 8, -iw * 0.4f, -id / 2 + q * id / 8, iw * 0.4f);
                    ln(-id * 0.35f, 0, id * 0.35f, 0);
                    ln(id * 0.35f, 0, id * 0.2f, iw * 0.15f);
                    ln(id * 0.35f, 0, id * 0.2f, -iw * 0.15f);
                    break;
                }
                case 'w':
                    if (it.staff == 2) {   // two belts: the one on the right goes the way it faces, the other back
                        ln(-id / 2, 0, id / 2, 0);
                        for (float u = -id * 0.4f; u <= id * 0.41f; u += std::max(4.0f, id * 0.2f))
                            for (float sg : {1.0f, -1.0f}) {
                                float v = -0.75f * sg, tip = u + 0.6f * sg;
                                ln(tip, v, tip - 0.9f * sg, v + 0.5f);
                                ln(tip, v, tip - 0.9f * sg, v - 0.5f);
                            }
                        break;
                    }
                    [[fallthrough]];
                case 'e':  // escalator / moving walkway: rails and direction arrows
                    ln(-id / 2, iw * 0.3f, id / 2, iw * 0.3f);
                    ln(-id / 2, -iw * 0.3f, id / 2, -iw * 0.3f);
                    for (float u = -id * 0.3f; u <= id * 0.31f; u += id * 0.3f) { ln(u + 0.6f, 0, u - 0.3f, iw * 0.2f); ln(u + 0.6f, 0, u - 0.3f, -iw * 0.2f); }
                    break;
                case 'l':  // elevator: crossed box
                    ln(-id / 2, -iw / 2, id / 2, iw / 2);
                    ln(-id / 2, iw / 2, id / 2, -iw / 2);
                    break;
                case 'm':  // machine: solid block with its screen side marked
                    rc(0, 0, id * 0.7f, iw * 0.8f, true);
                    break;
                case 'p':
                    DrawCircleLines((int)cc.x, (int)cc.y, fminf(iw, id) * 0.4f * zoom, gc);
                    break;
                case 't':
                    DrawCircleLines((int)cc.x, (int)cc.y, 0.5f * zoom, gc);
                    dot2(0.85f, 0, 0.2f); dot2(-0.85f, 0, 0.2f); dot2(0, 0.85f, 0.2f); dot2(0, -0.85f, 0.2f);
                    break;
                case 'q': {
                    int np = std::max(2, (int)(iw / 1.5f) + 1);
                    for (int q = 0; q < np; q++) dot2(0, -iw / 2 + q * iw / (np - 1), 0.12f);
                    break;
                }
                case 'r':  // room: inner wall line with a door gap in the front, furniture hint
                    ln(-id / 2 + 0.4f, -iw / 2 + 0.4f, -id / 2 + 0.4f, iw / 2 - 0.4f);
                    ln(-id / 2 + 0.4f, -iw / 2 + 0.4f, id / 2 - 0.4f, -iw / 2 + 0.4f);
                    ln(-id / 2 + 0.4f, iw / 2 - 0.4f, id / 2 - 0.4f, iw / 2 - 0.4f);
                    ln(id / 2 - 0.4f, -iw / 2 + 0.4f, id / 2 - 0.4f, -iw * 0.18f);
                    ln(id / 2 - 0.4f, iw / 2 - 0.4f, id / 2 - 0.4f, iw * 0.18f);
                    break;
                case 'f':
                    ln(-id / 2, -iw / 2, id / 2, iw / 2);
                    break;
                case 'c':
                    rc(0, 0, 0.3f, iw * 0.9f, true);
                    break;
                default: break;
            }
        }
        if (it.type == ItemType::CheckIn && it.airline >= 0 && wpx > 12.0f * U)   // an airline's own desk shows whose it is
            centredText(Sim::airline(it.airline).code, cc.x, cc.y, WHITE);
        else if (wpx > 26.0f * U) centredText(it.name.c_str(), cc.x, cc.y, WHITE);
        else if (wpx > 9.0f * U && itemShape(it.type) != 'D') centredText(itemCode(it.type), cc.x, cc.y, WHITE);
        if (!problem.empty() && (selected || zoom > 2.5f)) centredText(problem.c_str(), cc.x, cc.y + 14.0f * U, cWarn);
        else if (!problem.empty()) centredText("!", cc.x, cc.y - 12.0f * U, cWarn);
    }

    // the stairs, escalators and lifts of the floors below and above, where they are not joined to
    // this floor: dashed outlines, so their other end can be put right on top. A missing end blinks.
    {
        int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        bool blink = fmod(GetTime(), 0.8) < 0.5;
        std::vector<Rectangle> labels;
        for (int of : {fi - 1, fi + 1}) {
            if (of < 0 || of >= (int)t->floors.size()) continue;
            for (auto& o : t->floors[of].items) {
                if (!isFloorLink(o.type) || floorLinkPartner(*t, of, o, fi) >= 0) continue;
                bool missing = floorLinkOrphan(*t, of, o) && floorLinkTarget(*t, of) == fi;
                Color c = missing ? (blink ? cDosYel : cWarn) : Fade(cDosGray, 0.8f);
                Vec2 k[4];
                o.corners(k);
                for (int i = 0; i < 4; i++) dashLine(w2s(k[i]), w2s(k[(i + 1) % 4]), 4.0f * U, 3.0f * U, c, (float)U);
                Vector2 cc = w2s(o.pos);
                const char* where = of < fi ? "BELOW" : "ABOVE";
                const char* lab = missing ? TextFormat("%s ON F%d %s: ITS OTHER END GOES HERE (LINKFLOORS)", o.name.c_str(), of, where)
                                          : TextFormat("%s (F%d %s)", o.name.c_str(), of, where);
                float lw = (float)txtW(lab), ly = cc.y + (missing ? 16.0f : 10.0f) * U;
                if ((missing || zoom > 1.5f) && labelFree(labels, {cc.x - lw * 0.5f, ly - 6.0f * U, lw, 12.0f * U})) centredText(lab, cc.x, ly, c);
            }
        }
    }

    drawJetways();
    drawTermNav(1);   // queue lines, gate links, design problems

    // drawing in progress
    Vec2 cur = curSnap.p;
    Vector2 cs = w2s(cur);
    std::string readout;
    if (ttool == TTool::Secured || ttool == TTool::Intl || ttool == TTool::Plan) {
        Color c = ttool == TTool::Plan ? (planCut ? cWarn : cOk) : zoneColor(ttool == TTool::Intl ? TZoneType::Intl : TZoneType::Secured);
        if (rectMode) {
            if (pend.size() == 1) {
                neonLine(w2s(pend[0]), cs, c);
                readout = TextFormat("L %.1f m   HDG %.1f", dist(pend[0], cur), headingOf(cur - pend[0]));
            } else if (pend.size() == 2) {
                Vec2 a = pend[0], b = pend[1];
                Vec2 n = perp(normalize(b - a));
                float d = dot(cur - a, n);
                Vector2 q[4] = {w2s(a), w2s(b), w2s(b + n * d), w2s(a + n * d)};
                for (int i = 0; i < 4; i++) neonLine(q[i], q[(i + 1) % 4], c);
                readout = TextFormat("%.1f x %.1f m", dist(a, b), fabsf(d));
            }
        } else if (!pend.empty()) {
            for (size_t i = 0; i + 1 < pend.size(); i++) neonLine(w2s(pend[i]), w2s(pend[i + 1]), c);
            neonLine(w2s(pend.back()), cs, c);
            if (pend.size() >= 2) dashLine(cs, w2s(pend[0]), 5.0f * U, 5.0f * U, Fade(c, 0.6f), (float)U);
            readout = TextFormat("L %.1f m   HDG %.1f", dist(pend.back(), cur), headingOf(cur - pend.back()));
        }
    } else if (ttool == TTool::Wall && !pend.empty()) {
        Color wc = wallKind == WK_QUEUE ? cQueue : wallKind == WK_CONVEYOR ? cStand : WHITE;
        float L = dist(pend.back(), cur);
        for (size_t i = 0; i + 1 < pend.size(); i++) {
            DrawLineEx(w2s(pend[i]), w2s(pend[i + 1]), 2.0f * U, wc);
            L += dist(pend[i], pend[i + 1]);
        }
        DrawLineEx(w2s(pend.back()), cs, 2.0f * U, wc);
        if (wallKind == WK_QUEUE) readout = TextFormat("LINE %.1f m = %d PEOPLE", L, (int)(L / kQueuePitch));
        else if (wallKind == WK_WALL && pend.size() >= 3 && dist(pend[0], cur) * zoom < kPickPx * U) readout = "CLOSE THE ROOM";
        else readout = TextFormat("L %.1f m   HDG %.1f", dist(pend.back(), cur), headingOf(cur - pend.back()));
    } else if (ttool == TTool::Room && mouseInCanvas) {
        int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        const NavRoom* r = navFor(*t, true).roomAt(fi, mouseWorld);
        if (r) readout = r->type == roomType ? TextFormat("ALREADY A %s", roomName(r->type)) : TextFormat("%s: CLICK = MAKE IT A %s", roomName(r->type), roomName(roomType));
        else readout = TextFormat("%s: CLICK INSIDE A ROOM", roomName(roomType));
    } else if (ttool == TTool::Item && mouseInCanvas) {
        TermItem ghost;
        ghost.type = itemType;
        ghost.pos = cur;
        ghost.rot = itemRot;
        int gfi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
        bool ok = insideOrOn(cur, floorPts(*t, gfi));
        if (itemOnWall(itemType)) {
            Vec2 q, o;
            ok = nearestWall(*t, cur, q, o, gfi) && dist(q, cur) <= 30.0f;
            if (ok) { ghost.pos = q; ghost.rot = atan2f(o.y, o.x); dashLine(cs, w2s(q), 3.0f * U, 3.0f * U, WHITE, (float)U); }
        } else if (ok && itemOpening(itemType)) {
            if (termSnapOpening(ghost, true)) dashLine(cs, w2s(ghost.pos), 3.0f * U, 3.0f * U, WHITE, (float)U);
        }
        std::string gp = ok ? itemProblem(*t, *f, ghost) : std::string();
        Color c = ok && gp.empty() ? itemColor(itemType) : cWarn;
        Vec2 k[4];
        ghost.corners(k);
        {   // the ghost: filled, its front edge thick, an arrow out of the front and what stands where
            Vector2 p[4];
            for (int i = 0; i < 4; i++) p[i] = w2s(k[i]);
            DrawTriangle(p[0], p[1], p[2], Fade(c, 0.3f));
            DrawTriangle(p[0], p[2], p[3], Fade(c, 0.3f));
            DrawTriangle(p[0], p[2], p[1], Fade(c, 0.3f));
            DrawTriangle(p[0], p[3], p[2], Fade(c, 0.3f));
        }
        for (int i = 0; i < 4; i++) neonLine(w2s(k[i]), w2s(k[(i + 1) % 4]), c);
        neonLine(w2s(k[1]), w2s(k[2]), c, 3.0f);
        {
            Vec2 fd = {cosf(ghost.rot), sinf(ghost.rot)}, sd = perp(fd);
            float iw, id;
            itemSize(itemType, iw, id);
            float px = std::max(id * zoom, 1.0f), arrowLen = std::max(id * 0.5f + 18.0f * U / std::max(zoom, 0.01f), id * 0.9f);
            Vector2 a0 = w2s(ghost.pos), a1 = w2s(ghost.pos + fd * arrowLen);
            Vector2 h0 = w2s(ghost.pos + fd * (arrowLen - 6.0f * U / std::max(zoom, 0.01f)) + sd * (4.0f * U / std::max(zoom, 0.01f)));
            Vector2 h1 = w2s(ghost.pos + fd * (arrowLen - 6.0f * U / std::max(zoom, 0.01f)) - sd * (4.0f * U / std::max(zoom, 0.01f)));
            DrawLineEx(a0, a1, 2.0f * U, cDosYel);
            DrawTriangle(a1, h0, h1, cDosYel);
            DrawTriangle(a1, h1, h0, cDosYel);
            char sh = itemShape(itemType);
            bool staffed = sh == 'd' || sh == 'k' || sh == 'o' || itemType == ItemType::Security;
            const char* what = itemOnWall(itemType) ? "OUTSIDE" : itemOpening(itemType) ? "WALKED THROUGH THIS WAY" : staffed ? "PASSENGERS QUEUE HERE" : "FRONT";
            Vector2 tp = w2s(ghost.pos + fd * (arrowLen + 9.0f * U / std::max(zoom, 0.01f)));
            centredText(what, tp.x, tp.y, cDosYel);
            if (staffed && px > 6.0f * U) {   // the staff side, behind the counter
                Vector2 bp = w2s(ghost.pos - fd * (id * 0.5f + 7.0f * U / std::max(zoom, 0.01f)));
                centredText(itemType == ItemType::GateDesk ? "AGENTS (2 LINES)" : "STAFF", bp.x, bp.y, Fade(cDosYel, 0.8f));
            }
            Vector2 cp = w2s(ghost.pos);
            centredText(TextFormat(phone() ? "%.0f DEG  (TURN = 90)" : "%.0f DEG  (R = TURN 90, SHIFT+R = 15)", fmodf(deg(ghost.rot) + 720.0f, 360.0f)), cp.x, cp.y + std::max(px, iw * zoom) * 0.5f + 18.0f * U, WHITE);
        }
        if (!ok) readout = "outside terminal";
        else if (!gp.empty()) readout = std::string(itemName(itemType)) + ": " + gp;
        else readout = TextFormat("%s  -  %s ZONE  OK", itemName(itemType), paxZoneName(zoneAt(*f, cur)));
    } else if (ttool == TTool::Jetway && jetGate >= 0 && mouseInCanvas) {
        if (const TermItem* g = byId(f->items, jetGate)) {
            dashLine(w2s(g->pos), w2s(mouseWorld), 6.0f * U, 4.0f * U, WHITE, (float)U);
            for (auto& s : ap->stands) {
                Vec2 dv = mouseWorld - s.pos;
                if (fabsf(dot(dv, s.nose())) > s.length * 0.5f || fabsf(dot(dv, s.side())) > s.width * 0.5f) continue;
                float gap = standTerminalGap(s, *t, std::max(0, std::min(floorIdx, (int)t->floors.size() - 1)));
                readout = TextFormat("STAND %s   %.1f m from terminal  %s", s.name.c_str(), gap, gap <= kJetwayMaxGap ? "OK" : "TOO FAR");
                break;
            }
        }
    }
    for (auto& p : pend) {
        Vector2 q = w2s(p);
        DrawRectangleLinesEx({q.x - 3.0f * U, q.y - 3.0f * U, 6.0f * U, 6.0f * U}, (float)U, WHITE);
    }
    if (ttool != TTool::Select) drawSnapMarker(readout);

    // floor title + zone legend
    float x = canvas.x + 10.0f * U, y = canvas.y + 8.0f * U;
    if (phone()) {   // the floor is on its button above; the legend goes along the foot of the map
        y = canvas.y + canvas.height - 13.0f * U;
        DrawRectangleRec({canvas.x, y - 2.0f * U, canvas.width, 13.0f * U}, Fade(BLACK, 0.7f));
    } else {
        DrawRectangleRec({canvas.x, canvas.y, canvas.width, 48.0f * U}, Fade(BLACK, 0.7f));   // keeps the title readable over the plan
        txt(TextFormat("TERMINAL %s    FLOOR %d/%d   %s", t->name.c_str(), std::min(floorIdx, (int)t->floors.size() - 1) + 1,
                       (int)t->floors.size(), f->label.c_str()), x, y, cDosYel, 2);
        y += 26.0f * U;
    }
    auto legend = [&](const char* label, Color c) {
        DrawRectangleRec({x, y + 1.0f * U, 8.0f * U, 8.0f * U}, Fade(c, 0.5f));
        DrawRectangleLinesEx({x, y + 1.0f * U, 8.0f * U, 8.0f * U}, (float)U, c);
        txt(label, x + 12.0f * U, y, c);
        x += txtW(label) + 26.0f * U;
    };
    legend("FREE ZONE (LANDSIDE)", cZoneFree);
    legend("SECURED ZONE", cZoneSecured);
    legend("INTERNATIONAL ZONE", cZoneIntl);
    legend("OUTSIDE BOUNDARY", cTerminal);
    legend("WALL", WHITE);
    legend("QUEUE LINE", cQueue);
}

// What the walking grid knows about this floor. Pass 0: the rooms (drawn under the walls).
// Pass 1: what queue lines serve, which stands each gate serves, and the design problems.
void CadEditor::drawTermNav(int pass) {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) return;
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    TermNav& nav = navFor(*t, dragging);   // while something is dragged the last good grid is shown
    if (fi >= (int)nav.floors.size()) return;

    if (pass == 0) {
        struct Run { int room; int x0, x1, y; };
        static std::vector<Run> runs;
        static int key[3] = {-1, -1, -1};
        const NavFloor& nf = nav.floors[fi];
        if (key[0] != t->id || key[1] != fi || key[2] != nav.version) {
            key[0] = t->id; key[1] = fi; key[2] = nav.version;
            runs.clear();
            for (size_t ri = 0; ri < nav.rooms.size(); ri++) {
                const NavRoom& r = nav.rooms[ri];
                if (r.floor != fi || !r.closed) continue;
                std::vector<int> cells = r.cells;
                std::sort(cells.begin(), cells.end());
                for (size_t i = 0; i < cells.size();) {
                    size_t j = i;
                    while (j + 1 < cells.size() && cells[j + 1] == cells[j] + 1 && cells[j + 1] / nf.w == cells[i] / nf.w) j++;
                    runs.push_back({(int)ri, cells[i] % nf.w, cells[j] % nf.w, cells[i] / nf.w});
                    i = j + 1;
                }
            }
        }
        for (auto& rn : runs) {
            if (rn.room >= (int)nav.rooms.size()) continue;
            const NavRoom& r = nav.rooms[rn.room];
            bool selected = tsel.kind == 1 && tsel.id == r.zone;
            Color c = r.problem.empty() ? roomColor(r.type) : cWarn;
            Vector2 a = w2s({nf.org.x + rn.x0 * kNavCell, nf.org.y + (rn.y + 1) * kNavCell});
            Vector2 b = w2s({nf.org.x + (rn.x1 + 1) * kNavCell, nf.org.y + rn.y * kNavCell});
            DrawRectangleRec({a.x, a.y, b.x - a.x + 0.5f, b.y - a.y + 0.5f}, Fade(c, selected ? 0.42f : 0.24f));
        }
        for (auto& r : nav.rooms) {
            if (r.floor != fi) continue;
            const TermZone* z = byId(f->zones, r.zone);
            if (!z || z->pts.empty()) continue;
            bool selected = tsel.kind == 1 && tsel.id == r.zone;
            bool bad = !r.problem.empty();
            Color c = bad ? cWarn : roomColor(z->type);
            Vector2 sp = w2s(z->pts[0]);
            float dm = (selected ? 5.0f : 3.5f) * U;   // the room's marker: a small diamond
            Vector2 d4[4] = {{sp.x, sp.y - dm}, {sp.x + dm, sp.y}, {sp.x, sp.y + dm}, {sp.x - dm, sp.y}};
            for (int i = 0; i < 4; i++) DrawLineEx(d4[i], d4[(i + 1) % 4], (float)U, c);
            if (r.closed && !bad) {
                Vector2 lp = w2s(r.centre);
                float span = sqrtf(fmaxf(r.area, 1.0f)) * zoom;
                float rent = roomRent(z->type) * r.area;
                if (span > 34.0f * U) centredText(roomName(z->type), lp.x, lp.y - 9.0f * U, c);
                if (span > 80.0f * U)
                    centredText(rent > 0 ? TextFormat("%.0f m2  RENT %.0f/DAY", r.area, rent) : TextFormat("%.0f m2", r.area), lp.x, lp.y + 9.0f * U, Fade(c, 0.8f));
            } else centredText(roomName(z->type), sp.x, sp.y - 16.0f * U, c);   // what is wrong is said by its problem marker
        }
        return;
    }

    // ---- queue lines: what each one serves; where people line up when none is drawn
    for (auto& q : nav.queues) {
        if (q.floor != fi || q.pts.size() < 2) continue;
        if (q.wall < 0) {
            if (zoom < 2.2f) continue;
            for (size_t i = 0; i + 1 < q.pts.size(); i++) dashLine(w2s(q.pts[i]), w2s(q.pts[i + 1]), 2.0f * U, 5.0f * U, Fade(cQueue, 0.4f), (float)U);
            continue;
        }
        const TermWall* w = byId(f->walls, q.wall);
        if (!w || w->pts.size() < 2 || zoom < 1.4f) continue;
        Vec2 mid = w->pts[0];   // the label sits over the middle of the longest stretch
        float longest = 0;
        for (size_t i = 0; i + 1 < w->pts.size(); i++)
            if (dist(w->pts[i], w->pts[i + 1]) > longest) { longest = dist(w->pts[i], w->pts[i + 1]); mid = (w->pts[i] + w->pts[i + 1]) * 0.5f; }
        Vector2 tp = w2s(mid);
        if (q.services.empty()) centredText("LINE REACHES NO DESK", tp.x, tp.y - 9.0f * U, cWarn);
        else if (zoom > 2.2f || (tsel.kind == 2 && tsel.id == w->id))
            centredText(TextFormat("%s x%d  %d PEOPLE", svcName(q.kind), (int)q.services.size(), (int)(q.length() / kQueuePitch)), tp.x, tp.y - 9.0f * U, cQueue);
    }

    // ---- which stands each gate serves (the bridges are drawn; a ground gate serves whoever needs one)
    for (auto& it : f->items) {
        if (it.type != ItemType::Gate && it.type != ItemType::BusGate) continue;
        std::string names;
        int n = ap->standsOfGate(it.id, &names);
        Vector2 q = w2s(it.pos + Vec2{cosf(it.rot), sinf(it.rot)} * 5.0f);
        if (it.type == ItemType::BusGate) {
            if (n == 0) centredText("NO STAND WITHOUT A BRIDGE YET", q.x, q.y, cDosGray);
            else if (zoom > 1.2f) centredText(TextFormat("> ANY OF %d STANDS", n), q.x, q.y, Fade(cRunway, 0.9f));
        } else if (n == 0) centredText("NO BRIDGE YET", q.x, q.y, cWarn);
        else if (zoom > 1.2f) centredText(("> " + names).c_str(), q.x, q.y, Fade(cRunway, 0.9f));
    }

    // ---- design problems found on the walking grid
    Vector2 m = GetMousePosition();
    std::vector<Rectangle> taken;
    for (auto& is : nav.issues) {
        if (is.floor != fi) continue;
        Vector2 q = w2s(is.at);
        float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 5.0f);
        DrawRing(q, 6.0f * U, (7.5f + pulse * 2.0f) * U, 0, 360, 24, cWarn);
        centredText("!", q.x, q.y, cWarn);
        bool hov = mouseInCanvas && fabsf(m.x - q.x) + fabsf(m.y - q.y) < 16.0f * U;
        std::string s = is.text;
        if (!hov) {   // the headline only; the whole text on hover and in the floor's properties
            s = issueHeadline(s);
            float tw = txtW(s.c_str());
            float tx = fminf(fmaxf(q.x - tw * 0.5f, canvas.x + 4.0f * U), canvas.x + canvas.width - tw - 4.0f * U);
            Rectangle box = {tx - 3.0f * U, q.y + 10.0f * U, tw + 6.0f * U, 12.0f * U};
            if (!labelFree(taken, box)) continue;   // another problem's label is there: hover the ring to read it
            DrawRectangleRec(box, Fade(BLACK, 0.8f));
            txt(s.c_str(), tx, q.y + 11.0f * U, cWarn);
            continue;
        }
        // hovered: the whole text, what is wrong and after DO THIS what to build, over several lines
        std::vector<std::string> lines;
        std::string line;
        size_t dt = s.find(" DO THIS:");
        for (size_t i = 0; i < s.size();) {
            if (i == dt + 1 && !line.empty()) { lines.push_back(line); line.clear(); }   // the advice on a line of its own
            size_t j = s.find(' ', i);
            if (j == std::string::npos) j = s.size();
            std::string word = s.substr(i, j - i);
            if (!word.empty()) {
                std::string trial = line.empty() ? word : line + " " + word;
                if (!line.empty() && txtW(trial.c_str()) > 520.0f * U) { lines.push_back(line); line = word; }
                else line = trial;
            }
            i = j + 1;
        }
        if (!line.empty()) lines.push_back(line);
        float tw = 0;
        for (auto& l : lines) tw = fmaxf(tw, (float)txtW(l.c_str()));
        float tx = fminf(fmaxf(q.x - tw * 0.5f, canvas.x + 4.0f * U), canvas.x + canvas.width - tw - 4.0f * U);
        float lh = 12.0f * U;
        DrawRectangleRec({tx - 4.0f * U, q.y + 10.0f * U, tw + 8.0f * U, lh * lines.size() + 4.0f * U}, Fade(BLACK, 0.92f));
        DrawRectangleLinesEx({tx - 4.0f * U, q.y + 10.0f * U, tw + 8.0f * U, lh * lines.size() + 4.0f * U}, (float)U, cWarn);
        bool advice = false;
        for (size_t k = 0; k < lines.size(); k++) {
            if (lines[k].rfind("DO THIS", 0) == 0) advice = true;
            txt(lines[k].c_str(), tx, q.y + 12.0f * U + lh * k, advice ? cDosYel : cWarn);
        }
    }
}

void CadEditor::drawTermSide() {
    PolyArea* t = term();
    if (!t) return;
    float y = side.y + 4.0f * U;
    if (phone()) y = sheets[SH_TOOLS].y;   // phones: the TOOLS sheet (the settings and properties have sheets of their own)
    if (!phone()) sideItem(y, TextFormat("TERMINAL %s", t->name.c_str()), false, cDosYel);
    if (sideItem(y, "< BACK TO AIRPORT", false, WHITE)) { leaveTerminal(); return; }
    y += 4.0f * U;

    // floors, top floor first like a building section
    int n = (int)t->floors.size();
    floorIdx = std::max(0, std::min(floorIdx, n - 1));
    for (int i = n - 1; i >= 0; i--)
        if (sideItem(y, TextFormat("  F%d  %s", i, t->floors[i].label.c_str()), i == floorIdx, WHITE)) {
            floorIdx = i;
            tsel = {};
            pend.clear();
            jetGate = -1;
        }
    if (sideItem(y, "  + ADD FLOOR", false, cOk)) {
        pushUndo();
        Floor f;
        f.label = n == 0 ? "GROUND" : n == 1 ? "DEPARTURES" : "FLOOR " + std::to_string(n);
        t->floors.push_back(f);
        floorIdx = (int)t->floors.size() - 1;
        tsel = {};
        ap->resolve();
        say("Floor added. Rename it in the properties panel (e.g. ARRIVALS, DEPARTURES, BUS GATES).");
    }
    if (sideItem(y, "  - REMOVE FLOOR", false, cWarn)) {
        if (t->floors.size() > 1) {
            pushUndo();
            t->floors.erase(t->floors.begin() + floorIdx);
            floorIdx = std::max(0, floorIdx - 1);
            tsel = {};
            ap->resolve();
            say("Floor removed (UNDO restores it).");
        } else say("A terminal needs at least one floor.");
    }
    y += 4.0f * U;

    if (sideItem(y, "SELECT / EDIT", ttool == TTool::Select, WHITE)) setTTool(TTool::Select);
    if (floorIdx > 0) {   // an upper floor may be another shape than the ground floor
        if (sideItem(y, "  FLOOR AREA: ADD", ttool == TTool::Plan && !planCut, cTerminal)) {
            setTTool(TTool::Plan);
            planCut = false;
            say("ADD AREA: draw what this floor gets more than now. It may reach out over the apron: vehicles pass under it, but no parking area, vehicle park or taxi path may lie there.");
        }
        if (sideItem(y, "  FLOOR AREA: CUT", ttool == TTool::Plan && planCut, cTerminal)) {
            setTTool(TTool::Plan);
            planCut = true;
            say("CUT AREA: draw what is taken away from this floor.");
        }
    }
    if (sideItem(y, "  SECURED ZONE:", ttool == TTool::Secured, cZoneSecured)) setTTool(TTool::Secured);
    if (sideItem(y, "  INTL ZONE:", ttool == TTool::Intl, cZoneIntl)) setTTool(TTool::Intl);
    if (sideItem(y, "  WALL:", ttool == TTool::Wall && wallKind == WK_WALL, WHITE)) {
        setTTool(TTool::Wall);
        wallKind = WK_WALL;
        say("WALL: click its points. Walls are what keeps people out of a zone and what makes a room. Doors and checkpoints go into them.");
    }
    if (sideItem(y, TextFormat("  ROOM: %s", roomName(roomType)), ttool == TTool::Room, roomColor(roomType))) {
        setTTool(TTool::Room);
        palCat = IC_COUNT;
        say("ROOM: click inside a space closed by walls (with a DOOR in them) to give it a use. Pick the use under ROOMS in the palette.");
    }
    if (sideItem(y, "  QUEUE LINE:", ttool == TTool::Wall && wallKind == WK_QUEUE, cQueue)) {
        setTTool(TTool::Wall);
        wallKind = WK_QUEUE;
        say("QUEUE LINE: first click where the first person waits (in front of the desk or lane), then draw back along the way the line should form.");
    }
    if (sideItem(y, "  CONVEYOR BELT:", ttool == TTool::Wall && wallKind == WK_CONVEYOR, cStand)) { setTTool(TTool::Wall); wallKind = WK_CONVEYOR; }
    if (phone()) {   // phones: the objects have a sheet of their own
        if (sideItem(y, ttool == TTool::Item ? TextFormat("OBJECT: %s  (CHANGE)", itemName(itemType)) : "OBJECTS: DESKS, GATES, SEATS ...",
                     ttool == TTool::Item, cDosYel)) { openSheet(SH_OBJECTS); return; }
    } else
        sideItem(y, ttool == TTool::Item ? TextFormat("  OBJECT: %s", itemName(itemType)) : "  OBJECTS: PALETTE ON THE LEFT", ttool == TTool::Item, cDosYel);
    if (sideItem(y, "  JETWAY:", ttool == TTool::Jetway, WHITE)) { setTTool(TTool::Jetway); say("JETWAY: click a gate, then a stand within 10 m of the terminal."); }
    if (phone()) { sheets[SH_TOOLS].y = y; return; }

    drawSettingsItems(y);
    propY = y + 6.0f * U;
    drawTermProps();
}

void CadEditor::drawTermProps() {
    PolyArea* t = term();
    Floor* f = curFloor();
    if (!t || !f) return;
    std::string v;
    auto fval = [&](const std::string& s) { return (float)atof(s.c_str()); };

    DrawLineEx({side.x, propY}, {side.x + side.width, propY}, (float)U, cDosCyan);
    propY += 4.0f * U;

    TermItem* it = tsel.kind == 3 ? byId(f->items, tsel.id) : nullptr;
    TermZone* z = tsel.kind == 1 ? byId(f->zones, tsel.id) : nullptr;
    TermWall* w = tsel.kind == 2 ? byId(f->walls, tsel.id) : nullptr;
    int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
    TermNav& nav = navFor(*t, dragging);
    auto wrapInfo = [&](const std::string& s, Color c) {   // a long text over several lines of the panel
        float maxW = side.width - 14.0f * U;
        std::string line;
        for (size_t i = 0; i < s.size();) {
            size_t j = s.find(' ', i);
            if (j == std::string::npos) j = s.size();
            std::string word = s.substr(i, j - i);
            std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && txtW(trial.c_str()) > maxW) { infoLine(line.c_str(), c); line = word; }
            else line = trial;
            i = j + 1;
        }
        if (!line.empty()) infoLine(line.c_str(), c);
    };

    if (it) {
        infoLine(TextFormat("%s %s", itemName(it->type), it->name.c_str()), cDosYel);
        v = it->name;
        if (field("NAME", v, "ti.name") && !v.empty()) { pushUndo(); it->name = v; }
        v = num(deg(it->rot), 0);
        if (field("ROTATION", v, "ti.rot")) { pushUndo(); it->rot = rad(fval(v)); itemRot = it->rot; }
        v = num(it->pos.x);
        if (field("X", v, "ti.x")) { pushUndo(); it->pos.x = fval(v); }
        v = num(it->pos.y);
        if (field("Y", v, "ti.y")) { pushUndo(); it->pos.y = fval(v); }
        v = paxZoneName(zoneAt(*f, it->pos));
        field("ZONE", v, nullptr);
        if (!itemOnWall(it->type) && !phone()) infoLine(itemOpening(it->type) ? "R = TURN IT ROUND" : "R = TURN 90   SHIFT+R = 15", cDosGray);
        // how it serves passengers: positions, seconds per passenger, its line
        {
            int lanes = 0, kind = 0, qi = -1;
            for (auto& sv : nav.services)
                if (sv.item == it->id && sv.floor == fi) { lanes++; kind = sv.kind; qi = sv.queue; }
            if (lanes) {
                v = TextFormat("%d x %.0f s EACH", lanes, svcTime(kind));
                field("SERVES", v, nullptr);
                v = qi >= 0 && qi < (int)nav.queues.size() && nav.queues[qi].wall >= 0
                        ? TextFormat("DRAWN: %d PAX", (int)(nav.queues[qi].length() / kQueuePitch)) : "NOT DRAWN";
                field("QUEUE LINE", v, nullptr);
                if (qi >= 0 && qi < (int)nav.queues.size()) {   // behind that it goes on in rows as far as the floor goes
                    int room = (int)(nav.queues[qi].room() / kQueuePitch);
                    v = TextFormat("%d PAX", room);
                    field("FLOOR FOR", v, nullptr);
                    if (room < 40) wrapInfo("THERE IS LITTLE FLOOR BEHIND IT: A LONGER LINE CROWDS TOGETHER AT ITS END.", cDosYel);
                }
            }
        }
        if (it->type == ItemType::GateDesk) {
            v = "NO GATE WITHIN 25 m !";
            for (auto& sv : nav.services)
                if (sv.item == it->id && sv.gate >= 0)
                    if (const TermItem* g = byId(f->items, sv.gate)) v = g->name;
            field("BOARDS GATE", v, nullptr);
            infoLine("AGENTS (CLICK) - EACH HAS ITS OWN LINE:", cDosGray);
            if (int k = propButtons({"1 AGENT, 1 LINE", "2 AGENTS, 2 LINES"}, it->staff == 2 ? 1 : 0); k >= 0 && k + 1 != (it->staff == 2 ? 2 : 1)) {
                pushUndo();
                it->staff = k == 1 ? 2 : 1;
                say("Gate desk %s: %d agent(s), %d line(s). Each agent lets passengers through, so two board twice as fast (two gate agents are hired for it).",
                    it->name.c_str(), it->staff, it->staff);
            }
        }
        if (it->type == ItemType::Connector) {
            // the connectors of the other terminals it joins (same kind of zone), with the ride
            PaxZone zh = zoneAt(*f, it->at(3.0f + 1.2f, 0));
            int n = 0;
            for (auto& ot : ap->terminals) {
                if (ot.id == t->id) continue;
                for (size_t ofi = 0; ofi < ot.floors.size(); ofi++)
                    for (auto& o : ot.floors[ofi].items) {
                        if (o.type != ItemType::Connector) continue;
                        if (zoneAt(ot.floors[ofi], o.at(3.0f + 1.2f, 0)) != zh) continue;
                        float m = dist(o.pos, it->pos);
                        v = TextFormat("%s %s %.0f m: %s %.1f MIN", ot.name.c_str(), o.name.c_str(), m, m <= kConnectorTunnel ? "WALK TUNNEL" : "TRAIN",
                                       connectorSecs(m) / 60.0f);
                        field(n++ == 0 ? "JOINS" : "", v, nullptr);
                    }
            }
            if (!n) wrapInfo("IT JOINS NOTHING YET: PUT AN AIRSIDE CONNECTOR INTO THE OTHER TERMINAL TOO, IN THE SAME KIND OF ZONE.", cWarn);
            wrapInfo(TextFormat("PASSENGERS WHOSE GATE, CHECK-IN, BELT OR EXIT IS IN THE OTHER TERMINAL RIDE OVER: UNDER %.0f M A TUNNEL WITH MOVING WALKWAYS, "
                                "FURTHER A PEOPLE-MOVER TRAIN. A SATELLITE NEEDS NO ENTRANCE: ITS PASSENGERS CHECK IN AND PASS SECURITY IN THE MAIN TERMINAL.",
                                kConnectorTunnel), cDosGray);
        }
        if (it->type == ItemType::MovingWalk) {
            float iw, il;
            itemSize(*it, iw, il);
            v = num(il, 0);
            if (field("LENGTH m", v, "ti.len") && fval(v) > 0) {
                pushUndo();
                it->len = clampf(fval(v), 6, 300);
                say("Moving walkway %s is %.0f m long now: %.0f s on it instead of %.0f s walking.", it->name.c_str(), it->len,
                    (it->len + 1.8f) / (1.3f + kWalkwaySpeed), (it->len + 1.8f) / 1.3f);
            }
            infoLine("BELTS (CLICK):", cDosGray);
            if (int k = propButtons({"ONE WAY", "BOTH WAYS"}, it->staff == 2 ? 1 : 0); k >= 0 && k + 1 != (it->staff == 2 ? 2 : 1)) {
                pushUndo();
                it->staff = k == 1 ? 2 : 1;
            }
            wrapInfo(it->staff == 2 ? "TWO BELTS: ONE EACH WAY. PEOPLE STEP ON AT AN END AND WALK ON IT, HALF AGAIN AS FAST."
                                    : "ONE BELT, THE WAY THE ARROWS POINT: TURN IT ROUND (R TWICE) FOR THE OTHER WAY.", cDosGray);
        }
        if (it->type == ItemType::CheckIn) {
            v = it->airline < 0 ? "ANY (COMMON USE)" : Sim::airline(it->airline).name;
            int to = it->airline;
            if (field("AIRLINE", v, "ti.al")) {   // a name, its beginning or the two letters; ANY = every airline
                std::string q;
                for (char ch : v) q += (char)toupper(ch);
                int hit = -1;
                for (int a = 0; a < kAirlineCount && !q.empty(); a++) if (q == Sim::airline(a).code || q == Sim::airline(a).name) hit = a;
                for (int a = 0; a < kAirlineCount && hit < 0 && q.size() > 1; a++) if (std::string(Sim::airline(a).name).rfind(q, 0) == 0) hit = a;
                if (hit >= 0) to = hit;
                else if (q.empty() || q[0] == 'A') to = -1;
                else say("No airline called %s. Type its name, its two letters (BW), or ANY.", q.c_str());
            }
            if (int k = propButtons({"ANY", "< BEFORE", "NEXT >"}, it->airline < 0 ? 0 : -1); k >= 0)
                to = k == 0 ? -1 : (it->airline + (k == 1 ? -1 : 1) + kAirlineCount + (it->airline < 0 && k == 1 ? 1 : 0)) % kAirlineCount;
            if (to != it->airline) { pushUndo(); it->airline = to; }
            wrapInfo(it->airline < 0 ? "THE PLANNER GIVES THIS DESK TO THE FLIGHTS THAT OPEN CHECK-IN"
                                     : "ONLY THIS AIRLINE'S FLIGHTS CHECK IN HERE", cDosGray);
        }
        if (it->type == ItemType::Gate || it->type == ItemType::BusGate) {
            const bool ground = it->type == ItemType::BusGate;
            std::string names;
            int n = ap->standsOfGate(it->id, &names);
            v = ground ? (n ? TextFormat("ANY OF %d", n) : "NONE YET") : n ? names : "NO STAND !";
            field("STANDS", v, nullptr);
            for (auto& s : ap->stands)
                if (s.boarding == Boarding::Jetway && (s.gateId == it->id || s.gate2Id == it->id)) {
                    // a bridge to two floors: what this gate is for (set on the stand, airport map)
                    std::string role;
                    if (s.gate2Id >= 0) {
                        if (s.bridgeUse == BU_DOM_INTL) role = ap->gateOfStand(s, nullptr, nullptr, false, 1) == it ? " (INTL)" : " (DOMESTIC)";
                        else role = ap->gateOfStand(s, nullptr, nullptr, true) == it ? " (ARRIVALS)" : " (DEPARTURES)";
                    }
                    v = "STAND " + s.name + role;
                    field("JETWAY TO", v, nullptr);
                    std::string bp = ap->bridgeProblem(s);
                    if (!bp.empty()) wrapInfo(bp, cWarn);
                }
            wrapInfo(!ground ? "JETWAY GATE: FLOOR 1 OR 2. LINKING A STAND WITHIN 10 M BUILDS THE BRIDGE. ONE BRIDGE CAN SERVE GATES ON TWO FLOORS."
                             : "GROUND GATE: IT BELONGS TO NO STAND. A FLIGHT ON A REMOTE OR CONTACT STAND IS GIVEN THE GROUND GATE THAT IS FREE; THE BIG AIRCRAFT GET THE GATES WITH THE MOST AGENTS.", cDosGray);
            if (!ground && propButton("LINK ITS STAND >")) {
                int id = it->id;
                setTTool(TTool::Jetway);
                jetGate = id;
                say("Click the stand its bridge leads to (the linked stand again = unlink). Esc = done.");
                return;
            }
            // its desks now, and what the standard gate for its biggest stand has
            int desks = 0, agents = 0;
            for (auto& sv : nav.services)
                if (sv.floor == fi && sv.kind == SV_GATEDESK && sv.gate == it->id && sv.item != it->id) { desks++; agents++; }
            char code = 0;
            for (auto& s : ap->stands) if (s.gateId == it->id || s.gate2Id == it->id) code = std::max(code, standCodeForSize(s.width, s.length));
            v = desks ? TextFormat("%d AGENT(S)", agents) : "NONE: SCANNED AT THE DOOR";
            field("GATE DESKS", v, nullptr);
            if (ground) {   // a small gate or a big one: which aircraft it gets first
                infoLine("SIZE OF THIS GATE (CLICK):", cDosGray);
                if (int k = propButtons({"1 DESK", "2 DESKS", "3 DESKS"}, desks > 0 ? (desks + 1) / 2 - 1 : -1); k >= 0) {
                    pushUndo();
                    say("%s UNDO takes it back.", gateKit(*ap, *t, fi, it->id, nullptr, k + 1).c_str());
                    return;
                }
                wrapInfo("TWO AGENTS A DESK. 1 DESK: UP TO ABOUT 150 PASSENGERS, 2 DESKS: 300, 3 DESKS: THE GIANTS.", cDosGray);
            } else if (propButton(TextFormat("STANDARD GATE: %c, %d DESK%s", code ? code : 'C', gateKitDesks(code ? code : 'C'), gateKitDesks(code ? code : 'C') > 1 ? "S" : ""))) {
                gateKitCmd(false);
                return;
            }
        }
        if (isFloorLink(it->type)) {
            // which floors this end is joined to, and the button that adds the missing other end
            std::string joins;
            for (int of : {fi - 1, fi + 1}) {
                int p = floorLinkPartner(*t, fi, *it, of);
                if (p >= 0) joins += (joins.empty() ? "" : " + ") + floorTitle(*t, of);
            }
            v = joins.empty() ? "NO OTHER FLOOR !" : joins;
            field("JOINS", v, nullptr);
            if (joins.empty() && t->floors.size() > 1) {
                int to = floorLinkTarget(*t, fi);
                if (propButton(TextFormat(it->type == ItemType::Elevator ? "ADD OTHER ENDS (EVERY FLOOR)" : "ADD OTHER END ON F%d", to))) {
                    pushUndo();
                    std::vector<int> fl;
                    std::string nm = it->name;
                    addFloorLinkEnds(*ap, *t, fi, it->id, &fl);
                    ap->resolve();
                    std::string list;
                    for (int k : fl) list += (list.empty() ? "" : ", ") + floorTitle(*t, k);
                    say("%s: its other end was added on %s at the same spot - the floors are joined here now.", nm.c_str(), list.c_str());
                    return;
                }
                wrapInfo("IT JOINS NOTHING YET: ITS OTHER END MUST STAND ON THE NEXT FLOOR AT THE SAME SPOT.", cWarn);
            } else if (t->floors.size() < 2) wrapInfo("IT JOINS TWO FLOORS: ADD A FLOOR FIRST (+ ADD FLOOR).", cWarn);
            wrapInfo("ONE END ON EACH FLOOR, AT THE SAME SPOT. BOTH ENDS MOVE, TURN AND ERASE TOGETHER.", cDosGray);
        }
        std::string problem = itemProblem(*t, *f, *it);
        if (problem.empty()) infoLine("STATUS: OK", cOk);
        else wrapInfo(problem, cWarn);
    } else if (z && isRoom(z->type)) {
        const NavRoom* r = nullptr;
        for (auto& e : nav.rooms) if (e.zone == z->id) r = &e;
        infoLine(TextFormat("ROOM: %s", roomName(z->type)), cDosYel);
        if (propButton("CHANGE USE >")) {
            pushUndo();
            int n = (int)z->type + 1;
            if (n >= (int)TZoneType::Count) n = (int)TZoneType::Office;
            z->type = roomType = (TZoneType)n;
        }
        float rate = roomRent(z->type);
        if (r && r->closed) {
            v = num(r->area, 0);
            field("AREA m2", v, nullptr);
            v = std::to_string(r->doors);
            field("DOORS", v, nullptr);
            if (rate > 0) {
                v = TextFormat("%.0f  (%g / m2)", rate * r->area, rate);
                field("RENT / DAY", v, nullptr);
            }
        }
        wrapInfo(rate > 0 ? "A TENANT FITS IT OUT AND RUNS IT. WE ONLY COLLECT THE RENT." : "OUR OWN ROOM: FURNISHED BY ITS USE, NO RENT.", cDosGray);
        wrapInfo("ITS SHAPE IS THE WALLS AROUND IT: MOVE THE WALLS TO CHANGE IT.", cDosGray);
        if (!r || r->problem.empty()) infoLine("STATUS: OK", cOk);
        else wrapInfo(r->problem, cWarn);
    } else if (z) {
        infoLine(z->type == TZoneType::Intl ? "INTERNATIONAL ZONE" : "SECURED ZONE", cDosYel);
        v = std::to_string(z->pts.size());
        field("CORNERS", v, nullptr);
        v = num(fabsf(polyArea(z->pts)), 0);
        field("AREA m2", v, nullptr);
        std::string problem = zoneProblem(*t, *f, *z);
        infoLine(problem.empty() ? "STATUS: OK" : problem.c_str(), problem.empty() ? cOk : cWarn);
    } else if (w) {
        infoLine(wallKindName(w->kind), cDosYel);
        v = std::to_string(w->pts.size());
        field("POINTS", v, nullptr);
        float L = 0;
        for (size_t i = 0; i + 1 < w->pts.size(); i++) L += dist(w->pts[i], w->pts[i + 1]);
        v = num(L);
        field("LENGTH m", v, nullptr);
        if (w->kind == WK_QUEUE) {
            const NavQueue* q = nullptr;
            for (auto& e : nav.queues) if (e.floor == fi && e.wall == w->id) q = &e;
            v = std::to_string((int)(L / kQueuePitch));
            field("ROOM FOR", v, nullptr);
            v = q && !q->services.empty() ? TextFormat("%d x %s", (int)q->services.size(), svcName(q->kind)) : "NOTHING !";
            field("LEADS TO", v, nullptr);
            if (propButton("SWAP HEAD AND TAIL")) {
                pushUndo();
                std::reverse(w->pts.begin(), w->pts.end());
                w->svc = -1;   // its head is somewhere else now: it serves what stands there
            }
            if (q && !q->services.empty()) wrapInfo("PEOPLE JOIN AT THE TAIL AND MOVE UP ONE BY ONE. THE HEAD (DOT) IS WHERE THE FIRST ONE WAITS.", cDosGray);
            else wrapInfo("ITS HEAD (DOT) MUST BE IN FRONT OF A DESK, KIOSK OR CHECKPOINT - WITHIN 9 m OF WHERE THE PASSENGER IS SERVED.", cWarn);
        } else if (w->kind == WK_WALL) wrapInfo("NOBODY WALKS THROUGH A WALL. PUT A DOOR OR A CHECKPOINT INTO IT FOR AN OPENING.", cDosGray);
    } else if (tsel.kind == 4) {
        infoLine(TextFormat("OUTLINE OF F%d", floorIdx), cDosYel);
        v = std::to_string(floorPts(*t, fi).size());
        field("CORNERS", v, nullptr);
        v = num(floorArea(*t, fi), 0);
        field("AREA m2", v, nullptr);
        wrapInfo("DRAG A CORNER, OR A WALL BY ITS MIDDLE. GATES AND DOORS GO ALONG WITH THEIR WALL. ADD AREA / CUT AREA DRAW A PIECE MORE OR LESS.", cDosGray);
        if (!f->outline.empty() && propButton("SAME AS THE GROUND FLOOR")) { termResetPlan(); return; }
    } else {
        infoLine(TextFormat("FLOOR F%d", floorIdx), cDosYel);
        v = f->label;
        if (field("FLOOR NAME", v, "tf.label") && !v.empty()) { pushUndo(); f->label = v; }
        v = num(f->height);
        if (field("HEIGHT m", v, "tf.h") && fval(v) > 0) { pushUndo(); f->height = clampf(fval(v), 2.5f, 40); ap->resolve(); }
        v = num(snapStep);
        if (field("SNAP STEP m", v, "tf.snap") && fval(v) > 0) snapStep = clampf(fval(v), 0.1f, 500);
        if (fi > 0) {
            v = num(floorArea(*t, fi), 0);
            field("AREA m2", v, nullptr);
            infoLine(f->outline.empty() ? "SHAPE: AS THE GROUND FLOOR" : hasOverhang(*t, fi) ? "REACHES OUT ON COLUMNS" : "SHAPE: ITS OWN", cDosGray);
            if (propButton("CHANGE ITS OUTLINE >")) {
                setTTool(TTool::Select);
                tsel = {4, 0};
                say("The outline of F%d: drag a corner, or a wall by its middle. ADD AREA draws a piece more.", fi);
                return;
            }
        }
        int gates = 0, problems = 0;
        for (auto& i2 : f->items) {
            if (isGate(i2.type)) gates++;
            if (!itemProblem(*t, *f, i2).empty()) problems++;
        }
        for (auto& z2 : f->zones) if (!zoneProblem(*t, *f, z2).empty()) problems++;
        v = std::to_string(f->zones.size());
        field("ZONES", v, nullptr);
        v = std::to_string(gates);
        field("GATES", v, nullptr);
        if (gates && propButton("AUTO LINK + NAME GATES")) { autoLinkGates(); return; }
        if (gates && propButton("STANDARD GATES (ALL)")) { gateKitCmd(true); return; }
        v = std::to_string(f->items.size());
        field("ITEMS", v, nullptr);
        float rent = 0;
        int rooms = 0;
        for (auto& r : nav.rooms) {
            if (r.floor == fi) rooms++;
            if (r.closed && r.problem.empty()) rent += roomRent(r.type) * r.area;
        }
        v = std::to_string(rooms);
        field("ROOMS", v, nullptr);
        v = num(rent, 0);
        field("RENT / DAY", v, nullptr);
        int here = 0, other = 0;
        for (auto& is : nav.issues) (is.floor == fi ? here : other)++;
        problems += here;
        if (!nav.orphans.empty() && propButton(TextFormat("JOIN FLOORS: ADD %d ENDS", (int)nav.orphans.size()))) {
            linkFloors();
            return;
        }
        infoLine(problems ? TextFormat("%d PROBLEM(S) ON THIS FLOOR", problems) : "FLOOR OK", problems ? cWarn : cOk);
        int shown = 0;
        std::string advice;
        for (auto& is : nav.issues) {
            if (is.floor != fi) continue;
            if (shown++ < 4) wrapInfo("- " + issueHeadline(is.text), cWarn);
            size_t d = is.text.find("DO THIS:");
            if (advice.empty() && d != std::string::npos) advice = is.text.substr(d);
        }
        if (shown > 4) infoLine(TextFormat("  ... AND %d MORE (HOVER A ! RING)", shown - 4), cWarn);
        if (!advice.empty()) wrapInfo(advice, cDosYel);
        if (other) infoLine(TextFormat("+ %d ON OTHER FLOORS", other), cWarn);
    }
    if (editCommit) { editCommit = false; editKey.clear(); }
}

// The OBJECTS palette: a floating DOS window on the left of the floor plan. Groups open like
// folders; click an object, then click on the floor to place it (it stays armed for more).
void CadEditor::drawPalette() {
    if (termId < 0) return;
    Rectangle r = palRect;
    DrawRectangleRec(r, Fade(cDosBlue, 0.95f));
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    Vector2 m = GetMousePosition();
    float rowH = 11.0f * U, y = r.y + 4.0f * U;
    txt("OBJECTS", r.x + 6.0f * U, y, cDosYel);
    const char* hint = "PICK, THEN CLICK";
    txt(hint, r.x + r.width - txtW(hint) - 6.0f * U, y, cDosGray);
    y += rowH + 3.0f * U;
    for (int c = 0; c < IC_COUNT; c++) {
        bool any = false;   // groups whose objects all became rooms are not shown
        for (int i = 0; i < (int)ItemType::Count; i++)
            if (itemCat((ItemType)i) == c && !itemLegacy((ItemType)i)) any = true;
        if (!any) continue;
        Rectangle rr = {r.x + 2.0f * U, y, r.width - 4.0f * U, rowH};
        uiNote(itemCatName(c), rr);
        bool hov = CheckCollisionPointRec(m, rr);
        if (hov) DrawRectangleRec(rr, Color{40, 40, 230, 255});
        txt(TextFormat("%c %s", c == palCat ? '-' : '+', itemCatName(c)), rr.x + 4.0f * U, y + 0.5f * U, c == palCat ? WHITE : cDosCyan);
        if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) palCat = c;
        y += rowH;
        if (c != palCat) continue;
        for (int i = 0; i < (int)ItemType::Count; i++) {
            ItemType ty = (ItemType)i;
            if (itemCat(ty) != c || itemLegacy(ty)) continue;
            Rectangle ir = {r.x + 2.0f * U, y, r.width - 4.0f * U, rowH};
            uiNote(itemName(ty), ir);
            bool ih = CheckCollisionPointRec(m, ir);
            bool active = ttool == TTool::Item && itemType == ty;
            Color tc = WHITE;
            if (active) { DrawRectangleRec(ir, cDosCyan); tc = BLACK; }
            else if (ih) DrawRectangleRec(ir, Color{40, 40, 230, 255});
            Color ic = itemColor(ty);
            DrawRectangleRec({ir.x + 12.0f * U, y + 2.0f * U, 7.0f * U, 7.0f * U}, Fade(ic, 0.45f));
            DrawRectangleLinesEx({ir.x + 12.0f * U, y + 2.0f * U, 7.0f * U, 7.0f * U}, (float)U, active ? BLACK : ic);
            txt(itemName(ty), ir.x + 23.0f * U, y + 0.5f * U, tc);
            float w, d;
            itemSize(ty, w, d);
            const char* sz = TextFormat("%gx%g", w, d);
            txt(sz, ir.x + ir.width - txtW(sz) - 4.0f * U, y + 0.5f * U, active ? BLACK : cDosGray);
            if (ih && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                setTTool(TTool::Item, ty);
                if (itemOnWall(ty)) say("%s: click near the outer wall, it snaps into it.", itemName(ty));
                else if (itemOpening(ty)) say("%s: click on an interior wall - it makes the opening in it. R turns it round, Esc stops.", itemName(ty));
                else say("%s (%g x %g m): click on the floor to place. R or right-click turns it 90 deg, Shift+R 15 deg, Esc stops.", itemName(ty), w, d);
            }
            y += rowH;
        }
    }
    // Rooms are not objects: a space closed by walls is given a use.
    {
        Rectangle rr = {r.x + 2.0f * U, y, r.width - 4.0f * U, rowH};
        bool hov = CheckCollisionPointRec(m, rr), open = palCat == IC_COUNT;
        if (hov) DrawRectangleRec(rr, Color{40, 40, 230, 255});
        txt(TextFormat("%c ROOMS (CLICK INSIDE WALLS)", open ? '-' : '+'), rr.x + 4.0f * U, y + 0.5f * U, open ? WHITE : cDosCyan);
        if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) palCat = IC_COUNT;
        y += rowH;
        if (open)
            for (int i = (int)TZoneType::Office; i < (int)TZoneType::Count; i++) {
                TZoneType ty = (TZoneType)i;
                Rectangle ir = {r.x + 2.0f * U, y, r.width - 4.0f * U, rowH};
                uiNote(roomName(ty), ir);
                bool ih = CheckCollisionPointRec(m, ir);
                bool active = ttool == TTool::Room && roomType == ty;
                Color tc = WHITE;
                if (active) { DrawRectangleRec(ir, cDosCyan); tc = BLACK; }
                else if (ih) DrawRectangleRec(ir, Color{40, 40, 230, 255});
                Color ic = roomColor(ty);
                DrawRectangleRec({ir.x + 12.0f * U, y + 2.0f * U, 7.0f * U, 7.0f * U}, Fade(ic, 0.45f));
                DrawRectangleLinesEx({ir.x + 12.0f * U, y + 2.0f * U, 7.0f * U, 7.0f * U}, (float)U, active ? BLACK : ic);
                txt(roomName(ty), ir.x + 23.0f * U, y + 0.5f * U, tc);
                const char* rt = roomRent(ty) > 0 ? TextFormat("RENT %g/m2", roomRent(ty)) : "OWN";
                txt(rt, ir.x + ir.width - txtW(rt) - 4.0f * U, y + 0.5f * U, active ? BLACK : cDosGray);
                if (ih && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                    setTTool(TTool::Room);
                    roomType = ty;
                    if (roomRent(ty) > 0) say("%s: click inside a room closed by walls (with a DOOR). A tenant fits it out and pays %g per m2 a day.", roomName(ty), roomRent(ty));
                    else say("%s: click inside a room closed by walls (with a DOOR). It is furnished by its use.", roomName(ty));
                }
                y += rowH;
            }
    }
}
