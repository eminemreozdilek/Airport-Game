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

// What kind of airline each of the eight is.
enum { CR_FULL = 0, CR_LOWCOST, CR_REGIONAL, CR_LONGHAUL, CR_LEISURE };
const int kCarrier[8] = {CR_FULL, CR_FULL, CR_LOWCOST, CR_REGIONAL, CR_LONGHAUL, CR_REGIONAL, CR_FULL, CR_LEISURE};

const char* const kNear[12] = {"NORTHBAY", "PORT ALDER", "EASTHAVEN", "LAKEVIEW", "SILVERTON", "WESTMOOR",
                               "HARBOUR CITY", "REDCLIFF", "STONEBRIDGE", "GREENVALE", "KINGSFORD", "MILLBROOK"};
const char* const kMid[12] = {"LONDON", "PARIS", "ROME", "MADRID", "ATHENS", "ISTANBUL", "CAIRO", "VIENNA", "BERLIN", "LISBON", "OSLO", "DUBLIN"};
const char* const kFar[12] = {"NEW YORK", "TOKYO", "SINGAPORE", "DUBAI", "LOS ANGELES", "SAO PAULO",
                              "JOHANNESBURG", "SYDNEY", "BEIJING", "DELHI", "TORONTO", "MEXICO CITY"};

int round5(float v) { return (int)std::lround(v / 5.0f) * 5; }

// What a passenger of each class is worth to the airport, against an economy passenger.
float classFactor(const AircraftInfo* ac, int cabin) {
    CabinSeats cs = cabinSeats(ac, cabin);
    int t = cs.total();
    return t > 0 ? (cs.y + 2.0f * cs.c + 3.5f * cs.f) / (float)t : 1.0f;
}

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

void Sim::buildMarket() {
    std::vector<Offer> old = std::move(offers);
    offers.clear();
    auto add = [&](const AircraftInfo* ac, int airline, unsigned h) {
        int carrier = kCarrier[airline & 7];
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
        o.dest = o.intl ? (o.distKm > 4000 ? kFar : kMid)[(h >> 20) % 12] : kNear[(h >> 20) % 12];
        // how often, and how long it stays
        int pax = cabinSeats(ac, o.cabin).total();
        int r = (int)((h >> 12) & 63);
        if (sst) o.perDay = 1;
        else if (prop) o.perDay = 4 + r % 4;
        else if (rj) o.perDay = 3 + r % 4;
        else if (narrow) o.perDay = carrier == CR_LOWCOST ? 4 + r % 4 : 3 + r % 4;
        else o.perDay = ac->seats >= 500 ? 1 + r % 2 : ac->seats > 320 ? 1 + r % 3 : 2 + r % 3;
        float stay = wide || sst ? std::min(180.0f, 55 + pax * 0.22f) : std::max(25.0f, 22 + pax * 0.16f - (carrier == CR_LOWCOST ? 5 : 0));
        if (o.want == SC_REMOTE) stay += pax * 0.10f;   // by bus, forty at a time, takes longer
        o.stayMin = round5(stay);
        int a = (int)((h >> 24) & 255);
        if (o.perDay == 1) o.firstMin = o.lastMin = 480 + (a * 7) % 600;
        else if (wide) { o.firstMin = 420 + a % 160; o.lastMin = 1100 + (a * 3) % 200; }
        else { o.firstMin = 340 + a % 80; o.lastMin = 1230 + (a * 3) % 170; }
        static const char* const cab[] = {"D", "S", "2", "3"};
        o.key = std::string(Sim::airline(airline).code) + "-" + ac->id + "-" + cab[std::max(0, std::min(3, o.cabin))];
        for (auto& e : offers) if (e.key == o.key) return;
        offers.push_back(o);
    };
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* ac = aircraftType(i);
        if (ac->kind == 'g' || !aircraftInService(ac, year)) continue;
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
        add(ac, first, h);
        // the popular types are flown by a second airline of another kind, with another cabin
        if (ac->base[0] || rj || ac->kind == 'p' || ac->kind == 's' || (h >> 7) % 5 >= 2) continue;
        int second;
        if (ac->kind == 'n') second = kCarrier[first] == CR_FULL ? 2 : airbus ? 0 : boeing ? 1 : 6;
        else second = first == 4 ? 7 : 4;
        add(ac, second, h * 2654435761u + 977u);
    }
    std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.airline < b.airline; });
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
        f.paxIn = 1 + (int)(hash01(h + 1u) * std::max(1, f.ac->seats - 1));
        f.paxOut = 1 + (int)(hash01(h + 2u) * std::max(1, f.ac->seats - 1));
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
        if (c.prob.empty()) {
            // plan one whole day with this contract added: its flights that find no stand, and the
            // flights of signed contracts that lose theirs because of it
            if (baseVer_ != planVer_) { baseVer_ = planVer_; baseFail_ = dayFail(-1, nullptr, nullptr); }
            int own = 0, down = 0;
            int all = dayFail(i, &own, &down);
            c.conflicts = o.active ? own : own + std::max(0, all - own - baseFail_);
            c.downgrades = down;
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
    int n = 0;
    if (ap) dayFail(-1, nullptr, nullptr, &n);
    return n;
}

int Sim::dayFail(int i, int* own, int* down, int* standsUsed) const {
    int fail = 0;
    if (own) *own = 0;
    if (down) *down = 0;
    {
        {
            struct Slot { double a, d; int offer; };
            std::vector<Slot> slots;
            for (size_t j = 0; j < offers.size(); j++) {
                if (!offers[j].active && (int)j != i) continue;
                for (int k = 0; k < offers[j].perDay; k++) {
                    double a = offerSlotMinute(offers[j], (int)j, k) * 60;
                    slots.push_back({a, a + offers[j].stayMin * 60.0, (int)j});
                }
            }
            std::sort(slots.begin(), slots.end(), [](const Slot& x, const Slot& y) { return x.a < y.a; });
            std::vector<std::vector<Slot>> busy(ap->stands.size());
            double before = opt[OT_BUFBEFORE] * 60.0, after = opt[OT_BUFAFTER] * 60.0;
            for (auto& sl : slots) {
                const Offer& oj = offers[sl.offer];
                const AircraftInfo* aj = aircraftById(oj.type);
                int best = -1;
                float bs = 1e18f;
                for (size_t si = 0; aj && si < ap->stands.size(); si++) {
                    const Stand& s = ap->stands[si];
                    if (standNode[si] < 0 || !standFits(s, aj, &oj)) continue;
                    bool clash = false;
                    for (auto& u : busy[si]) if (sl.a - before < u.d + after && u.a - before < sl.d + after) { clash = true; break; }
                    if (clash) continue;
                    float sc = standScore(s, oj.want);
                    if (sc < bs) { bs = sc; best = (int)si; }
                }
                if (best >= 0) {
                    busy[best].push_back(sl);
                    if (sl.offer == i && down && ap->stands[best].cls() > oj.want) (*down)++;
                } else {
                    fail++;
                    if (sl.offer == i && own) (*own)++;
                }
            }
            if (standsUsed) { *standsUsed = 0; for (auto& b : busy) if (!b.empty()) (*standsUsed)++; }
        }
    }
    return fail;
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
    float fuel = depots_.empty() ? 0.0f : fuelUplift(ac, (float)o.distKm) * (float)(fuelSellPrice() - 0.70);
    return offerPax(i) * 12.0f * classFactor(ac, o.cabin) + o.stayMin * 3.0f + standFee(ac, o.want) + fuel;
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
