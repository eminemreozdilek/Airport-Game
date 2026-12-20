// sim_mood.cpp - what passengers and airlines think of the airport, how people get here and away, and
// the baggage halls.
//   Satisfaction: everybody who flies off or walks out gives an opinion (sim_pax.cpp works it out). The
//   airport's figure follows the last thousand or so. Happy passengers come back: more seats are sold
//   (demand()), and the airlines offer more flights here (sim_airlines.cpp).
//   Baggage: a bag dropped at check-in is sorted in the baggage hall of the terminal - so many an hour by
//   hand, many more with sorting machines -, then the baggage train takes it out. What is not sorted or
//   driven out in time stays behind, and that costs money and good will.
#include "economy.h"
#include "landside.h"
#include "sim.h"
#include <algorithm>
#include <cmath>

void setVehPath(SimVehicle& v, const std::vector<Vec2>& p, const std::vector<unsigned char>& anc);   // sim_ground.cpp

namespace {

const PlaceDef kPlaces[PL_COUNT] = {
    {"WC", 0.50f, 90, 240, 0},          {"CAFE", 0.42f, 420, 1100, 8.5f},    {"RESTAURANT", 0.24f, 900, 1900, 21.0f},
    {"SHOP", 0.45f, 240, 720, 13.0f},   {"DUTY FREE", 0.45f, 240, 840, 32.0f}, {"VIP LOUNGE", 0.08f, 1200, 3000, 30.0f},
    {"VENDING MACHINE", 0.20f, 35, 70, 3.5f}, {"WATER FOUNTAIN", 0.15f, 15, 35, 0}, {"CASH MACHINE, EXCHANGE", 0.08f, 50, 120, 4.0f},
    {"CAR RENTAL", 0.07f, 240, 480, 45.0f},
};

const int kSortHand = 250;        // bags an hour a terminal sorts by hand ...
const int kSortDesk = 20;         // ... and more for every check-in desk (its belt)
const int kSortMachine = 900;     // ... and for every sorting machine

}  // namespace

const PlaceDef& placeDef(int kind) { return kPlaces[std::max(0, std::min(kind, PL_COUNT - 1))]; }

const char* moodReason(int r, bool good) {
    static const char* const bad[MR_COUNT] = {"LONG LINES", "NO SEAT AT THE GATE", "LEFT LATE", "MISSED THE FLIGHT", "WAITED LONG FOR THE BAGS", "BAG LEFT BEHIND",
                                              "NO SHOP OR CAFE ON THE WAY", "FOUND NO WC", "NO BUS, TRAIN OR CAR PARK"};
    static const char* const ok[MR_COUNT] = {"SHORT LINES", "A SEAT AT THE GATE", "ON TIME", "CAUGHT THE FLIGHT", "BAGS CAME QUICKLY", "BAG CAME ALONG",
                                             "SHOPS AND CAFES", "WC NEARBY", "EASY TO GET HERE"};
    r = std::max(0, std::min(r, MR_COUNT - 1));
    return good ? ok[r] : bad[r];
}

void MoodBook::add(const MoodBook& o) {
    n += o.n; sum += o.sum;
    for (int i = 0; i < MR_COUNT; i++) { by[i] += o.by[i]; hit[i] += o.hit[i]; }
    for (int i = 0; i < kAccessModes; i++) mode[i] += o.mode[i];
    for (int i = 0; i < PL_COUNT; i++) visits[i] += o.visits[i];
    spent += o.spent;
    bagsOut += o.bagsOut; bagsIn += o.bagsIn; bagsMissed += o.bagsMissed; bagWait += o.bagWait; bagWaits += o.bagWaits;
}

void Sim::opinion(float v, const float by[MR_COUNT]) {
    v = std::max(0.0f, std::min(100.0f, v));
    MoodBook& m = today().mood;
    m.n++;
    m.sum += v;
    for (int i = 0; i < MR_COUNT; i++) { m.by[i] += by[i]; if (by[i] < -0.5f) m.hit[i]++; }
    paxMood += (v - paxMood) / 900.0f;
}

double Sim::demand() const { return std::max(0.80, std::min(1.15, 1.0 + (paxMood - kMoodNeutral) * 0.005)); }

float Sim::airlineMood() const {
    double s = 0, n = 0;
    for (auto& o : offers) if (o.active && o.airline >= 0 && o.airline < (int)relations.size()) { s += (double)o.perDay * relations[o.airline].v; n += o.perDay; }
    return n > 0 ? (float)(s / n) : 50.0f;
}

std::string Sim::moodAdvice(int* reason) const {
    if (reason) *reason = -1;
    MoodBook m = sumDays(2).mood;
    if (m.n < 40) return "";
    int worst = -1;
    for (int i = 0; i < MR_COUNT; i++) if (worst < 0 || m.by[i] < m.by[worst]) worst = i;
    if (m.by[worst] / m.n > -1.2) return "";
    if (reason) *reason = worst;
    static const char* const what[MR_COUNT] = {
        "OPEN MORE DESKS OR SECURITY LANES WHERE THE LINE IS LONG (OPERATIONS > RESULTS SHOWS WHICH)",
        "PUT MORE SEATS NEAR THE GATES",
        "SEE WHAT THE AIRCRAFT WAIT FOR (OPERATIONS > RESULTS)",
        "SHORTER LINES AND SHORTER WAYS TO THE GATES",
        "MORE BAGGAGE TRAINS, AND ANOTHER BAGGAGE CLAIM BELT",
        "PUT A BAGGAGE SORTING MACHINE INTO THE TERMINAL (OBJECTS > BAGGAGE), BUY BAGGAGE TRAINS",
        "BUILD SHOPS AND CAFES BEHIND SECURITY, NEAR THE GATES (WALL IN A ROOM, GIVE IT A USE); A VENDING MACHINE HELPS TOO",
        "BUILD A WC ON EVERY FLOOR, BEHIND SECURITY TOO",
        "DRAW A CAR PARK, A BUS OR A METRO STATION NEAR THE ENTRANCE (DESIGN MAP, THE PICTURES UNDER FREE ZONE)"};
    return std::string(moodReason(worst, false)) + TextFormat(" (%d OF %d PASSENGERS). DO THIS: ", m.hit[worst], m.n) + what[worst];
}

// ---------------------------------------------------------------- car parks and stations

LandUse& Sim::landBook(int id) {
    LandUse* u = nullptr;
    for (auto& k : landUses) if (k.id == id) u = &k;
    if (!u) {
        landUses.push_back(LandUse());
        u = &landUses.back();
        u->id = id;
    }
    if (u->cars < 0) {   // it opens: some of the cars of people who are away stand here already
        int cap = 0;
        for (auto& p : landPlan(*ap).places) if (p.id == id) cap = p.lay->cars;
        u->cars = cap * 0.35;
    }
    int hour = (int)(now / 3600), day = (int)(now / 86400);
    if (u->hour != hour) { u->hour = hour; u->in = u->out = 0; }
    if (u->day != day) {
        bool next = u->day == day - 1;
        u->peopleY = next ? u->people : 0;
        u->incomeY = next ? u->income : 0;
        u->people = 0;
        u->income = 0;
        u->day = day;
    }
    return *u;
}
LandUse Sim::landUse(int id) const {
    for (auto& k : landUses) if (k.id == id) return k;
    LandUse u;
    u.id = id;
    u.cars = 0;
    return u;
}

// ---------------------------------------------------------------- baggage

int Sim::sortPerHour(int ti) const {
    if (!ap || ti < 0 || ti >= (int)ap->terminals.size()) return 0;
    int desks = 0, machines = 0;
    for (auto& f : ap->terminals[ti].floors)
        for (auto& it : f.items) { desks += it.type == ItemType::CheckIn || it.type == ItemType::BagDrop; machines += it.type == ItemType::BagSort; }
    return kSortHand + kSortDesk * desks + kSortMachine * machines;
}

int Sim::bagsWaiting(int ti) const {
    double n = 0;
    for (auto& f : flights) if (f.landTerm == ti && !f.doorsClosed && f.ph <= Phase::Parked) n += std::max(0.0f, f.bagChk - f.bagSort);
    return (int)n;
}

// Once a second: what the halls sort, for the flight that leaves first.
void Sim::bagTick() {
    if (!ap) return;
    for (size_t t = 0; t < ap->terminals.size(); t++) {
        std::vector<Flight*> l;
        for (auto& f : flights) if (f.landTerm == (int)t && f.bagSort < f.bagChk && !f.doorsClosed && f.ph <= Phase::Parked) l.push_back(&f);
        if (l.empty()) continue;
        std::sort(l.begin(), l.end(), [](const Flight* a, const Flight* b) { return a->sdt < b->sdt; });
        float can = sortPerHour((int)t) / 3600.0f;
        for (Flight* f : l) {
            float d = std::min(can, f->bagChk - f->bagSort);
            f->bagSort += d;
            can -= d;
            if (can <= 1e-5f) break;
        }
    }
}

std::string Sim::bagWarning() const {
    for (size_t t = 0; ap && t < ap->terminals.size(); t++) {
        int n = bagsWaiting((int)t), cap = sortPerHour((int)t);
        float mins = cap ? n * 60.0f / cap : 0;
        if (mins < 14 || n < 60) continue;
        return TextFormat("%d BAGS WAIT TO BE SORTED, ABOUT %.0f MIN. DO THIS: PUT A BAGGAGE SORTING MACHINE (OBJECTS > BAGGAGE) ANYWHERE INTO TERMINAL %s", n, mins, ap->terminals[t].name.c_str());
    }
    return "";
}

// Where the baggage train stops: at the wall of the terminal where the bags are, as near to the stand as
// there is room on the apron. False = nowhere: it drives straight.
bool Sim::bagDock(int vi, const Flight& f, Vec2& at) const {
    int si = standIndex(f.stand);
    if (si < 0 || drive.w <= 0) return false;
    for (int ti : {f.landTerm, f.gateTerm}) {
        if (ti < 0 || ti >= (int)ap->terminals.size()) continue;
        const PolyArea& t = ap->terminals[ti];
        Vec2 on, out;
        if (!nearestWall(t, ap->stands[si].front(), on, out)) continue;
        Vec2 along = perp(out);
        for (int k = 0; k < 41; k++) {
            float o = 7.0f * ((k + 1) / 2) * (k % 2 ? 1.0f : -1.0f);
            Vec2 w, wo, c = on + along * o + out * 6.5f;
            if (!nearestWall(t, c, w, wo) || dist(w, c) > 9.5f || dist(w, c) < 4.5f || pointInPoly(c, t.pts)) continue;
            int cc = drive.cellAt(c);
            if (cc < 0 || !drive.open(cc, -1, -1)) continue;
            bool taken = false;
            for (size_t i = 0; i < vehicles.size(); i++) if ((int)i != vi && vehicles[i].hasStop && dist(vehicles[i].stopAt, c) < 13.0f) taken = true;
            if (taken) continue;
            if (!drive.reach(vehicles[vi].pos, c, si, -1)) break;
            at = c;
            return true;
        }
    }
    return false;
}

float Sim::bagRun(int vi, const Flight& f, bool toStand) {
    SimVehicle& v = vehicles[vi];
    Vec2 stop;
    const bool dock = bagDock(vi, f, stop);
    if (!dock && toStand) return 0;    // (acquire() has sent it there already)
    if (!dock) return 60;
    std::vector<Vec2> p = {v.pos};
    std::vector<unsigned char> anc = {1};
    v.pauseIdx = -1;
    v.atPause = false;
    v.revUntil = 0;
    v.hasStop = true;
    v.stopAt = stop;
    if (toStand) {
        std::vector<Vec2> via;
        float rot = 0;
        jobPath(f, V_BAGS, via, rot);
        if (v.bay >= 0 && dist(v.pos, v.home) < 1.0f) { p.push_back(v.pos + Vec2{cosf(v.rot), sinf(v.rot)} * v.bayOut()); anc.push_back(1); }
        driveLeg(vi, p.back(), stop, p, anc);
        p.push_back(stop); anc.push_back(1);
        v.pauseIdx = (int)p.size() - 1;
        v.pause = 30;
        driveLeg(vi, p.back(), via[0], p, anc);
        for (auto& q : via) { p.push_back(q); anc.push_back(1); }
        v.exitPath.assign(via.rbegin(), via.rend());
        v.finalRot = rot;
        v.state = 1;
    } else {
        for (size_t k = 1; k < v.exitPath.size(); k++) { p.push_back(v.exitPath[k]); anc.push_back(1); }
        if (p.size() > 1) v.revUntil = dist(p[0], p[1]);
        driveLeg(vi, p.back(), stop, p, anc);
        p.push_back(stop); anc.push_back(1);
        v.pauseIdx = (int)p.size() - 1;
        v.pause = 35;
        homeLeg(vi, p, anc);
        v.exitPath.clear();
        v.finalRot = v.homeRot;
        v.state = 3;
        v.flight = -1;
        v.aboard = 0;
    }
    const int at = v.pauseIdx;
    setVehPath(v, p, anc);
    if (!toStand && p.size() >= 2) v.revFrom = v.cum[p.size() - 2];
    if (v.pauseIdx <= 0) v.pauseIdx = -1;
    return at > 0 && at < (int)v.cum.size() ? v.cum[at] / 6.5f + 12.0f : 60.0f;
}
