// airport.h - the airport data model. Everything is defined in 2D (metres) on the
// design map; the 3D view is generated from this same data.
#pragma once
#include "geom.h"
#include <string>
#include <vector>

enum class EntType { None, Runway, Taxiway, TaxiPath, Apron, Stand, Terminal, FreeZone, Road, VehiclePark };

// Vehicle parking areas for ground service equipment.
enum VParkKind { VP_GSE = 0, VP_FUEL = 1, VP_BUS = 2 };
const char* vparkName(int kind);

// The four main structure zones. Every entity type belongs to exactly one.
enum class Zone { Runway = 0, Apron = 1, Terminal = 2, Free = 3 };

Zone zoneOf(EntType t);
const char* zoneName(Zone z);
const char* typeName(EntType t);

// A runway is defined by its two head points and a width.
struct Runway {
    int id = 0;
    std::string name;  // auto-generated designator, e.g. "09/27"
    Vec2 a, b;         // head points (centreline ends)
    float width = 45;

    float length() const { return dist(a, b); }
    Vec2 dir() const { return normalize(b - a); }
    float heading() const { return headingOf(b - a); }
    void corners(Vec2 out[4]) const;
};

// ---------------------------------------------------------------- terminal interior

// Passenger zones inside a terminal. Whatever is not drawn as Secured/Intl is the Free
// (landside) zone. An International zone must lie inside a Secured zone.
// Zones only say what a part of the floor is meant to be: what keeps people out is walls. Where a
// wall is missing, passengers walk straight in (the editor and the operations report that leak).
enum class PaxZone { Free = 0, Secured = 1, Intl = 2 };
// Secured / Intl are polygons. The others are ROOMS: a space closed by walls (with doors in them)
// that is given a use by clicking inside it. A room zone stores one point, its seed.
enum class TZoneType { Secured = 0, Intl = 1, Office, WC, Shop, Cafe, Restaurant, DutyFree, Lounge, StaffRoom, Storage, Police, RampOffice, Count };
inline bool isRoom(TZoneType t) { return (int)t >= (int)TZoneType::Office; }
const char* roomName(TZoneType t);
float roomRent(TZoneType t);     // what the tenant pays per square metre and day (0 = our own room)
void roomRGB(TZoneType t, unsigned char& r, unsigned char& g, unsigned char& b);

struct TermZone {
    int id = 0;
    TZoneType type = TZoneType::Secured;
    std::vector<Vec2> pts;  // polygon; rooms: the seed point only
};

enum WallKind { WK_WALL = 0, WK_CONVEYOR = 1, WK_QUEUE = 2 };

struct TermWall {
    int id = 0;
    int kind = 0;           // WallKind. A queue line starts at its head (first point, at the desk).
    std::vector<Vec2> pts;  // polyline
};

// Point objects placed on a floor. New types are appended so saved files keep their numbers.
// CheckIn = staffed check-in desk, Baggage = baggage reclaim belt, Kiosk = self check-in machine,
// EGate = automatic passport gate, Office = staff office, RampOffice = ramp agents' room.
// There are two kinds of gate. Gate = JETWAY GATE: on floor 1 or 2 (one or two levels above the
// ground), the door of a passenger bridge. BusGate = GROUND GATE: on the ground floor, its passengers
// go to the aircraft by apron bus, or on foot when the stand lies right at the terminal.
// Door = a door in an interior wall, ExitDoor = one-way door out of the secured zone.
// The room objects (Shop, Cafe, WC, Office ...) are kept for old files only: rooms are now zones.
enum class ItemType { Entrance = 0, CheckIn, Security, Passport, Gate, Baggage, Shop, Cafe, WC, Stairs,
                      GateDesk, Kiosk, EGate, Office, RampOffice, BusGate,
                      Seats, SeatBlock, Sofa, Table, Escalator, Elevator, MovingWalk, QueueBarrier,
                      TicketDesk, BagDrop, BagWrap, InfoDesk, Customs,
                      TrolleyBay, Oversize, LostFound, BagSort,
                      Restaurant, Bar, DutyFree, Pharmacy, Exchange, Vending, ATM,
                      Lounge, FIDS, Charging, Planter, Bin, Water, FirstAid, Prayer, Smoking, KidsArea, BabyRoom, CarRental,
                      Police, StaffRoom, OpsRoom, Storage,
                      Door, ExitDoor, Count };
// Palette categories of the terminal objects.
enum ItemCat { IC_ACCESS = 0, IC_CHECKIN, IC_SECURITY, IC_GATES, IC_BAGGAGE, IC_SEATING, IC_SHOPS, IC_SERVICES, IC_STAFF, IC_COUNT };
const char* itemCatName(int cat);
int itemCat(ItemType t);
const char* itemName(ItemType t);
const char* itemCode(ItemType t);
void itemSize(ItemType t, float& width, float& depth);
// 3D look: a shape class letter (see view3d.cpp) and a base colour.
char itemShape(ItemType t);
void itemRGB(ItemType t, unsigned char& r, unsigned char& g, unsigned char& b);

struct TermItem {
    int id = 0;
    ItemType type = ItemType::Gate;
    std::string name;
    Vec2 pos;
    float rot = 0;  // facing direction, radians CCW from +X
    int staff = 1;     // gate desks: one or two agents
    int airline = -1;  // check-in desks: -1 = common use (given to flights by the planner), else the airline
    int use = 0;       // jetway gates, set by Airport::resolve(): 1 = only arriving passengers come through it
    void corners(Vec2 out[4]) const;
    Vec2 at(float u, float v) const { return pos + Vec2{std::cos(rot), std::sin(rot)} * u + Vec2{-std::sin(rot), std::cos(rot)} * v; }
};
// Objects that are no longer offered in the palette (old room objects, the queue barrier).
bool itemLegacy(ItemType t);
// Objects that stand in an interior wall and make the opening in it: doors and checkpoints.
bool itemOpening(ItemType t);

struct Floor {
    std::string label = "GROUND";
    float height = 5;
    std::vector<TermZone> zones;
    std::vector<TermWall> walls;
    std::vector<TermItem> items;
};

// Taxiways, aprons, terminals and free zones are all free-form polygons.
// For a terminal the polygon is the outside boundary of the building.
struct PolyArea {
    int id = 0;
    std::string name;
    std::vector<Vec2> pts;
    float height = 15;          // terminals: total building height (sum of floors)
    int kind = 0;               // vehicle parks: VParkKind
    std::vector<Floor> floors;  // terminals only
};

bool insideOrOn(Vec2 p, const std::vector<Vec2>& poly, float tol = 0.5f);
// Doors and gates (entrance, jetway gate, ground gate) sit in the outer wall of the terminal.
bool itemOnWall(ItemType t);
inline bool isGate(ItemType t) { return t == ItemType::Gate || t == ItemType::BusGate; }
constexpr int kJetwayMaxFloor = 2;      // a jetway gate is on floor 1 or 2
// Closest point on an interior wall of the floor and the direction of that wall.
bool nearestInnerWall(const Floor& f, Vec2 p, Vec2& onWall, Vec2& along);
// Closest point on the terminal's outer wall and the outward normal there.
bool nearestWall(const PolyArea& term, Vec2 p, Vec2& onWall, Vec2& outward);
// Jetway layout (shared by the 2D map and the 3D view): a fixed corridor runs from the gate out
// into the stand area to the rotunda, a second telescopic corridor reaches from there to the
// aircraft door. door = point on the fuselage skin, doorOut = unit vector pointing away from it.
void jetwayLayout(Vec2 gate, Vec2 outward, Vec2 door, Vec2 doorOut, Vec2& rotunda, Vec2& cab);
PaxZone zoneAt(const Floor& f, Vec2 p);
const char* paxZoneName(PaxZone z);
// Empty string = valid, otherwise a short reason.
std::string zoneProblem(const PolyArea& term, const Floor& f, const TermZone& z);
std::string itemProblem(const PolyArea& term, const Floor& f, const TermItem& it);
void shiftTerminalContents(PolyArea& term, Vec2 d);

// ---------------------------------------------------------------- stands

// How passengers get on and off at a stand.
// Jetway = bridge to a jetway gate (floor 1 or 2). The others use a ground gate:
// Walk = on foot, with the aircraft's own stairs, StairCar = on foot, with mobile stairs - both only
// where the stand lies right at the terminal (where a jetway could be built) -
// Bus = remote stand: stairs at the aircraft and an apron bus to the ground gate.
enum class Boarding { Walk = 0, StairCar = 1, Jetway = 2, Bus = 3 };
const char* boardingName(Boarding b);
constexpr float kJetwayMaxGap = 10.0f;  // a jetway (or a walk to the gate) needs the stand within 10 m of the terminal
// What a stand offers an airline, best first. The fee an airline pays depends on it.
enum StandClass { SC_JETWAY = 0, SC_CONTACT = 1, SC_REMOTE = 2 };
const char* standClassName(int c);

// A parking area inside an apron. Always a rectangle, freely rotatable, holds one aircraft.
struct Stand {
    int id = 0;
    std::string name;
    Vec2 pos;              // centre
    float width = 42;      // across the wings
    float length = 45;     // nose to tail
    float rot = kPi / 2;   // nose direction, radians CCW from +X
    char code = 'C';       // ICAO aerodrome code letter the stand is sized for
    int apronId = -1;      // apron that contains it (-1 = none, invalid)
    Boarding boarding = Boarding::StairCar;
    int gateId = -1;       // the gate its passengers use: the bridge's jetway gate or a ground gate (-1 = nearest ground gate)
    int gate2Id = -1;      // jetway stands: a second jetway gate on another floor that the same bridge serves
    int use = 0;           // 0 = airline flights (contracts), 1 = general aviation parking

    Vec2 nose() const { return {std::cos(rot), std::sin(rot)}; }
    Vec2 side() const { return {-std::sin(rot), std::cos(rot)}; }
    Vec2 entrance() const { return pos - nose() * (length * 0.5f); }   // where taxi paths attach
    Vec2 stopPoint() const { return pos + nose() * (length * 0.30f); } // nose-wheel stop
    Vec2 door() const { return pos + nose() * (length * 0.24f) + side() * (width * 0.05f); }  // front-left door
    float heading() const { return headingOf(nose()); }
    void corners(Vec2 out[4]) const;  // rear-left, front-left, front-right, rear-right
    int cls() const { return boarding == Boarding::Jetway ? SC_JETWAY : boarding == Boarding::Bus ? SC_REMOTE : SC_CONTACT; }
};

void standSizeForCode(char code, float& width, float& length);
float standTerminalGap(const Stand& s, const PolyArea& term);

// ---------------------------------------------------------------- taxi paths

// What a taxi path end is attached to. This is the node information future
// features (routing, ground traffic) will rely on.
enum class AnchorType { Free = 0, RunwayCL = 1, StandEntry = 2, PathJoin = 3 };

struct Anchor {
    AnchorType type = AnchorType::Free;
    int ref = -1;   // runway / stand / path id
    int seg = 0;    // PathJoin: segment index on the referenced path
    float t = 0;    // RunwayCL: 0..1 along a->b.  PathJoin: 0..1 along the segment
};

// A taxi path is a polyline with an allowable width and explicit start/end anchors.
// Paths only ever meet at their ends: joining the middle of a path splits it in two.
struct TaxiPath {
    int id = 0;
    std::string name;
    std::vector<Vec2> pts;
    float width = 23;
    int dir = 0;  // allowed taxi direction: 0 = both ways, 1 = start -> end only, 2 = end -> start only
    Anchor start, end;

    float length() const;
};

struct Airport {
    std::string name = "UNTITLED";
    int nextId = 1;
    std::vector<Runway> runways;
    std::vector<PolyArea> taxiways, aprons, terminals, freezones;
    std::vector<Stand> stands;
    std::vector<TaxiPath> paths;
    std::vector<TaxiPath> roads;    // airside service roads for vehicles (polyline + width, no anchors)
    std::vector<PolyArea> vparks;   // vehicle parking areas (GSE, fuel trucks, buses)

    TaxiPath* findRoad(int id);
    const TaxiPath* findRoad(int id) const;
    int busGateCount() const;

    bool empty() const;
    int newId() { return nextId++; }

    std::vector<PolyArea>& polys(EntType t);
    const std::vector<PolyArea>& polys(EntType t) const;

    Runway* findRunway(int id);
    const Runway* findRunway(int id) const;
    Stand* findStand(int id);
    const Stand* findStand(int id) const;
    TaxiPath* findPath(int id);
    const TaxiPath* findPath(int id) const;
    PolyArea* findPoly(EntType t, int id);
    const PolyArea* findPoly(EntType t, int id) const;
    // Looks a gate (or bus gate) up in every terminal / floor.
    const TermItem* findGate(int gateId, const PolyArea** term = nullptr, int* floorIdx = nullptr) const;
    // The gate the passengers of a stand use: the linked one, else the nearest ground gate.
    // A bridge that serves two floors: departing passengers board from the upper gate, arriving
    // ones (arriving = true) leave through the lower one.
    const TermItem* gateOfStand(const Stand& s, const PolyArea** term = nullptr, int* floorIdx = nullptr, bool arriving = false) const;
    // Smallest gap between a stand and any terminal (1e9 = no terminal).
    float standGap(const Stand& s) const;
    // Passenger zone a stand belongs to (the zone its gate opens into).
    PaxZone standZone(const Stand& s) const;
    int standsOfGate(int gateId, std::string* names = nullptr) const;

    int apronAt(Vec2 p) const;           // id of the apron containing p, or -1
    bool nameUsed(const std::string& n) const;

    bool anchorPos(const Anchor& a, Vec2& out) const;
    std::string anchorDesc(const Anchor& a) const;
    // True when the path end is anchored or another path is joined to it.
    bool endAttached(const TaxiPath& p, bool start) const;
    std::string endDesc(const TaxiPath& p, bool start) const;

    // Splits a path at (seg, t). Returns false when that is already one of its ends.
    bool splitPath(int pathId, int seg, float t);
    // Splits every path that another path joins in its middle, then resolve().
    void normalizeJoins();

    // Re-derives everything that depends on other geometry: runway designators,
    // stand->apron ownership, jetway links and the pinned ends of taxi paths.
    void resolve();

    void erase(EntType t, int id);
    bool bounds(Vec2& mn, Vec2& mx) const;

    bool save(const std::string& path) const;
    bool load(const std::string& path);

    static Airport demo();
};
