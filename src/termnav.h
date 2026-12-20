// termnav.h - where people can walk inside a terminal.
// Every floor is rasterised into a grid of one-metre cells: outside and walls block, furniture
// blocks, doors open walls. On top of the grid sit the things passengers use:
//   service points (a desk position, a security lane, a passport booth) with their queue lines,
//   links (stairs, lifts, one-way exits), seats, gates, doors to the kerb, baggage belts,
//   rooms (a space closed by walls that was given a use).
// The editor uses it to check a design (is a room closed, can the secured zone be entered without
// a check, can every gate be reached), the operations use it to move every passenger along the
// shortest way, and the 3D view uses it to furnish rooms and draw queue lines.
#pragma once
#include "airport.h"
#include <map>
#include <string>
#include <vector>

constexpr float kNavCell = 1.0f;
constexpr float kQueuePitch = 0.8f;   // metres per person in a line

enum SvcKind { SV_CHECKIN = 0, SV_KIOSK, SV_BAGDROP, SV_TICKET, SV_GATEDESK, SV_SECURITY, SV_PASSPORT, SV_EGATE, SV_CUSTOMS, SV_KINDS };
const char* svcName(int kind);
float svcTime(int kind);    // seconds a normal passenger takes
float svcExtra(int kind);   // extra seconds for the one in ten who needs a closer look
bool svcPortal(int kind);   // true: it is passed through (checkpoint), false: one walks up to it and away again

enum { NS_AGENT = 0, NS_SECURITY = 1, NS_POLICE = 2 };   // who works at a service point

struct NavSeat { int floor; Vec2 pos; float rot; int item; };
// The seats of a seating object, exactly where the 3D view draws them.
void seatSpots(const TermItem& it, std::vector<Vec2>& pos, std::vector<float>& rot);

struct NavService {
    int item = 0, kind = 0, floor = 0, queue = -1;
    Vec2 entry;                 // where the first in line steps to
    Vec2 stand;                 // where the passenger stands while served
    Vec2 exit;                  // where the passenger is let go
    Vec2 aside;                 // where a closer check is done (the lane is free meanwhile)
    Vec2 via[2];
    int nvia = 0;               // checkpoints: points walked between stand and exit
    float face = 0;
    Vec2 back;                  // direction in which its line forms
    Vec2 staff[2];
    float staffRot[2] = {0, 0};
    int nstaff = 0, staffRole = 0;
    bool portal = false;
    int gate = -1;              // gate desks: the gate (item id)
    int airline = -1;           // check-in desks: the airline it belongs to (-1 = common use)
};

struct NavQueue {
    int floor = 0, kind = 0, wall = -1;   // wall = id of the drawn queue line, -1 = automatic
    std::vector<Vec2> pts;                // head first
    std::vector<float> cum;
    std::vector<int> services;
    Vec2 join;                            // where people walk to in order to join
    int field = -1;
    // Where the line goes on when it is longer than that: straight on from the tail, then back and
    // forth in rows, always on floor that can be walked (never through a wall). over[0] = the tail.
    std::vector<Vec2> over;
    std::vector<float> overCum;
    float length() const { return cum.empty() ? 0.0f : cum.back(); }
    float room() const { return length() + (overCum.empty() ? 0.0f : overCum.back()); }   // metres of line there is floor for
    Vec2 at(float s) const;               // s metres behind the head (beyond room(): its last point)
};

struct NavLink {
    int item = 0, kind = 0;               // 0 stairs / escalator, 1 lift, 2 one-way door, 3 moving walkway (one belt)
    int floorA = 0, floorB = 0;
    Vec2 a, b;
    float time = 10;
    bool oneWay = false;
    std::string name;                     // the object's name, for messages
};

struct NavPortal {
    int queue = -1;                       // a checkpoint with its line ...
    int link = -1;                        // ... or a link,
    bool rev = false;                     // walked from b to a
    int floorIn = 0, floorOut = 0;
    Vec2 in, out;
    int regIn = -1, regOut = -1;
    float cost = 0;                       // metres worth of time when nobody is waiting
    int field = -1;
};

// bus = a ground gate (apron bus or on foot), otherwise a jetway gate. arrOnly = only arriving passengers use it.
struct NavGate { int item = 0, floor = 0; bool bus = false, arrOnly = false; Vec2 pos, out, inside, lounge; PaxZone zone = PaxZone::Free; std::string name; };
struct NavDoor { int item = 0, floor = 0; Vec2 pos, out, inside, kerb; };
struct NavBelt { int item = 0, floor = 0; Vec2 pos; float rot = 0; std::vector<Vec2> slots; std::vector<float> slotRot; };
// An airside connector station: passengers step in at `at` (and come out there when they arrive from
// another terminal). zone: connectors join those of other terminals in the same kind of zone.
struct NavConn { int item = 0, floor = 0; Vec2 pos, at; PaxZone zone = PaxZone::Secured; std::string name; };
struct NavRoom {
    int zone = 0, floor = 0;
    TZoneType type = TZoneType::Office;
    Vec2 seed, centre, door;
    float area = 0, doorRot = 0;
    bool closed = false;
    int doors = 0;
    std::vector<int> cells;
    std::string problem;                  // empty = fine
};
// What stands in a room with a use: on a three metre lattice, where there is room all round.
// kind: 0 a table with four chairs, 1 a shelf, 2 a cubicle, 3 an office desk, 4 crates, 5 a counter
struct NavThing { Vec2 p; int kind = 0; unsigned seed = 0; };
inline float tableTurn(unsigned seed) { return (seed % 2) * kPi * 0.25f; }   // how a table is turned; its chairs stand 0.85 m from its middle
// What a design problem is about. The text says what is wrong and, after "DO THIS:", what to build.
enum { NI_OTHER = 0, NI_FLOORLINK, NI_LEAK, NI_GATE_IN, NI_GATE_OUT, NI_GATE_BELT, NI_ROOM, NI_QUEUE, NI_NODOOR };
struct NavIssue { int floor; Vec2 at; std::string text; int kind = NI_OTHER; int item = -1; };
// A stair, escalator or lift that joins no other floor.
struct NavOrphan { int floor = 0, item = 0; Vec2 pos; std::string name; ItemType type = ItemType::Stairs; int target = -1; };

enum { NF_WALL = 1, NF_SOLID = 2, NF_LANE = 4, NF_DOOR = 8, NF_BLOCK = 7 };

struct NavFloor {
    int w = 0, h = 0;
    Vec2 org;
    float base = 0;
    std::string title;                    // "F1 DEPARTURES"
    std::vector<unsigned char> flag, zone;
    std::vector<short> region, room;
    int regions = 0, regBase = 0;
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    int cellAt(Vec2 p) const;
    Vec2 centre(int c) const { return {org.x + (c % w + 0.5f) * kNavCell, org.y + (c / w + 0.5f) * kNavCell}; }
    bool walk(int c) const { return c >= 0 && !(flag[c] & NF_BLOCK); }
};

class TermNav {
public:
    void build(const PolyArea& t);

    int termId = 0;
    int version = 0;                      // goes up with every build (for caches made from it)
    std::vector<NavFloor> floors;
    std::vector<NavService> services;
    std::vector<NavQueue> queues;
    std::vector<NavLink> links;
    std::vector<NavPortal> portals;
    std::vector<NavSeat> seats;
    std::vector<NavGate> gates;
    std::vector<NavDoor> doors;
    std::vector<NavBelt> belts;
    std::vector<NavConn> conns;
    std::vector<NavRoom> rooms;
    std::vector<NavIssue> issues;         // the floor links first, then leaks, gates, rooms
    std::vector<NavOrphan> orphans;       // stairs, escalators and lifts without their other end
    int secLeaks = 0;                     // issues that are leaks into the secured / international zone
    // per region (regBase + region of its floor): its floor, and the passenger zones it covers (bit 1 << PaxZone)
    std::vector<int> regFloor;
    std::vector<unsigned char> regZones;

    const NavGate* gate(int itemId) const;
    const NavRoom* roomAt(int floor, Vec2 p) const;
    void furniture(int room, std::vector<NavThing>& out) const;
    int regionAt(int floor, Vec2 p) const;                 // -1 = not walkable
    int regionCount() const { return (int)regFloor.size(); }
    Vec2 freeNear(int floor, Vec2 p, float maxR = 5) const;
    bool los(int floor, Vec2 a, Vec2 b) const;
    // Can someone starting in regFrom get to regTo, using checkpoints and links?
    bool reach(int regFrom, int regTo) const;
    // Grows a set of regions (flags per region) by everything reached through checkpoints and links;
    // backward = by everything from which the set is reached.
    void closure(std::vector<char>& set, bool backward) const;
    // Why nobody gets from the regions `from` to the regions `to`, and what to build so that they do:
    // "ON F0 GROUND NO ONE-WAY EXIT LEADS ... DO THIS: ...". Empty = they do get there.
    // at / atFloor, when given, get the spot where the fix belongs (atFloor -1 = no single spot).
    std::string whyNot(const std::vector<int>& from, const std::vector<int>& to, Vec2* at = nullptr, int* atFloor = nullptr) const;
    // The same for one passenger: from a point to the target of a field.
    std::string whyNoRoute(int floor, Vec2 from, int field) const;

    // A field holds the walking distance from every cell of a floor to one target.
    int field(int floor, Vec2 target) const;
    float fieldDist(int f, Vec2 p) const;                  // metres, 1e9 = no way on this floor
    bool fieldStep(int f, Vec2 p, Vec2& wp) const;         // next point to walk to
    int portalField(int p) const;                          // the field that leads to the way into portal p
    int fieldFloor(int f) const { return fields[f].floor; }
    Vec2 fieldTarget(int f) const { return fields[f].target; }
    // Cheapest way from a point to the target of a field, through checkpoints and over stairs.
    // pen[p] = metres worth of waiting at portal p right now. first = portal to go to first (-1 = none).
    float route(int floor, Vec2 from, int targetField, const std::vector<float>& pen, int& first) const;
    // A short walk between two points of one floor, around the furniture.
    bool path(int floor, Vec2 a, Vec2 b, std::vector<Vec2>& out, int maxExpand = 6000) const;

private:
    struct Field { int floor = 0, cell = 0; Vec2 target; std::vector<unsigned short> d; std::vector<float> fromPortal; };
    mutable std::vector<Field> fields;
    mutable std::map<long long, int> fieldIx;
    mutable std::vector<float> pp;                         // portal exit -> portal entry distances
    mutable std::vector<std::vector<unsigned>> stamp;
    mutable std::vector<std::vector<float>> gCost;
    mutable std::vector<std::vector<int>> parent;
    mutable unsigned gen = 0;

    void raster(const PolyArea& t, int fi);
    void addServices(const PolyArea& t, int fi);
    void buildQueues(const PolyArea& t, int fi);
    void growQueues(int fi);              // the rows a line fills when it is longer than drawn (NavQueue::over)
    void label(int fi);
    void buildRooms(const PolyArea& t, int fi);
    void buildPortals();
    void check(const PolyArea& t);
    float portalToPortal(int i, int j) const;
    float fieldFromPortal(int f, int p) const;
};

// The navigation of a terminal, rebuilt when the terminal has changed. peek = give the last one
// built even when it is out of date (used while something is being dragged).
unsigned termHash(const PolyArea& t);
TermNav& navFor(const PolyArea& t, bool peek = false);
// The queue lines drawn on the terminal keep the kind of desk they serve now (TermWall::svc): called
// before something is put on a floor that could lie nearer to the head of one of them.
void bindQueueLines(PolyArea& t);
