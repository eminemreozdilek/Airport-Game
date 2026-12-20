// aircraft3d.h - parametric 3D airliners, ported from the Airliner project's plane3d.js:
// each type is built from its real dimensions (length, wingspan, fuselage width) and layout.
#pragma once
#include "raylib.h"
#include <vector>
#include "geom.h"
#include <cmath>
#include <string>

// The outline of one type, resolved from the Airliner project's shapes.js the way plane3d.js's
// params() does (see tools_dev/gen_aircraft.py). NAN = not given, the builder works it out.
struct AcShape {
    char kind;            // w jets under the wing, r jets at the tail, t two under the wing + one in the fin,
                          // p propellers, c engines buried in the wing root, d delta wing
    int n;                // engines
    bool high, T, prop, wide, modern;
    int yr;               // entry into service
    float S;              // wing area m2
    float h, nf, tf, tu, nd, tip, wz, hump0, hump1;   // fuselage (hump0 < 0: no upper-deck hump)
    float g[4], nt, wb;
    int gp, mask, eb;
    float sw, tr, dih, kink, ke, xw;                  // wing
    char wl;              // wingtip: 0 none, b blended winglet, s sharklet, c canted, f fence, r raked, x split, y scimitar, m above and below
    float wh;
    float sv, st, ht, hd, df;                         // tail
    int fins;
    float arv, lv, swv;
    const char* et;       // engine type: j slim jet pod, f high-bypass fan, m long-duct fan, c buried, tp turboprop, pr piston
    float ed, el;
    int ney;              // engine positions given (fractions of the half span), 0 = by layout
    float ey[3];
    float ex, eg, rx;
    char cs;              // centre engine: s S-duct, b straight through the fin
    float cl, pd;
    int pb;               // propeller blades
    float gc;             // landing gear
    int gw;
    char gm;
    float gt;
    int gb, gcn, td, pods, fixed;
    float fair;
    bool hasNs;           // the nose of its family (lengths from the nose tip, heights from the middle line)
    float nsTip, nsTop[5], nsBot, nsPlan, nsRad[2], nsBrow, nsChin, nsWq, nsNg, nsD1, nsXr;
    char ckS;             // flight-deck glass style
    float ckZs, ckZt, ckX2, ckHa, ckNh, ckNw, ckSl, ckSp, ckPw;
    int ckN, ckGn;
};

struct AircraftInfo {
    const char* id;
    float L, span, W;     // length, wingspan, fuselage width (metres)
    const char* layout;   // w2/w4 jets under the wing, r2 jets at the tail, p2 propellers; prefix h = high wing;
                          // suffix T = T-tail, W = winglets, H = upper-deck hump, D = full double deck
    char code;            // ICAO aerodrome code letter (A..F) by wingspan on the ground
    int seats;            // the most seats it may have (one class, tight)
    float rwy;            // runway length needed with full tanks (metres)
    float vapp;           // approach speed (m/s)
    const char* name;     // "777-300ER"
    const char* maker;
    int intro, last;      // first and last year it was sold (last 0 = still sold)
    int range;            // km
    int cruise;           // km/h
    float price;          // million $
    float burn;           // fuel kg per km
    int crew;             // on the flight deck
    char kind;            // p propeller, n narrow-body, w wide-body, s supersonic, g general aviation
    int engines;
    float gspan;          // wingspan on the ground (777-9: wingtips folded)
    const char* line;     // the model line it is a version of ("Boeing 777")
    const char* base;     // a version with an option fitted: the type it is built from, else ""
    const AcShape* shape;
};

// A cabin layout. Seats as the Airliner project works them out: the cabin holds `seats` units when
// tight, 90 % of that at standard pitch, a business seat takes 2 to 2.9 units, a first-class seat 4.
enum CabinCfg { CAB_DENSE = 0, CAB_STANDARD = 1, CAB_TWO_CLASS = 2, CAB_THREE_CLASS = 3, CAB_COUNT };
const char* cabinName(int cfg);
struct CabinSeats { int y = 0, c = 0, f = 0; int total() const { return y + c + f; } };
CabinSeats cabinSeats(const AircraftInfo* ac, int cfg);
// The runway a flight of distKm needs: the full figure only with tanks filled for the longest range.
float runwayNeed(const AircraftInfo* ac, float distKm);
// The fuel it takes on for a flight of distKm (kg): the trip, the reserves, taxi.
float fuelUplift(const AircraftInfo* ac, float distKm);
// Small types with stairs of their own in the door (no stair truck needed).
bool ownStairs(const AircraftInfo* ac);
// "BOEING 777-300ER"
const char* aircraftFullName(const AircraftInfo* ac);
std::string aircraftNiceName(const AircraftInfo* ac);   // "Boeing 777-300ER"
// In service in that year: sold by then, and not older than 25 years after the last one was sold.
bool aircraftInService(const AircraftInfo* ac, int year);

// Everything that moves on an aircraft. Angles in degrees except rot (radians CCW from +X).
struct AircraftPose {
    Vec2 pos;                      // design-map position of the fuselage middle
    float alt = 0, rot = 0, pitch = 0, roll = 0;
    float flaps = 0, spoilers = 0, reversers = 0;   // 0 = stowed .. 1 = fully out
    float propAngle = 0;           // propeller rotation (radians)
    bool gear = true;
    bool lights = false, beacon = false, strobe = false, landing = false;
};
void drawAircraftPose(const AircraftInfo* ac, const AircraftPose& p, int livery);
void liveryColours(int livery, Color& tail, Color& second);   // the paint of an airline
int aircraftTypeCount();
const AircraftInfo* aircraftType(int i);

// The room a stand must leave beside the wingtips, both sides together (metres): 3 for code A and
// B, 4.5 for code C, 7 for the bigger ones. The stand must be that much wider than the wingspan,
// and a metre longer than the aircraft.
float wingtipRoom(char code);
float standWidthNeed(const AircraftInfo* ac);
float standLengthNeed(const AircraftInfo* ac);
bool aircraftFitsStand(const AircraftInfo* ac, float standW, float standL);

// A type that fits a stand of the given code and size (nullptr when nothing fits).
const AircraftInfo* aircraftForStand(char code, float standW, float standL, int seed);
const AircraftInfo* aircraftById(const char* id);

// pos2 is the design-map position of the fuselage middle, rot is radians CCW from +X.
void drawAircraftModel(const AircraftInfo* ac, Vec2 pos2, float altitude, float rot, float pitchDeg, int livery);

// Front-left passenger door: distance ahead of the fuselage middle, sideways offset, sill height above ground.
void aircraftDoor(const AircraftInfo* ac, float& fwd, float& side, float& sill);
// The doors on the left side that stairs can use at the same time, in the order they are taken: the
// front one, the rear one, the second one ahead of the wing, one more behind it (long wide-bodies).
// Never empty. ahead = it lies ahead of the wing (a second bridge can reach it).
struct AcDoor { float fwd = 8, side = 2, sill = 3.4f; bool ahead = true; };
const std::vector<AcDoor>& aircraftDoors(const AircraftInfo* ac);

void unloadAircraftModels();
