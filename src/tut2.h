// tut2.h - the airport that the second tutorial (TUTORIAL 2: FULL AIRPORT) builds, click by click:
// two parallel runways, a contact apron with four jetway stands at a three-storey terminal, a remote
// apron with four stands reached by apron bus, and the ground service. The tutorial puts its click
// marks on these points, the tests build the same airport from them and check that it works.
//
//   F0 GROUND      landside hall (entrances, check-in) | wall with security lanes and a one-way exit |
//                  secured strip along the apron: baggage belts, the ground gate for the remote stands,
//                  an escalator up to F1
//   F1 DEPARTURES  all secured: the two domestic jetway gates, an escalator up to F2
//   F2 FLOOR 2     secured, its east half international behind a wall with two passport booths
//                  (one into the zone for departures, one out of it for arrivals): two jetway gates
// Stand 3's bridge reaches a gate on F2 (international) and one on F1 (domestic): it takes both kinds of flight.
// Arriving passengers come down the escalators to the belts on F0 and leave through the one-way exit:
// the escalators join secured zone to secured zone, the exit is on the floor that has one.
#pragma once
#include "geom.h"

namespace tut2 {

// ---- airfield
const Vec2 kRwy1[2] = {{-1200, 0}, {1200, 0}};       // south runway 09/27
const Vec2 kRwy2[2] = {{-1200, 900}, {1200, 900}};   // north runway, beyond the terminal
const Vec2 kApronA[3] = {{-160, 150}, {160, 150}, {160, 300}};   // contact apron: edge, edge, depth
const Vec2 kApronB[3] = {{360, 150}, {660, 150}, {660, 300}};    // remote apron
const float kJetX[4] = {-105, -35, 35, 105};          // jetway stands, nose north to the terminal
const float kJetY = 270;
const float kRemX[4] = {400, 470, 540, 610};          // remote stands
const float kRemY = 240;
const float kNoseDy = 28;                             // second stand click: this far north of the centre
const Vec2 kTaxilane[2] = {{-300, 190}, {610, 190}};  // along both aprons, ending where the last remote stand joins
const Vec2 kLink1[2] = {{250, 0}, {250, 190}};        // runway 1 centreline -> taxilane
const Vec2 kLink2[2] = {{-300, 900}, {-300, 190}};    // runway 2 centreline -> taxilane start, west of the terminal
const float kLaneY = 190;

// ---- terminal (outline: three clicks of a rectangle)
const Vec2 kTerm[3] = {{-160, 300}, {160, 300}, {160, 360}};
const float kTermS = 300, kTermN = 360, kTermW = -160, kTermE = 160;

// F0 GROUND
const Vec2 kSec0[3] = {{-160, 300}, {160, 300}, {160, 330}};    // the secured strip along the apron
const Vec2 kWall0[2] = {{-160, 330}, {160, 330}};
const Vec2 kEntr[2] = {{-40, 360}, {40, 360}};
const int kChkN = 12;                 // check-in desks side by side, 3 m apart, facing the entrances
const float kChkX0 = -110, kChkY = 342;
inline Vec2 chk(int i) { return {kChkX0 + 3.0f * i, kChkY}; }
const Vec2 kSecLane[4] = {{-25, 330}, {-20, 330}, {-15, 330}, {-10, 330}};   // one queue line serves all four
const Vec2 kQueue[3] = {{-17, 335}, {-17, 340}, {-50, 340}};
const Vec2 kExit = {40, 330};
const Vec2 kBelt[2] = {{60, 315}, {110, 315}};
const Vec2 kGroundGate = {145, 300};
const Vec2 kSeat0 = {145, 322};      // SEATING AREA at the ground gate
const Vec2 kEsc01 = {-60, 315};      // escalator F0 -> F1 (inside the secured strip)
// F1 DEPARTURES
const Vec2 kSec1[3] = {{-160, 300}, {160, 300}, {160, 360}};
const Vec2 kGate1[2] = {{-118, 300}, {-48, 300}};
const Vec2 kSeat1[2] = {{-100, 325}, {-30, 325}};   // SEATING AREA: 128 seats each
const Vec2 kGateDual = {22, 300};    // a domestic gate right below stand 3's international one: one bridge, two floors
const Vec2 kEsc12 = {-60, 345};      // escalator F1 -> F2
// F2
const Vec2 kSec2[3] = {{-160, 300}, {160, 300}, {160, 360}};
const Vec2 kIntl2[3] = {{0, 300}, {160, 300}, {160, 360}};
const Vec2 kBorder[2] = {{0, 300}, {0, 360}};
const Vec2 kPassIn = {0, 340};       // departures: front east, into the international zone
const Vec2 kEgateIn = {0, 347};      // ... and three automatic lanes beside it
const Vec2 kPassOut = {0, 320};      // arrivals: front west, out of it
const Vec2 kEgateOut = {0, 313};
const Vec2 kGate2[2] = {{22, 300}, {92, 300}};
const Vec2 kSeat2[2] = {{40, 325}, {110, 325}};

// ---- ground service
// the parks reach up to the service road: the vehicles drive out of them onto it
const Vec2 kParkBus[3] = {{180, 230}, {220, 230}, {220, 292}};
const Vec2 kParkFuel[3] = {{240, 230}, {280, 230}, {280, 292}};
const Vec2 kParkGse[3] = {{300, 230}, {340, 230}, {340, 292}};
const Vec2 kRoad[2] = {{165, 296}, {660, 296}};

}  // namespace tut2
