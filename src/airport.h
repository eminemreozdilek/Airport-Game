// airport.h - the airport data model. Everything is defined in 2D (metres) on the
// design map; the 3D view is generated from this same data.
#pragma once
#include "geom.h"
#include <iosfwd>
#include <string>
#include <vector>
#include <algorithm>
#include <utility>

enum class EntType { None, Runway, Taxiway, TaxiPath, Apron, Stand, Terminal, FreeZone, Road, VehiclePark, Tower };

// Vehicle parking areas. A vehicle park takes every kind of ground vehicle (kinds 0 to 2 are the
// three separate kinds of park of older files: they are all the same park now). VP_DEPOT is the
// fuel depot: storage tanks that are filled from outside, and a loading bay where the fuel trucks
// fill up.
enum VParkKind { VP_GSE = 0, VP_FUEL = 1, VP_BUS = 2, VP_DEPOT = 3 };
const char* vparkName(int kind);
inline bool isDepot(int kind) { return kind == VP_DEPOT; }
// How many storage tanks stand in a depot of that outline (1 to 6), and what one tank holds (kg).
int depotTanks(const std::vector<Vec2>& outline);
constexpr double kTankKg = 400000.0;
// The loading bay of a depot: where a fuel truck stands to fill up (inside, along its longest
// edge), and the way it faces.
void depotBay(const std::vector<Vec2>& outline, Vec2& pos, float& rot);
// The part of a depot where vehicles drive: the lane along the longest edge, past the loading bay.
bool depotLane(const std::vector<Vec2>& outline, Vec2 p);
// (what a vehicle park looks like inside: parkLayout, further down)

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
    int svc = -1;           // queue lines: the kind of desk (SvcKind, termnav.h) it was drawn for. It keeps it when
                            // another kind of desk is put nearer to its head. -1 = the nearest kind.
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
                      Door, ExitDoor, Connector, Count };
// Connector: an AIRSIDE CONNECTOR station - the people mover (or, under 300 m, a tunnel with moving
// walkways) to another terminal, such as a satellite without an entrance of its own. Every
// connector is joined to the connectors of the other terminals that stand in the same kind of zone.
constexpr float kConnectorTunnel = 300.0f;   // up to this far apart the terminals are joined by a walk tunnel
// Seconds from one connector to another (a tunnel with walkways is walked; a train is waited for and ridden).
float connectorSecs(float metres);
// Palette categories of the terminal objects.
enum ItemCat { IC_ACCESS = 0, IC_CHECKIN, IC_SECURITY, IC_GATES, IC_BAGGAGE, IC_SEATING, IC_SHOPS, IC_SERVICES, IC_STAFF, IC_COUNT };
const char* itemCatName(int cat);
int itemCat(ItemType t);
const char* itemName(ItemType t);
const char* itemCode(ItemType t);
void itemSize(ItemType t, float& width, float& depth);
struct TermItem;
void itemSize(const TermItem& it, float& width, float& depth);   // this one object (a moving walkway has its own length)
constexpr float kWalkwaySpeed = 0.65f;   // m/s a moving walkway's belt adds to the walking speed
// 3D look: a shape class letter (see view3d.cpp) and a base colour.
char itemShape(ItemType t);
void itemRGB(ItemType t, unsigned char& r, unsigned char& g, unsigned char& b);

struct TermItem {
    int id = 0;
    ItemType type = ItemType::Gate;
    std::string name;
    Vec2 pos;
    float rot = 0;  // facing direction, radians CCW from +X
    int staff = 1;     // gate desks: one or two agents. Moving walkways: belts - 1 = one way (as it faces), 2 = one each way
    int airline = -1;  // check-in desks: -1 = common use (given to flights by the planner), else the airline
    int use = 0;       // jetway gates, set by Airport::resolve(): 1 = only arriving passengers come through it
    float len = 0;     // moving walkways: the length in metres (0 = the standard 24 m)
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
    // The outline of this floor when it is not the one of the ground floor (PolyArea::pts): an upper
    // floor may reach out over the apron. Empty = the same as the ground floor. Never set for floor 0.
    std::vector<Vec2> outline;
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
    int kind = 0;               // vehicle parks: VParkKind; free zones: FreeKind (landside.h)
    std::vector<Floor> floors;  // terminals only
};

// The outline of one floor of a terminal: its own, or the ground floor's.
inline const std::vector<Vec2>& floorPts(const PolyArea& t, int fi) {
    return fi > 0 && fi < (int)t.floors.size() && t.floors[fi].outline.size() >= 3 ? t.floors[fi].outline : t.pts;
}

bool insideOrOn(Vec2 p, const std::vector<Vec2>& poly, float tol = 0.5f);
// Doors and gates (entrance, jetway gate, ground gate) sit in the outer wall of the terminal.
bool itemOnWall(ItemType t);
inline bool isGate(ItemType t) { return t == ItemType::Gate || t == ItemType::BusGate; }
constexpr int kJetwayMaxFloor = 2;      // a jetway gate is on floor 1 or 2
// Closest point on an interior wall of the floor and the direction of that wall.
bool nearestInnerWall(const Floor& f, Vec2 p, Vec2& onWall, Vec2& along);
// Closest point on the outer wall of one floor of the terminal and the outward normal there.
bool nearestWall(const PolyArea& term, Vec2 p, Vec2& onWall, Vec2& outward, int floor = 0);
// Which floor of the terminal f is (0 when it is none of them).
int floorIndexOf(const PolyArea& term, const Floor& f);
// Jetway layout (shared by the 2D map and the 3D view): a fixed corridor runs from the gate out
// into the stand area to the rotunda, a second telescopic corridor reaches from there to the
// aircraft door. door = point on the fuselage skin, doorOut = unit vector pointing away from it.
void jetwayLayout(Vec2 gate, Vec2 outward, Vec2 door, Vec2 doorOut, Vec2& rotunda, Vec2& cab);
PaxZone zoneAt(const Floor& f, Vec2 p);
const char* paxZoneName(PaxZone z);
// Empty string = valid, otherwise a short reason.
std::string zoneProblem(const PolyArea& term, const Floor& f, const TermZone& z);
std::string itemProblem(const PolyArea& term, const Floor& f, const TermItem& it);
// A desk or checkpoint where the passengers, or the object itself, would be outside the walls.
bool itemSticksOut(const PolyArea& term, int floor, const TermItem& it);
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
// A bridge that reaches jetway gates on two floors: what each gate is for.
//   BU_DEP_UP    departing passengers board from the upper gate, arriving ones come in at the lower
//   BU_DEP_DOWN  the other way round: boarding below, arrivals above
//   BU_DOM_INTL  domestic flights use the gate outside the international zone, international flights
//                the one inside it - both ways each (the stand takes both kinds of flight)
enum BridgeUse { BU_DEP_UP = 0, BU_DEP_DOWN = 1, BU_DOM_INTL = 2 };
const char* bridgeUseName(int u);
// The largest ICAO code letter whose standard stand fits into this size.
char standCodeForSize(float width, float length);
// How far short of the stand's front edge (the terminal side) the nose stops: 10 m, 5 m for an
// aircraft under 25 m long. The standard stand sizes include it; an aircraft still fits a stand
// 1 m longer than itself, its nose then closer to the front.
inline float standNoseRoom(float acL) { return acL < 25 ? 5.0f : 10.0f; }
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
    int gateId = -1;       // jetway stands: the jetway gate its bridge leads to. Ground gates belong to no stand (groundGates)
    int gate2Id = -1;      // jetway stands: a second jetway gate on another floor that the same bridge serves
    int bridgeUse = BU_DEP_UP;   // ... and what the two gates are for (BridgeUse)
    int bridges = 1;       // jetway stands of code D, E, F: 2 = a double bridge, to the first and the second door
    int use = 0;           // 0 = airline flights (contracts), 1 = general aviation parking

    Vec2 nose() const { return {std::cos(rot), std::sin(rot)}; }
    Vec2 side() const { return {-std::sin(rot), std::cos(rot)}; }
    Vec2 entrance() const { return pos - nose() * (length * 0.5f); }   // where taxi paths attach
    Vec2 stopPoint() const { return pos + nose() * (length * 0.30f); } // nose-wheel stop
    Vec2 door() const { return pos + nose() * (length * 0.24f) + side() * (width * 0.05f); }  // front-left door
    // Where the middle of a parked aircraft of length acL is: it stops with its nose at the stop line
    // near the front of the stand, so a short aircraft on a long stand is still close to the terminal.
    // Where an aircraft acL long stands: its nose noseRoom() short of the front edge - less if the
    // stand is shorter than that needs (down to 1 m: the tail then reaches the entrance).
    Vec2 parkPos(float acL) const {
        if (acL + 1 > length) return pos;   // too long for it: in the middle
        float room = std::min(standNoseRoom(acL), std::max(1.0f, length - acL));
        return pos + nose() * (length * 0.5f - room - acL * 0.5f);
    }
    Vec2 front() const { return pos + nose() * (length * 0.5f); }
    float heading() const { return headingOf(nose()); }
    void corners(Vec2 out[4]) const;  // rear-left, front-left, front-right, rear-right
    int cls() const { return boarding == Boarding::Jetway ? SC_JETWAY : boarding == Boarding::Bus ? SC_REMOTE : SC_CONTACT; }
};
// The side of the aircraft its boarding bridge docks on: +1 = the left (front-left door, side()),
// -1 = the right, when the gate stands clearly on the right of the stand.
bool canDoubleBridge(const Stand& s);   // code D, E or F with a bridge: it may be doubled
inline float jetSide(const Stand& s, Vec2 gatePos) { return dot(gatePos - s.pos, s.side()) < -s.width * 0.15f ? -1.0f : 1.0f; }

void standSizeForCode(char code, float& width, float& length);
float standTerminalGap(const Stand& s, const PolyArea& term, int floor = 0);   // to the outer wall of that floor
// Two stands cover the same ground (touching edges do not count).
bool standsOverlap(const Stand& a, const Stand& b);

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
    // ATC towers: the outline is the base building, height the eye height of the controllers in
    // the glass cab on top. The tower controllers work the runways from there (see towerView()).
    std::vector<PolyArea> towers;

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
    // The gate the passengers of a stand use: its bridge's jetway gate. Without a bridge any ground gate
    // does (groundGates); then this is the nearest one.
    // A bridge that serves two floors (see BridgeUse): which of its gates depends on whether the
    // passengers arrive or depart, and - for BU_DOM_INTL - on intl (1 international, 0 domestic,
    // -1 not known: the domestic gate).
    const TermItem* gateOfStand(const Stand& s, const PolyArea** term = nullptr, int* floorIdx = nullptr, bool arriving = false, int intl = -1) const;
    // What flights a stand takes, by its gate(s): 1 = domestic, 2 = international, 3 = both (a bridge
    // to a domestic and an international gate), 0 = neither (no gate).
    int standServes(const Stand& s) const;
    // A two-floor bridge set to domestic / international whose gates are not one of each: the reason.
    std::string bridgeProblem(const Stand& s) const;
    // Smallest gap between a stand and any terminal (1e9 = no terminal).
    float standGap(const Stand& s) const;
    // The ground gates the passengers of a stand without a bridge may use. They belong to nobody, and
    // nobody assigns them: the operations give every flight the one that suits it (Sim::groundGate).
    // A remote stand (apron bus): every ground gate. At the terminal (on foot): those within 120 m of
    // the same terminal, else the nearest one.
    // intl: 1 only gates in an international zone, 0 only the others, -1 all.
    struct GroundGate { const PolyArea* term = nullptr; const TermItem* gate = nullptr; float d = 0; bool intl = false; };
    std::vector<GroundGate> groundGates(const Stand& s, int intl = -1) const;
    // Passenger zone a stand belongs to (the zone its gate opens into).
    PaxZone standZone(const Stand& s) const;
    // The stands a gate serves: a jetway gate those its bridge reaches, a ground gate every one it may be given.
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
    void write(std::ostream& out) const;   // the same text, to anywhere
    bool read(std::istream& in);

    static Airport demo();
};

// ---------------------------------------------------------------- ATC tower
constexpr float kTowerMaxRange = 4500.0f;   // the controllers must see every runway end within this
// What the controllers in a tower cab (eye at `eye`, `eyeH` m up) see of a point on the ground:
// "" = in sight, else why not ("TOO FAR", "BEHIND T1" ...). Terminals and other towers block the view.
std::string towerSight(const Airport& ap, Vec2 eye, float eyeH, Vec2 target, int selfId);
// Every runway end the tower cannot see (empty = sees them all); no tower = one line saying so.
std::vector<std::string> towerProblems(const Airport& ap);

// ---------------------------------------------------------------- runways side by side
// How the traffic of two runways depends on each other (the tower's rule, and the design hints):
//   1  they cross, or their flight paths do (not parallel, closer than 600 m): one movement at a time
//   2  parallel, less than 760 m apart: wake spacing as if one runway
//   3  parallel, 760-1035 m apart: approaches to the two staggered by 30 s
//   4  parallel, 1035 m or more apart: independent
//   0  nothing in common
// spacing (optional) receives the distance between the centre lines of two parallel runways.
int runwayRelationOf(const Runway& a, const Runway& b, float* spacing = nullptr);
const char* runwayRelationName(int rel);

// ---------------------------------------------------------------- wings beside a taxi path
// The paved width of a taxi path is for the wheels. The wings need a clear strip on each side of
// its centre line: half the largest wingspan of the code letter plus a margin - 4.5 m (codes A-C)
// or 7.5 m (D-F) on an apron, where aircraft taxi slowly to and from the stands, 8 m or 11 m
// elsewhere (ICAO's taxilane / taxiway "centre line to object" distances), rounded up to 5 m:
// on an apron C 25, D 35, E 40, F 50 m; elsewhere C 30, D 40, E 45, F 50 m. Buildings, the tower,
// vehicle parks and parked aircraft (stands) count as objects; the stands a path leads into do not.
float codeMaxSpan(char code);                 // A 15, B 24, C 36, D 52, E 65, F 80 m
float wingClearNeed(char code, bool apron);   // the distance from the centre line to the nearest object
char codeForTaxiWidth(float width);           // the biggest code whose wheels the paved width takes (0 = none)
float taxiWidthNeed(char code);               // the paved width a code needs: A 7.5, B 10.5, C 15, D 18, E and F 23 m
// The code a taxi path is planned for: what its width takes, but no bigger than the biggest stand
// whose aircraft taxi on it (the shortest way from a runway to the stand runs over it). pathId < 0:
// a path being drawn, planned for the stands at its ends (standA / standB) or, without one, for the
// biggest stand of the airport. biggestStand: the stand code it was held to (0 = no stand).
char pathWingCode(const Airport& ap, float width, char* biggestStand = nullptr, int pathId = -1, int standA = -1, int standB = -1);
// The biggest stand code whose shortest way from a runway runs over that path (0 = none does).
char pathTrafficCode(const Airport& ap, int pathId);
char wingCodeFor(float clear, bool apron);    // the biggest code whose wings clear `clear` metres (0 = none)
struct WingClear {
    float d = 1e9f;        // the narrowest clearance (centre line to an object) along the path
    bool apron = false;    // that stretch lies on an apron
    char code = 'F';       // the biggest code whose wings clear the whole path (0 = none)
    Vec2 from, at;         // the point on the path and the object there
    std::string what;      // the object, e.g. "TERMINAL T1", "STAND S3"
};
// The wing clearance of a taxi path drawn through pts. Stands startStand / endStand (ids, -1 =
// none) are the ones it leads into: they and, on the stretch touching them, every stand are skipped.
WingClear wingClearance(const Airport& ap, const std::vector<Vec2>& pts, int startStand = -1, int endStand = -1);

// ---------------------------------------------------------------- the landing roll
// ICAO's Three Segment Method (Aerodrome Design Manual, Doc 9157 Part 2, 1.3.12):
//   1. threshold to touchdown: 450 m for approach categories C and D (over 120 kt), 250 m for A and B
//      (less on a runway too short for that);
//   2. transition, 10 s: spoilers up and reversers out, the wheel brakes not yet hard; it touches down
//      5 kt below the threshold speed and is 15 kt below it when it starts braking;
//   3. braking down to the speed it can turn off at: 1.5 to 2.2 m/s2 is normal (ICAO plans with 1.5 for
//      a wet runway; Airbus autobrake LO 1.7, Boeing 3 about 2.2), up to 3 m/s2 is firm (MED / Boeing 4).
constexpr float kBrakeNormalMin = 1.5f, kBrakeNormal = 2.2f, kBrakeFirm = 3.0f;
struct LandingRoll {
    float aim = 0, td = 0;      // aiming point and touchdown, metres past the threshold
    float vtd = 0, vba = 0;     // m/s at touchdown and when the brakes go on
    float trans = 0;            // metres rolled in the transition
};
LandingRoll landingRoll(float vapp, float runwayLen);
// How far past the threshold the turn-off point must be to leave at speed vex after braking at decel.
// The margin covers the nose-to-centre distance of the aircraft (a quarter of its length) and 20 m.
float landingExitDist(float vapp, float runwayLen, float decel, float vex, float acLength);

// ---------------------------------------------------------------- upper floors over the apron
// An upper floor may have an outline of its own (Floor::outline) and reach out over the apron, on
// columns. Under it there may be an apron and service roads: vehicles and people pass. A parking area,
// a vehicle park, a taxi path, a runway or a tower cannot lie there: an aircraft's tail is higher.
constexpr float kOverhangClear = 4.5f;   // how high it must be for a bus or a fuel truck to pass
// Joins polygon b to a (add) or cuts it out of a; out = the biggest piece. False = nothing changed.
bool polyCombine(const std::vector<Vec2>& a, const std::vector<Vec2>& b, bool add, std::vector<Vec2>& out);
// The upper floor with its own outline that an area / a strip `width` wide along a line would lie under
// ("T1 F1 DEPARTURES"), "" = none.
std::string underUpperFloor(const Airport& ap, const std::vector<Vec2>& area);
std::string underUpperFloor(const Airport& ap, const std::vector<Vec2>& line, float width);
std::vector<std::string> overhangProblems(const Airport& ap);   // what lies where it cannot, one line each
bool hasOverhang(const PolyArea& t, int floor);                 // it reaches out further than the ground floor
// Gives an upper floor its outline (empty = the ground floor's). The gates and doors in its walls move
// with them. Returns why it cannot be, "" = done.
std::string setFloorOutline(Airport& ap, PolyArea& t, int floor, std::vector<Vec2> outline);
float floorArea(const PolyArea& t, int floor);
std::vector<Vec2> overhangColumns(const Airport& ap, const PolyArea& t);   // what holds it up
// Draws a taxi path from every stand that has none straight back to the taxi path behind it (within
// 160 m, with nothing in between). Returns how many stands were joined; `left` gets the names of those
// that could not be.
int linkStands(Airport& ap, std::vector<std::string>* left = nullptr);
// Lays taxiways under the stretches of a taxi path that run over grass (not over an apron, a taxiway
// or a runway). Returns how many pieces; area = their square metres.
int paveUnderPath(Airport& ap, const std::vector<Vec2>& pts, float width, float* area = nullptr);
bool pathOnGrass(const Airport& ap, const std::vector<Vec2>& pts, float width);   // does any stretch need that?

// ---------------------------------------------------------------- floor links
// Stairs, escalators and lifts join two floors. In the data each floor holds its own end: an object
// on one floor and one of these on the next floor up, within kFloorLinkReach of each other, are the
// two ends of one escalator. An end without the other one joins nothing. The editor places, moves,
// turns and erases the ends of a stack together; the walking grid (termnav) uses the same rule.
constexpr float kFloorLinkReach = 10.0f;
inline bool isFloorLink(ItemType t) { return t == ItemType::Stairs || t == ItemType::Escalator || t == ItemType::Elevator; }
// The end on floor `other` (floor + 1 or floor - 1) that the floor link `it` on `floor` is joined to,
// as an index into that floor's items; -1 = none. Up: the nearest floor link within reach.
// Down: a floor link below that reaches up to `it`.
int floorLinkPartner(const PolyArea& t, int floor, const TermItem& it, int other);
// Every end of the stack the floor link itemId on `floor` belongs to, itself included: (floor, item id).
std::vector<std::pair<int, int>> floorLinkStack(const PolyArea& t, int floor, int itemId);
// A floor link that joins no other floor (in a terminal with more than one floor).
bool floorLinkOrphan(const PolyArea& t, int floor, const TermItem& it);
// The floor where the missing end of an orphan on `floor` belongs: the floor above, on the top floor
// the one below; -1 = the terminal has one floor.
int floorLinkTarget(const PolyArea& t, int floor);
// Gives an orphan floor link its other end: the same object at the same spot on floorLinkTarget()
// (a lift: on every floor of its shaft). Returns how many ends were added; `floors` gets their floors.
int addFloorLinkEnds(Airport& ap, PolyArea& t, int floor, int itemId, std::vector<int>* floors = nullptr);
// Every orphan floor link of the terminal gets its other end. Returns how many ends were added.
int addMissingFloorLinkEnds(Airport& ap, PolyArea& t);
// "F1 DEPARTURES"
std::string floorTitle(const PolyArea& t, int floor);

// ---------------------------------------------------------------- building a terminal interior
// What the editor does when an object is placed or a stand is linked, as plain functions: the
// editor calls them for every click, the tests call them to build airports.
// Puts a door or checkpoint into the nearest interior wall (within 4 m), square to it. autoFace: a
// security lane turns its front into the secured zone, a one-way exit out of it.
bool snapOpening(const Floor& f, TermItem& it, bool autoFace);
// ---------------------------------------------------------------- the vehicle park (parking.cpp)

// A car park: rows of bays fill the whole area, with aisles between them. On every edge that touches an
// apron or a service road the vehicles drive in and out; the rows there nose straight onto it.
constexpr float kBayWidth = 4.0f, kBayAisle = 16.0f;
constexpr float kBayOut = 8.0f;        // how far a vehicle drives out of its bay (its middle, ahead of the bay's front) before it turns
struct ParkBay {
    Vec2 pos;                          // the middle of the bay
    float rot = 0, depth = 16;         // the way the vehicle's nose points; how long the bay is
    float way = 0;                     // from its front to the nearest way out (0 = it noses out)
};
struct ParkLayout {
    std::vector<ParkBay> bays;         // those near a way out come first
    std::vector<std::pair<Vec2, Vec2>> exits;   // the edges of the outline the vehicles use
};
const ParkLayout& parkLayout(const Airport& ap, const PolyArea& vp);   // remembered until the park or what lies beside it changes
int parkBayCount(const Airport& ap, const PolyArea& vp);

// Places an object like the OBJECTS palette: entrances and gates jump into the outer wall, doors
// and checkpoints into an interior wall, a gate gets its gate desk, a stair / escalator / lift its
// other end. Returns the new object's id, or -1 when it cannot go there (`why` says why). `notes`
// gets what else was done, one line each.
int placeItem(Airport& ap, PolyArea& t, int floor, ItemType type, Vec2 at, float rot, std::string* why = nullptr,
              std::vector<std::string>* notes = nullptr);
// Links a stand to a jetway gate of floor `floor`: that builds a bridge (the stand within 10 m of the
// terminal); linked already = unlink. A ground gate is refused: those belong to no stand.
// Returns what happened; `changed` = the airport was changed (false: refused, the text says why).
std::string linkStandToGate(Airport& ap, PolyArea& t, int floor, int gateId, int standId, bool* changed = nullptr);
// AUTOGATES. Links every jetway gate of terminal t (floors 1-2) that has no stand yet to the stand
// its bridge reaches (within 10 m of the terminal, the nose nearest the gate; the closest pairs
// first, one gate per stand and floor; a gate on each upper floor makes a two-floor bridge). Then
// names every jetway gate after its stand: B10; the second gate of a two-floor bridge B10A (arrivals)
// or B10I (international). Returns what it did; `linked` / `renamed` count it.
std::string autoGates(Airport& ap, PolyArea& t, int* linked = nullptr, int* renamed = nullptr);
// The standard gate (GATEKIT): the gate's desks are replaced by the standard ones - one desk with
// two agents for a code A-C stand, two for D-E, three for F (the biggest stand linked to the gate;
// code C when none is) - beside the door, each agent with a drawn queue line of 12 m into the hall,
// and a seating area (about 120 seats) per desk where there is not that much seating yet.
int gateKitDesks(char code);
std::string gateKit(Airport& ap, PolyArea& t, int fi, int gateId, int* desks = nullptr, int askDesks = 0);   // askDesks 1 - 3: that many
std::string gateKits(Airport& ap, PolyArea& t, int fi, int* gates = nullptr);   // every gate of the floor
