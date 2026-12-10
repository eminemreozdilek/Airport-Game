// cad_tutorial.cpp - the click-by-click tutorial. It walks through building a small airport:
// runway, apron, two stands, taxi paths, a terminal with its interior (a ground gate on the ground
// floor, a jetway gate on an upper floor), ground service.
// Every step arms the right tool, zooms to the right place, shows numbered click marks on
// the map and moves on by itself as soon as the airport contains what the step asked for.
#include "cad.h"
#include "ui.h"
#include <algorithm>
#include <functional>

struct CadEditor::TutStep {
    const char* title = "";
    std::vector<std::string> text;
    std::vector<Vec2> marks;          // numbered click targets on the map
    bool anyOrder = false;            // marks are independent spots, not a click sequence
    std::function<bool()> done;       // the airport now has what this step builds
    std::function<void()> setup;      // arms the tool for the step
    std::function<bool()> armed;      // the right tool is still active
    Vec2 vmn, vmx;                    // map area to show
};

void CadEditor::startTutorial() {
    if (termId >= 0) leaveTerminal();
    setTool(Tool::Select);
    rectMode = true;
    snapOn = true;
    osnapOn = true;
    trackOn = true;
    angleStep = 0;
    snapStep = 5;
    standCode = 'C';
    rwyWidth = 45;
    pathWidth = 18;
    roadWidth = 8;
    needFit = false;
    tutStep = 0;
    tutShown = -1;
    say("TUTORIAL started. Follow the numbered marks on the map; the panel at the bottom left explains each step.");
}

// Shows the given map area in the part of the canvas that is not covered by the left-hand panels.
void CadEditor::tutView(Vec2 mn, Vec2 mx) {
    float colW = 300.0f * U;
    float availW = std::max(200.0f, canvas.width - colW);
    float w = std::max(mx.x - mn.x, 60.0f), h = std::max(mx.y - mn.y, 40.0f);
    zoom = std::min(availW / (w * 1.25f), canvas.height / (h * 1.4f));
    Vec2 c = (mn + mx) * 0.5f;
    cam = {c.x - colW * 0.5f / zoom, c.y};
    needFit = false;
}

std::vector<CadEditor::TutStep> CadEditor::tutSteps() {
    // ---- what the airport has right now
    struct Have {
        int item[(int)ItemType::Count] = {0};
        int secured = 0, linked = 0, unlinked = 0, jet = 0, oneWay = 0, standsOk = 0;
        int walls = 0, lines = 0, rooms = 0, gateLinks = 0;
        int floors = 0, securedUp = 0, stairs0 = 0, stairsUp = 0, seatsUp = 0;
    } hv;
    for (auto& t : ap->terminals) {
        hv.floors = std::max(hv.floors, (int)t.floors.size());
        for (size_t fi = 0; fi < t.floors.size(); fi++) {
            const Floor& f = t.floors[fi];
            for (auto& z : f.zones) {
                if (z.type == TZoneType::Secured) { hv.secured++; if (fi > 0) hv.securedUp++; }
                if (isRoom(z.type)) hv.rooms++;
            }
            for (auto& w : f.walls) {
                if (w.kind == WK_WALL) hv.walls++;
                if (w.kind == WK_QUEUE) hv.lines++;
            }
            for (auto& it : f.items) {
                hv.item[(int)it.type]++;
                if (it.type == ItemType::Stairs) (fi == 0 ? hv.stairs0 : hv.stairsUp)++;
                if (it.type == ItemType::Seats && fi > 0) hv.seatsUp++;
            }
        }
    }
    for (auto& s : ap->stands) {
        if (s.apronId >= 0) hv.standsOk++;
        if (s.boarding == Boarding::Jetway) hv.jet++;
        else if (s.gateId >= 0) hv.gateLinks++;
        bool l = false;
        for (auto& p : ap->paths)
            if ((p.start.type == AnchorType::StandEntry && p.start.ref == s.id) ||
                (p.end.type == AnchorType::StandEntry && p.end.ref == s.id)) l = true;
        if (l) hv.linked++; else hv.unlinked++;
    }
    for (auto& p : ap->paths) if (p.dir != 0) hv.oneWay++;

    // ---- where things are (the real objects once they exist, the planned spots before)
    Vec2 s1 = {-45, 250}, s2 = {45, 250}, e1 = {-45, 227.5f}, e2 = {45, 227.5f};
    if (ap->stands.size() > 0) { s1 = ap->stands[0].pos; e1 = ap->stands[0].entrance(); }
    if (ap->stands.size() > 1) { s2 = ap->stands[1].pos; e2 = ap->stands[1].entrance(); }
    Vec2 node = ap->paths.empty() ? Vec2{0, 170} : ap->paths[0].pts.back();
    float L = -100, R = 100, B = 280, T = 340;  // terminal: left, right, bottom (apron side), top
    if (!ap->terminals.empty() && !ap->terminals[0].pts.empty()) {
        auto& pts = ap->terminals[0].pts;
        L = R = pts[0].x; B = T = pts[0].y;
        for (auto& p : pts) { L = std::min(L, p.x); R = std::max(R, p.x); B = std::min(B, p.y); T = std::max(T, p.y); }
    }
    float cx = (L + R) * 0.5f;
    // the jetway gate (upstairs, at stand 1) and the ground gate (ground floor, at stand 2)
    Vec2 gateJ = {s1.x - 13, B}, gateG = {s2.x - 13, B};
    bool foundJ = false, foundG = false;
    for (auto& t : ap->terminals)
        for (auto& f : t.floors)
            for (auto& it : f.items) {
                if (it.type == ItemType::Gate && !foundJ) { gateJ = it.pos; foundJ = true; }
                if (it.type == ItemType::BusGate && !foundG) { gateG = it.pos; foundG = true; }
            }
    const Vec2 stairsAt = {cx - 80, B + 12};
    const Vec2 allMn = {-650, -120}, allMx = {650, 380};
    const Vec2 apMn = {-130, 80}, apMx = {130, 350};
    const Vec2 teMn = {L - 10, B - 60}, teMx = {R + 10, T + 10};

    // ---- step builders
    auto airSetup = [this](Tool t) {
        return [this, t]() { setTool(t); rectMode = true; };
    };
    auto airArmed = [this](Tool t) {
        return [this, t]() { return termId < 0 && tool == t; };
    };
    auto goInside = [this]() {
        if (termId < 0 && !ap->terminals.empty()) enterTerminal(ap->terminals[0].id);
    };
    auto itemSetup = [this, goInside](ItemType ty, float rotDeg, int fl = 0) {
        return [this, goInside, ty, rotDeg, fl]() {
            goInside();
            if (termId < 0) return;
            floorIdx = fl;
            setTTool(TTool::Item, ty);
            itemRot = rad(rotDeg);
            palCat = itemCat(ty);
        };
    };
    auto itemArmed = [this](ItemType ty, int fl = 0) {
        return [this, ty, fl]() { return termId >= 0 && floorIdx == fl && ttool == TTool::Item && itemType == ty; };
    };
    auto wallSetup = [this, goInside](int kind) {
        return [this, goInside, kind]() {
            goInside();
            if (termId < 0) return;
            floorIdx = 0;
            setTTool(TTool::Wall);
            wallKind = kind;
        };
    };
    auto wallArmed = [this](int kind) {
        return [this, kind]() { return termId >= 0 && ttool == TTool::Wall && wallKind == kind; };
    };
    auto always = []() { return true; };

    std::vector<TutStep> st;
    auto add = [&](const char* title, std::vector<std::string> text, std::vector<Vec2> marks, Vec2 vmn, Vec2 vmx,
                   std::function<bool()> done, std::function<void()> setup, std::function<bool()> armed) -> TutStep& {
        TutStep s;
        s.title = title; s.text = std::move(text); s.marks = std::move(marks); s.vmn = vmn; s.vmx = vmx;
        s.done = std::move(done); s.setup = std::move(setup); s.armed = std::move(armed);
        st.push_back(std::move(s));
        return st.back();
    };

    add("RUNWAY",
        {"A runway is two head points and a width.", "The RUNWAY tool is already picked for you",
         "(see the menu on the right). Click mark 1,", "then mark 2.", "Mouse wheel = zoom, right-drag = move map."},
        {{-600, 0}, {600, 0}}, allMn, allMx,
        [this]() { return !ap->runways.empty(); }, airSetup(Tool::Runway), airArmed(Tool::Runway));

    add("APRON",
        {"The apron is the concrete where aircraft", "park. A rectangle takes 3 clicks: two for",
         "one edge, a third for the depth.", "Click marks 1, 2 and 3."},
        {{-100, 100}, {100, 100}, {100, 280}}, apMn, apMx,
        [this]() { return !ap->aprons.empty(); }, airSetup(Tool::Apron), airArmed(Tool::Apron));

    add("STAND 1 (PARKING AREA)",
        {"One stand holds one aircraft. Click the", "centre (mark 1) inside the apron, then",
         "click mark 2 to point the nose north,", "towards where the terminal will be."},
        {{-45, 250}, {-45, 278}}, apMn, apMx,
        [hv]() { return hv.standsOk >= 1; }, airSetup(Tool::Stand), airArmed(Tool::Stand));

    add("STAND 2",
        {"Same again for the second stand:", "centre at mark 1, nose towards mark 2."},
        {{45, 250}, {45, 278}}, apMn, apMx,
        [hv]() { return hv.standsOk >= 2; }, airSetup(Tool::Stand), airArmed(Tool::Stand));

    add("TAXI PATH: RUNWAY TO APRON",
        {"Taxi paths are the lines aircraft follow.", "Click mark 1: it snaps to the runway",
         "centreline. Click mark 2, then press", "Enter (or right-click) to end the path."},
        {{0, 0}, {0, 170}}, {-200, -40}, {200, 300},
        [this]() { return !ap->paths.empty(); }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath));

    add("TAXI PATH: STAND 1",
        {"Start on the stand entrance (mark 1, at", "the tail end of the stand), click mark 2,",
         "then mark 3 on the end of the first path.", "Reaching another path or a stand ends", "the new path automatically."},
        {e1, {e1.x, node.y}, node}, apMn, apMx,
        [hv]() { return hv.linked >= 1; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath));

    add("TAXI PATH: STAND 2",
        {"Link the second stand the same way:", "marks 1, 2, 3. Green end markers mean",
         "a path end is connected, red = open."},
        {e2, {e2.x, node.y}, node}, apMn, apMx,
        [hv]() { return hv.standsOk >= 2 && hv.unlinked == 0; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath));

    add("TERMINAL BUILDING",
        {"Draw the outside boundary of the terminal", "right behind the stands: marks 1, 2, 3.",
         "A stand within 10 m of the building can", "get a jetway later."},
        {{-100, 280}, {100, 280}, {100, 340}}, apMn, apMx,
        [this]() { return !ap->terminals.empty(); }, airSetup(Tool::Terminal), airArmed(Tool::Terminal));

    add("OPEN THE TERMINAL INTERIOR",
        {"Click the red terminal outline (mark 1) to", "select it, then click the button",
         "EDIT FLOORS / INTERIOR at the bottom of", "the right-hand panel.", "Shortcut: type FLOORS and press Enter."},
        {{cx, T}}, apMn, apMx,
        [this]() { return termId >= 0; }, airSetup(Tool::Select), always);

    add("SECURED ZONE",
        {"You are inside the terminal now. The whole", "floor starts as the FREE zone (landside).",
         "Draw the SECURED zone along the apron", "side: marks 1, 2, 3. Gates must be in it."},
        {{L, B}, {R, B}, {R, B + 25}}, teMn, teMx,
        [hv]() { return hv.secured >= 1; },
        [this, goInside]() { goInside(); if (termId >= 0) { floorIdx = 0; setTTool(TTool::Secured); rectMode = true; } },
        [this]() { return termId >= 0 && ttool == TTool::Secured; });

    add("WALL ROUND THE SECURED ZONE",
        {"A zone is only a name: people walk in", "wherever no wall stops them. Draw a WALL",
         "along the zone border: click mark 1,", "mark 2, then press Enter (right-click).",
         "Until security stands in it, nobody can", "reach the gates - the plan will say so."},
        {{L, B + 25}, {R, B + 25}}, teMn, teMx,
        [hv]() { return hv.walls >= 1; }, wallSetup(WK_WALL), wallArmed(WK_WALL));

    add("ENTRANCE DOOR",
        {"Objects come from the OBJECTS palette on", "the left: click one, then click the floor.",
         "R (or right-click) turns an object by 90", "degrees, Shift+R by 15. Outside doors",
         "snap into the outer wall by themselves.", "ENTRANCE DOOR is picked: click mark 1."},
        {{cx, T}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Entrance] >= 1; }, itemSetup(ItemType::Entrance, 90), itemArmed(ItemType::Entrance));

    add("CHECK-IN DESKS",
        {"One CHECK-IN DESK is one agent. Place", "two side by side: marks 1 and 2. The",
         "planner gives desks to flights; select a", "desk later to make it one airline's own.",
         "A red object breaks a rule; the reason", "is written next to the cursor."},
        {{cx - 50, B + 42}, {cx - 47, B + 42}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::CheckIn] >= 2; }, itemSetup(ItemType::CheckIn, 90), itemArmed(ItemType::CheckIn))
        .anyOrder = true;

    add("SECURITY LANE",
        {"A SECURITY LANE goes INTO the wall and", "is the opening in it: click mark 1 on",
         "the wall. It turns itself to lead into", "the secured zone. Passengers pass one",
         "by one; 1 in 10 gets a closer check."},
        {{cx, B + 25}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Security] >= 1; }, itemSetup(ItemType::Security, 270), itemArmed(ItemType::Security));

    add("QUEUE LINE",
        {"Say where the line forms. Click mark 1:", "the HEAD, where the first person waits",
         "in front of the lane. Then marks 2 and 3", "back along the way the line should grow,",
         "and press Enter. Without a drawn line", "only a short one forms."},
        {{cx + 1, B + 30}, {cx + 1, B + 34}, {cx - 20, B + 34}}, teMn, teMx,
        [hv]() { return hv.lines >= 1; }, wallSetup(WK_QUEUE), wallArmed(WK_QUEUE));

    add("ONE-WAY EXIT",
        {"Arriving passengers must get out of the", "secured zone - and nobody in that way.",
         "ONE-WAY EXIT is picked: click mark 1 on", "the wall. Its arrow points out."},
        {{cx + 40, B + 25}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::ExitDoor] >= 1; }, itemSetup(ItemType::ExitDoor, 90), itemArmed(ItemType::ExitDoor));

    add("GROUND GATE",
        {"A gate is the door to the aircraft. There", "are two kinds. A GROUND GATE is a door",
         "on the ground floor: passengers walk out", "to a stand at the terminal, or an apron",
         "bus takes them to a remote stand. Click", "mark 1, left of stand 2. A gate desk for",
         "the boarding check is added beside it."},
        {{s2.x - 13, B}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::BusGate] >= 1; }, itemSetup(ItemType::BusGate, 270), itemArmed(ItemType::BusGate));

    add("WAITING SEATS",
        {"People waiting at a gate sit down when", "there is a free seat. Place two SEAT",
         "ROWs in the gate area: marks 1 and 2.", "Have a look at the other groups in the", "palette too."},
        {{s1.x + 8, B + 14}, {s2.x + 8, B + 14}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Seats] >= 2; }, itemSetup(ItemType::Seats, 90), itemArmed(ItemType::Seats))
        .anyOrder = true;

    add("BAGGAGE CLAIM",
        {"Arriving passengers collect their bags", "INSIDE the secured zone and then leave",
         "through the one-way exit. BAGGAGE CLAIM", "is picked: click mark 1."},
        {{cx + 75, B + 13}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Baggage] >= 1; }, itemSetup(ItemType::Baggage, 90), itemArmed(ItemType::Baggage));

    add("A ROOM: WALLS",
        {"Offices, WCs, shops and cafes are rooms:", "spaces closed by walls. Close off the",
         "corner: click marks 1, 2, 3, then Enter.", "Wall ends on another wall join it."},
        {{R - 30, T}, {R - 30, T - 15}, {R, T - 15}}, teMn, teMx,
        [hv]() { return hv.walls >= 2; }, wallSetup(WK_WALL), wallArmed(WK_WALL));

    add("A ROOM: DOOR",
        {"A room needs a way in. DOOR is picked:", "click mark 1 on the new wall - the door",
         "makes the opening in it."},
        {{R - 30, T - 8}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Door] >= 1; }, itemSetup(ItemType::Door, 0), itemArmed(ItemType::Door));

    add("A ROOM: ITS USE",
        {"Now give the room a use: CAFE is picked", "(palette, ROOMS). Click inside the room,",
         "mark 1. The tenant furnishes the cafe", "and pays you rent per m2 every day."},
        {{R - 15, T - 8}}, teMn, teMx,
        [hv]() { return hv.rooms >= 1; },
        [this, goInside]() { goInside(); if (termId >= 0) { setTTool(TTool::Room); roomType = TZoneType::Cafe; palCat = IC_COUNT; } },
        [this]() { return termId >= 0 && ttool == TTool::Room; });

    add("GATE > STANDS",
        {"Every gate serves at least one stand; a", "ground gate may serve several. GATE >",
         "STANDS is picked: click the ground gate", "(mark 1), then stand 2 (mark 2). The",
         "stand is at the terminal, so passengers", "walk out to it. A stand farther away",
         "would be reached by apron bus."},
        {gateG, s2}, teMn, teMx,
        [hv]() { return hv.gateLinks >= 1; },
        [this, goInside]() { goInside(); if (termId >= 0) { floorIdx = 0; setTTool(TTool::Link); } },
        [this]() { return termId >= 0 && floorIdx == 0 && ttool == TTool::Link; });

    add("AN UPPER FLOOR",
        {"The other kind is the JETWAY GATE: a", "bridge leads from it to the aircraft",
         "door. That is why it sits on floor 1 or", "2, never on the ground floor.",
         "Click  + ADD FLOOR  in the menu on the", "right (under the list of floors)."},
        {}, teMn, teMx,
        [hv]() { return hv.floors >= 2; },
        [this, goInside]() { goInside(); if (termId >= 0) setTTool(TTool::Select); }, always);

    add("SECURED ZONE UPSTAIRS",
        {"You are on the new floor F1 now (see the", "floor list on the right). Everybody up",
         "here has passed security downstairs:", "draw the SECURED zone over the whole",
         "floor - marks 1, 2, 3."},
        {{L, B}, {R, B}, {R, T}}, teMn, teMx,
        [hv]() { return hv.securedUp >= 1; },
        [this, goInside]() { goInside(); if (termId >= 0) { floorIdx = 1; setTTool(TTool::Secured); rectMode = true; } },
        [this]() { return termId >= 0 && floorIdx == 1 && ttool == TTool::Secured; });

    add("STAIRS: GROUND FLOOR",
        {"Floors are joined by STAIRS, ESCALATORS", "or LIFTS that stand at the same spot on",
         "both floors. First the ground floor (F0", "is shown again): click mark 1, inside",
         "the secured zone."},
        {stairsAt}, teMn, teMx,
        [hv]() { return hv.stairs0 >= 1; }, itemSetup(ItemType::Stairs, 0, 0), itemArmed(ItemType::Stairs, 0));

    add("STAIRS: UPPER FLOOR",
        {"The same stairs again on F1, at the", "same spot: click mark 1."},
        {stairsAt}, teMn, teMx,
        [hv]() { return hv.stairsUp >= 1; }, itemSetup(ItemType::Stairs, 0, 1), itemArmed(ItemType::Stairs, 1));

    add("JETWAY GATE",
        {"JETWAY GATE is picked. It snaps into the", "outer wall. Put it a little to the left",
         "of stand 1 so the bridge has room:", "click mark 1. It gets its gate desk too."},
        {{s1.x - 13, B}}, teMn, teMx,
        [hv]() { return hv.item[(int)ItemType::Gate] >= 1; }, itemSetup(ItemType::Gate, 270, 1), itemArmed(ItemType::Gate, 1));

    add("SEATS AT THE JETWAY GATE",
        {"A SEAT ROW for the people who wait at", "this gate: click mark 1."},
        {{s1.x + 8, B + 14}}, teMn, teMx,
        [hv]() { return hv.seatsUp >= 1; }, itemSetup(ItemType::Seats, 90, 1), itemArmed(ItemType::Seats, 1));

    add("JETWAY",
        {"The JETWAY tool links a jetway gate to a", "stand within 10 m of the terminal. Click",
         "the gate (mark 1), then stand 1 (mark 2).", "A jetway gate on another floor may share",
         "the same bridge: then people board", "upstairs and arrive downstairs."},
        {gateJ, s1}, teMn, teMx,
        [hv]() { return hv.jet >= 1; },
        [this, goInside]() { goInside(); if (termId >= 0) { floorIdx = 1; setTTool(TTool::Jetway); } },
        [this]() { return termId >= 0 && floorIdx == 1 && ttool == TTool::Jetway; });

    add("BACK TO THE AIRPORT MAP",
        {"Click  < BACK TO AIRPORT  at the top of", "the right-hand menu, or press Esc until",
         "the airport map is back."},
        {}, teMn, teMx,
        [this]() { return termId < 0; },
        [this]() { if (termId >= 0) setTTool(TTool::Select); }, always);

    add("FUEL TRUCK PARKING",
        {"Ground vehicles need a place to park.", "VEHICLE PARK is picked, kind FUEL TRUCKS:",
         "click marks 1, 2, 3 on the apron."},
        {{75, 110}, {95, 110}, {95, 150}}, apMn, apMx,
        [this]() { return !ap->vparks.empty(); },
        [this]() { setTool(Tool::VehiclePark); rectMode = true; vparkKind = VP_FUEL; },
        airArmed(Tool::VehiclePark));

    add("SERVICE ROAD",
        {"Service roads are for buses, fuel trucks", "and baggage tugs. Click mark 1, mark 2,",
         "then press Enter (or right-click)."},
        {{85, 150}, {85, 270}}, apMn, apMx,
        [this]() { return !ap->roads.empty(); }, airSetup(Tool::Road), airArmed(Tool::Road));

    add("ONE-WAY TAXI PATH",
        {"Click a yellow taxi path to select it,", "then click CHANGE DIRECTION in the panel",
         "on the right. The arrows show what is", "allowed: both ways, start -> end only,", "or end -> start only."},
        {}, apMn, apMx,
        [hv]() { return hv.oneWay >= 1; }, airSetup(Tool::Select), always);

    add("SAVE AND LOOK IN 3D",
        {"Press Ctrl+S to save, then Tab for the 3D", "view. In 3D press C for the CUTAWAY view",
         "and look inside your terminal.", "The airport is LIVE there: aircraft land,",
         "turn round on your stands and leave.", "CLICK an aircraft: the services it needs",
         "and waits for. CLICK a passenger: what", "he or she is doing. The three offices:",
         "O = COO (contracts, schedule, times),", "B = CFO (money), H = HR (staff).",
         "F2 lists what a full airport still needs."},
        {}, allMn, allMx,
        []() { return false; }, airSetup(Tool::Select), always);
    return st;
}

void CadEditor::tutUpdate() {
    if (tutStep < 0) return;
    std::vector<TutStep> st = tutSteps();
    if (tutStep >= (int)st.size()) {
        tutStep = -1;
        say("Tutorial finished. F2 = design guide checklist, F1 = help.");
        return;
    }
    TutStep& s = st[tutStep];
    if (tutShown != tutStep) {
        tutShown = tutStep;
        s.setup();
        Vec2 mn = s.vmn, mx = s.vmx;
        tutView(mn, mx);
        return;
    }
    if (!dragging && pend.empty() && s.done()) {
        say("Tutorial: step %d done - %s.", tutStep + 1, s.title);
        tutStep++;
    }
}

// Numbered, blinking click targets on the map.
void CadEditor::drawTutorialMarks() {
    if (tutStep < 0) return;
    std::vector<TutStep> st = tutSteps();
    if (tutStep >= (int)st.size()) return;
    const TutStep& s = st[tutStep];
    int n = (int)s.marks.size();
    if (!n) return;
    int cur = std::min((int)pend.size(), n - 1);
    if (termId >= 0 && (ttool == TTool::Jetway || ttool == TTool::Link)) cur = jetGate < 0 ? 0 : std::min(1, n - 1);
    bool blink = fmod(GetTime(), 0.8) < 0.5;
    if (!s.anyOrder)
        for (int i = 0; i + 1 < n; i++) {
            Vector2 a = w2s(s.marks[i]), b = w2s(s.marks[i + 1]);
            float dx = b.x - a.x, dy = b.y - a.y, len2 = sqrtf(dx * dx + dy * dy);
            if (len2 < 1 || len2 > 20000) continue;
            dx /= len2; dy /= len2;
            for (float u = 0; u < len2; u += 10.0f * U)
                DrawLineEx({a.x + dx * u, a.y + dy * u}, {a.x + dx * fminf(len2, u + 4.0f * U), a.y + dy * fminf(len2, u + 4.0f * U)},
                           (float)U, Fade(cDosYel, 0.45f));
        }
    for (int i = 0; i < n; i++) {
        Vector2 q = w2s(s.marks[i]);
        bool hot = s.anyOrder || i == cur;
        Color c = hot ? cDosYel : Fade(cDosCyan, 0.7f);
        float r = (hot && blink ? 12.0f : 9.0f) * U;
        DrawCircleV(q, r, Fade(BLACK, 0.55f));
        DrawRing(q, r - 1.5f * U, r, 0, 360, 24, c);
        if (hot) {
            DrawLineEx({q.x - r - 5.0f * U, q.y}, {q.x - r, q.y}, (float)U, c);
            DrawLineEx({q.x + r, q.y}, {q.x + r + 5.0f * U, q.y}, (float)U, c);
            DrawLineEx({q.x, q.y - r - 5.0f * U}, {q.x, q.y - r}, (float)U, c);
            DrawLineEx({q.x, q.y + r}, {q.x, q.y + r + 5.0f * U}, (float)U, c);
        }
        const char* num = TextFormat("%d", i + 1);
        txt(num, q.x - txtW(num) * 0.5f, q.y - 5.0f * U, c);
    }
}

// The tutorial window (bottom left of the map).
void CadEditor::drawTutorial() {
    if (tutStep < 0) return;
    std::vector<TutStep> st = tutSteps();
    if (tutStep >= (int)st.size()) return;
    const TutStep& s = st[tutStep];
    Rectangle r = tutRect;
    DrawRectangleRec({r.x + 4.0f * U, r.y + 4.0f * U, r.width, r.height}, Fade(BLACK, 0.5f));
    DrawRectangleRec(r, cDosBlue);
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    DrawRectangleLinesEx({r.x + 3.0f * U, r.y + 3.0f * U, r.width - 6.0f * U, r.height - 6.0f * U}, (float)U, cDosCyan);
    float x = r.x + 10.0f * U, y = r.y + 8.0f * U, lh = 11.0f * U;
    txt(TextFormat("TUTORIAL   STEP %d / %d", tutStep + 1, (int)st.size()), x, y, cDosCyan);
    // progress bar
    float bw = 80.0f * U, bx = r.x + r.width - bw - 10.0f * U;
    DrawRectangleLinesEx({bx, y + 1.0f * U, bw, 7.0f * U}, (float)U, cDosCyan);
    DrawRectangleRec({bx, y + 1.0f * U, bw * (tutStep + 1) / (float)st.size(), 7.0f * U}, cDosCyan);
    y += lh + 2.0f * U;
    txt(s.title, x, y, cDosYel);
    y += lh + 3.0f * U;
    for (auto& l : s.text) { txt(l.c_str(), x, y, WHITE); y += lh; }
    if (tutShown == tutStep && !s.armed()) {
        y += 2.0f * U;
        txt("Tool is not active - click RE-ARM TOOL (F5).", x, y, cWarn);
    }

    // buttons
    Vector2 m = GetMousePosition();
    float by = r.y + r.height - 21.0f * U, bh = 13.0f * U;
    float bxx = x;
    auto button = [&](const char* label) {
        float w = txtW(label) + 14.0f * U;
        Rectangle b = {bxx, by, w, bh};
        bool hov = CheckCollisionPointRec(m, b);
        DrawRectangleRec(b, hov ? cDosCyan : Color{0, 0, 90, 255});
        DrawRectangleLinesEx(b, (float)U, cDosCyan);
        txt(label, b.x + 7.0f * U, b.y + 1.5f * U, hov ? BLACK : cDosYel);
        bxx += w + 6.0f * U;
        return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    };
    bool last = tutStep + 1 >= (int)st.size();
    if (button("RE-ARM TOOL F5")) tutShown = -1;
    if (button(last ? "FINISH F6" : "SKIP STEP F6")) tutStep++;
    if (!last && button("CLOSE")) { tutStep = -1; say("Tutorial closed. Type TUTORIAL to start it again."); }
}
