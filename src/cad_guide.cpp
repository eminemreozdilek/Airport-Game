// cad_guide.cpp - the step-by-step design guide (F2). It reads the current airport, ticks
// off what is already there and explains how to draw the next missing thing.
#include "cad.h"
#include "sim.h"
#include "termnav.h"
#include "ui.h"
#include <string>
#include <vector>

namespace {
struct Step {
    const char* title;
    bool done;
    bool optional;
    std::vector<std::string> how;  // shown for the first step that is not done yet
};
}  // namespace

void CadEditor::drawGuide() {
    // ---- look at what exists
    int standsNoApron = 0, standsNoPath = 0, openEnds = 0, runwayLinks = 0, busStands = 0, jetways = 0, standsNoGate = 0, bridgeBad = 0;
    for (auto& s : ap->stands) {
        if (s.apronId < 0) standsNoApron++;
        if (s.boarding == Boarding::Bus) busStands++;
        if (s.use == 0 && !ap->gateOfStand(s)) standsNoGate++;   // its passengers have no gate to use
        if (!ap->bridgeProblem(s).empty()) bridgeBad++;
        if (s.boarding == Boarding::Jetway) jetways++;
        bool linked = false;
        for (auto& p : ap->paths)
            if ((p.start.type == AnchorType::StandEntry && p.start.ref == s.id) ||
                (p.end.type == AnchorType::StandEntry && p.end.ref == s.id)) linked = true;
        if (!linked) standsNoPath++;
    }
    for (auto& p : ap->paths) {
        if (!ap->endAttached(p, true)) openEnds++;
        if (!ap->endAttached(p, false)) openEnds++;
        if (p.start.type == AnchorType::RunwayCL || p.end.type == AnchorType::RunwayCL) runwayLinks++;
    }
    int floors = 0, secured = 0, problems = 0, busGates = ap->busGateCount();
    int count[(int)ItemType::Count] = {0};
    int belts = 0, walls = 0, qlines = 0, rooms = 0, leaks = 0, gatesNoStand = 0, multiFloor = 0, floorLinkIssues = 0;
    std::string firstIssue, floorIssue;
    for (auto& t : ap->terminals) {
        floors += (int)t.floors.size();
        for (auto& f : t.floors) {
            for (auto& z : f.zones) {
                if (z.type == TZoneType::Secured) secured++;
                if (isRoom(z.type)) rooms++;
                if (!zoneProblem(t, f, z).empty()) problems++;
            }
            for (auto& it : f.items) {
                count[(int)it.type]++;
                if (!itemProblem(t, f, it).empty()) problems++;
                if (it.type == ItemType::Gate && ap->standsOfGate(it.id) == 0) gatesNoStand++;
            }
            for (auto& w : f.walls) {
                if (w.kind == WK_CONVEYOR) belts++;
                if (w.kind == WK_WALL) walls++;
                if (w.kind == WK_QUEUE) qlines++;
            }
        }
        if (t.floors.empty()) continue;
        // what the walking grid found: leaks into the secured zone, rooms that are not closed, unreachable gates
        TermNav& nav = navFor(t, dragging);
        leaks += nav.secLeaks;
        problems += (int)nav.issues.size();
        if (firstIssue.empty() && !nav.issues.empty()) firstIssue = nav.issues[0].text;
        if (t.floors.size() > 1) multiFloor++;
        // the floors are joined: no stair without its other end, and no gate cut off from the entrances
        for (auto& is : nav.issues) {
            bool cutOff = (is.kind == NI_GATE_IN || is.kind == NI_GATE_OUT || is.kind == NI_GATE_BELT) && is.text.find("NOT JOINED") != std::string::npos;
            if (is.kind == NI_FLOORLINK || cutOff || (is.kind != NI_ROOM && is.text.find("NOTHING JOINS") != std::string::npos)) {
                floorLinkIssues++;
                if (floorIssue.empty()) floorIssue = is.text;
            }
        }
    }
    for (auto& p : overhangProblems(*ap)) {   // what lies under an upper floor and cannot
        problems++;
        if (firstIssue.empty()) firstIssue = p;
    }
    // a long text cut into lines that fit the panel
    auto wrap = [](const std::string& s, std::vector<std::string>& out) {
        std::string line;
        for (size_t i = 0; i < s.size();) {
            size_t j = s.find(' ', i);
            if (j == std::string::npos) j = s.size();
            std::string word = s.substr(i, j - i);
            if (!line.empty() && line.size() + word.size() + 1 > 38) { out.push_back(line); line = word; }
            else line = line.empty() ? word : line + " " + word;
            i = j + 1;
        }
        if (!line.empty()) out.push_back(line);
    };
    auto has = [&](ItemType t) { return count[(int)t] > 0; };
    bool anyVP = !ap->vparks.empty();

    std::vector<Step> steps;
    steps.push_back({"RUNWAY", !ap->runways.empty(), false,
                     {"Pick RUNWAY, click the two head points.", "Type a number before clicking = width.",
                      "Later: select it and drag the heads or", "the width grip, or type exact values."}});
    steps.push_back({"APRON", !ap->aprons.empty(), false,
                     {"Pick APRON. SHAPE: RECTANGLE = 3 clicks", "(edge start, edge end, depth).",
                      "SHAPE: POLYGON = click corners, Enter."}});
    steps.push_back({"STANDS (PARKING AREAS)", !ap->stands.empty() && standsNoApron == 0, false,
                     {"Pick STAND, click a centre inside the", "apron, then the nose direction.",
                      "CODE A..F sets the size (C = A320/737).", "Nose towards the terminal for jetways.",
                      "Within 10 m of the terminal: JETWAY or", "CONTACT stand. Farther out: a REMOTE",
                      "stand - cheap, reached by apron bus."}});
    steps.push_back({"TAXI PATHS", !ap->paths.empty() && standsNoPath == 0 && openEnds == 0 && runwayLinks > 0, false,
                     {"Pick TAXIPATH. Start on the runway", "centreline, end on a stand entrance",
                      "(orange triangle). Join other paths:", "the old path is split at the junction.",
                      "F8 ANGLE 0/45/90, F4 TRACK = straight.",
                      TextFormat("Now: %d stand(s) unlinked, %d open end(s)", standsNoPath, openEnds),
                      runwayLinks ? "" : "No path reaches a runway yet."}});
    steps.push_back({"TAXIWAY SURFACES", !ap->taxiways.empty(), true,
                     {"A TAXI PATH over grass gets its own", "pavement. TAXIWAY draws more of it:", "wider bends, holding areas."}});
    steps.push_back({"TERMINAL OUTSIDE BOUNDARY", !ap->terminals.empty(), false,
                     {"Pick TERMINAL and draw the building", "outline beside the apron. Stands within",
                      "10 m of it can get a jetway."}});
    steps.push_back({"FLOORS + PASSENGER ZONES", floors > 0 && secured > 0, false,
                     {"Select the terminal, click", "EDIT FLOORS / INTERIOR. F0 = ground",
                      "floor (GROUND GATES, arrivals). Add F1", "or F2 for JETWAY GATES (departures).",
                      "Draw a SECURED ZONE, then an INTL ZONE", "inside it. The rest is the FREE zone."}});
    if (multiFloor) {
        std::vector<std::string> how = {"STAIRS, ESCALATORS and LIFTS join the", "floors. Each has one end on each floor,",
                                        "at the same spot: placing one adds its", "other end on the next floor by itself.",
                                        "Type LINKFLOORS to give every lonely", "end its partner. Both ends must stand", "in the same kind of zone."};
        if (!floorIssue.empty()) wrap("Now: " + floorIssue, how);
        steps.push_back({"FLOORS JOINED (STAIRS + LIFTS)", floorLinkIssues == 0, false, how});
    }
    steps.push_back({"WALLS ROUND THE SECURED ZONE", secured > 0 && walls > 0 && has(ItemType::Security) && leaks == 0, false,
                     {"A zone is only a name: people walk", "wherever no WALL stops them. Draw WALLs",
                      "along the secured border (and the intl", "border). SECURITY LANEs, PASSPORT BOOTHs",
                      "and ONE-WAY EXITs go INTO the wall.",
                      leaks ? TextFormat("Now: %d open leak(s), marked ! on the plan", leaks) : ""}});
    steps.push_back({"DEPARTURE FLOW", has(ItemType::Entrance) && (has(ItemType::CheckIn) || has(ItemType::Kiosk)) &&
                                           has(ItemType::Security) && (has(ItemType::Gate) || has(ItemType::BusGate)), false,
                     {"Free zone: ENTRANCE on the outer wall,", "small CHECK-IN DESKs side by side (each",
                      "common use or one airline's own),", "CONVEYOR BELT behind them. SECURITY in",
                      "the wall of the secured zone. A gate:", "JETWAY GATE on floor 1 or 2, GROUND GATE",
                      "on the ground floor - each with a", "GATE DESK (1 or 2 agents) + SEATS.",
                      "GATEKITS sets the standard desks,", "lines and seats at every gate."}});
    steps.push_back({"QUEUE LINES", qlines > 0, false,
                     {"QUEUE LINE: click where the first person", "waits (in front of the desks or lanes),",
                      "then draw back the way the line should", "form - a zigzag holds the most people.",
                      "One line can feed several desks."}});
    steps.push_back({"ARRIVAL FLOW", has(ItemType::Baggage) && has(ItemType::ExitDoor), false,
                     {"BAGGAGE CLAIM belts stand inside the", "secured zone. A ONE-WAY EXIT in its wall",
                      "lets arrivals out to the free zone and", "nobody back in. PASSPORT BOOTH for intl",
                      "arrivals, an ENTRANCE to leave through."}});
    steps.push_back({"BOARDING: JETWAY / BUS / STAIRS", !ap->stands.empty() && (jetways > 0 || busGates > 0) && !(busStands > 0 && busGates == 0) && gatesNoStand == 0 && standsNoGate == 0 && bridgeBad == 0, false,
                     {"JETWAY GATE (floor 1 or 2): tool JETWAY,",
                      "click the gate, then a stand within 10 m.", "A gate on another floor may share that",
                      "bridge: board upstairs, arrive below.", "GROUND GATE (floor 0): just place it. The",
                      "flights on stands without a bridge take", "the one that is free: near stands on",
                      "foot, far ones by apron bus.",
                      "International flights need a gate", "inside the INTL zone.",
                      gatesNoStand ? TextFormat("Now: %d jetway gate(s) have no bridge", gatesNoStand) : "",
                      standsNoGate ? TextFormat("Now: %d stand(s) have no gate: a remote", standsNoGate) : "",
                      standsNoGate ? "stand needs a GROUND GATE on floor 0." : "",
                      bridgeBad ? TextFormat("Now: %d bridge(s) set DOMESTIC / INTL", bridgeBad) : "",
                      bridgeBad ? "without one gate in each zone." : ""}});
    {
        // vehicles drive on aprons, in their parks and on service roads only: can they reach every stand?
        std::string reach = anyVP ? vehicleReachProblem(*ap) : std::string();
        std::vector<std::string> how = {"VEHICLE PARK: area for GSE, FUEL TRUCKS", "or BUSES (KIND G / F / B), on the apron",
                                        "or next to it. Vehicles drive on aprons,", "in their parks and on SERVICE ROADS",
                                        "only: a road joins a park or a remote", "apron that does not touch the others."};
        if (!reach.empty()) wrap("Now: " + reach, how);
        steps.push_back({"VEHICLE PARKS + SERVICE ROADS", anyVP && reach.empty(), false, how});
    }
    {
        std::vector<std::string> tp = towerProblems(*ap);
        std::vector<std::string> how = {"ATC TOWER: draw its base (about 30 m", "square) where the controllers see every",
                                        "runway end - within 4.5 km and over the", "terminals. Select it: green lines = in",
                                        "sight. EYE HEIGHT raises the cab."};
        if (!tp.empty()) wrap("Now: " + tp[0], how);
        steps.push_back({"ATC TOWER", !ap->towers.empty() && tp.empty(), false, how});
    }
    steps.push_back({"ROOMS: OFFICE, WC, SHOP, CAFE", rooms > 0, true,
                     {"Close a space with WALLs, put a DOOR", "into one, pick a use under ROOMS in the",
                      "palette and click inside. Shops and cafes", "are fitted out by their tenants, who",
                      "pay rent per m2 every day."}});
    {
        std::vector<std::string> how = {TextFormat("%d thing(s) break a rule (red, or ! on", problems), "the plan). Select one: the reason is in",
                                        "the properties panel."};
        if (!firstIssue.empty()) wrap("First: " + firstIssue, how);
        steps.push_back({"FIX PROBLEMS", problems == 0 && floors > 0, false, how});
    }
    steps.push_back({"SAVE + 3D VIEW", !dirty && !ap->empty(), false,
                     {"Ctrl+S saves. Tab = 3D view, where the", "airport runs. There: click an aircraft",
                      "or a passenger to see what it waits", "for. O = COO (contracts, schedule,",
                      "times), B = CFO (money), H = HR (staff)."}});

    int current = -1;
    for (int i = 0; i < (int)steps.size(); i++)
        if (!steps[i].done && !steps[i].optional) { current = i; break; }
    (void)belts;

    // ---- draw: a DOS window in the top-right corner of the map
    float lh = 11.0f * U, w = 262.0f * U;
    int lines = (int)steps.size() + 2;
    if (current >= 0) lines += (int)steps[current].how.size();
    float h = lines * lh + 10.0f * U;
    float x = canvas.x + canvas.width - w - 54.0f * U, y = canvas.y + 6.0f * U;
    if (x < canvas.x + 4.0f * U) x = canvas.x + 4.0f * U;
    DrawRectangleRec({x, y, w, h}, Fade(cDosBlue, 0.88f));
    DrawRectangleLinesEx({x, y, w, h}, (float)U, cDosCyan);
    float ty = y + 5.0f * U, tx = x + 6.0f * U;
    txt("DESIGN GUIDE", tx, ty, cDosYel);
    const char* f2 = "F2 = hide";
    txt(f2, x + w - txtW(f2) - 6.0f * U, ty, cDosGray);
    ty += lh + 2.0f * U;
    bool linkable = current == 3 && !ap->paths.empty() && !ap->stands.empty();   // TAXI PATHS: stands without one
    for (int i = 0; i < (int)steps.size(); i++) {
        const Step& s = steps[i];
        Color c = s.done ? cOk : i == current ? cDosYel : s.optional ? cDosGray : WHITE;
        if (i == current) DrawRectangleRec({x + 2.0f * U, ty - 1.0f * U, w - 4.0f * U, lh}, Color{40, 40, 230, 255});
        txt(TextFormat("[%c] %2d %s%s", s.done ? 'X' : ' ', i + 1, s.title, s.optional ? " (opt)" : ""), tx, ty, c);
        ty += lh;
        if (i == current)
            for (auto& l : s.how) {
                if (!l.empty()) txt(l.c_str(), tx + 22.0f * U, ty, cDosCyan);
                else if (linkable) {   // (the empty line at the foot of the step takes a button)
                    linkBtn = {tx + 22.0f * U, ty - 1.0f * U, txtW("JOIN THEM TO THE PATH BEHIND") + 10.0f * U, lh + 1.0f * U};
                    bool hov = CheckCollisionPointRec(GetMousePosition(), linkBtn);
                    DrawRectangleRec(linkBtn, hov ? WHITE : cDosCyan);
                    txt("JOIN THEM TO THE PATH BEHIND", linkBtn.x + 5.0f * U, ty, BLACK);
                    uiNote("LINK STANDS", linkBtn);
                    if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) joinStands();
                    linkable = false;
                }
                ty += lh;
            }
    }
    if (current < 0) txt("ALL STEPS DONE", tx, ty, cOk);
}
