// landside.h - how passengers get to the airport and away from it. A free zone can be a car park, a
// multi-storey garage, a bus station, a metro station, a railway station or a taxi rank. Each has
// places for its vehicles, places where people wait, a timetable, and a way on foot to the entrance
// doors of the terminals - worked out here from the design, around everything that is in the way.
// What nobody built a place for comes by car and is set down at the kerb in front of the door.
#pragma once
#include "airport.h"
#include <string>
#include <vector>

enum FreeKind { FK_PLAIN = 0, FK_CARPARK, FK_GARAGE, FK_BUS, FK_METRO, FK_TRAIN, FK_TAXI, FK_KINDS };
struct FreeKindDef {
    const char* name;      // "BUS STATION"
    const char* sign;      // on the map
    const char* prefix;    // of its name in a design: BUS1
    const char* help;      // one line for the editor
    float minL, minW;      // the least it needs (metres)
    float w0, l0;          // a good size to begin with
};
const FreeKindDef& freeKind(int kind);
inline bool landStation(int kind) { return kind == FK_BUS || kind == FK_METRO || kind == FK_TRAIN; }
inline bool landCars(int kind) { return kind == FK_CARPARK || kind == FK_GARAGE; }
constexpr float kGarageLevel = 3.0f;   // metres a level of a garage is high
constexpr int kGarageMax = 8;          // levels at most
int garageLevels(const PolyArea& p);

struct LandSpot { Vec2 pos; float rot = 0; };
// What lies inside one facility.
struct LandLayout {
    bool ok = false;               // big enough for what it is
    std::string problem;           // ... else what is missing
    Vec2 c, ax;                    // middle, direction of the long side
    float L = 0, W = 0;            // its size along and across
    std::vector<LandSpot> bays;    // cars (of one level), taxis, or the places where the buses stop
    std::vector<LandSpot> tracks;  // railway: the middle of each track
    std::vector<LandSpot> wait;    // where people stand and wait
    LandSpot hall;                 // metro: the entrance building; station building of the railway
    int levels = 1;
    int cars = 0;                  // cars it holds
    float perHour = 0;             // people it takes an hour, each way
    float period = 0, dwell = 0;   // seconds between two departures (of one stop / track), and how long it stands
    int lanes() const { return (int)(bays.empty() ? tracks.size() : bays.size()); }
};
const LandLayout& landLayout(const PolyArea& p);

// The way on foot from a door of a terminal to the facility: outdoors all the way. pts[0] = in front of
// the door, the last one = the edge of the facility.
struct LandWay { int term = -1, item = -1; std::vector<Vec2> pts; float len = 0; };
struct LandPlace {
    int index = -1, id = 0, kind = FK_PLAIN;
    std::string name;
    const LandLayout* lay = nullptr;
    std::vector<LandWay> ways;
    std::string problem;           // why nobody uses it and what to do, "" = fine
    float nearest() const { float d = 1e9f; for (auto& w : ways) if (w.len < d) d = w.len; return d; }
};
struct LandPlan { unsigned key = 0; std::vector<LandPlace> places; };
constexpr float kLandWalk = 650;       // the longest way on foot that somebody takes
// Of the whole airport; worked out again when something that matters has changed.
const LandPlan& landPlan(const Airport& ap);

// The timetable. Stop `lane` of a station: the last arrival at or before t, and the next departure after t.
double landArrival(const LandLayout& l, int id, int lane, double t);
double landDeparture(const LandLayout& l, int id, int lane, double t);
