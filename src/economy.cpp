// economy.cpp - the construction prices (see economy.h).
//   Pavement by the square metre (a runway is the thickest and has lights along it; a taxi path
//   on a taxiway or apron only needs its centreline lights and markings, off them it needs its
//   pavement too), buildings by the floor area of every storey, stands and bridges by the size of
//   the aircraft they take, the equipment in the terminal by the piece. The prices are kept
//   low enough against the fees that an extension pays for itself in days of operations, not years.
#include "economy.h"
#include "landside.h"
#include <cmath>
#include <cstdio>

namespace {

const double kRunwayM2 = 32;       // per square metre of runway
const double kRunwayLightsM = 260; // per metre of runway: edge, centreline and approach lights
const double kTaxiwayM2 = 22;      // a taxiway area
const double kApronM2 = 16;        // an apron
const double kTaxiLightsM = 70;    // per metre of taxi path: centreline lights, signs and markings
const double kRoadM2 = 8;          // a service road
const double kParkM2 = 9;          // a vehicle park
const double kDepotTank = 380000;  // a fuel storage tank with its pumps
const double kShellM2 = 190;       // per square metre of terminal floor (every storey)
const double kWallM = 220;         // per metre of interior wall
const double kBeltM = 1600;        // per metre of baggage conveyor
const double kTowerBase = 900000;  // an ATC tower: the building and the cab ...
const double kTowerM = 30000;      // ... and per metre of height

// The size of what a stand takes, against a stand for code C.
double codeFactor(char c) {
    switch (c) {
        case 'A': return 0.45;
        case 'B': return 0.65;
        case 'C': return 1.0;
        case 'D': return 1.45;
        case 'E': return 1.8;
        default: return 2.2;
    }
}

double polyM2(const std::vector<Vec2>& p) { return p.size() >= 3 ? fabs(polyArea(p)) : 0.0; }

bool paved(const Airport& ap, Vec2 p) {
    for (auto& t : ap.taxiways) if (insideOrOn(p, t.pts, 1.0f)) return true;
    for (auto& a : ap.aprons) if (insideOrOn(p, a.pts, 1.0f)) return true;
    for (auto& r : ap.runways) if (distPointSeg(p, r.a, r.b) <= r.width * 0.5f + 1.0f) return true;
    return false;
}

// A taxi path: its lights and markings, and the pavement of the part that does not lie on a
// taxiway, an apron or a runway already.
double pathPrice(const Airport& ap, const TaxiPath& p) {
    double total = 0;
    for (size_t i = 0; i + 1 < p.pts.size(); i++) {
        Vec2 a = p.pts[i], b = p.pts[i + 1];
        float L = dist(a, b);
        int n = std::max(1, (int)std::ceil(L / 10.0f));
        int bare = 0;
        for (int k = 0; k < n; k++) if (!paved(ap, lerp(a, b, (k + 0.5f) / n))) bare++;
        total += L * kTaxiLightsM + (double)L * p.width * kTaxiwayM2 * bare / n;
    }
    return total;
}

double lineLength(const std::vector<Vec2>& pts) {
    double L = 0;
    for (size_t i = 0; i + 1 < pts.size(); i++) L += dist(pts[i], pts[i + 1]);
    return L;
}

double interiorPrice(const PolyArea& t) {
    double s = 0;
    for (auto& f : t.floors) {
        for (auto& it : f.items) s += itemPrice(it);
        for (auto& w : f.walls) {
            if (w.kind == WK_WALL) s += lineLength(w.pts) * kWallM;
            else if (w.kind == WK_CONVEYOR) s += lineLength(w.pts) * kBeltM;
        }
    }
    // an airside connector: the tunnel (or the people-mover track) to the nearest station of
    // another terminal is paid half by each end
    return s;
}

}  // namespace

const char* costCatName(int c) {
    static const char* const n[CC_COUNT] = {"RUNWAYS", "TAXIWAYS AND TAXI PATHS", "APRONS", "STANDS", "PASSENGER BRIDGES", "TERMINAL BUILDINGS",
                                            "TERMINAL INTERIOR", "SERVICE ROADS", "VEHICLE PARKS", "FUEL DEPOTS", "ATC TOWERS", "CAR PARKS AND STATIONS"};
    return c >= 0 && c < CC_COUNT ? n[c] : "?";
}

double runwayPrice(const Runway& r) { return r.length() * r.width * kRunwayM2 + r.length() * kRunwayLightsM; }

double standPrice(const Stand& s) {
    if (s.use == 1) return 30000 + s.width * s.length * 4.0;   // general aviation: markings, tie-downs, power
    double base = s.boarding == Boarding::Bus ? 40000 : 65000;   // markings, ground power, water; a contact stand its walkway too
    return base * codeFactor(s.code);
}

double bridgePrice(const Stand& s) {
    if (s.boarding != Boarding::Jetway || s.use == 1) return 0;
    double one = 420000 * (0.6 + 0.4 * codeFactor(s.code));
    // a second gate on another floor: a second level of bridge; a double bridge: a second tunnel and cab
    return one + (s.gate2Id >= 0 ? one * 0.6 : 0) + (s.bridges == 2 ? one * 0.7 : 0);
}

double itemPrice(const TermItem& it) {
    switch (it.type) {
        case ItemType::Entrance: return 25000;
        case ItemType::CheckIn: return 14000;
        case ItemType::TicketDesk: return 9000;
        case ItemType::Kiosk: return 9000;
        case ItemType::BagDrop: return 22000;
        case ItemType::BagWrap: return 6000;
        case ItemType::Security: return 160000;   // the X-ray machine, the walk-through arch, the lane
        case ItemType::Passport: return 30000;
        case ItemType::EGate: return 45000;
        case ItemType::Customs: return 40000;
        case ItemType::Gate: return 30000;
        case ItemType::BusGate: return 45000;
        case ItemType::GateDesk: return 8000;
        case ItemType::Baggage: return 140000;    // a reclaim belt
        case ItemType::BagSort: return 220000;
        case ItemType::Oversize: return 25000;
        case ItemType::Stairs: return 30000;
        case ItemType::Escalator: return 170000;
        case ItemType::Elevator: return 130000;
        case ItemType::MovingWalk: return 2600.0 * (it.len > 0 ? it.len : 24.0f) * (it.staff == 2 ? 1.7 : 1.0);
        case ItemType::Connector: return 650000;  // the station (and its half of the link)
        case ItemType::Seats: return 1200;
        case ItemType::SeatBlock: return 6000;
        case ItemType::Sofa: return 2500;
        case ItemType::Table: return 800;
        case ItemType::FIDS: return 6000;
        case ItemType::InfoDesk: return 7000;
        case ItemType::Charging: return 2500;
        case ItemType::Water: return 1500;
        case ItemType::Door: case ItemType::ExitDoor: return 4000;
        case ItemType::Planter: case ItemType::Bin: return 400;
        case ItemType::Vending: case ItemType::ATM: return 0;   // the operator brings it
        case ItemType::Shop: case ItemType::Cafe: case ItemType::Restaurant: case ItemType::Bar: case ItemType::DutyFree:
        case ItemType::Pharmacy: case ItemType::Exchange: case ItemType::CarRental: return 0;   // the tenant fits it out
        default: return 5000;
    }
}

double landsidePrice(const PolyArea& p) {
    const double m2 = polyM2(p.pts);
    switch (p.kind) {
        case FK_CARPARK: return m2 * 45;                                  // asphalt, lamps, barriers, pay machines
        case FK_GARAGE: return m2 * (60 + 210.0 * garageLevels(p));
        case FK_BUS: return m2 * 60 + 70000.0 * landLayout(p).bays.size();  // a shelter and a display for every stop
        case FK_METRO: return 6500000 + m2 * 400;                         // the tunnel station below
        case FK_TRAIN: return 5500000 + m2 * 320 + 2500000.0 * landLayout(p).tracks.size();
        case FK_TAXI: return m2 * 70;
        default: return 0;
    }
}

double terminalShellPrice(const PolyArea& t) {
    double m2 = polyM2(t.pts);   // every floor by its own size
    for (size_t fi = 1; fi < t.floors.size(); fi++) m2 += floorArea(t, (int)fi);
    return m2 * kShellM2;
}

BuildCost airportCost(const Airport& ap) {
    BuildCost c;
    for (auto& r : ap.runways) c.v[CC_RUNWAY] += runwayPrice(r);
    for (auto& t : ap.taxiways) c.v[CC_TAXI] += polyM2(t.pts) * kTaxiwayM2;
    for (auto& p : ap.paths) c.v[CC_TAXI] += pathPrice(ap, p);
    for (auto& a : ap.aprons) c.v[CC_APRON] += polyM2(a.pts) * kApronM2;
    for (auto& s : ap.stands) { c.v[CC_STANDS] += standPrice(s); c.v[CC_BRIDGES] += bridgePrice(s); }
    for (auto& t : ap.terminals) { c.v[CC_TERMINAL] += terminalShellPrice(t); c.v[CC_INTERIOR] += interiorPrice(t); }
    for (auto& r : ap.roads) c.v[CC_ROADS] += lineLength(r.pts) * r.width * kRoadM2;
    for (auto& v : ap.vparks) {
        if (isDepot(v.kind)) c.v[CC_DEPOT] += polyM2(v.pts) * kParkM2 + depotTanks(v.pts) * kDepotTank;
        else c.v[CC_VPARKS] += polyM2(v.pts) * kParkM2;
    }
    for (auto& p : ap.freezones) c.v[CC_LANDSIDE] += landsidePrice(p);
    for (auto& t : ap.towers) c.v[CC_TOWER] += kTowerBase + kTowerM * t.height;
    return c;
}

double entityPrice(const Airport& ap, EntType t, int id) {
    switch (t) {
        case EntType::Runway: if (const Runway* r = ap.findRunway(id)) return runwayPrice(*r); break;
        case EntType::TaxiPath: if (const TaxiPath* p = ap.findPath(id)) return pathPrice(ap, *p); break;
        case EntType::Road: if (const TaxiPath* p = ap.findRoad(id)) return lineLength(p->pts) * p->width * kRoadM2; break;
        case EntType::Stand: if (const Stand* s = ap.findStand(id)) return standPrice(*s) + bridgePrice(*s); break;
        case EntType::Taxiway: if (const PolyArea* p = ap.findPoly(t, id)) return polyM2(p->pts) * kTaxiwayM2; break;
        case EntType::Apron: if (const PolyArea* p = ap.findPoly(t, id)) return polyM2(p->pts) * kApronM2; break;
        case EntType::Terminal: if (const PolyArea* p = ap.findPoly(t, id)) return terminalShellPrice(*p) + interiorPrice(*p); break;
        case EntType::VehiclePark:
            if (const PolyArea* p = ap.findPoly(t, id)) return polyM2(p->pts) * kParkM2 + (isDepot(p->kind) ? depotTanks(p->pts) * kDepotTank : 0.0);
            break;
        case EntType::FreeZone: if (const PolyArea* p = ap.findPoly(t, id)) return landsidePrice(*p); break;
        case EntType::Tower: if (const PolyArea* p = ap.findPoly(t, id)) return kTowerBase + kTowerM * p->height; break;
        default: break;
    }
    return 0;
}

double budgetAmount(int kind) {
    switch (kind) {
        case BUDGET_SMALL: return 25e6;
        case BUDGET_STANDARD: return 60e6;
        case BUDGET_LARGE: return 150e6;
        default: return 1e9;
    }
}

const char* budgetName(int kind) {
    switch (kind) {
        case BUDGET_SMALL: return "SMALL BUDGET";
        case BUDGET_STANDARD: return "STANDARD BUDGET";
        case BUDGET_LARGE: return "LARGE BUDGET";
        default: return "SANDBOX";
    }
}

const char* budgetHint(int kind) {
    switch (kind) {
        case BUDGET_SMALL: return "25 M: one runway, a small terminal, a few stands - then grow from the fees";
        case BUDGET_STANDARD: return "60 M: a runway, a terminal with bridges and a dozen stands";
        case BUDGET_LARGE: return "150 M: two runways and a big terminal from the start";
        default: return "money never runs out: build anything, the books still show what it would cost";
    }
}

std::string moneyText(double v) {
    char b[48];
    double a = fabs(v);
    const char* s = v < -0.5 ? "-" : "";
    if (a >= 1e9) snprintf(b, sizeof b, "%s%.2f BN", s, a / 1e9);
    else if (a >= 1e6) snprintf(b, sizeof b, "%s%.2f M", s, a / 1e6);
    else if (a >= 1e4) snprintf(b, sizeof b, "%s%.0f K", s, a / 1e3);
    else snprintf(b, sizeof b, "%s%.0f", s, a);
    return b;
}
