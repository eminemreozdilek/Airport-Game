// sim_market.cpp - the aircraft market and what every type asks of the airport.
//   Every airliner type that is in service in the chosen year is offered by an airline whose
//   business it suits: the type, a cabin layout, a route, so many rotations a day.
//   A type can only come when the airport has what it needs: a stand wide and long enough, taxi
//   paths and a runway wide enough for its code letter, a runway long enough for the route, and -
//   on a long route - fuel.
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

unsigned hashStr(const char* s) {
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return h;
}
float hash01(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (x & 0xffffff) / 16777216.0f;
}

// The airlines. The first eight are those of the first version (their contracts keep their names
// in the save files); the others came with the bigger market. livery = the paint scheme.
const Airline kAirlines[kAirlineCount] = {
    {"BLUEWING", "BW", 0, CR_FULL}, {"REDLINE AIR", "RL", 1, CR_FULL}, {"ORANGE JET", "OJ", 2, CR_LOWCOST}, {"EMERALD", "EM", 3, CR_REGIONAL},
    {"VIOLET AIR", "VA", 4, CR_LONGHAUL}, {"NORDSTAR", "NS", 5, CR_REGIONAL}, {"TEALSKY", "TS", 6, CR_FULL}, {"SUNWAYS", "SW", 7, CR_LEISURE},
    {"CRESTLINE", "CR", 8, CR_FULL}, {"HALCYON AIR", "HA", 9, CR_FULL}, {"NORTHGATE", "NG", 10, CR_FULL}, {"AZURA", "AZ", 11, CR_FULL},
    {"KESTREL AIRWAYS", "KE", 12, CR_FULL}, {"PALADIN AIR", "PD", 13, CR_FULL}, {"SOLANDER", "SO", 14, CR_FULL}, {"VANTAGE AIR", "VG", 15, CR_FULL},
    {"ZIPJET", "ZJ", 16, CR_LOWCOST}, {"PENNYWING", "PW", 17, CR_LOWCOST}, {"SKYHOP", "SH", 18, CR_LOWCOST}, {"THRIFTAIR", "TA", 19, CR_LOWCOST},
    {"FLYMINT", "FM", 20, CR_LOWCOST}, {"QUICKFARE", "QK", 21, CR_LOWCOST}, {"COINJET", "CJ", 22, CR_LOWCOST}, {"HOPSCOTCH AIR", "HS", 23, CR_LOWCOST},
    {"ISLANDER LINK", "IL", 24, CR_REGIONAL}, {"VALLEY AIR", "VL", 25, CR_REGIONAL}, {"COASTAL CONNECT", "CC", 26, CR_REGIONAL}, {"HIGHLAND HOP", "HH", 27, CR_REGIONAL},
    {"RIVERLINE", "RV", 28, CR_REGIONAL}, {"PINECREST AIR", "PC", 29, CR_REGIONAL}, {"FJORD AIR", "FJ", 30, CR_REGIONAL}, {"PRAIRIE WINGS", "PR", 31, CR_REGIONAL},
    {"GLOBAL HORIZON", "GH", 32, CR_LONGHAUL}, {"EQUATOR AIRWAYS", "EQ", 33, CR_LONGHAUL}, {"CONTINENTA", "CT", 34, CR_LONGHAUL}, {"PACIFIC CROWN", "PK", 35, CR_LONGHAUL},
    {"SILK ROUTE AIR", "SR", 36, CR_LONGHAUL}, {"POLARIS INTERNATIONAL", "PI", 37, CR_LONGHAUL}, {"ATLAS ORIENT", "AO", 38, CR_LONGHAUL}, {"SOUTHWIND INTL", "SI", 39, CR_LONGHAUL},
    {"SUNCHASER", "SC", 40, CR_LEISURE}, {"HOLIDAYJET", "HJ", 41, CR_LEISURE}, {"CORAL AIR", "CA", 42, CR_LEISURE}, {"PALM BREEZE", "PB", 43, CR_LEISURE},
    {"RIVIERA AIR", "RA", 44, CR_LEISURE}, {"TROPICANA AIR", "TR", 45, CR_LEISURE}, {"SNOWLINE CHARTER", "SN", 46, CR_LEISURE}, {"MEDITERRA", "MD", 47, CR_LEISURE},
};

// Destinations. The first twelve of each list are those of the first version.
const char* const kNear[] = {"NORTHBAY", "PORT ALDER", "EASTHAVEN", "LAKEVIEW", "SILVERTON", "WESTMOOR", "HARBOUR CITY", "REDCLIFF",
                             "STONEBRIDGE", "GREENVALE", "KINGSFORD", "MILLBROOK", "ASHFORD BAY", "BRIGHTWATER", "CEDAR FALLS", "DUNMORE",
                             "ELMSWORTH", "FAIRHAVEN", "GLENROCK", "HOLLOWAY", "IRONGATE", "JUNIPER", "KILBRIDE", "LONGMEAD"};
const char* const kMid[] = {"LONDON", "PARIS", "ROME", "MADRID", "ATHENS", "ISTANBUL", "CAIRO", "VIENNA", "BERLIN", "LISBON",
                            "OSLO", "DUBLIN", "AMSTERDAM", "BRUSSELS", "ZURICH", "MUNICH", "MILAN", "PRAGUE", "WARSAW", "BUDAPEST",
                            "COPENHAGEN", "STOCKHOLM", "HELSINKI", "BARCELONA", "NICE", "TEL AVIV", "BEIRUT", "TUNIS", "CASABLANCA", "KYIV"};
const char* const kFar[] = {"NEW YORK", "TOKYO", "SINGAPORE", "DUBAI", "LOS ANGELES", "SAO PAULO", "JOHANNESBURG", "SYDNEY",
                            "BEIJING", "DELHI", "TORONTO", "MEXICO CITY", "CHICAGO", "MIAMI", "BOSTON", "SAN FRANCISCO",
                            "BANGKOK", "HONG KONG", "SEOUL", "SHANGHAI", "MUMBAI", "DOHA", "NAIROBI", "LAGOS",
                            "BUENOS AIRES", "LIMA", "BOGOTA", "PERTH", "AUCKLAND", "KUALA LUMPUR"};
const int kNearN = (int)(sizeof kNear / sizeof kNear[0]), kMidN = (int)(sizeof kMid / sizeof kMid[0]), kFarN = (int)(sizeof kFar / sizeof kFar[0]);

int round5(float v) { return (int)std::lround(v / 5.0f) * 5; }

const float kLoad = 0.86f;   // the share of the seats that is usually sold

}  // namespace

float taxiWidthNeed(char code) {
    switch (code) {
        case 'A': return 7.5f;
        case 'B': return 10.5f;
        case 'C': return 15.0f;
        case 'D': return 18.0f;
        case 'E': return 23.0f;
        default: return 25.0f;
    }
}

float runwayWidthNeed(char code) {
    switch (code) {
        case 'A': return 18.0f;
        case 'B': return 23.0f;
        case 'C': return 30.0f;
        default: return 45.0f;
    }
}

// ---------------------------------------------------------------- the offers

const Airline& Sim::airline(int i) { return kAirlines[((i % kAirlineCount) + kAirlineCount) % kAirlineCount]; }

const char* carrierName(int kind) {
    static const char* const n[CR_KINDS] = {"FULL SERVICE", "LOW-COST", "REGIONAL", "LONG-HAUL", "LEISURE"};
    return kind >= 0 && kind < CR_KINDS ? n[kind] : "?";
}

// Every type in service is offered first by the airline whose business it suits best (and the
// popular ones by a second one): these are the offers of the first version, with the same names.
// Then the other airlines of the kinds that fly such a type add their own routes with it - each its
// own cabin, route, frequency and times - so the market holds about ten times as many offers.
void Sim::buildMarket() {
    std::vector<Offer> old = std::move(offers);
    offers.clear();
    // extra = a route of the bigger market (its own key, destinations from the whole lists)
    auto add = [&](const AircraftInfo* ac, int airline, unsigned h, bool extra) {
        int carrier = kAirlines[airline].kind;
        bool wide = ac->kind == 'w', prop = ac->kind == 'p', sst = ac->kind == 's';
        bool rj = ac->kind == 'n' && ac->seats <= 130;
        bool narrow = ac->kind == 'n' && !rj;
        Offer o;
        o.airline = airline;
        o.type = ac->id;
        // the cabin
        switch (carrier) {
            case CR_FULL: o.cabin = wide ? ((h >> 3) & 1 ? CAB_THREE_CLASS : CAB_TWO_CLASS) : narrow ? CAB_TWO_CLASS : CAB_STANDARD; break;
            case CR_LOWCOST: o.cabin = CAB_DENSE; break;
            case CR_REGIONAL: o.cabin = rj && ac->seats >= 70 && (h >> 4) % 3 == 0 ? CAB_TWO_CLASS : CAB_STANDARD; break;
            case CR_LONGHAUL: o.cabin = wide || sst ? CAB_THREE_CLASS : CAB_TWO_CLASS; break;
            default: o.cabin = wide ? CAB_STANDARD : CAB_DENSE; break;
        }
        if (sst) o.cabin = CAB_STANDARD;
        // the stand it asks for
        bool own = ownStairs(ac);
        switch (carrier) {
            case CR_FULL: o.want = own ? SC_CONTACT : SC_JETWAY; break;
            case CR_LOWCOST: o.want = SC_REMOTE; break;
            case CR_REGIONAL: o.want = prop ? (ac->seats <= 50 ? SC_REMOTE : SC_CONTACT) : own ? SC_CONTACT : (h >> 5) % 3 == 0 ? SC_JETWAY : SC_CONTACT; break;
            case CR_LONGHAUL: o.want = SC_JETWAY; break;
            default: o.want = wide ? ((h >> 5) & 1 ? SC_JETWAY : SC_CONTACT) : ((h >> 5) & 1 ? SC_REMOTE : SC_CONTACT); break;
        }
        o.needJetway = o.want == SC_JETWAY;
        // the route
        float u = (float)((h >> 8) & 1023) / 1024.0f, d;
        if (sst) d = ac->range * 0.9f;
        else if (prop) d = 200 + u * 500;
        else if (rj) d = 400 + u * 1300;
        else if (narrow) d = carrier == CR_LOWCOST ? 500 + u * 1900 : 600 + u * 2600;
        else d = (float)ac->range * (carrier == CR_LONGHAUL ? 0.60f + 0.30f * u : 0.45f + 0.40f * u);
        d = std::min(d, (float)ac->range * 0.85f);
        o.distKm = std::max(100, (int)std::lround(d / 50.0f) * 50);
        int k = (int)((h >> 18) & 15);
        o.intl = wide || sst || o.distKm > 1800 ||
                 (carrier == CR_REGIONAL ? k % 5 == 0 : carrier == CR_FULL ? k % 3 == 0 : k % 2 == 0);
        unsigned di = h >> 20;
        if (extra) o.dest = o.intl ? (o.distKm > 4000 ? kFar[di % kFarN] : kMid[di % kMidN]) : kNear[di % kNearN];
        else o.dest = o.intl ? (o.distKm > 4000 ? kFar : kMid)[di % 12] : kNear[di % 12];
        // how often, and how long it stays
        int pax = cabinSeats(ac, o.cabin).total();
        int r = (int)((h >> 12) & 63);
        if (sst) o.perDay = 1;
        else if (prop) o.perDay = 4 + r % 4;
        else if (rj) o.perDay = 3 + r % 4;
        else if (narrow) o.perDay = carrier == CR_LOWCOST ? 4 + r % 4 : 3 + r % 4;
        else o.perDay = ac->seats >= 500 ? 1 + r % 2 : ac->seats > 320 ? 1 + r % 3 : 2 + r % 3;
        if (extra && o.perDay > 2 && (h >> 27) % 3 == 0) o.perDay -= 1 + (int)((h >> 29) % 2);   // a second route is often flown less
        float stay = wide || sst ? std::min(180.0f, 55 + pax * 0.22f) : std::max(25.0f, 22 + pax * 0.16f - (carrier == CR_LOWCOST ? 5 : 0));
        if (o.want == SC_REMOTE) stay += pax * 0.10f;   // by bus, forty at a time, takes longer
        o.stayMin = round5(stay);
        int a = (int)((h >> 24) & 255);
        if (o.perDay == 1) o.firstMin = o.lastMin = 480 + (a * 7) % 600;
        else if (wide) { o.firstMin = 420 + a % 160; o.lastMin = 1100 + (a * 3) % 200; }
        else { o.firstMin = 340 + a % 80; o.lastMin = 1230 + (a * 3) % 170; }
        // what fees it will stand: a low-cost airline the least, a long-haul one the most
        static const float tariff[CR_KINDS] = {1.45f, 1.10f, 1.25f, 1.60f, 1.20f};
        o.maxTariff = tariff[carrier] + 0.35f * hash01(h ^ 0x5bd1e995u);
        static const char* const cab[] = {"D", "S", "2", "3"};
        o.key = std::string(kAirlines[airline].code) + "-" + ac->id + "-" + cab[std::max(0, std::min(3, o.cabin))];
        if (extra) {
            std::string base = o.key;
            for (int n = 2; offerKeys_.count(o.key); n++) o.key = base + "-" + std::to_string(n);
        } else if (offerKeys_.count(o.key)) return;
        offerKeys_.insert(o.key);
        offers.push_back(o);
    };
    offerKeys_.clear();
    std::vector<const AircraftInfo*> types;
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* ac = aircraftType(i);
        if (ac->kind == 'g' || !aircraftInService(ac, year)) continue;
        types.push_back(ac);
        unsigned h = hashStr(ac->id);
        bool airbus = !strcmp(ac->maker, "Airbus"), boeing = !strcmp(ac->maker, "Boeing");
        bool rj = ac->kind == 'n' && ac->seats <= 130;
        int first;
        if (ac->kind == 'p') first = h & 1 ? 3 : 5;
        else if (ac->kind == 's') first = 4;
        else if (rj) { static const int c[] = {3, 5, 6}; first = c[h % 3]; }
        else if (ac->kind == 'n') {
            static const int ca[] = {0, 2, 0, 7}, cb[] = {1, 2, 1, 7}, co[] = {6, 7, 6, 0};
            first = (airbus ? ca : boeing ? cb : co)[h % 4];
        } else {
            static const int ca[] = {0, 4, 6}, cb[] = {1, 4, 7}, co[] = {6, 4, 7};
            first = (airbus ? ca : boeing ? cb : co)[h % 3];
        }
        add(ac, first, h, false);
        // the popular types are flown by a second airline of another kind, with another cabin
        if (ac->base[0] || rj || ac->kind == 'p' || ac->kind == 's' || (h >> 7) % 5 >= 2) continue;
        int second;
        if (ac->kind == 'n') second = kAirlines[first].kind == CR_FULL ? 2 : airbus ? 0 : boeing ? 1 : 6;
        else second = first == 4 ? 7 : 4;
        add(ac, second, h * 2654435761u + 977u, false);
    }
    // the bigger market: every airline of a kind that flies such an aircraft may take it on a route
    // of its own (and some on two)
    for (const AircraftInfo* ac : types) {
        bool rj = ac->kind == 'n' && ac->seats <= 130;
        float take[CR_KINDS] = {};
        switch (ac->kind) {
            case 'p': take[CR_REGIONAL] = 0.60f; take[CR_LEISURE] = ac->seats >= 40 ? 0.15f : 0; take[CR_FULL] = ac->seats >= 50 ? 0.12f : 0; break;
            case 's': take[CR_LONGHAUL] = 0.40f; take[CR_FULL] = 0.25f; break;
            case 'w': take[CR_LONGHAUL] = 0.60f; take[CR_FULL] = 0.40f; take[CR_LEISURE] = ac->seats <= 350 ? 0.30f : 0.10f; break;
            default:
                if (rj) { take[CR_REGIONAL] = 0.50f; take[CR_FULL] = 0.30f; take[CR_LONGHAUL] = 0.10f; take[CR_LEISURE] = 0.08f; }
                else { take[CR_FULL] = 0.45f; take[CR_LOWCOST] = 0.50f; take[CR_LEISURE] = 0.45f; take[CR_LONGHAUL] = 0.20f; take[CR_REGIONAL] = ac->seats <= 180 ? 0.10f : 0; }
        }
        float variant = ac->base[0] ? 0.5f : 1.0f;   // a version with an option fitted is flown by fewer
        unsigned ht = hashStr(ac->id);
        for (int al = 0; al < kAirlineCount; al++) {
            unsigned h = ht * 2246822519u + (unsigned)al * 3266489917u + 374761393u;
            if (hash01(h) >= take[kAirlines[al].kind] * variant) continue;
            int routes = 1 + ((h >> 9) % 3 == 0 ? 1 : 0);
            for (int r = 0; r < routes; r++) add(ac, al, h * 668265263u + (unsigned)r * 2654435761u + 12345u, true);
        }
    }
    std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.airline < b.airline; });
    // flight numbers: every airline counts its own offers
    int seq[kAirlineCount] = {};
    for (auto& o : offers) o.num = 100 + 10 * seq[o.airline]++;
    for (auto& o : offers)
        for (auto& p : old)
            if (p.key == o.key) { o.active = p.active; o.shift = p.shift; }
    offerCache_.clear();
    planVer_++;
}

int Sim::offerByKey(const std::string& key) const {
    for (size_t i = 0; i < offers.size(); i++) if (offers[i].key == key) return (int)i;
    return -1;
}

// Another year: other types are flown. Signed contracts whose type is still in service stay signed.
void Sim::setYear(int y) {
    y = std::max(1950, std::min(2035, y));
    if (y == year) return;
    std::vector<std::string> keys(flights.size());
    for (size_t i = 0; i < flights.size(); i++) if (flights[i].offer >= 0) keys[i] = offers[flights[i].offer].key;
    year = y;
    buildMarket();
    for (size_t i = 0; i < flights.size(); i++) if (flights[i].offer >= 0) flights[i].offer = offerByKey(keys[i]);
    // a flight whose contract is gone and that has not called in yet does not come
    flights.erase(std::remove_if(flights.begin(), flights.end(), [](const Flight& f) { return f.ph == Phase::Scheduled && f.airline >= 0 && f.offer < 0; }), flights.end());
    if (ap && opened) planFlights(now + 420);
    saveState();
}

int Sim::offerPax(int i) const {
    const Offer& o = offers[i];
    const AircraftInfo* ac = aircraftById(o.type);
    return ac ? std::max(1, (int)std::lround(cabinSeats(ac, o.cabin).total() * kLoad)) : 0;
}

// Passengers, fuel and runway of one flight. The cabin is never quite full, and never the same twice.
void Sim::flightNumbers(Flight& f) const {
    if (!f.ac) return;
    unsigned h = (unsigned)f.id * 2654435761u + hashStr(f.call.c_str());
    bool depot = !depots_.empty();
    if (f.offer >= 0) {
        const Offer& o = offers[f.offer];
        int seats = cabinSeats(f.ac, o.cabin).total();
        f.cabin = o.cabin;
        f.paxIn = std::max(1, (int)std::lround(seats * (0.72f + 0.26f * hash01(h + 1u))));
        f.paxOut = std::max(1, (int)std::lround(seats * (0.72f + 0.26f * hash01(h + 2u))));
        f.fuelKg = depot ? fuelUplift(f.ac, (float)o.distKm) : 0.0f;
        f.rwyNeed = runwayNeed(f.ac, (float)o.distKm);
    } else {
        f.cabin = CAB_DENSE;
        int cabin = std::min(f.ac->seats, 12);   // a private cabin: a dozen at most
        f.paxIn = 1 + (int)(hash01(h + 1u) * std::max(1, cabin - 1));
        f.paxOut = 1 + (int)(hash01(h + 2u) * std::max(1, cabin - 1));
        f.fuelKg = depot ? fuelUplift(f.ac, 400.0f + 600.0f * hash01(h + 3u)) : 0.0f;
        f.rwyNeed = runwayNeed(f.ac, 700.0f);
    }
}

// ---------------------------------------------------------------- what a type needs

std::string Sim::typeProblem(const AircraftInfo* ac, float distKm, int intl) const {
    if (!ac) return "UNKNOWN AIRCRAFT TYPE";
    if (!ap || standNode.size() != ap->stands.size()) return "NO AIRPORT";
    char b[220];
    int use = ac->kind == 'g' ? 1 : 0;
    float tw = taxiWidthNeed(ac->code);
    bool size = false, zoneOk = false, linked = false, wideOk = false;
    float bestPath = 0;
    std::string narrowStand;
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (s.use != use || !aircraftFitsStand(ac, s.width, s.length)) continue;
        size = true;
        if (intl >= 0 && !use && !((si < standServe.size() && standServe[si] ? standServe[si] : 1) & (intl ? 2 : 1))) continue;
        zoneOk = true;
        if (standNode[si] < 0) continue;
        linked = true;
        float w = si < standPathW.size() ? standPathW[si] : 0.0f;
        if (w + 0.01f < tw) {
            if (w > bestPath || narrowStand.empty()) { bestPath = w; narrowStand = s.name; }
            continue;
        }
        wideOk = true;
    }
    if (!size) {
        snprintf(b, sizeof b, "NO %s STAND BIG ENOUGH: THE %s NEEDS ONE %d M WIDE AND %d M LONG", use ? "GENERAL-AVIATION" : "AIRLINE", ac->id,
                 (int)ceilf(standWidthNeed(ac) - 0.01f), (int)ceilf(standLengthNeed(ac) - 0.01f));
        return b;
    }
    if (!zoneOk) return intl ? "INTERNATIONAL: NEEDS A STAND WHOSE GATE IS IN AN INTERNATIONAL ZONE" : "DOMESTIC: EVERY STAND THAT FITS HAS ITS GATE IN AN INTERNATIONAL ZONE";
    if (!linked) return "THE STAND THAT FITS HAS NO TAXI PATH TO A RUNWAY";
    if (!wideOk) {
        snprintf(b, sizeof b, "TAXI PATHS TOO NARROW: CODE %c NEEDS %.4g M ALL THE WAY TO THE STAND (THE WAY TO %s IS %.4g M AT ITS NARROWEST)", ac->code, tw,
                 narrowStand.c_str(), bestPath);
        return b;
    }
    float need = runwayNeed(ac, distKm), wNeed = runwayWidthNeed(ac->code);
    float longest = 0, longestWide = 0;
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {
        if (!runwayUsable((int)ri)) continue;
        const Runway& r = ap->runways[ri];
        longest = std::max(longest, r.length());
        if (r.width + 0.01f >= wNeed) longestWide = std::max(longestWide, r.length());
    }
    if (longest <= 0) return "NO RUNWAY IS CONNECTED TO THE STANDS";
    if (longest + 0.5f < need) {
        snprintf(b, sizeof b, "RUNWAY TOO SHORT: THIS ROUTE (%d KM) NEEDS %d M, THE LONGEST IS %d M", (int)distKm, (int)need, (int)longest);
        return b;
    }
    if (longestWide + 0.5f < need) {
        snprintf(b, sizeof b, "RUNWAY TOO NARROW: CODE %c NEEDS A RUNWAY %d M WIDE (AND %d M LONG)", ac->code, (int)wNeed, (int)need);
        return b;
    }
    if (distKm > 1500 && depots_.empty()) return "LONG ROUTE: IT MUST REFUEL HERE - BUILD A FUEL DEPOT (AND OWN A FUEL TRUCK)";
    return "";
}

// Can the offer be signed? First what its aircraft type needs of the airport (stand, taxi paths,
// runway, fuel), then whether its flights find a stand: the signed contracts are planned for a whole
// day once (each flight on the best free stand that fits, in the order of the slots), and the
// offer's own flights are fitted into what is left. A signed offer reports how its flights fared
// in that plan. Both are remembered until the contracts, the stands or the times change.
std::string Sim::offerProblem(int i, int* conflicts, int* downgrades) const {
    if (conflicts) *conflicts = 0;
    if (downgrades) *downgrades = 0;
    if (i < 0 || i >= (int)offers.size()) return "NO SUCH OFFER";
    if (offerCache_.size() != offers.size()) offerCache_.assign(offers.size(), OfferCheck());
    OfferCheck& c = offerCache_[i];
    if (c.ver != planVer_) {
        c.ver = planVer_;
        c.conflicts = c.downgrades = 0;
        const Offer& o = offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        c.prob = typeProblem(ac, (float)o.distKm, o.intl ? 1 : 0);
        if (c.prob.empty() && !o.active && tariff > o.maxTariff + 1e-4f)
            c.prob = TextFormat("YOUR FEES ARE TOO HIGH FOR %s: IT PAYS UP TO %d %% OF THE LIST PRICES, YOU ASK %d %% (CFO: FEES)", airline(o.airline).name,
                                (int)std::lround(o.maxTariff * 100), (int)std::lround(tariff * 100));
        if (c.prob.empty()) {
            basePlan();
            if (o.active) {
                c.conflicts = baseOwnFail_[i];
                c.downgrades = baseOwnDown_[i];
            } else fitOffer(i, &c.conflicts, &c.downgrades);
            // an airline does not sign for flights that mostly find no stand
            if (!o.active && c.conflicts * 4 > o.perDay)
                c.prob = TextFormat("NO FREE STAND FOR %d OF ITS %d FLIGHTS A DAY: MOVE ITS SLOTS (- / +), CANCEL ANOTHER CONTRACT OR BUILD STANDS THAT FIT IT", c.conflicts, o.perDay);
        }
    }
    if (conflicts) *conflicts = c.conflicts;
    if (downgrades) *downgrades = c.downgrades;
    return c.prob;
}

int Sim::plannedStands() const {
    if (!ap) return 0;
    basePlan();
    int n = 0;
    for (auto& b : baseBusy_) if (!b.empty()) n++;
    return n;
}

// One whole day of the signed contracts: every flight, in the order of its slot, on the best free
// stand that fits (keeping the stand free before and after it as the COO's times say).
void Sim::basePlan() const {
    if (baseVer_ == planVer_ && baseBusy_.size() == ap->stands.size()) return;
    baseVer_ = planVer_;
    baseFail_ = 0;
    baseOwnFail_.assign(offers.size(), 0);
    baseOwnDown_.assign(offers.size(), 0);
    baseBusy_.assign(ap->stands.size(), {});
    struct Slot { double a, d; int offer; };
    std::vector<Slot> slots;
    for (size_t j = 0; j < offers.size(); j++) {
        if (!offers[j].active) continue;
        for (int k = 0; k < offers[j].perDay; k++) {
            double a = offerSlotMinute(offers[j], (int)j, k) * 60;
            slots.push_back({a, a + offers[j].stayMin * 60.0, (int)j});
        }
    }
    std::sort(slots.begin(), slots.end(), [](const Slot& x, const Slot& y) { return x.a < y.a; });
    for (auto& sl : slots) {
        int cls = -1;
        int best = bestFreeStand(sl.offer, sl.a, sl.d, nullptr, &cls);
        if (best >= 0) {
            baseBusy_[best].push_back({sl.a, sl.d});
            if (cls > offers[sl.offer].want) baseOwnDown_[sl.offer]++;
        } else {
            baseFail_++;
            baseOwnFail_[sl.offer]++;
        }
    }
}

// The best stand for one flight of an offer from a to d (seconds of the day) that is free in the
// day's plan and in `extra` (more flights put on stands meanwhile). -1 = none.
int Sim::bestFreeStand(int offer, double a, double d, const std::vector<std::vector<std::pair<double, double>>>* extra, int* cls) const {
    const Offer& o = offers[offer];
    const AircraftInfo* ac = aircraftById(o.type);
    if (!ac) return -1;
    double before = opt[OT_BUFBEFORE] * 60.0, after = opt[OT_BUFAFTER] * 60.0;
    int best = -1;
    float bs = 1e18f;
    auto clash = [&](const std::vector<std::pair<double, double>>& v) {
        for (auto& u : v) if (a - before < u.second + after && u.first - before < d + after) return true;
        return false;
    };
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (standNode[si] < 0 || !standFits(s, ac, &o)) continue;
        if (clash(baseBusy_[si]) || (extra && clash((*extra)[si]))) continue;
        float sc = standScore(s, o.want);
        if (sc < bs) { bs = sc; best = (int)si; }
    }
    if (cls && best >= 0) *cls = ap->stands[best].cls();
    return best;
}

// An offer that is not signed: its flights fitted into the gaps the signed contracts leave.
void Sim::fitOffer(int i, int* fail, int* down) const {
    *fail = *down = 0;
    std::vector<std::vector<std::pair<double, double>>> mine(ap->stands.size());
    const Offer& o = offers[i];
    for (int k = 0; k < o.perDay; k++) {
        double a = offerSlotMinute(o, i, k) * 60, d = a + o.stayMin * 60.0;
        int cls = -1;
        int s = bestFreeStand(i, a, d, &mine, &cls);
        if (s < 0) { (*fail)++; continue; }
        mine[s].push_back({a, d});
        if (cls > o.want) (*down)++;
    }
}

void Sim::setOffer(int i, bool on) {
    if (i < 0 || i >= (int)offers.size() || offers[i].active == on) return;
    offers[i].active = on;
    starterDone = true;
    planVer_++;
    if (ap && opened) planFlights(now + 420);
    saveState();
}

// The flights that have not called in yet are planned again from that time on.
void Sim::planFlights(double from) {
    flights.erase(std::remove_if(flights.begin(), flights.end(), [](const Flight& f) { return f.ph == Phase::Scheduled && f.offer >= 0; }), flights.end());
    if (!ap || !opened) return;
    (void)from;
    planDay((int)(now / 86400), false);
}

float Sim::offerIncome(int i) const {
    const Offer& o = offers[i];
    const AircraftInfo* ac = aircraftById(o.type);
    if (!ac) return 0;
    int pax = offerPax(i);
    double fuel = depots_.empty() ? 0.0 : fuelUplift(ac, (float)o.distKm) * (fuelSellPrice() - fuelPrice());   // what is left after buying it
    return (float)(turnFees(ac, o.cabin, pax, pax, o.want, o.stayMin, 0).total() + pax * concessionPerPax() + fuel);
}

// ---------------------------------------------------------------- open and closed

std::vector<std::string> Sim::openChecklist(std::vector<int>* state) const {
    std::vector<std::string> out;
    std::vector<int> st;
    auto line = [&](int s, const std::string& t) { out.push_back(t); st.push_back(s); };
    if (!ap) { line(2, "NO AIRPORT"); if (state) *state = st; return out; }
    int usable = 0;
    float longest = 0;
    for (size_t ri = 0; ri < ap->runways.size(); ri++) if (runwayUsable((int)ri)) { usable++; longest = std::max(longest, ap->runways[ri].length()); }
    if (ap->runways.empty()) line(2, "NO RUNWAY - DRAW ONE ON THE DESIGN MAP");
    else if (!usable) line(2, "NO TAXI PATH LEAVES THE RUNWAY - DRAW A TAXI PATH FROM THE RUNWAY TO THE STANDS");
    else line(0, TextFormat("RUNWAY: %d CONNECTED, THE LONGEST %d M", usable, (int)longest));
    int stands = 0, linked = 0;
    for (size_t i = 0; i < ap->stands.size(); i++) if (ap->stands[i].use == 0) { stands++; if (standNode[i] >= 0 && standPathW[i] > 0) linked++; }
    if (!stands) line(2, "NO AIRCRAFT STAND - PLACE STANDS ON AN APRON");
    else if (!linked) line(2, "NO STAND HAS A TAXI PATH TO A RUNWAY - JOIN THE STAND ENTRANCES TO THE TAXI PATHS");
    else line(linked < stands ? 1 : 0, TextFormat("STANDS: %d OF %d HAVE A TAXI PATH TO A RUNWAY", linked, stands));
    int act = 0, perDay = 0, can = 0;
    for (size_t i = 0; i < offers.size(); i++) {
        if (offers[i].active) { act++; perDay += offers[i].perDay; }
        else if (offerProblem((int)i).empty()) can++;
    }
    if (!act) line(can ? 1 : 2, can ? TextFormat("NO CONTRACT SIGNED YET: %d AIRLINE OFFERS FIT THIS AIRPORT (COO, KEY O)", can) : "NO AIRLINE OFFER FITS THIS AIRPORT YET (COO, KEY O, SAYS WHY)");
    else line(0, TextFormat("CONTRACTS: %d SIGNED, %d FLIGHTS A DAY", act, perDay));
    if (bays_.empty()) line(1, "NO VEHICLE PARK: EVERY STAND KEEPS ITS OWN EQUIPMENT (DRAW A VEHICLE PARK TO RUN A FLEET)");
    else {
        int n = 0;
        for (int k = 0; k < V_KINDS; k++) n += fleetParked(k);
        std::string w = fleetWarning();
        line(w.empty() ? 0 : 1, w.empty() ? std::string(TextFormat("VEHICLES: %d IN %d BAYS", n, (int)bays_.size())) : w);
    }
    if (depots_.empty()) line(1, "NO FUEL DEPOT: AIRCRAFT ARE NOT REFUELLED HERE, LONG ROUTES CANNOT COME");
    else line(fuelStock < 20000 ? 1 : 0, TextFormat("FUEL: %.0f T IN THE DEPOT (IT HOLDS %.0f T)", fuelStock / 1000, fuelCapacity() / 1000));
    std::string sw = staffWarning();
    line(sw.empty() ? 0 : 1, sw.empty() ? "STAFF: EVERY POSITION HAS SOMEBODY" : sw);
    if (state) *state = st;
    return out;
}

std::string Sim::openProblem() const {
    std::vector<int> st;
    std::vector<std::string> l = openChecklist(&st);
    for (size_t i = 0; i < l.size(); i++) if (st[i] == 2) return l[i];
    return "";
}

void Sim::setOpen(bool on, bool warm) {
    if (!ap) return;
    if (on == opened) return;
    if (on) {
        if (!openProblem().empty()) return;
        opened = true;
        warm_ = warm;
        openAt_ = warm ? -1e9 : now;
        plannedDay = -1;
        lastGA = now - (warm ? 400 : -1200);
    } else {
        opened = false;
        // nobody new comes; who has called in already still lands and is served
        flights.erase(std::remove_if(flights.begin(), flights.end(), [](const Flight& f) { return f.ph == Phase::Scheduled; }), flights.end());
        plannedDay = -1;
    }
    saveState();
}
