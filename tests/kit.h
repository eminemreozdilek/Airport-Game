// kit.h - builds airports in code for the tests, through the same functions the editor calls
// (placeItem, linkStandToGate, the floor-link rules). Points are given like the editor's clicks.
#pragma once
#include "airport.h"
#include "termnav.h"
#include "sim.h"
#include <string>
#include <vector>

namespace kit {

// The editor's three-click rectangle: two points of one edge, then the depth.
std::vector<Vec2> rect3(Vec2 a, Vec2 b, Vec2 c);
std::vector<Vec2> box(float x0, float y0, float x1, float y1);

int runway(Airport& ap, Vec2 a, Vec2 b, float width = 45);
int area(Airport& ap, EntType t, const std::vector<Vec2>& pts, int kind = 0);
int stand(Airport& ap, Vec2 centre, float rotDeg, char code = 'C');
// A taxi path; its ends attach to whatever lies under them (stand entrance, path, runway centreline).
int path(Airport& ap, const std::vector<Vec2>& pts, float width = 18);
int road(Airport& ap, const std::vector<Vec2>& pts, float width = 8);

// Terminal interior. floors() makes sure the terminal has n floors (GROUND, DEPARTURES, FLOOR 2 ...).
PolyArea& term(Airport& ap, int id);
void floors(Airport& ap, int termId, int n);
int zone(Airport& ap, int termId, int floor, TZoneType type, const std::vector<Vec2>& pts);
int wall(Airport& ap, int termId, int floor, const std::vector<Vec2>& pts, int kind = WK_WALL);
// Places an object like the OBJECTS palette; fails the running test when it is refused.
int item(Airport& ap, int termId, int floor, ItemType type, Vec2 at, float rotDeg = 0);
// GATE > STANDS / JETWAY: links a stand to a gate of that floor.
bool link(Airport& ap, int termId, int floor, int gateId, int standId);

const TermItem* findItem(const Airport& ap, int itemId, int* floor = nullptr);
TermNav& nav(Airport& ap, int termId);
std::string issues(const TermNav& nav);   // every problem, one per line (for failure messages)

// A one-floor terminal 100 x 40 m at (0,0)-(100,40): landside north (entrance at the top wall),
// secured strip south behind a wall at y = 20 with a security lane and a one-way exit, a ground gate
// in the south wall. Used as the base of the routing scenarios.
struct Simple {
    Airport ap;
    int term = -1, gate = -1, entrance = -1, security = -1, exitDoor = -1, wall = -1;
};
Simple simpleTerminal(bool withSecurity = true, bool withExit = true, bool withBelt = true);

// The airport of TUTORIAL 2 (tut2.h), built from the same points the tutorial asks to click.
struct Tut2 {
    Airport ap;
    int term = -1;
    std::vector<int> jetStands, remoteStands, gatesF1, gatesF2;
    int groundGate = -1;
    int gateDual = -1;   // F1, at stand 3's bridge (which also reaches gatesF2[0]): domestic / international
};
Tut2 tutorial2();

// The first offer of a single-aisle jet (code C) on a domestic or an international route that this
// airport can take. -1 = none.
int jetOffer(const Sim& sim, bool intl);

}  // namespace kit
