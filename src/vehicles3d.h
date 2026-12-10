// vehicles3d.h - detailed models of the ground service vehicles and the fuel depot.
#pragma once
#include "geom.h"
#include <vector>

// How a vehicle looks right now.
struct VehState {
    bool beacon = false;   // the amber beacon flashes (the vehicle is at work)
    bool lights = false;   // head and tail lamps on
    bool brake = false;    // brake lamps on (standing still at work)
    float steer = 0;       // front wheel angle, radians, + = left
    float roll = 0;        // distance driven in metres (wheel spin)
    bool driver = true;    // somebody sits in the cab
    unsigned seed = 0;     // small variations: fleet number, bag colours, dirt
    float camDist = 0;     // distance from the camera in metres (0 = unknown: full detail)
};

// Mobile passenger stairs. door = the aircraft door on the map, away = unit vector pointing away from the fuselage, sill = door height.
void drawStairTruck3D(Vec2 door, Vec2 away, float sill, const VehState& st);
// The same truck driving or parked with the stairs lowered for travel: c = its centre, rot = heading.
void drawStairTruckDriving3D(Vec2 c, float rot, const VehState& st);
// Low-floor apron bus (about 12.5 m long, 2.7 m wide - wide airport bus), aboard = passengers inside (0..40), doorsOpen = its doors on the right side are open.
void drawApronBus3D(Vec2 c, float rot, int aboard, bool doorsOpen, const VehState& st);
// Refueller (tank truck, about 9.6 m). fill 0..1 = how full its tank is, pumping = hose deck open / pump running.
void drawFuelTruck3D(Vec2 c, float rot, float fill, bool pumping, const VehState& st);
// Conventional pushback tractor (low, heavy, about 5 m x 2.4 m).
void drawPushbackTug3D(Vec2 c, float rot, const VehState& st);
// Baggage tractor (small, about 3.2 m) and its carts (3.0 m, load 0..1 = how many bags lie on it).
void drawBaggageTractor3D(Vec2 c, float rot, const VehState& st);
void drawBaggageCart3D(Vec2 c, float rot, float load, const VehState& st);
// The fuel farm: upright storage tanks inside a low bund wall, a pump house, a loading bay with a canopy for one truck, pipes, a fence. outline = the area on the map, fill 0..1 = how full the tanks are (shown by a level gauge on each tank).
void drawFuelDepot3D(const std::vector<Vec2>& outline, float fill, unsigned seed);
// The driver / seated figure is drawn by the main scene file: vehicles3d.cpp calls this.
void vehSeatedFigure(Vec2 p, float base, float rot, unsigned seed);
