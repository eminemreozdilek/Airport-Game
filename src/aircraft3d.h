// aircraft3d.h - parametric 3D airliners, ported from the Airliner project's plane3d.js:
// each type is built from its real dimensions (length, wingspan, fuselage width) and layout.
#pragma once
#include "raylib.h"
#include "geom.h"

struct AircraftInfo {
    const char* id;
    float L, span, W;     // length, wingspan, fuselage width (metres)
    const char* layout;   // w2/w4 jets under the wing, r2 jets at the tail, p2 propellers; prefix h = high wing;
                          // suffix T = T-tail, W = winglets, H = upper-deck hump, D = full double deck
    char code;            // ICAO aerodrome code letter (A..F) by wingspan
    int seats;            // passengers when full
    float rwy;            // runway length needed (metres)
    float vapp;           // approach speed (m/s)
};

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
int aircraftTypeCount();
const AircraftInfo* aircraftType(int i);

// A type that fits a stand of the given code and size (nullptr when nothing fits).
const AircraftInfo* aircraftForStand(char code, float standW, float standL, int seed);
const AircraftInfo* aircraftById(const char* id);

// pos2 is the design-map position of the fuselage middle, rot is radians CCW from +X.
void drawAircraftModel(const AircraftInfo* ac, Vec2 pos2, float altitude, float rot, float pitchDeg, int livery);

// Front-left passenger door: distance ahead of the fuselage middle, sideways offset, sill height above ground.
void aircraftDoor(const AircraftInfo* ac, float& fwd, float& side, float& sill);

void unloadAircraftModels();
