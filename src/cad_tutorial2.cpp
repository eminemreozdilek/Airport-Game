// cad_tutorial2.cpp - TUTORIAL 2: FULL AIRPORT. From an empty map to two runways, four jetway stands
// at a three-storey terminal and four remote stands reached by apron bus; then (in the 3D view,
// view3d_ui.cpp) contracts until every stand is used. Where everything goes is in tut2.h - the tests
// build the same airport from those points (tests/kit.cpp) and check that it works.
// Each step arms the tool, shows the right part of the map, puts numbered marks where to click and
// goes on by itself when the airport has what the step asked for. Every step also says which menu
// entries it uses, so the demo player (demo.cpp) can click through it like a player.
#include "cad.h"
#include "tut2.h"
#include "ui.h"
#include <algorithm>

using namespace tut2;

namespace {
// What the airport has right now, as far as this tutorial is concerned.
struct Have2 {
    int runways = 0, aprons = 0, standsA = 0, standsB = 0, linkedA = 0, linkedB = 0;
    bool lane = false, rw1 = false, rw2 = false;
    int floors = 0;
    int sec[3] = {0, 0, 0}, intl[3] = {0, 0, 0}, walls[3] = {0, 0, 0}, lines[3] = {0, 0, 0};
    int item[3][(int)ItemType::Count] = {};
    int passIn = 0, passOut = 0, egIn = 0, egOut = 0;   // on F2: front east (into the international zone) / west
    int jetF1 = 0, jetF2 = 0;                           // stands with a bridge from F1 / F2
    int remoteLinked = 0;                               // remote stands that use the ground gate
    int dualStands = 0;                                 // stands whose bridge serves a domestic and an international gate
    int parks[2] = {0, 0};                              // [0] vehicle parks, [1] fuel depots
    int roads = 0;
    int groundGate = -1;
    std::vector<const Stand*> sa, sb;                   // the stands of the two aprons, west to east
    std::vector<const TermItem*> gates1, gates2;        // the jetway gates of F1 and F2, west to east
    const TermItem* gg = nullptr;                       // the ground gate
};

Have2 look(const Airport& ap) {
    Have2 h;
    h.runways = (int)ap.runways.size();
    h.aprons = (int)ap.aprons.size();
    int apA = ap.apronAt({0, 225}), apB = ap.apronAt({510, 225});
    int r1 = -1, r2 = -1;
    for (auto& r : ap.runways) {
        Vec2 mid = (r.a + r.b) * 0.5f;
        if (dist(mid, (kRwy1[0] + kRwy1[1]) * 0.5f) < 120) r1 = r.id;
        if (dist(mid, (kRwy2[0] + kRwy2[1]) * 0.5f) < 120) r2 = r.id;
    }
    for (auto& s : ap.stands) {
        if (s.apronId < 0) continue;
        if (s.apronId == apA) h.sa.push_back(&s);
        else if (s.apronId == apB) h.sb.push_back(&s);
    }
    auto byX = [](const Stand* a, const Stand* b) { return a->pos.x < b->pos.x; };
    std::sort(h.sa.begin(), h.sa.end(), byX);
    std::sort(h.sb.begin(), h.sb.end(), byX);
    h.standsA = (int)h.sa.size();
    h.standsB = (int)h.sb.size();
    auto linked = [&](const Stand* s) {
        for (auto& p : ap.paths)
            if ((p.start.type == AnchorType::StandEntry && p.start.ref == s->id) || (p.end.type == AnchorType::StandEntry && p.end.ref == s->id)) return true;
        return false;
    };
    for (auto* s : h.sa) h.linkedA += linked(s);
    for (auto* s : h.sb) h.linkedB += linked(s);
    for (auto& p : ap.paths) {
        for (auto& q : p.pts) if (dist(q, kTaxilane[1]) < 3) h.lane = true;
        for (const Anchor* a : {&p.start, &p.end})
            if (a->type == AnchorType::RunwayCL) {
                if (a->ref == r1) h.rw1 = true;
                if (a->ref == r2) h.rw2 = true;
            }
    }
    if (!ap.terminals.empty()) {
        const PolyArea& t = ap.terminals[0];
        h.floors = (int)t.floors.size();
        for (int f = 0; f < 3 && f < (int)t.floors.size(); f++) {
            const Floor& F = t.floors[f];
            for (auto& z : F.zones) {
                if (z.type == TZoneType::Secured) h.sec[f]++;
                if (z.type == TZoneType::Intl) h.intl[f]++;
            }
            for (auto& w : F.walls) {
                if (w.kind == WK_WALL) h.walls[f]++;
                if (w.kind == WK_QUEUE) h.lines[f]++;
            }
            for (auto& it : F.items) {
                h.item[f][(int)it.type]++;
                if (f == 2 && (it.type == ItemType::Passport || it.type == ItemType::EGate)) {
                    bool in = cosf(it.rot) > 0.5f, out = cosf(it.rot) < -0.5f;
                    if (it.type == ItemType::Passport) { h.passIn += in; h.passOut += out; }
                    else { h.egIn += in; h.egOut += out; }
                }
                if (it.type == ItemType::Gate && f == 1) h.gates1.push_back(&it);
                if (it.type == ItemType::Gate && f == 2) h.gates2.push_back(&it);
                if (it.type == ItemType::BusGate && f == 0 && !h.gg) h.gg = &it;
            }
        }
        auto gx = [](const TermItem* a, const TermItem* b) { return a->pos.x < b->pos.x; };
        std::sort(h.gates1.begin(), h.gates1.end(), gx);
        std::sort(h.gates2.begin(), h.gates2.end(), gx);
        if (h.gg) h.groundGate = h.gg->id;
    }
    for (auto& s : ap.stands) {
        if (s.boarding == Boarding::Jetway) {
            int f = -1;
            ap.findGate(s.gateId, nullptr, &f);
            if (f == 1) h.jetF1++;
            if (f == 2) h.jetF2++;
        }
        if (s.boarding == Boarding::Bus && h.groundGate >= 0 && s.gateId == h.groundGate) h.remoteLinked++;
        if (s.gate2Id >= 0 && s.bridgeUse == BU_DOM_INTL && ap.standServes(s) == 3) h.dualStands++;
    }
    for (auto& v : ap.vparks) h.parks[isDepot(v.kind) ? 1 : 0]++;
    h.roads = (int)ap.roads.size();
    return h;
}
}  // namespace

std::vector<TutStep> CadEditor::tutSteps2() {
    Have2 hv = look(*ap);
    std::vector<TutStep> st;
    auto add = [&](const char* title, std::vector<std::string> text, std::vector<Vec2> marks, Vec2 vmn, Vec2 vmx,
                   std::function<bool()> done, std::function<void()> setup, std::function<bool()> armed,
                   std::vector<std::string> ui = {}) -> TutStep& {
        TutStep s;
        s.title = title; s.text = std::move(text); s.marks = std::move(marks); s.vmn = vmn; s.vmx = vmx;
        s.done = std::move(done); s.setup = std::move(setup); s.armed = std::move(armed); s.ui = std::move(ui);
        st.push_back(std::move(s));
        return st.back();
    };
    // ---- tools
    auto airSetup = [this](Tool t) { return [this, t]() { setTool(t); rectMode = true; standRow = false; }; };
    auto airArmed = [this](Tool t) { return [this, t]() { return termId < 0 && tool == t; }; };
    auto goInside = [this]() { if (termId < 0 && !ap->terminals.empty()) enterTerminal(ap->terminals[0].id); };
    auto inside = [this](int fl, TTool t) { return [this, fl, t]() { return termId >= 0 && floorIdx == fl && ttool == t; }; };
    auto itemSetup = [this, goInside](ItemType ty, float rotDeg, int fl) {
        return [this, goInside, ty, rotDeg, fl]() {
            goInside();
            if (termId < 0) return;
            floorIdx = fl;
            setTTool(TTool::Item, ty);
            itemRot = rad(rotDeg);
            palCat = itemCat(ty);
        };
    };
    auto itemArmed = [this](ItemType ty, int fl) {
        return [this, ty, fl]() { return termId >= 0 && floorIdx == fl && ttool == TTool::Item && itemType == ty; };
    };
    auto termSetup = [this, goInside](TTool t, int fl, int kind = 0) {
        return [this, goInside, t, fl, kind]() {
            goInside();
            if (termId < 0) return;
            floorIdx = fl;
            setTTool(t);
            rectMode = true;
            if (t == TTool::Wall) wallKind = kind;
        };
    };
    auto wallArmed = [this](int kind, int fl) {
        return [this, kind, fl]() { return termId >= 0 && floorIdx == fl && ttool == TTool::Wall && wallKind == kind; };
    };
    auto always = []() { return true; };
    // the names the side menu shows for the floors
    auto floorRow = [this](int f) -> std::string {
        if (ap->terminals.empty() || f >= (int)ap->terminals[0].floors.size()) return "";
        return TextFormat("  F%d  %s", f, ap->terminals[0].floors[f].label.c_str());
    };
    auto pal = [](ItemType ty) { return std::vector<std::string>{itemCatName(itemCat(ty)), itemName(ty)}; };
    auto cat2 = [](std::vector<std::string> a, std::vector<std::string> b) { a.insert(a.end(), b.begin(), b.end()); return a; };

    // ---- where things are: the real objects once they exist, the planned spots before
    auto standAt = [&](const std::vector<const Stand*>& v, int i, float x, float y) { return i < (int)v.size() ? v[i]->pos : Vec2{x, y}; };
    auto entryAt = [&](const std::vector<const Stand*>& v, int i, float x, float y) { return i < (int)v.size() ? v[i]->entrance() : Vec2{x, y - 22.5f}; };
    auto gateAt = [&](const std::vector<const TermItem*>& v, int i, Vec2 p) { return i < (int)v.size() ? v[i]->pos : p; };

    const Vec2 allMn = {-1300, -80}, allMx = {1300, 980};
    const Vec2 apAMn = {-200, 120}, apAMx = {200, 380};
    const Vec2 apBMn = {330, 120}, apBMx = {700, 320};
    const Vec2 teMn = {kTermW - 20, kTermS - 15}, teMx = {kTermE + 20, kTermN + 15};

    // ================================================================ the airfield
    add("TWO RUNWAYS: RUNWAY 1",
        {"This tutorial builds a full airport:", "2 runways, 4 jetway stands at a 3-floor", "terminal, 4 remote stands, then flights",
         "on every stand. RUNWAY is picked (menu", "on the right): click mark 1, then 2.", "Wheel = zoom, right-drag = move map."},
        {kRwy1[0], kRwy1[1]}, allMn, allMx, [hv]() { return hv.runways >= 1; }, airSetup(Tool::Runway), airArmed(Tool::Runway), {"  RUNWAY:"});
    add("RUNWAY 2",
        {"A second runway, parallel to the first,", "north of where the terminal will stand.", "Aircraft use the one the wind favours.",
         "Click mark 1, then mark 2."},
        {kRwy2[0], kRwy2[1]}, allMn, allMx, [hv]() { return hv.runways >= 2; }, airSetup(Tool::Runway), airArmed(Tool::Runway), {"  RUNWAY:"});
    add("CONTACT APRON",
        {"The apron at the terminal. A rectangle", "takes 3 clicks: two for one edge, a", "third for the depth. Click marks 1, 2, 3."},
        {kApronA[0], kApronA[1], kApronA[2]}, apAMn, apAMx, [hv]() { return hv.aprons >= 1; }, airSetup(Tool::Apron), airArmed(Tool::Apron), {"  APRON:"});
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 4; i++) { m.push_back({kJetX[i], kJetY}); m.push_back({kJetX[i], kJetY + kNoseDy}); }
        add("4 STANDS AT THE TERMINAL",
            {"A stand holds one aircraft. For each of", "the four: click its centre (odd mark),", "then the mark north of it - the nose",
             "points to the terminal, close enough", "for a jetway (10 m) later."},
            m, apAMn, apAMx, [hv]() { return hv.standsA >= 4; }, airSetup(Tool::Stand), airArmed(Tool::Stand), {"  STAND:"})
            .progress = [hv]() { return 2 * std::min(4, hv.standsA); };
    }
    add("REMOTE APRON",
        {"Out on the field, far from the terminal:", "an apron for remote stands. Cheap to", "build; passengers go by apron bus.",
         "Click marks 1, 2, 3."},
        {kApronB[0], kApronB[1], kApronB[2]}, apBMn, apBMx, [hv]() { return hv.aprons >= 2; }, airSetup(Tool::Apron), airArmed(Tool::Apron), {"  APRON:"});
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 4; i++) { m.push_back({kRemX[i], kRemY}); m.push_back({kRemX[i], kRemY + kNoseDy}); }
        add("4 REMOTE STANDS",
            {"Four stands on the remote apron, the", "same way: centre, then nose."},
            m, apBMn, apBMx, [hv]() { return hv.standsB >= 4; }, airSetup(Tool::Stand), airArmed(Tool::Stand), {"  STAND:"})
            .progress = [hv]() { return 2 * std::min(4, hv.standsB); };
    }
    add("TAXILANE",
        {"Taxi paths are the lines aircraft", "follow. One taxilane runs along both", "aprons: click mark 1, mark 2, then",
         "press Enter (or right-click) to end it."},
        {kTaxilane[0], kTaxilane[1]}, {-350, 120}, {700, 320}, [hv]() { return hv.lane; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath),
        {"  TAXIPATH:"})
        .keyAfter = KEY_ENTER;
    add("RUNWAY 1 TO THE TAXILANE",
        {"Mark 1 snaps to the runway centreline,", "mark 2 onto the taxilane: reaching", "another path ends the new one by itself."},
        {kLink1[0], kLink1[1]}, {-120, -60}, {450, 260}, [hv]() { return hv.rw1; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath),
        {"  TAXIPATH:"});
    add("RUNWAY 2 TO THE TAXILANE",
        {"The same from runway 2: mark 1 on its", "centreline, mark 2 on the west end of", "the taxilane, past the terminal."},
        {kLink2[0], kLink2[1]}, {-700, 120}, {100, 960}, [hv]() { return hv.rw2; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath),
        {"  TAXIPATH:"});
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 4; i++) { m.push_back(entryAt(hv.sa, i, kJetX[i], kJetY)); m.push_back({standAt(hv.sa, i, kJetX[i], kJetY).x, kLaneY}); }
        add("TAXI PATHS TO THE TERMINAL STANDS",
            {"Every stand needs a path. Start on the", "stand entrance (its tail end), then click", "the taxilane. Four times: marks 1-8.",
             "Green ends are attached, red are open."},
            m, apAMn, apAMx, [hv]() { return hv.linkedA >= 4; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath), {"  TAXIPATH:"})
            .progress = [hv]() { return 2 * std::min(4, hv.linkedA); };
    }
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 4; i++) { m.push_back(entryAt(hv.sb, i, kRemX[i], kRemY)); m.push_back({standAt(hv.sb, i, kRemX[i], kRemY).x, kLaneY}); }
        add("TAXI PATHS TO THE REMOTE STANDS",
            {"The same for the four remote stands:", "entrance, then the taxilane."},
            m, apBMn, apBMx, [hv]() { return hv.linkedB >= 4; }, airSetup(Tool::TaxiPath), airArmed(Tool::TaxiPath), {"  TAXIPATH:"})
            .progress = [hv]() { return 2 * std::min(4, hv.linkedB); };
    }

    // ================================================================ the terminal
    add("TERMINAL BUILDING",
        {"The outside boundary of the terminal,", "right behind the four stands: marks", "1, 2, 3. It gets three floors."},
        {kTerm[0], kTerm[1], kTerm[2]}, apAMn, apAMx, [this]() { return !ap->terminals.empty(); }, airSetup(Tool::Terminal), airArmed(Tool::Terminal),
        {"  TERMINAL:"});
    add("OPEN THE TERMINAL",
        {"Click the red outline (mark 1) to select", "the terminal, then EDIT FLOORS /", "INTERIOR at the bottom of the menu on",
         "the right."},
        {{0, kTermN}}, apAMn, apAMx, [this]() { return termId >= 0; }, airSetup(Tool::Select), always)
        .demo = {{TA_UI, 0, "SELECT / EDIT"}, {TA_MARK, 0, ""}, {TA_WAIT, 12, ""}, {TA_UI, 0, "EDIT FLOORS / INTERIOR >"}};
    add("THREE FLOORS",
        {"F0 is the ground floor: arrivals, the", "check-in hall and a ground gate for the", "bus. F1 gets the domestic jetway gates,",
         "F2 the international ones. Click", "+ ADD FLOOR twice (menu on the right)."},
        {}, teMn, teMx, [hv]() { return hv.floors >= 3; }, [this, goInside]() { goInside(); if (termId >= 0) setTTool(TTool::Select); }, always)
        .demo = {{TA_UI, 0, "  + ADD FLOOR"}, {TA_WAIT, 20, ""}, {TA_UI, 0, "  + ADD FLOOR"}};

    // ---- F0 GROUND
    add("F0: THE SECURED STRIP",
        {"Back on F0 (floor list, right). The", "whole floor is the FREE zone until a", "zone is drawn. The SECURED zone runs",
         "along the apron side: marks 1, 2, 3."},
        {kSec0[0], kSec0[1], kSec0[2]}, teMn, teMx, [hv]() { return hv.sec[0] >= 1; }, termSetup(TTool::Secured, 0), inside(0, TTool::Secured),
        {floorRow(0), "  SECURED ZONE:"});
    add("F0: THE WALL",
        {"A zone is only a name: people walk", "wherever no wall stops them. A WALL", "along the border: mark 1, mark 2, Enter."},
        {kWall0[0], kWall0[1]}, teMn, teMx, [hv]() { return hv.walls[0] >= 1; }, termSetup(TTool::Wall, 0, WK_WALL), wallArmed(WK_WALL, 0), {"  WALL:"})
        .keyAfter = KEY_ENTER;
    add("F0: ENTRANCES",
        {"Objects come from the OBJECTS palette", "on the left. ENTRANCE DOOR is picked:", "click marks 1 and 2 - doors snap into",
         "the outer wall by themselves."},
        {kEntr[0], kEntr[1]}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::Entrance] >= 2; }, itemSetup(ItemType::Entrance, 90, 0),
        itemArmed(ItemType::Entrance, 0), pal(ItemType::Entrance))
        .anyOrder = true;
    {
        std::vector<Vec2> m;
        for (int i = 0; i < kChkN; i++) m.push_back(chk(i));
        add("F0: TWELVE CHECK-IN DESKS",
            {"A full airport checks in thousands of", "passengers a day: twelve desks side by", "side, one agent each. Click the 12 marks.",
             "The planner gives desks to the flights."},
            m, {-125, 322}, {-60, 366}, [hv]() { return hv.item[0][(int)ItemType::CheckIn] >= kChkN; }, itemSetup(ItemType::CheckIn, 90, 0),
            itemArmed(ItemType::CheckIn, 0), pal(ItemType::CheckIn))
            .anyOrder = true;
    }
    add("F0: FOUR SECURITY LANES",
        {"A SECURITY LANE goes INTO the wall and", "is the opening in it; it turns itself to", "lead into the secured zone. Click the",
         "4 marks on the wall."},
        {kSecLane[0], kSecLane[1], kSecLane[2], kSecLane[3]}, {-60, 316}, {20, 352}, [hv]() { return hv.item[0][(int)ItemType::Security] >= 4; },
        itemSetup(ItemType::Security, 270, 0), itemArmed(ItemType::Security, 0), pal(ItemType::Security))
        .anyOrder = true;
    add("F0: ONE QUEUE LINE FOR THEM",
        {"Where the line forms: mark 1 is the HEAD", "(the first one waits there, in front of", "the lanes), then marks 2, 3 back along",
         "the way it grows, then Enter."},
        {kQueue[0], kQueue[1], kQueue[2]}, {-60, 316}, {20, 352}, [hv]() { return hv.lines[0] >= 1; }, termSetup(TTool::Wall, 0, WK_QUEUE),
        wallArmed(WK_QUEUE, 0), {"  QUEUE LINE:"})
        .keyAfter = KEY_ENTER;
    add("F0: ONE-WAY EXIT",
        {"Arriving passengers leave the secured", "zone here - and nobody gets in that way.", "Click mark 1 on the wall."},
        {kExit}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::ExitDoor] >= 1; }, itemSetup(ItemType::ExitDoor, 90, 0),
        itemArmed(ItemType::ExitDoor, 0), pal(ItemType::ExitDoor));
    add("F0: BAGGAGE BELTS",
        {"Arrivals collect their bags INSIDE the", "secured zone, then take the exit. Two", "BAGGAGE CLAIM belts: marks 1 and 2."},
        {kBelt[0], kBelt[1]}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::Baggage] >= 2; }, itemSetup(ItemType::Baggage, 90, 0),
        itemArmed(ItemType::Baggage, 0), pal(ItemType::Baggage))
        .anyOrder = true;
    add("F0: GROUND GATE",
        {"The remote stands are reached by apron", "bus from a GROUND GATE on the ground", "floor: click mark 1. Its gate desk is",
         "added beside it."},
        {kGroundGate}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::BusGate] >= 1; }, itemSetup(ItemType::BusGate, 270, 0),
        itemArmed(ItemType::BusGate, 0), pal(ItemType::BusGate));
    add("F0: SEATS AT THE GROUND GATE",
        {"People wait for the bus sitting down:", "a SEATING AREA (128 seats), mark 1."},
        {kSeat0}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::SeatBlock] >= 1; }, itemSetup(ItemType::SeatBlock, 90, 0),
        itemArmed(ItemType::SeatBlock, 0), pal(ItemType::SeatBlock));
    add("F0: ESCALATOR UP",
        {"An ESCALATOR in the secured strip takes", "departing passengers up to their gates,", "arrivals down to the belts. It has one",
         "end on each floor: click mark 1, and", "its end on F1 is added by itself.", "Both ends must be in the same kind of", "zone: secured here, secured up there."},
        {kEsc01}, teMn, teMx, [hv]() { return hv.item[0][(int)ItemType::Escalator] >= 1 && hv.item[1][(int)ItemType::Escalator] >= 1; },
        itemSetup(ItemType::Escalator, 0, 0), itemArmed(ItemType::Escalator, 0), pal(ItemType::Escalator));

    // ---- F1 DEPARTURES
    add("F1: ALL SECURED",
        {"Floor F1 (floor list, right). Everybody", "up here has passed security below: the", "whole floor is SECURED - marks 1, 2, 3.",
         "The dashed outline is the escalator", "from F0: its end is here already."},
        {kSec1[0], kSec1[1], kSec1[2]}, teMn, teMx, [hv]() { return hv.sec[1] >= 1; }, termSetup(TTool::Secured, 1), inside(1, TTool::Secured),
        {floorRow(1), "  SECURED ZONE:"});
    add("F1: TWO JETWAY GATES",
        {"A JETWAY GATE is the door of a passenger", "bridge, so it is on floor 1 or 2. It", "snaps into the outer wall: marks 1, 2,",
         "left of the two west stands."},
        {kGate1[0], kGate1[1]}, teMn, teMx, [hv]() { return hv.item[1][(int)ItemType::Gate] >= 2; }, itemSetup(ItemType::Gate, 270, 1),
        itemArmed(ItemType::Gate, 1), pal(ItemType::Gate))
        .anyOrder = true;
    add("F1: SEATS",
        {"A SEATING AREA for each gate: marks 1, 2."},
        {kSeat1[0], kSeat1[1]}, teMn, teMx, [hv]() { return hv.item[1][(int)ItemType::SeatBlock] >= 2; }, itemSetup(ItemType::SeatBlock, 90, 1),
        itemArmed(ItemType::SeatBlock, 1), pal(ItemType::SeatBlock))
        .anyOrder = true;
    add("F1: ESCALATOR UP TO F2",
        {"International passengers go on up to", "F2: another escalator, mark 1. Its end", "on F2 comes with it."},
        {kEsc12}, teMn, teMx, [hv]() { return hv.item[1][(int)ItemType::Escalator] >= 2 && hv.item[2][(int)ItemType::Escalator] >= 1; },
        itemSetup(ItemType::Escalator, 0, 1), itemArmed(ItemType::Escalator, 1), pal(ItemType::Escalator));

    // ---- F2: international
    add("F2: SECURED",
        {"Floor F2: secured too - marks 1, 2, 3."},
        {kSec2[0], kSec2[1], kSec2[2]}, teMn, teMx, [hv]() { return hv.sec[2] >= 1; }, termSetup(TTool::Secured, 2), inside(2, TTool::Secured),
        {floorRow(2), "  SECURED ZONE:"});
    add("F2: INTERNATIONAL ZONE",
        {"The east half is INTERNATIONAL: behind", "the border, inside the secured zone.", "International flights need a gate here.",
         "INTL ZONE: marks 1, 2, 3."},
        {kIntl2[0], kIntl2[1], kIntl2[2]}, teMn, teMx, [hv]() { return hv.intl[2] >= 1; }, termSetup(TTool::Intl, 2), inside(2, TTool::Intl),
        {"  INTL ZONE:"});
    add("F2: THE BORDER WALL",
        {"A WALL along the border: mark 1,", "mark 2, Enter."},
        {kBorder[0], kBorder[1]}, teMn, teMx, [hv]() { return hv.walls[2] >= 1; }, termSetup(TTool::Wall, 2, WK_WALL), wallArmed(WK_WALL, 2), {"  WALL:"})
        .keyAfter = KEY_ENTER;
    add("F2: PASSPORT CONTROL - DEPARTURES",
        {"A PASSPORT BOOTH in the border wall,", "its front (thick edge) INTO the", "international zone: click mark 1."},
        {kPassIn}, {-40, 300}, {60, 360}, [hv]() { return hv.passIn >= 1; }, itemSetup(ItemType::Passport, 0, 2), itemArmed(ItemType::Passport, 2),
        pal(ItemType::Passport));
    add("F2: E-GATES - DEPARTURES",
        {"Three automatic lanes beside it, for", "most passengers: AUTO E-GATE, mark 1."},
        {kEgateIn}, {-40, 300}, {60, 360}, [hv]() { return hv.egIn >= 1; }, itemSetup(ItemType::EGate, 0, 2), itemArmed(ItemType::EGate, 2),
        pal(ItemType::EGate));
    add("F2: PASSPORT CONTROL - ARRIVALS",
        {"Arrivals cross the border the other way:", "a booth whose front points OUT of the", "international zone. R turns an object",
         "round - it is turned for you. Mark 1."},
        {kPassOut}, {-40, 300}, {60, 360}, [hv]() { return hv.passOut >= 1; }, itemSetup(ItemType::Passport, 180, 2), itemArmed(ItemType::Passport, 2),
        pal(ItemType::Passport))
        .demo = {{TA_UI, 0, itemCatName(IC_SECURITY)}, {TA_UI, 0, itemName(ItemType::Passport)}, {TA_CAPTION, 0, "R  TURNS IT ROUND (DONE FOR YOU)"}, {TA_MARK, 0, ""}};
    add("F2: E-GATES - ARRIVALS",
        {"And e-gates out of the zone: mark 1."},
        {kEgateOut}, {-40, 300}, {60, 360}, [hv]() { return hv.egOut >= 1; }, itemSetup(ItemType::EGate, 180, 2), itemArmed(ItemType::EGate, 2),
        pal(ItemType::EGate));
    add("F2: TWO INTERNATIONAL GATES",
        {"Two JETWAY GATES in the international", "zone, left of the two east stands:", "marks 1, 2."},
        {kGate2[0], kGate2[1]}, teMn, teMx, [hv]() { return hv.item[2][(int)ItemType::Gate] >= 2; }, itemSetup(ItemType::Gate, 270, 2),
        itemArmed(ItemType::Gate, 2), pal(ItemType::Gate))
        .anyOrder = true;
    add("F2: SEATS",
        {"A SEATING AREA at each: marks 1, 2."},
        {kSeat2[0], kSeat2[1]}, teMn, teMx, [hv]() { return hv.item[2][(int)ItemType::SeatBlock] >= 2; }, itemSetup(ItemType::SeatBlock, 90, 2),
        itemArmed(ItemType::SeatBlock, 2), pal(ItemType::SeatBlock))
        .anyOrder = true;

    // ---- the bridges and the bus
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 2; i++) { m.push_back(gateAt(hv.gates1, i, kGate1[i])); m.push_back(standAt(hv.sa, i, kJetX[i], kJetY)); }
        add("JETWAYS FROM F1",
            {"The JETWAY tool builds the bridge from", "a jetway gate to a stand within 10 m:", "click a gate, then its stand - marks",
             "1, 2 and then 3, 4."},
            m, {-180, 230}, {180, 370}, [hv]() { return hv.jetF1 >= 2; }, termSetup(TTool::Jetway, 1), inside(1, TTool::Jetway),
            {floorRow(1), "  JETWAY:"})
            .progress = [hv]() { return 2 * std::min(2, hv.jetF1); };
    }
    {
        std::vector<Vec2> m;
        for (int i = 0; i < 2; i++) { m.push_back(gateAt(hv.gates2, i, kGate2[i])); m.push_back(standAt(hv.sa, 2 + i, kJetX[2 + i], kJetY)); }
        add("JETWAYS FROM F2",
            {"The same on F2 for the two east stands:", "their flights will be international."},
            m, {-180, 230}, {180, 370}, [hv]() { return hv.jetF2 >= 2; }, termSetup(TTool::Jetway, 2), inside(2, TTool::Jetway),
            {floorRow(2), "  JETWAY:"})
            .progress = [hv]() { return 2 * std::min(2, hv.jetF2); };
    }
    add("ONE BRIDGE, TWO FLOORS: A SECOND GATE",
        {"A bridge can reach gates on two floors.", "Stand 3's goes to F2, international. Put",
         "a JETWAY GATE right below it on F1 -", "domestic, the whole floor is secured:", "mark 1."},
        {kGateDual}, teMn, teMx, [hv]() { return hv.item[1][(int)ItemType::Gate] >= 3; }, itemSetup(ItemType::Gate, 270, 1),
        itemArmed(ItemType::Gate, 1), cat2(std::vector<std::string>{floorRow(1)}, pal(ItemType::Gate)));
    {
        const TermItem* gd = nullptr;   // the gate of F1 nearest to that spot
        for (auto* g : hv.gates1) if (!gd || dist(g->pos, kGateDual) < dist(gd->pos, kGateDual)) gd = g;
        add("ONE BRIDGE, TWO FLOORS: LINK IT",
            {"JETWAY: the new gate (mark 1), then stand", "3 (mark 2). Its bridge now serves both",
             "floors: domestic flights board on F1,", "international ones on F2 - the stand", "takes both kinds. (Select a stand to",
             "make it ARRIVALS / DEPARTURES instead.)"},
            {gd ? gd->pos : kGateDual, standAt(hv.sa, 2, kJetX[2], kJetY)}, {-180, 230}, {180, 370}, [hv]() { return hv.dualStands >= 1; },
            termSetup(TTool::Jetway, 1), inside(1, TTool::Jetway), {"  JETWAY:"});
    }
    {
        std::vector<Vec2> m = {hv.gg ? hv.gg->pos : kGroundGate};
        for (int i = 0; i < 4; i++) m.push_back(standAt(hv.sb, i, kRemX[i], kRemY));
        add("GROUND GATE > REMOTE STANDS",
            {"GATE > STANDS: click the ground gate", "(mark 1), then the four remote stands.", "They are far from the terminal, so the",
             "passengers go by apron bus."},
            m, {90, 190}, {700, 330}, [hv]() { return hv.remoteLinked >= 4; }, termSetup(TTool::Link, 0), inside(0, TTool::Link),
            {floorRow(0), "  GATE > STANDS:"})
            .progress = [this, hv]() { return jetGate >= 0 ? std::min(4, hv.remoteLinked) : 0; };
    }
    add("BACK TO THE AIRPORT MAP",
        {"Click < BACK TO AIRPORT at the top of", "the menu on the right."},
        {}, teMn, teMx, [this]() { return termId < 0; }, [this]() { if (termId >= 0) setTTool(TTool::Select); }, always, {"< BACK TO AIRPORT"});

    // ================================================================ ground service
    add("VEHICLE PARK",
        {"Apron buses, fuel trucks, tugs, stair", "trucks and baggage trains all share one", "VEHICLE PARK: marks 1, 2, 3. It reaches", "up to where the service road will run."},
        {kParkBus[0], kParkBus[1], kParkBus[2]}, {150, 200}, {420, 320}, [hv]() { return hv.parks[0] >= 1; },
        [this]() { setTool(Tool::VehiclePark); rectMode = true; vparkKind = VP_GSE; }, airArmed(Tool::VehiclePark), {"  VEHICLE PARK:"});
    add("FUEL DEPOT",
        {"Fuel is bought in and stored in a FUEL", "DEPOT; the fuel trucks refill there. The", "kind is FUEL DEPOT now: marks 1, 2, 3."},
        {kParkFuel[0], kParkFuel[1], kParkFuel[2]}, {150, 200}, {420, 320}, [hv]() { return hv.parks[1] >= 1; },
        [this]() { setTool(Tool::VehiclePark); rectMode = true; vparkKind = VP_DEPOT; }, airArmed(Tool::VehiclePark), {"  VEHICLE PARK:"});
    add("SECOND VEHICLE PARK",
        {"A second vehicle park, so the vehicles", "have room. Marks 1, 2, 3."},
        {kParkGse[0], kParkGse[1], kParkGse[2]}, {150, 200}, {420, 320}, [hv]() { return hv.parks[0] >= 2; },
        [this]() { setTool(Tool::VehiclePark); rectMode = true; vparkKind = VP_GSE; }, airArmed(Tool::VehiclePark), {"  VEHICLE PARK:"});
    add("SERVICE ROAD",
        {"Vehicles drive on aprons, in their parks", "and on SERVICE ROADS only - never over", "the grass. This road joins both aprons",
         "and the three parks: mark 1, mark 2,", "Enter."},
        {kRoad[0], kRoad[1]}, {130, 200}, {700, 330}, [hv]() { return hv.roads >= 1; }, airSetup(Tool::Road), airArmed(Tool::Road), {"  SERVICE ROAD:"})
        .keyAfter = KEY_ENTER;
    add("SAVE",
        {"The airport is built. Press Ctrl+S to", "save it (or click SAVE: on the right)."},
        {}, allMn, allMx, [this]() { return !dirty; }, airSetup(Tool::Select), always)
        .demo = {{TA_CTRL_KEY, KEY_S, "CTRL+S  SAVE"}};
    TutStep& last = add("INTO OPERATIONS: 3D VIEW",
        {"Press Tab (or click 3D VIEW): the", "airport runs there. The tutorial goes", "on in the 3D view: contracts, until",
         "every stand has flights."},
        {}, allMn, allMx, []() { return false; }, airSetup(Tool::Select), always);
    last.to3D = true;
    last.demo = {{TA_KEY, KEY_TAB, "TAB  3D VIEW"}};
    return st;
}
