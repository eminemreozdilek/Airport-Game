// cad_hints.cpp - HINTS: the rules of what is being built, shown while it is built. For the tool in
// hand (or the selected thing): first a few live lines worked out for what is under the cursor now -
// which code letters this width takes, how far the runway beside is and what that means for the
// tower, whether the wings clear what stands beside a taxi path - then the rules the game plays by.
// Desktop: a panel at the top left of the map (F10, or HINTS in the menu). Phones: the RULES sheet,
// and the first live line under the prompt.
#include "cad.h"
#include "aircraft3d.h"
#include "mobile.h"
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

void dashLine(Vector2 a, Vector2 b, float dash, float gap, Color c, float th) {
    float dx = b.x - a.x, dy = b.y - a.y, L = sqrtf(dx * dx + dy * dy);
    if (L < 1) return;
    dx /= L;
    dy /= L;
    for (float s = 0; s < L; s += dash + gap) {
        float e = std::min(L, s + dash);
        DrawLineEx({a.x + dx * s, a.y + dy * s}, {a.x + dx * e, a.y + dy * e}, th, c);
    }
}

std::vector<std::string> wrapW(const std::string& s, float w) {
    std::vector<std::string> out;
    std::string line;
    size_t i = 0;
    while (i <= s.size()) {
        size_t j = s.find(' ', i);
        if (j == std::string::npos) j = s.size();
        std::string word = s.substr(i, j - i);
        std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && txtW(trial.c_str()) > w) { out.push_back(line); line = "  " + word; }
        else line = trial;
        i = j + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

char runwayCodeForWidth(float w) {
    return w + 0.01f >= 45 ? 'F' : w + 0.01f >= 30 ? 'C' : w + 0.01f >= 23 ? 'B' : w + 0.01f >= 18 ? 'A' : 0;
}

// How many of today's airliner types a runway of length L takes: on short routes (68 % of the
// full-tank figure) and with full tanks; the biggest one that needs more than L with full tanks.
void runwayFit(float L, int& shortOk, int& fullOk, int& all, const AircraftInfo** notFull) {
    shortOk = fullOk = all = 0;
    *notFull = nullptr;
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* a = aircraftType(i);
        if (a->base[0] || a->kind == 'g' || !aircraftInService(a, 2026)) continue;
        all++;
        if (a->rwy * 0.68f <= L + 5) shortOk++;
        if (a->rwy <= L + 5) fullOk++;
        else if (!*notFull || a->seats > (*notFull)->seats) *notFull = a;
    }
}

int pct(int a, int b) { return b ? (int)lroundf(100.0f * a / b) : 0; }

// A few familiar types, to say who can take a runway exit.
const char* const kExitRefs[][2] = {{"AT76", "ATR 72"}, {"A320", "A320"}, {"B738", "737-800"}, {"A333", "A330"}, {"B77W", "777"}, {"A388", "A380"}};

// The speed a landing type turns off at when the exit leaves the runway at th radians: as the sim
// takes a bend (1.1 m/s2 sideways on the radius its quarter length cuts), at most its taxi speed.
float exitTurnSpeed(const AircraftInfo* a, float th) {
    float taxi = a->code >= 'D' ? 10.0f : 12.0f;
    if (th < 0.05f) return taxi;
    float R = std::max(6.0f, 0.5f * a->L / th);
    return std::min(taxi, std::max(2.5f, sqrtf(1.1f * R)));
}

// Who can leave at an exit c metres past the threshold of a runway Lr long, turning th radians.
std::string exitVerdict(float c, float Lr, float th, bool* anyNormal) {
    std::string normal, firm, early;
    for (auto& r : kExitRefs) {
        const AircraftInfo* a = aircraftById(r[0]);
        if (!a) continue;
        float v = exitTurnSpeed(a, th);
        float n = landingExitDist(a->vapp, Lr, kBrakeNormal, v, a->L), f = landingExitDist(a->vapp, Lr, kBrakeFirm, v, a->L);
        std::string& to = c >= n ? normal : c >= f ? firm : early;
        if (!to.empty()) to += ", ";
        to += r[1];
        if (&to == &early) to += TextFormat(" %.0f", 10 * ceilf(f / 10));
    }
    if (anyNormal) *anyNormal = !normal.empty();
    std::string s;
    if (!normal.empty()) s += "NORMAL BRAKING: " + normal;
    if (!firm.empty()) s += (s.empty() ? "" : "; ") + std::string("FIRM BRAKING: ") + firm;
    if (!early.empty()) s += (s.empty() ? "" : "; ") + std::string("TOO EARLY (FIRM BRAKING NEEDS): ") + early + " M";
    return s;
}

}  // namespace

// ---------------------------------------------------------------- the words

std::vector<CadEditor::Hint> CadEditor::hints(std::string* title) const {
    std::vector<Hint> h;
    auto live = [&](const std::string& s, Color c = cDosYel) { h.push_back({s, c, true}); };
    auto rule = [&](const std::string& s) { h.push_back({s, WHITE, false}); };
    std::string ttl;
    char b[260];

    // what the hints are about: the tool in hand, else the selected thing
    Tool t = tool;
    if (termId < 0 && t == Tool::Select && sel.valid()) {
        switch (sel.type) {
            case EntType::Runway: t = Tool::Runway; break;
            case EntType::TaxiPath: t = Tool::TaxiPath; break;
            case EntType::Stand: t = Tool::Stand; break;
            case EntType::Tower: t = Tool::Tower; break;
            case EntType::Apron: t = Tool::Apron; break;
            case EntType::Terminal: t = Tool::Terminal; break;
            case EntType::VehiclePark: t = Tool::VehiclePark; break;
            case EntType::Road: t = Tool::Road; break;
            case EntType::Taxiway: t = Tool::Taxiway; break;
            case EntType::FreeZone: t = Tool::FreeZone; break;
            default: break;
        }
    }
    bool drawing = t == tool;   // (else: about the selection)

    if (termId >= 0) {   // ---------------- inside the terminal: the gates and the bridges
        bool jet = ttool == TTool::Jetway || (ttool == TTool::Item && itemType == ItemType::Gate);
        bool ground = ttool == TTool::Item && itemType == ItemType::BusGate;
        if (jet) {
            ttl = "JETWAY GATES";
            if (floorIdx < 1 || floorIdx > 2) live(TextFormat("THIS IS F%d: A JETWAY GATE WORKS ON FLOOR 1 OR 2 ONLY", floorIdx), cWarn);
            rule("A JETWAY GATE GOES IN THE OUTER WALL, ON FLOOR 1 OR 2, IN THE SECURED ZONE.");
            rule("JETWAY TOOL: CLICK THE GATE, THEN THE STAND. THE STAND'S NOSE (FRONT EDGE) MUST BE WITHIN 10 M OF THE TERMINAL.");
            rule("AUTOGATES (OR AUTO LINK + NAME GATES IN THE FLOOR): EVERY FREE JETWAY GATE TO THE STAND IN FRONT OF IT, AND EVERY GATE NAMED AFTER ITS STAND (B10; THE SECOND FLOOR B10A OR B10I).");
            rule("ONE BRIDGE, TWO FLOORS: LINK A GATE ON F1 AND ONE ON F2 (IN THIS TERMINAL) TO THE SAME STAND.");
            rule("BOTH GATES IN THE SAME ZONE: DEPARTURES BOARD ABOVE, ARRIVALS COME IN BELOW (SELECT THE STAND: SWAP).");
            rule("ONE GATE IN AN INTL ZONE AND ONE OUTSIDE IT: DOMESTIC / INTERNATIONAL - THE STAND TAKES BOTH KINDS OF FLIGHT.");
            rule("SELECT THE STAND ON THE AIRPORT MAP: BRIDGE = ARRIVALS / DEPARTURES OR DOMESTIC / INTL.");
            rule("DOUBLE BRIDGE: A STAND OF CODE D, E OR F CAN HAVE TWO TUNNELS, TO THE FIRST AND THE SECOND DOOR (SELECT THE STAND, OR DOUBLEJET FOR ALL). PASSENGERS GET ON AND OFF TWICE AS FAST; GIVE THE GATE 2 OR 3 DESKS TOO.");
            rule("GATEKIT (A GATE SELECTED) OR GATEKITS (EVERY GATE OF THE FLOOR): THE STANDARD DESKS FOR ITS BIGGEST STAND - CODE C ONE, D-E TWO, F THREE, TWO AGENTS EACH - A QUEUE LINE PER AGENT AND SEATS.");
        } else if (ttool == TTool::Item && itemType == ItemType::MovingWalk) {
            ttl = "MOVING WALKWAY";
            rule("PEOPLE STEP ON AT AN END AND WALK ON IT HALF AGAIN AS FAST: THEY TAKE IT WHEN THAT IS QUICKER THAN WALKING BESIDE IT.");
            rule("NEW ONES HAVE TWO BELTS, ONE EACH WAY. SELECT IT: LENGTH (6 - 300 M) AND ONE WAY / BOTH WAYS. NOBODY CROSSES IT: LEAVE ROOM AT THE ENDS.");
        } else if (ttool == TTool::Item && itemType == ItemType::Connector) {
            ttl = "AIRSIDE CONNECTOR";
            rule("ONE IN EACH OF TWO TERMINALS, BOTH IN THE SECURED ZONE (OR BOTH IN THE INTL ZONE): THEY ARE JOINED.");
            rule(TextFormat("UNDER %.0f M APART A WALK TUNNEL WITH MOVING WALKWAYS, FURTHER A PEOPLE-MOVER TRAIN (A MINUTE'S WAIT, 12 M/S).", kConnectorTunnel));
            rule("A SATELLITE NEEDS NO ENTRANCE: ITS PASSENGERS CHECK IN, PASS SECURITY AND COLLECT THEIR BAGS IN THE MAIN TERMINAL.");
        } else if (ground) {
            ttl = "GROUND GATES";
            rule("A GROUND GATE IS ON F0, IN THE OUTER WALL OF THE SECURED ZONE.");
            rule("IT BELONGS TO NO STAND: A FLIGHT ON A REMOTE OR CONTACT STAND GETS THE GROUND GATE THAT IS FREE. NO GATE GETS A SECOND FLIGHT BEFORE EVERY ONE HAS ONE.");
            rule("SELECT IT: 1, 2 OR 3 DESKS. A GATE WITH MORE AGENTS GETS THE BIGGER AIRCRAFT.");
            rule("ONE GROUND GATE IN THE INTL ZONE AND ONE OUTSIDE IT: THE REMOTE STANDS TAKE BOTH KINDS OF FLIGHT.");
            rule("STANDS WITHIN 10 M OF THE TERMINAL: PASSENGERS WALK; FARTHER OUT: APRON BUS (40 SEATS).");
            rule("PEOPLE WAIT FOR THE BUS SITTING: PUT SEATS NEAR THE GATE.");
        } else if (ttool == TTool::Plan) {
            ttl = "FLOOR AREA";
            const PolyArea* pt = term();
            if (pt && pt->floors[0].height < kOverhangClear)
                live(TextFormat("THE GROUND FLOOR IS %.1f M HIGH: A BUS NEEDS %.1f M TO PASS UNDER THIS FLOOR. MAKE F0 HIGHER", pt->floors[0].height, kOverhangClear), cWarn);
            rule("AN UPPER FLOOR MAY BE ANOTHER SHAPE THAN THE GROUND FLOOR: ADD AREA DRAWS A PIECE MORE, CUT AREA ONE LESS. SELECTED, ITS WALLS AND CORNERS ARE DRAGGED.");
            rule("IT MAY REACH OUT OVER THE APRON, ON COLUMNS. VEHICLES AND SERVICE ROADS PASS UNDER IT. NO PARKING AREA, VEHICLE PARK, TAXI PATH, RUNWAY OR TOWER CAN LIE THERE.");
            rule("A JETWAY STARTS AT THE WALL OF ITS GATE'S FLOOR: A STAND MAY BE 10 M FROM THE UPPER FLOOR INSTEAD OF THE GROUND FLOOR.");
            rule("STAIRS, ESCALATORS AND LIFTS STAND WHERE BOTH FLOORS ARE. THE GATES IN A WALL MOVE WITH IT.");
        } else if (ttool == TTool::Intl) {
            ttl = "INTERNATIONAL ZONE";
            rule("THE INTERNATIONAL ZONE LIES INSIDE THE SECURED ZONE. INTERNATIONAL FLIGHTS NEED THEIR GATE IN IT, DOMESTIC ONES A GATE OUTSIDE IT.");
            rule("A WALL ALONG ITS BORDER, WITH PASSPORT BOOTHS AND E-GATES: FACING INTO THE ZONE FOR DEPARTURES, OUT OF IT FOR ARRIVALS.");
            rule("ONE STAND, BOTH KINDS: A JETWAY GATE IN THE ZONE AND ONE OUTSIDE IT (OTHER FLOOR), BOTH LINKED TO THE STAND.");
        }
        if (title) *title = ttl;
        return h;
    }

    switch (t) {
        case Tool::Runway: {   // ---------------- RUNWAY
            const Runway* sr = drawing ? nullptr : ap->findRunway(sel.id);
            Runway cand;
            bool have = false;
            if (sr) { cand = *sr; have = true; }
            else if (pend.size() == 1 && dist(pend[0], curSnap.p) > 50) { cand.a = pend[0]; cand.b = curSnap.p; cand.width = rwyWidth; cand.id = -1; have = true; }
            float w = sr ? sr->width : rwyWidth;
            ttl = sr ? "RUNWAY " + sr->name : "RUNWAY";
            char c = runwayCodeForWidth(w);
            if (c == 'F') live(TextFormat("WIDTH %.0f M: EVERY CODE, A-F", w), cOk);
            else if (c) live(TextFormat("WIDTH %.0f M: UP TO CODE %c - CODES %c-F NEED %.0f M", w, c, c + 1, c >= 'C' ? 45.0f : c == 'B' ? 30.0f : 23.0f), cDosYel);
            else live(TextFormat("WIDTH %.0f M: TOO NARROW FOR ANY AIRLINER (CODE A NEEDS 18 M)", w), cWarn);
            if (have) {
                float L = cand.length();
                int so, fo, all;
                const AircraftInfo* nf;
                runwayFit(L, so, fo, all, &nf);
                snprintf(b, sizeof b, "LENGTH %.0f M: %d %% OF TODAY'S AIRLINERS ON SHORT ROUTES, %d %% WITH FULL TANKS", L, pct(so, all), pct(fo, all));
                live(b, fo == all ? cOk : cDosYel);
                if (nf) live(TextFormat("TOO SHORT WITH FULL TANKS FOR THE %s (NEEDS %.0f M)", nf->id, nf->rwy), cDosGray);
                // the runways beside it, and what the tower makes of the two
                for (auto& o : ap->runways) {
                    if (sr && o.id == sr->id) continue;
                    float sp = 0;
                    int rel = runwayRelationOf(cand, o, &sp);
                    if (!rel) continue;
                    if (rel >= 2) snprintf(b, sizeof b, "%s IS %.0f M AWAY - %s", o.name.c_str(), sp, runwayRelationName(rel));
                    else snprintf(b, sizeof b, "WITH %s: %s", o.name.c_str(), runwayRelationName(rel));
                    live(b, rel == 4 ? cOk : cDosYel);
                }
                if (!ap->towers.empty()) {
                    int seen = 0;
                    for (Vec2 e : {cand.a, cand.b})
                        for (auto& tw : ap->towers)
                            if (towerSight(*ap, polyCentroid(tw.pts), tw.height, e, tw.id).empty()) { seen++; break; }
                    live(seen == 2 ? "THE TOWER SEES BOTH ENDS" : TextFormat("THE TOWER SEES %d OF ITS 2 ENDS", seen), seen == 2 ? cOk : cWarn);
                }
            }
            rule("WIDTH: CODE A 18 M, B 23 M, C 30 M, D-F 45 M.");
            rule("LENGTH: A FLIGHT NEEDS 68 % (SHORT ROUTE) TO 100 % (FULL TANKS) OF ITS TYPE'S RUNWAY: A320 2100 M, 737-800 2300, A330-300 2800, 777-300ER 3100, A380 3000.");
            rule("PARALLEL RUNWAYS: LESS THAN 760 M APART = WAKE SPACING AS IF ONE RUNWAY; 760-1035 M = APPROACHES 30 S APART; 1035 M OR MORE = INDEPENDENT.");
            rule("RUNWAYS THAT CROSS, OR CONVERGE WITHIN 600 M: ONE LANDING OR TAKE-OFF AT A TIME ON THE TWO.");
            rule("TWO PARALLELS: THE ONE NEAREST THE STANDS TAKES THE DEPARTURES, THE OTHER THE ARRIVALS - THEY CROSS THE DEPARTURE RUNWAY BETWEEN TWO TAKE-OFFS.");
            rule("WAKE: ARRIVALS 75 S APART, 120 S BEHIND A HEAVY (WIDE-BODY); DEPARTURES 60 S, 120 S BEHIND A HEAVY.");
            {   // the landing roll, and where the first exit can be for each type
                std::string n, f;
                for (auto& r : kExitRefs)
                    if (const AircraftInfo* a = aircraftById(r[0])) {
                        float v = exitTurnSpeed(a, 0.6f);   // a rapid exit, about 35 deg
                        n += TextFormat("%s%s %.0f", n.empty() ? "" : ", ", r[1], 10 * roundf(landingExitDist(a->vapp, 3000, kBrakeNormal, v, a->L) / 10));
                        f += TextFormat("%s%s %.0f", f.empty() ? "" : ", ", r[1], 10 * roundf(landingExitDist(a->vapp, 3000, kBrakeFirm, v, a->L) / 10));
                    }
                rule("LANDING (ICAO): TOUCHDOWN 450 M PAST THE THRESHOLD (250 M UNDER 121 KT), 10 S ROLLING WITH SPOILERS AND REVERSE THRUST, "
                     "THEN BRAKES 1.5-2.2 M/S2 (FIRM: 3) DOWN TO THE TURN-OFF SPEED.");
                rule("FIRST RAPID EXIT FROM THE THRESHOLD, NORMAL BRAKING: " + n + " M. FIRM BRAKING: " + f + " M. NO EXIT BY THEN: IT STOPS, TURNS ROUND AND TAXIES BACK.");
            }
            rule("CONNECT IT WITH TAXI PATHS FROM ITS CENTRE LINE. THE ATC TOWER MUST SEE BOTH ENDS (WITHIN 4.5 KM).");
            break;
        }
        case Tool::TaxiPath: {   // ---------------- TAXI PATH
            const TaxiPath* sp = drawing ? nullptr : ap->findPath(sel.id);
            float w = sp ? sp->width : pathWidth;
            ttl = sp ? "TAXI PATH " + sp->name : "TAXI PATH";
            char wc = codeForTaxiWidth(w);
            if (wc == 'F') live(TextFormat("WIDTH %.0f M: THE WHEELS OF EVERY CODE, A-F", w), cOk);
            else if (wc) live(TextFormat("WIDTH %.0f M: WHEELS UP TO CODE %c (CODE %c NEEDS %.4g M)", w, wc, wc + 1,
                                         (double)(wc == 'A' ? 10.5f : wc == 'B' ? 15.0f : wc == 'C' ? 18.0f : 23.0f)), cDosYel);
            else live(TextFormat("WIDTH %.0f M: TOO NARROW FOR ANY AIRCRAFT (CODE A NEEDS 7.5 M)", w), cWarn);
            // the wings: the stretch being drawn, or the whole selected path
            std::vector<Vec2> pts;
            int s0 = -1, s1 = -1;
            if (sp) {
                pts = sp->pts;
                if (sp->start.type == AnchorType::StandEntry) s0 = sp->start.ref;
                if (sp->end.type == AnchorType::StandEntry) s1 = sp->end.ref;
            } else if (!pend.empty()) {
                pts = {pend.back(), curSnap.p};
                if (pend.size() == 1 && pendStart.type == AnchorType::StandEntry) s0 = pendStart.ref;
                if (curSnap.anchor.type == AnchorType::StandEntry) s1 = curSnap.anchor.ref;
            }
            if (pts.size() >= 2) {
                WingClear k = wingClearance(*ap, pts, s0, s1);
                char big = 0, want = pathWingCode(*ap, w, &big, sp ? sp->id : -1, s0, s1);
                if (!want) want = 'A';
                if (wc && big && big < wc)
                    live(TextFormat("WINGS PLANNED FOR CODE %c: THE BIGGEST STAND WHOSE AIRCRAFT TAXI HERE IS CODE %c, NOTHING BIGGER COMES THIS WAY", want, big), cDosGray);
                const char* where = k.apron ? "ON AN APRON" : "OFF THE APRONS";
                if (k.d >= 1e8f) live(sp ? "WINGS: NOTHING STANDS BESIDE IT - EVERY CODE CLEARS" : "WINGS: NOTHING STANDS BESIDE THIS STRETCH", cOk);
                else if (k.code >= want) {
                    snprintf(b, sizeof b, "WINGS: CLEAR FOR CODE %c - THE NEAREST, %s, IS %.0f M FROM THE CENTRE LINE", k.code, k.what.c_str(), k.d);
                    live(b, cOk);
                } else {
                    snprintf(b, sizeof b, "WINGS: %s IS %.0f M FROM THE CENTRE LINE - CODE %c NEEDS %.4g M %s. %s", k.what.c_str(), k.d, want,
                             (double)wingClearNeed(want, k.apron), where, k.code ? TextFormat("ONLY CODE %c CLEARS IT.", k.code) : "NOTHING CLEARS IT.");
                    live(b, cWarn);
                }
            }
            // an exit: which types can leave a landing there, from each end of the runway
            std::vector<std::pair<Vec2, Vec2>> ends;   // the point on the runway, the next point of the path
            if (sp && sp->pts.size() >= 2) {
                ends.push_back({sp->pts.front(), sp->pts[1]});
                ends.push_back({sp->pts.back(), sp->pts[sp->pts.size() - 2]});
            } else if (!pend.empty()) {
                ends.push_back({pend.front(), pend.size() > 1 ? pend[1] : curSnap.p});
                ends.push_back({curSnap.p, pend.back()});
            }
            for (auto& [p, q] : ends)
                for (auto& r : ap->runways) {
                    if (dist(p, q) < 1 || distPointSeg(p, r.a, r.b) > r.width * 0.5f + 1 || distPointSeg(q, r.a, r.b) < r.width * 0.5f) continue;
                    size_t slash = r.name.find('/');
                    for (int e = 0; e < 2; e++) {
                        Vec2 thr = e ? r.b : r.a, d = normalize((e ? r.a : r.b) - thr);
                        float c = dot(p - thr, d), th = acosf(std::min(1.0f, std::max(-1.0f, dot(d, normalize(q - p)))));
                        if (c < 300 || th > 1.75f) continue;   // too near the threshold, or it turns back
                        std::string end = slash == std::string::npos ? r.name : e ? r.name.substr(slash + 1) : r.name.substr(0, slash);
                        bool ok = false;
                        std::string v = exitVerdict(c, r.length(), th, &ok);
                        live(TextFormat("EXIT %.0f M PAST THRESHOLD %s, TURNING %.0f DEG - %s", c, end.c_str(), th * 180 / kPi, v.c_str()), ok ? cOk : cDosYel);
                    }
                }
            rule("THE WIDTH IS FOR THE WHEELS: CODE A 7.5 M, B 10.5, C 15, D 18, E AND F 23. THE NARROWEST PIECE BETWEEN THE RUNWAY AND THE STAND COUNTS. SET IT WITH THE CODE BUTTONS A-F ON THE RIGHT (OR TYPE CODE D); A SELECTED PATH HAS THEM TOO.");
            rule("A LANDING LEAVES AT THE FIRST EXIT IT REACHES WITH NORMAL BRAKING (SEE RUNWAY). A SHARP TURN-OFF IS TAKEN SLOWLY AND NEEDS MORE RUNWAY "
                 "THAN A RAPID EXIT AT 30-45 DEG.");
            rule("THE WINGS NEED ROOM BESIDE IT: FROM THE CENTRE LINE TO A BUILDING, THE TOWER, A VEHICLE PARK OR A PARKED AIRCRAFT - "
                 "ON AN APRON C 25 M, D 35, E 40, F 50; OFF THE APRONS C 30 M, D 40, E 45, F 50 (100 M FROM SIDE TO SIDE). THE DASHED LINES SHOW IT.");
            rule("WHERE IT RUNS OVER GRASS ITS TAXIWAY IS LAID BY ITSELF. OLDER PATHS: SELECT ONE, LAY A TAXIWAY UNDER IT, OR TYPE PAVE FOR ALL.");
            rule("START ON A STAND ENTRANCE (ITS TAIL END) OR A RUNWAY CENTRE LINE. REACHING ANOTHER PATH ENDS THE NEW ONE.");
            rule("MEETING ANOTHER PATH IN ITS MIDDLE: JOIN = SQUARE, MIDDLE, 45 OR 30 DEG (FREE: THE NEAREST ONE PULLS).");
            rule("A PATH ACROSS A RUNWAY IS A CROSSING: AIRCRAFT HOLD SHORT UNTIL NOTHING LANDS OR TAKES OFF THERE. A WAY ROUND ITS END SAVES THE WAIT.");
            rule("AIRCRAFT WAIT AT A JUNCTION WHILE ANOTHER PASSES. ONE-WAY: SELECT THE PATH, CHANGE DIRECTION.");
            break;
        }
        case Tool::Stand: {   // ---------------- STAND
            const Stand* ss = drawing ? nullptr : ap->findStand(sel.id);
            ttl = ss ? "STAND " + ss->name : standRow ? "STAND ROW" : "STAND";
            float w, l;
            if (ss) { w = ss->width; l = ss->length; }
            else standSizeForCode(standCode, w, l);
            const AircraftInfo* big = nullptr;
            for (int i = 0; i < aircraftTypeCount(); i++) {
                const AircraftInfo* a = aircraftType(i);
                if (a->base[0] || a->kind == 'g' || !aircraftInService(a, 2026) || !aircraftFitsStand(a, w, l)) continue;
                if (!big || a->seats > big->seats) big = a;
            }
            live(TextFormat("%.0f x %.0f M: FITS UP TO %s", w, l, big ? TextFormat("THE %s (%d SEATS)", big->id, big->seats) : "NO AIRLINER"), big ? cOk : cWarn);
            if (ss) {
                float gap = ap->standGap(*ss);
                if (gap > 1e8f) live("NO TERMINAL YET: PASSENGERS NEED ONE", cDosGray);
                else if (gap <= kJetwayMaxGap + 0.01f) live(TextFormat("%.0f M FROM THE TERMINAL: A JETWAY REACHES IT", gap), cOk);
                else live(TextFormat("%.0f M FROM THE TERMINAL: A REMOTE STAND - APRON BUS (A JETWAY NEEDS 10 M OR LESS)", gap), cDosYel);
            }
            rule("SIZE: WINGSPAN + 3 M (CODE A-B), + 4.5 M (C), + 7 M (D-F) WIDE; LENGTH + 10 M (5 M UNDER 25 M LONG): THE NOSE STOPS THAT FAR SHORT "
                 "OF THE FRONT EDGE. IT STILL FITS 1 M LONGER THAN ITSELF, THE NOSE THEN CLOSER TO THE TERMINAL.");
            rule("STANDARD SIZES: A 20 x 25 M, B 30 x 35, C 45 x 55, D 60 x 75, E 75 x 90, F 90 x 90. SIZES CHANGE IN 5 M STEPS (SNAP OFF: 1 M). "
                 "STANDS+ (OR ALL STANDS +10 M LONGER) LENGTHENS EVERY STAND AT ITS TAIL.");
            rule("IT MUST LIE ON AN APRON AND NOT OVERLAP ANOTHER STAND. A TAXI PATH MUST REACH ITS ENTRANCE (THE TAIL END).");
            rule("JETWAY: THE NOSE (FRONT EDGE) WITHIN 10 M OF THE TERMINAL, A JETWAY GATE ON FLOOR 1 OR 2 - GATES ON F1 AND F2 CAN SHARE ONE BRIDGE.");
            rule("FARTHER OUT IT IS A REMOTE STAND: PASSENGERS GO BY APRON BUS, FROM WHICHEVER GROUND GATE IS FREE.");
            rule("AIRCRAFT UNDER 30.5 M WITH UP TO 80 SEATS CARRY THEIR OWN STAIRS; BIGGER ONES NEED A JETWAY OR A STAIR TRUCK.");
            rule("A PARKED AIRCRAFT IS IN THE WAY OF WINGS: A TAXI PATH BEHIND THE ROW NEEDS THE WING ROOM OF A TAXI PATH FROM THE TAIL EDGES.");
            break;
        }
        case Tool::Tower: {   // ---------------- ATC TOWER
            const PolyArea* st = drawing ? nullptr : ap->findPoly(EntType::Tower, sel.id);
            ttl = st ? "ATC TOWER " + st->name : "ATC TOWER";
            Vec2 eye = st ? polyCentroid(st->pts) : curSnap.p;
            float eh = st ? st->height : 45.0f;
            int seen = 0, ends = 0;
            for (auto& rw : ap->runways)
                for (Vec2 e : {rw.a, rw.b}) { ends++; seen += towerSight(*ap, eye, eh, e, st ? st->id : -1).empty(); }
            if (ends) live(TextFormat("%s (EYE %.0f M) IT SEES %d OF %d RUNWAY ENDS", st ? "FROM THERE" : "FROM THE CROSS", eh, seen, ends), seen == ends ? cOk : cWarn);
            else live("NO RUNWAY YET", cDosGray);
            rule("THE CONTROLLERS MUST SEE EVERY RUNWAY END, WITHIN 4.5 KM. TERMINALS (THEIR HEIGHT) AND OTHER TOWERS BLOCK THE VIEW.");
            rule("EYE HEIGHT 15-150 M, 45 M AT FIRST: SELECT IT TO CHANGE IT. SELECTED, IT DRAWS A LINE TO EACH END: GREEN = IN SIGHT.");
            rule("IT IS IN THE WAY OF WINGS: KEEP IT AWAY FROM TAXI PATHS (40 M FROM AN APRON TAXI PATH FOR CODE E).");
            rule("WHAT EACH RUNWAY IS USED FOR: OPERATIONS > RUNWAYS.");
            break;
        }
        case Tool::Apron:
            ttl = "APRON";
            rule("AIRCRAFT PARK ON APRONS AND VEHICLES DRIVE ON THEM. EVERY STAND MUST LIE ON ONE.");
            rule("TAXI PATHS ON AN APRON NEED LESS WING ROOM (SLOW TAXIING): CENTRE LINE TO OBJECT C 25 M, D 35, E 40, F 50.");
            rule("ROOM FOR A ROW: THE STAND LENGTH, PLUS A TAXI PATH BEHIND THE TAILS WITH ITS WING ROOM ON BOTH SIDES.");
            break;
        case Tool::Taxiway:
            ttl = "TAXIWAY";
            rule("A TAXIWAY IS PAVEMENT ONLY: AIRCRAFT FOLLOW TAXI PATHS. DRAW A TAXI PATH ALONG IT - OR ONLY THE PATH: OVER GRASS ITS TAXIWAY COMES WITH IT.");
            rule("ITS WIDTH IS FOR THE WHEELS (CODE C 15 M, E 23 M); THE WINGS NEED ROOM BEYOND IT, FREE OF BUILDINGS AND PARKED AIRCRAFT.");
            break;
        case Tool::Terminal:
            ttl = "TERMINAL";
            rule("DRAW THE OUTSIDE. THEN SELECT IT: EDIT FLOORS / INTERIOR. F0 = CHECK-IN, ARRIVALS, GROUND GATES; F1 AND F2 = JETWAY GATES.");
            rule("A STAND WHOSE NOSE IS WITHIN 10 M OF IT CAN HAVE A JETWAY; THE OTHERS ARE REMOTE (APRON BUS).");
            rule("ITS UPPER FLOORS MAY REACH OUT OVER THE APRON (EDIT FLOORS, PICK F1, FLOOR AREA: ADD): VEHICLES PASS UNDER THEM, PARKING AREAS AND TAXI PATHS CANNOT LIE THERE.");
            rule("IT BLOCKS THE TOWER'S VIEW (BY ITS HEIGHT) AND IS IN THE WAY OF WINGS BESIDE TAXI PATHS.");
            rule("MORE THAN ONE TERMINAL: EACH FLIGHT'S PASSENGERS USE THE TERMINAL OF ITS GATE.");
            break;
        case Tool::Road:
            ttl = "SERVICE ROAD";
            rule("VEHICLES DRIVE ON APRONS AND SERVICE ROADS ONLY - NEVER OVER GRASS, A RUNWAY OR A BUILDING.");
            rule("EVERY STAND MUST BE REACHED FROM A VEHICLE PARK. AN APRON BUS CARRIES 40 PASSENGERS.");
            break;
        case Tool::FreeZone: {
            const PolyArea* fz = drawing ? nullptr : ap->findPoly(EntType::FreeZone, sel.id);
            const int k = fz ? fz->kind : freeType;
            ttl = fz ? std::string(freeKind(k).name) + " " + fz->name : freeKind(k).name;
            if (fz && k != FK_PLAIN && !dragging)
                for (auto& q : landPlan(*ap).places) {
                    if (q.id != fz->id) continue;
                    if (!q.problem.empty()) live(q.problem, cWarn);
                    else live(TextFormat("%.0f M ON FOOT TO THE NEAREST DOOR (THE DASHED GREEN LINES). %s", q.nearest(), q.nearest() > 250 ? "NEARER = MORE PEOPLE TAKE IT" : "THAT IS A SHORT WALK"), q.nearest() > 250 ? cDosYel : cOk);
                }
            if (k == FK_PLAIN) rule("PLAIN GROUND DOES NOTHING. THE PICTURES (CARS, GARAGE, TAXI, BUS, METRO, TRAIN) MAKE IT A CAR PARK OR A STATION.");
            else rule(freeKind(k).help);
            rule("PASSENGERS CHOOSE WHAT IS NEAR THE DOOR AND HAS ROOM. WITHOUT ANY OF IT EVERYBODY IS SET DOWN AT THE KERB BY CAR, AND LIKES THE AIRPORT LESS.");
            rule("IT MUST LIE ON THE ENTRANCE SIDE OF THE TERMINAL, WITHIN 650 M ON FOOT. NOBODY WALKS ACROSS APRONS, TAXIWAYS OR RUNWAYS.");
            rule("CAR PARKS EARN THE PARKING FEE, STATIONS AND TAXIS A SMALL SHARE OF EVERY TICKET. HAPPY PASSENGERS FILL MORE SEATS.");
            break;
        }
        case Tool::VehiclePark:
            ttl = "VEHICLE PARK";
            rule("ONE PARK HOLDS EVERY KIND OF VEHICLE. SELECT IT, FUEL DEPOT: IT BECOMES THE FUEL FARM.");
            rule("THE WHOLE AREA FILLS WITH PARKING BAYS AND AISLES. VEHICLES DRIVE IN AND OUT ON EVERY SIDE THAT TOUCHES AN APRON OR A SERVICE ROAD (GREEN).");
            rule("ROUTES OVER 1500 KM REFUEL HERE: THEY NEED A FUEL DEPOT AND A FUEL TRUCK.");
            rule("IT IS IN THE WAY OF WINGS: KEEP IT AWAY FROM TAXI PATHS.");
            break;
        default: break;
    }
    if (title) *title = ttl;
    return h;
}

// ---------------------------------------------------------------- desktop: the panel

void CadEditor::drawHints() {
    hintRect = {};
    if (!hintsOn || tutStep >= 0 || helpOn || phone()) return;
    std::string title;
    std::vector<Hint> hs = hints(&title);
    if (hs.empty()) return;
    float w = std::min(400.0f * U, canvas.width * 0.42f);
    float x = canvas.x + 6.0f * U + mobileLeft(), y = canvas.y + 6.0f * U;
    if (termId >= 0) x = palRect.x + palRect.width + 6.0f * U;
    float lh = 11.0f * U, inner = w - 12.0f * U;
    struct L { std::string s; Color c; };
    std::vector<L> lines;
    bool wasLive = true;
    for (auto& hn : hs) {
        if (wasLive && !hn.live && !lines.empty()) lines.push_back({"", WHITE});   // a gap between live lines and rules
        wasLive = hn.live;
        for (auto& l : wrapW(std::string(hn.live ? "> " : "- ") + hn.text, inner)) lines.push_back({l, hn.live ? hn.c : Color{200, 200, 200, 255}});
    }
    int maxLines = std::max(3, (int)((canvas.height - 40.0f * U) / lh) - 2);
    if ((int)lines.size() > maxLines) lines.resize(maxLines);
    float h = (lines.size() + 1) * lh + 12.0f * U;
    Rectangle r = {x, y, w, h};
    DrawRectangleRec(r, Fade(cDosBlue, 0.88f));
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    float tx = x + 6.0f * U, ty = y + 5.0f * U;
    txt((title + ": RULES").c_str(), tx, ty, cDosCyan);
    const char* f = "F10 = hide";
    txt(f, x + w - 6.0f * U - txtW(f), ty, cDosGray);
    ty += lh + 2.0f * U;
    for (auto& l : lines) { txt(l.s.c_str(), tx, ty, l.c); ty += lh; }
    hintRect = r;
}

// ---------------------------------------------------------------- phones: the RULES sheet

void CadEditor::phoneHintsPage() {
    float px = tui::smallPx(), g = tui::pad();
    std::vector<Hint> hs = hints();
    if (hs.empty()) {
        tui::text("PICK A TOOL (OR SELECT SOMETHING): ITS RULES SHOW HERE.", side.x, propY, px, cDosGray);
        propY += px * 1.3f;
        return;
    }
    bool wasLive = true;
    for (auto& hn : hs) {
        if (wasLive && !hn.live) propY += g * 3;
        wasLive = hn.live;
        for (auto& l : tui::wrap(std::string(hn.live ? "> " : "- ") + hn.text, px, side.width)) {
            tui::text(l.c_str(), side.x, propY, px, hn.live ? hn.c : WHITE);
            propY += px * 1.3f;
        }
        propY += g;
    }
}

// ---------------------------------------------------------------- the map: room for the wings

void CadEditor::drawWingCorridor() {
    if (termId >= 0 || !visible(EntType::TaxiPath)) return;
    std::vector<Vec2> pts;
    float width = pathWidth;
    int s0 = -1, s1 = -1;
    if (tool == Tool::TaxiPath && !pend.empty()) {
        pts = pend;
        pts.push_back(curSnap.p);
        if (pendStart.type == AnchorType::StandEntry) s0 = pendStart.ref;
        if (curSnap.anchor.type == AnchorType::StandEntry) s1 = curSnap.anchor.ref;
    } else if (tool == Tool::Select && sel.type == EntType::TaxiPath) {
        const TaxiPath* p = ap->findPath(sel.id);
        if (!p) return;
        pts = p->pts;
        width = p->width;
        if (p->start.type == AnchorType::StandEntry) s0 = p->start.ref;
        if (p->end.type == AnchorType::StandEntry) s1 = p->end.ref;
    } else return;
    int pid = tool == Tool::Select && sel.type == EntType::TaxiPath ? sel.id : -1;
    char big = 0, code = pathWingCode(*ap, width, &big, pid, s0, s1);   // the width's code, no bigger than the stands it serves
    if (!code) code = 'A';
    size_t ns = pts.size() - 1;
    for (size_t i = 0; i < ns; i++) {
        Vec2 a = pts[i], bb = pts[i + 1];
        if (dist(a, bb) < 1) continue;
        WingClear k = wingClearance(*ap, {a, bb}, i == 0 ? s0 : -1, i + 1 == ns ? s1 : -1);
        bool apron = k.d < 1e8f ? k.apron : false;
        if (k.d >= 1e8f)
            for (auto& ar : ap->aprons) if (pointInPoly((a + bb) * 0.5f, ar.pts)) { apron = true; break; }
        float need = wingClearNeed(code, apron);
        if (need * zoom < 4) continue;
        bool ok = k.d + 0.01f >= need;
        Color c = Fade(ok ? cOk : cWarn, 0.75f);
        Vec2 n = perp(normalize(bb - a)) * need;
        for (float sgn : {1.0f, -1.0f}) dashLine(w2s(a + n * sgn), w2s(bb + n * sgn), 7.0f * U, 5.0f * U, c, (float)U);
        if (!ok) {
            Vector2 f = w2s(k.from), o = w2s(k.at);
            DrawLineEx(f, o, 2.0f * U, cWarn);
            DrawCircleV(o, 3.0f * U, cWarn);
            txt(TextFormat("%.0f M < %.4g", k.d, (double)need), o.x + 5.0f * U, o.y - 14.0f * U, cWarn);
        }
        if (i == 0) {   // what the dashed lines are: beside the outer one, away from the path's own labels at its ends
            Vector2 lab = w2s((a + bb) * 0.5f - n);
            txt(TextFormat("WINGS CODE %c %s%s", code, apron ? "(APRON)" : "", big && big == code && codeForTaxiWidth(width) > code ? "  = ITS BIGGEST STAND" : ""),
                lab.x + 4.0f * U, lab.y + 2.0f * U, c);
        }
    }
}
