// kit.cpp - see kit.h.
#include "kit.h"
#include "test.h"
#include "tut2.h"
#include <algorithm>

namespace kit {

std::vector<Vec2> rect3(Vec2 a, Vec2 b, Vec2 c) {
    Vec2 n = perp(normalize(b - a));
    float d = dot(c - a, n);
    return {a, b, b + n * d, a + n * d};
}

std::vector<Vec2> box(float x0, float y0, float x1, float y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

int runway(Airport& ap, Vec2 a, Vec2 b, float width) {
    Runway r;
    r.id = ap.newId();
    r.a = a;
    r.b = b;
    r.width = width;
    ap.runways.push_back(r);
    ap.resolve();
    return r.id;
}

int area(Airport& ap, EntType t, const std::vector<Vec2>& pts, int kind) {
    PolyArea p;
    p.id = ap.newId();
    p.pts = pts;
    p.kind = kind;
    const char* prefix = t == EntType::Apron ? "AP" : t == EntType::Terminal ? "T" : t == EntType::VehiclePark ? "VP" : t == EntType::Taxiway ? "TWY" : "FZ";
    if (t == EntType::Apron) {
        for (char c = 'A'; c <= 'Z'; c++)
            if (!ap.nameUsed(std::string(1, c))) { p.name = std::string(1, c); break; }
    } else
        for (int i = 1;; i++)
            if (!ap.nameUsed(prefix + std::to_string(i))) { p.name = prefix + std::to_string(i); break; }
    ap.polys(t).push_back(p);
    ap.resolve();
    return p.id;
}

int stand(Airport& ap, Vec2 centre, float rotDeg, char code) {
    Stand s;
    s.id = ap.newId();
    s.pos = centre;
    s.rot = rad(rotDeg);
    s.code = code;
    standSizeForCode(code, s.width, s.length);
    int apron = ap.apronAt(centre);
    const PolyArea* a = ap.findPoly(EntType::Apron, apron);
    for (int i = 1;; i++) {
        s.name = (a ? a->name : std::string("S")) + std::to_string(i);
        if (!ap.nameUsed(s.name)) break;
    }
    ap.stands.push_back(s);
    ap.resolve();
    return s.id;
}

// What a path end clicked at p attaches to, like the editor's object snap.
static Anchor anchorAt(const Airport& ap, Vec2 p) {
    for (auto& s : ap.stands) if (dist(s.entrance(), p) < 1.0f) return Anchor{AnchorType::StandEntry, s.id, 0, 0};
    for (auto& q : ap.paths)
        for (size_t i = 0; i + 1 < q.pts.size(); i++) {
            float t = 0;
            if (distPointSeg(p, q.pts[i], q.pts[i + 1], &t) < 1.0f) return Anchor{AnchorType::PathJoin, q.id, (int)i, t};
        }
    for (auto& r : ap.runways) {
        float t = 0;
        if (distPointSeg(p, r.a, r.b, &t) < 1.0f) return Anchor{AnchorType::RunwayCL, r.id, 0, t};
    }
    return Anchor{};
}

int path(Airport& ap, const std::vector<Vec2>& pts, float width) {
    TaxiPath p;
    p.id = ap.newId();
    for (int i = 1;; i++)
        if (!ap.nameUsed("TP" + std::to_string(i))) { p.name = "TP" + std::to_string(i); break; }
    p.pts = pts;
    p.width = width;
    p.start = anchorAt(ap, pts.front());
    p.end = anchorAt(ap, pts.back());
    ap.paths.push_back(p);
    ap.normalizeJoins();
    return p.id;
}

int road(Airport& ap, const std::vector<Vec2>& pts, float width) {
    TaxiPath r;
    r.id = ap.newId();
    r.name = "RD" + std::to_string(ap.roads.size() + 1);
    r.pts = pts;
    r.width = width;
    ap.roads.push_back(r);
    return r.id;
}

PolyArea& term(Airport& ap, int id) { return *ap.findPoly(EntType::Terminal, id); }

void floors(Airport& ap, int termId, int n) {
    PolyArea& t = term(ap, termId);
    while ((int)t.floors.size() < n) {
        Floor f;
        int k = (int)t.floors.size();
        f.label = k == 0 ? "GROUND" : k == 1 ? "DEPARTURES" : "FLOOR " + std::to_string(k);
        f.height = k == 0 ? 6.0f : 5.0f;   // what the editor gives a new floor
        t.floors.push_back(f);
    }
    ap.resolve();
}

int zone(Airport& ap, int termId, int floor, TZoneType type, const std::vector<Vec2>& pts) {
    TermZone z;
    z.id = ap.newId();
    z.type = type;
    z.pts = pts;
    term(ap, termId).floors[floor].zones.push_back(z);
    return z.id;
}

int wall(Airport& ap, int termId, int floor, const std::vector<Vec2>& pts, int kind) {
    TermWall w;
    w.id = ap.newId();
    w.kind = kind;
    w.pts = pts;
    term(ap, termId).floors[floor].walls.push_back(w);
    return w.id;
}

int item(Airport& ap, int termId, int floor, ItemType type, Vec2 at, float rotDeg) {
    std::string why;
    int id = placeItem(ap, term(ap, termId), floor, type, at, rad(rotDeg), &why);
    if (id < 0) {
        gFails++;
        printf("    FAIL kit::item %s at %.1f,%.1f on F%d refused: %s\n", itemName(type), at.x, at.y, floor, why.c_str());
    }
    return id;
}

bool link(Airport& ap, int termId, int floor, int gateId, int standId) {
    bool changed = false;
    std::string msg = linkStandToGate(ap, term(ap, termId), floor, gateId, standId, &changed);
    if (!changed) {
        gFails++;
        printf("    FAIL kit::link refused: %s\n", msg.c_str());
    }
    return changed;
}

const TermItem* findItem(const Airport& ap, int itemId, int* floor) {
    for (auto& t : ap.terminals)
        for (size_t f = 0; f < t.floors.size(); f++)
            for (auto& it : t.floors[f].items)
                if (it.id == itemId) {
                    if (floor) *floor = (int)f;
                    return &it;
                }
    return nullptr;
}

TermNav& nav(Airport& ap, int termId) { return navFor(term(ap, termId)); }

std::string issues(const TermNav& nav) {
    std::string s;
    for (auto& is : nav.issues) s += "\n           F" + std::to_string(is.floor) + ": " + is.text;
    return s.empty() ? "(none)" : s;
}

Simple simpleTerminal(bool withSecurity, bool withExit, bool withBelt) {
    Simple k;
    Airport& ap = k.ap;
    k.term = area(ap, EntType::Terminal, box(0, 0, 100, 40));
    floors(ap, k.term, 1);
    zone(ap, k.term, 0, TZoneType::Secured, box(0, 0, 100, 20));
    k.wall = wall(ap, k.term, 0, {{0, 20}, {100, 20}});
    k.entrance = item(ap, k.term, 0, ItemType::Entrance, {50, 40});
    if (withSecurity) k.security = item(ap, k.term, 0, ItemType::Security, {40, 20}, 0);
    if (withExit) k.exitDoor = item(ap, k.term, 0, ItemType::ExitDoor, {60, 20}, 0);
    if (withBelt) item(ap, k.term, 0, ItemType::Baggage, {75, 10}, 90);
    k.gate = item(ap, k.term, 0, ItemType::BusGate, {20, 0});
    return k;
}

Tut2 tutorial2() {
    using namespace tut2;
    Tut2 k;
    Airport& ap = k.ap;
    ap.name = "TUTORIAL_2";
    runway(ap, kRwy1[0], kRwy1[1]);
    runway(ap, kRwy2[0], kRwy2[1]);
    area(ap, EntType::Apron, rect3(kApronA[0], kApronA[1], kApronA[2]));
    area(ap, EntType::Apron, rect3(kApronB[0], kApronB[1], kApronB[2]));
    for (float x : kJetX) k.jetStands.push_back(stand(ap, {x, kJetY}, 90));
    for (float x : kRemX) k.remoteStands.push_back(stand(ap, {x, kRemY}, 90));
    path(ap, {kTaxilane[0], kTaxilane[1]});
    path(ap, {kLink1[0], kLink1[1]});
    path(ap, {kLink2[0], kLink2[1]});
    for (int sid : k.jetStands) { const Stand* s = ap.findStand(sid); path(ap, {s->entrance(), {s->pos.x, kLaneY}}); }
    for (int sid : k.remoteStands) { const Stand* s = ap.findStand(sid); path(ap, {s->entrance(), {s->pos.x, kLaneY}}); }

    k.term = area(ap, EntType::Terminal, rect3(kTerm[0], kTerm[1], kTerm[2]));
    floors(ap, k.term, 3);
    // F0 GROUND: landside hall, the security line, the secured strip with the belts and the ground gate
    zone(ap, k.term, 0, TZoneType::Secured, rect3(kSec0[0], kSec0[1], kSec0[2]));
    wall(ap, k.term, 0, {kWall0[0], kWall0[1]});
    for (Vec2 p : kEntr) item(ap, k.term, 0, ItemType::Entrance, p);
    for (int i = 0; i < kChkN; i++) item(ap, k.term, 0, ItemType::CheckIn, chk(i), 90);
    for (Vec2 p : kSecLane) item(ap, k.term, 0, ItemType::Security, p, 270);
    wall(ap, k.term, 0, {kQueue[0], kQueue[1], kQueue[2]}, WK_QUEUE);
    item(ap, k.term, 0, ItemType::ExitDoor, kExit, 90);
    for (Vec2 p : kBelt) item(ap, k.term, 0, ItemType::Baggage, p, 90);
    k.groundGate = item(ap, k.term, 0, ItemType::BusGate, kGroundGate);
    item(ap, k.term, 0, ItemType::SeatBlock, kSeat0, 90);
    item(ap, k.term, 0, ItemType::Escalator, kEsc01, 0);
    // F1 DEPARTURES: all secured, the domestic jetway gates
    zone(ap, k.term, 1, TZoneType::Secured, rect3(kSec1[0], kSec1[1], kSec1[2]));
    for (Vec2 p : kGate1) k.gatesF1.push_back(item(ap, k.term, 1, ItemType::Gate, p));
    for (Vec2 p : kSeat1) item(ap, k.term, 1, ItemType::SeatBlock, p, 90);
    item(ap, k.term, 1, ItemType::Escalator, kEsc12, 0);
    // F2: secured, the east half international behind the border wall
    zone(ap, k.term, 2, TZoneType::Secured, rect3(kSec2[0], kSec2[1], kSec2[2]));
    zone(ap, k.term, 2, TZoneType::Intl, rect3(kIntl2[0], kIntl2[1], kIntl2[2]));
    wall(ap, k.term, 2, {kBorder[0], kBorder[1]});
    item(ap, k.term, 2, ItemType::Passport, kPassIn, 0);
    item(ap, k.term, 2, ItemType::EGate, kEgateIn, 0);
    item(ap, k.term, 2, ItemType::Passport, kPassOut, 180);
    item(ap, k.term, 2, ItemType::EGate, kEgateOut, 180);
    for (Vec2 p : kGate2) k.gatesF2.push_back(item(ap, k.term, 2, ItemType::Gate, p));
    for (Vec2 p : kSeat2) item(ap, k.term, 2, ItemType::SeatBlock, p, 90);
    // the bridges, and the ground gate for the remote stands
    for (int i = 0; i < 2; i++) link(ap, k.term, 1, k.gatesF1[i], k.jetStands[i]);
    for (int i = 0; i < 2; i++) link(ap, k.term, 2, k.gatesF2[i], k.jetStands[2 + i]);
    // one bridge, two floors: stand 3 also gets a domestic gate right below its international one
    k.gateDual = item(ap, k.term, 1, ItemType::Gate, kGateDual);
    link(ap, k.term, 1, k.gateDual, k.jetStands[2]);
    for (int sid : k.remoteStands) link(ap, k.term, 0, k.groundGate, sid);
    // ground service
    area(ap, EntType::VehiclePark, rect3(kParkBus[0], kParkBus[1], kParkBus[2]), VP_GSE);
    area(ap, EntType::VehiclePark, rect3(kParkFuel[0], kParkFuel[1], kParkFuel[2]), VP_DEPOT);
    area(ap, EntType::VehiclePark, rect3(kParkGse[0], kParkGse[1], kParkGse[2]), VP_GSE);
    road(ap, {kRoad[0], kRoad[1]});
    ap.resolve();
    return k;
}

int jetOffer(const Sim& sim, bool intl) {
    for (size_t i = 0; i < sim.offers.size(); i++) {
        const AircraftInfo* a = aircraftById(sim.offers[i].type);
        if (a && a->kind == 'n' && a->code == 'C' && sim.offers[i].intl == intl && sim.offerProblem((int)i).empty()) return (int)i;
    }
    return -1;
}

}  // namespace kit
