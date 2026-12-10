// sim_mgmt.cpp - the three offices that run the airport.
//   COO  operations: the operating times, changes to single flights and whole contracts, and the
//        list of what a parked aircraft needs and is waiting for.
//   CFO  finance: every amount that comes in or goes out is booked under a heading, day by day.
//   HR   staff: how many people of each kind are hired. A position without a person stays closed,
//        a vehicle without a driver stays parked.
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace {

const OpTimeDef kOpt[OT_COUNT] = {
    {"GROUND WAIT FOR A STAND", "AN ARRIVAL WHOSE STAND IS STILL OCCUPIED LANDS AND WAITS ON THE GROUND THIS LONG. THEN IT IS SENT TO ANOTHER FREE STAND.", 10, 0, 40, 1},
    {"STAND FREE BEFORE AN ARRIVAL", "THE PLANNER KEEPS A STAND FREE THIS LONG BEFORE THE NEXT AIRCRAFT IS DUE ON IT.", 8, 0, 30, 1},
    {"STAND FREE AFTER A DEPARTURE", "... AND THIS LONG AFTER THE AIRCRAFT BEFORE IT SHOULD HAVE LEFT. MORE = ROOM FOR DELAYS, FEWER FLIGHTS PER STAND.", 10, 0, 45, 1},
    {"CHECK-IN OPENS", "SO LONG BEFORE DEPARTURE. EARLIER = DESKS (AND AGENTS) ARE BUSY LONGER, LINES ARE SHORTER.", 90, 60, 180, 5},
    {"CHECK-IN CLOSES", "SO LONG BEFORE DEPARTURE. WHOEVER COMES LATER GOES STRAIGHT TO SECURITY.", 30, 15, 40, 5},
    {"WAIT FOR LATE PASSENGERS", "AFTER ITS DEPARTURE TIME A FLIGHT WAITS THIS LONG FOR PASSENGERS WHO ARE NOT AT THE GATE YET.", 10, 0, 30, 1},
    {"DIVERT AFTER", "AN ARRIVAL THAT CANNOT LAND AT ALL GIVES UP AFTER THIS LONG IN THE HOLD AND FLIES ELSEWHERE.", 25, 10, 60, 5},
};

const char* const kLedger[L_COUNT] = {
    "PASSENGER FEES", "STAND FEES", "PARKING (TIME ON STAND)", "GENERAL AVIATION", "RENT FROM SHOPS, CAFES ...",
    "WAGES", "UPKEEP: STANDS, VEHICLES, TERMINAL", "COMPENSATION: WORSE STAND THAN CONTRACTED", "COMPENSATION: PASSENGERS LEFT BEHIND",
    "DIVERTED FLIGHTS", "SECURITY BREACH FINES",
};

const StaffDef kStaff[SR_COUNT] = {
    {"CHECK-IN AGENTS", "ONE AT EVERY OPEN CHECK-IN DESK AND TICKET DESK POSITION", 700},
    {"GATE AGENTS", "ONE OR TWO AT A GATE DESK WHILE ITS GATE IS OPEN", 700},
    {"SECURITY OFFICERS", "TWO AT EVERY OPEN SECURITY LANE", 800},
    {"BORDER POLICE", "ONE IN EVERY OPEN PASSPORT BOOTH AND CUSTOMS CHECK", 800},
    {"RAMP AGENTS", "A TEAM OF TWO FOR EVERY AIRCRAFT ON A STAND", 750},
    {"DRIVERS", "ONE FOR EVERY VEHICLE THAT IS OUT (TUG, BUS, STAIRS, FUEL, BAGGAGE)", 750},
    {"CABIN CLEANERS", "A TEAM OF TWO FOR EVERY CABIN THAT IS BEING CLEANED", 600},
};

const double kManagers = 3 * 1500.0;   // the COO, the CFO and the HR manager
const double kPaxFee = 12.0;           // per seat and turnaround

const char* vehName(int kind) {
    switch (kind) {
        case V_STAIRS: return "STAIR TRUCK";
        case V_BUS: return "APRON BUS";
        case V_FUEL: return "FUEL TRUCK";
        case V_BAGS: return "BAGGAGE TRAIN";
        default: return "PUSHBACK TUG";
    }
}

}  // namespace

void DayBook::add(const DayBook& o) {
    for (int i = 0; i < L_COUNT; i++) v[i] += o.v[i];
    flights += o.flights; late += o.late; standChanges += o.standChanges; downgrades += o.downgrades;
    groundWaits += o.groundWaits; skyHolds += o.skyHolds;
    delayMin += o.delayMin; groundWaitMin += o.groundWaitMin; skyHoldMin += o.skyHoldMin;
    for (int i = 0; i < V_KINDS; i++) vehWait[i] += o.vehWait[i];
    for (int i = 0; i < 2; i++) teamWait[i] += o.teamWait[i];
}

const OpTimeDef& Sim::optDef(int i) { return kOpt[std::max(0, std::min(i, OT_COUNT - 1))]; }
const char* Sim::ledgerName(int cat) { return cat >= 0 && cat < L_COUNT ? kLedger[cat] : "?"; }
const StaffDef& Sim::staffDef(int role) { return kStaff[std::max(0, std::min(role, SR_COUNT - 1))]; }

// ---------------------------------------------------------------- CFO

DayBook& Sim::today() {
    int day = (int)(now / 86400);
    if (books.empty() || books.back().day != day) {
        DayBook b;
        b.day = day;
        books.push_back(b);
        if (books.size() > 14) { total.add(books.front()); books.erase(books.begin()); }   // older days live on in the total
        if (books.size() > 1) saveState();
    }
    return books.back();
}

// The last n days added up (n <= 0: everything since the airport opened).
DayBook Sim::sumDays(int n) const {
    DayBook t;
    if (n <= 0) t = total;
    size_t from = n <= 0 || (size_t)n >= books.size() ? 0 : books.size() - (size_t)n;
    for (size_t i = from; i < books.size(); i++) t.add(books[i]);
    return t;
}

void Sim::book(int cat, double amount) {
    if (cat < 0 || cat >= L_COUNT) return;
    today().v[cat] += amount;
    money += cat < L_INCOME_END ? amount : -amount;
}

float Sim::standFee(const AircraftInfo* ac, int cls) const {
    if (!ac) return 0;
    return (float)ac->seats * (cls <= SC_JETWAY ? 4.0f : cls == SC_CONTACT ? 2.0f : 0.6f);
}

float Sim::downgradeFee(const AircraftInfo* ac, int steps) const { return ac ? 3.0f * (float)ac->seats * (float)std::max(0, steps) : 0.0f; }

float Sim::offerIncome(int i) const {
    const Offer& o = offers[i];
    const AircraftInfo* ac = aircraftById(o.type);
    return (ac ? ac->seats * (float)kPaxFee : 0.0f) + o.stayMin * 3.0f + standFee(ac, o.want);
}

// The airline pays when its aircraft is pushed back: for the passengers, for the time on the
// stand, and for the stand - at the rate of the class it asked for, or of the cheaper class it got.
// A worse stand than contracted costs the airport a compensation on top.
void Sim::settle(Flight& f) {
    DayBook& d = today();
    double late = std::max(0.0, (now - (f.sdt0 > 0 ? f.sdt0 : f.sdt)) / 60.0);
    d.flights++;
    d.delayMin += late;
    if (late > 15) d.late++;
    if (f.offer < 0) { book(L_GA, 150 + (f.sdt - f.sta) / 60 * 2); return; }
    const Offer& o = offers[f.offer];
    int si = standIndex(f.stand);
    int cls = si >= 0 ? ap->stands[si].cls() : o.want;
    double inc = 0, pen = 0;
    auto in = [&](int cat, double a) { book(cat, a); inc += a; };
    in(L_PAX, f.ac->seats * kPaxFee);
    in(L_PARKING, o.stayMin * 3.0);
    in(L_STAND, standFee(f.ac, std::max(cls, o.want)));
    bool worse = cls > o.want && f.debTotal > 0;   // an aircraft that only stood here overnight did not ask for anything
    if (worse) {
        double a = downgradeFee(f.ac, cls - o.want);
        book(L_PEN_STAND, a);
        pen += a;
        d.downgrades++;
    }
    if (f.paxMissed > 0) {
        double a = 14.0 * f.paxMissed;
        book(L_PEN_MISSED, a);
        pen += a;
    }
    AirlineBook& ab = airlineBook[o.airline & 7];
    ab.flights++;
    ab.income += inc;
    ab.penalty += pen;
    ab.delayMin += late;
    if (late > 15) ab.late++;
    if (worse) ab.downgrades++;
}

double Sim::wagesPerDay() const {
    double w = kManagers;
    for (int r = 0; r < SR_COUNT; r++) w += (double)hired[r] * kStaff[r].wage;
    return w;
}

double Sim::upkeepPerDay() const { return upkeep_; }

// ---------------------------------------------------------------- HR

int Sim::staffNeed(int role) const { return role >= 0 && role < SR_COUNT ? need_[role] : 0; }

int Sim::teamsBusy(bool cleaning) const {
    int n = 0;
    for (auto& f : flights) {
        if (f.airline < 0) continue;   // private aircraft are handled by their own crews
        if (cleaning) { if (f.cleanTeam) n++; }
        else if (f.ramp && f.ph >= Phase::Parked && f.ph <= Phase::Pushback) n++;
    }
    return n;
}

int Sim::staffBusy(int role) const {
    switch (role) {
        case SR_RAMP: return std::min(hired[role], 2 * teamsBusy(false));
        case SR_CLEANER: return std::min(hired[role], 2 * teamsBusy(true));
        case SR_DRIVER: {
            int n = 0;
            for (auto& v : vehicles) if (v.flight >= 0 || v.state != 0) n++;
            return n;
        }
        default: return servicesOpen(role);
    }
}

void Sim::hire(int role, int delta) {
    if (role < 0 || role >= SR_COUNT) return;
    autoHire = false;
    hired[role] = std::max(0, std::min(999, hired[role] + delta));
    saveState();
}

std::string Sim::staffWarning() const {
    char b[200];
    for (int r = 0; r < SR_COUNT; r++) {
        if (hired[r] >= need_[r]) continue;
        const char* what = r == SR_CHECKIN ? "DESKS STAY CLOSED" : r == SR_GATE ? "GATE DESKS STAY CLOSED" : r == SR_SECURITY ? "SECURITY LANES STAY CLOSED"
                         : r == SR_POLICE ? "PASSPORT BOOTHS STAY CLOSED" : r == SR_RAMP ? "AIRCRAFT WAIT FOR A RAMP TEAM"
                         : r == SR_DRIVER ? "VEHICLES STAY PARKED" : "CABINS WAIT FOR CLEANING";
        snprintf(b, sizeof b, "%s: %d HIRED FOR %d POSITIONS - %s WHEN IT GETS BUSY", kStaff[r].name, hired[r], need_[r], what);
        return b;
    }
    return "";
}

// Why acquire() gave no vehicle: all of them are out, or nobody is left to drive one.
const char* Sim::lackOf(int kind) const {
    static const char* none[V_KINDS] = {"NO FREE STAIR TRUCK", "NO FREE APRON BUS", "NO FREE FUEL TRUCK", "NO FREE BAGGAGE TRAIN", "NO FREE PUSHBACK TUG"};
    static const char* drv[V_KINDS] = {"NO FREE DRIVER FOR A STAIR TRUCK", "NO FREE DRIVER FOR AN APRON BUS", "NO FREE DRIVER FOR A FUEL TRUCK",
                                       "NO FREE DRIVER FOR A BAGGAGE TRAIN", "NO FREE DRIVER FOR A PUSHBACK TUG"};
    kind = std::max(0, std::min(kind, V_KINDS - 1));
    return vehiclesFree(kind) > 0 ? drv[kind] : none[kind];
}

void Sim::mgmtReset() {
    // what the design asks for: one person for every position
    for (int r = 0; r < SR_COUNT; r++) need_[r] = 0;
    paxStaffNeed(need_);
    int airlineStands = 0;
    upkeep_ = 0;
    for (size_t i = 0; i < ap->stands.size(); i++) {
        const Stand& s = ap->stands[i];
        if (s.use == 1) { upkeep_ += 80; continue; }
        if (standNode[i] >= 0) airlineStands++;
        upkeep_ += s.cls() == SC_JETWAY ? 900 : s.cls() == SC_CONTACT ? 350 : 120;
    }
    need_[SR_RAMP] = 2 * airlineStands;
    need_[SR_CLEANER] = airlineStands > 0 ? 2 * ((airlineStands + 2) / 3) : 0;
    need_[SR_DRIVER] = (int)vehicles.size();
    upkeep_ += 120.0 * (double)vehicles.size();
    for (auto& t : ap->terminals) upkeep_ += 0.12 * fabs(polyArea(t.pts)) * (double)std::max<size_t>(1, t.floors.size());
    if (!hrInit) {
        hrInit = true;
        for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
    }
    if (autoHire) for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
}

void Sim::mgmtTick(float h, bool tick) {
    book(L_WAGES, wagesPerDay() * h / 86400.0);
    book(L_UPKEEP, upkeep_ * h / 86400.0);
    if (!tick) return;
    if (autoHire) for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
    int day = (int)(now / 86400);
    if (day != peakDay) { peakDay = day; for (int r = 0; r < SR_COUNT; r++) staffPeak[r] = 0; }
    for (int r = 0; r < SR_COUNT; r++) staffPeak[r] = std::max(staffPeak[r], staffBusy(r));
}

// ---------------------------------------------------------------- COO

void Sim::setOpt(int i, int v) {
    if (i < 0 || i >= OT_COUNT) return;
    opt[i] = std::max(kOpt[i].mn, std::min(kOpt[i].mx, v));
    if (opt[OT_CIOPEN] < opt[OT_CICLOSE] + 30) opt[i == OT_CIOPEN ? OT_CICLOSE : OT_CIOPEN] = i == OT_CIOPEN ? opt[OT_CIOPEN] - 30 : opt[OT_CICLOSE] + 30;
    saveState();
}

bool Sim::shiftOffer(int i, int minutes) {
    if (i < 0 || i >= (int)offers.size()) return false;
    int v = std::max(-180, std::min(180, offers[i].shift + minutes));
    if (v == offers[i].shift) return false;
    offers[i].shift = v;
    if (offers[i].active) {
        // its flights that have not called in yet are planned again at the new times
        flights.erase(std::remove_if(flights.begin(), flights.end(), [](const Flight& f) { return f.ph == Phase::Scheduled && f.offer >= 0; }), flights.end());
        if (ap && plannedDay >= 0) planDay((int)(now / 86400), false);
    }
    saveState();
    return true;
}

std::string Sim::moveFlight(int flightId, int what, int delta) {
    Flight* f = nullptr;
    for (auto& g : flights) if (g.id == flightId) f = &g;
    if (!f) return "THAT FLIGHT IS GONE";
    char b[200];
    if (what == 0) {
        if (f->ph != Phase::Scheduled) return f->call + " HAS CALLED IN ALREADY: ITS ARRIVAL TIME CANNOT BE MOVED ANY MORE";
        double t = f->sta + delta * 60.0;
        if (t < now + 600) return f->call + " CANNOT COME THAT EARLY";
        f->sdt += t - f->sta;
        f->sta = t;
        if (!f->manualStand) {
            int s = pickStand(*f, false);
            if (s >= 0) f->stand = s;
        }
        snprintf(b, sizeof b, "%s NOW ARRIVES %s AND LEAVES %s", f->call.c_str(), hhmm(f->sta).c_str(), hhmm(f->sdt).c_str());
        f->note = "TIMES MOVED BY THE COO (AIRLINE ASKED FOR " + hhmm(f->sta0) + " - " + hhmm(f->sdt0) + ")";
        return b;
    }
    if (what == 1) {
        if (f->ph > Phase::Parked || f->doorsClosed) return f->call + ": THE DOORS ARE CLOSED, IT LEAVES AS IT IS";
        double t = f->sdt + delta * 60.0;
        if (t < f->sta + 20 * 60) return f->call + " NEEDS AT LEAST 20 MINUTES ON THE STAND";
        if (t < now + 600 && delta < 0) return f->call + " CANNOT LEAVE THAT SOON";
        f->sdt = t;
        if (!f->brdOpen) f->tBoardPlan = 0;   // boarding is planned again from the new time
        snprintf(b, sizeof b, "%s NOW LEAVES %s (THE AIRLINE ASKED FOR %s)", f->call.c_str(), hhmm(f->sdt).c_str(), hhmm(f->sdt0).c_str());
        f->note = "DEPARTURE MOVED BY THE COO (AIRLINE ASKED FOR " + hhmm(f->sdt0) + ")";
        return b;
    }
    if (f->ph > Phase::Holding) return f->call + " IS ALREADY ON ITS WAY TO ITS STAND";
    const Offer* o = f->offer >= 0 ? &offers[f->offer] : nullptr;
    std::vector<int> fit;
    for (size_t i = 0; i < ap->stands.size(); i++)
        if (standNode[i] >= 0 && standFits(ap->stands[i], f->ac, o)) fit.push_back(ap->stands[i].id);
    if (fit.empty()) return "NO STAND FITS " + f->call;
    int at = -1;
    for (size_t i = 0; i < fit.size(); i++) if (fit[i] == f->stand) at = (int)i;
    int n = (int)fit.size();
    at = at < 0 ? 0 : ((at + (delta >= 0 ? 1 : -1)) % n + n) % n;
    f->stand = fit[at];
    f->manualStand = true;
    const Stand& s = ap->stands[standIndex(f->stand)];
    bool clash = false;
    for (auto& g : flights)
        if (g.id != f->id && g.stand == f->stand && g.ph < Phase::Pushback && f->sta < g.sdt && g.sta < f->sdt) clash = true;
    snprintf(b, sizeof b, "%s -> STAND %s (%s)%s%s", f->call.c_str(), s.name.c_str(), standClassName(s.cls()),
             o && s.cls() > o->want ? " - WORSE THAN CONTRACTED: COMPENSATION" : "", clash ? " - ANOTHER FLIGHT IS PLANNED THERE AT THAT TIME" : "");
    f->note = "STAND " + s.name + " CHOSEN BY THE COO";
    return b;
}

// What a parked aircraft needs, one line per service, in the order things happen.
void Sim::flightServices(const Flight& f, std::vector<SvcLine>& out) const {
    out.clear();
    int si = standIndex(f.stand);
    if (si < 0 || !f.ac || (f.ph != Phase::Parked && f.ph != Phase::PushWait)) return;
    const Stand& st = ap->stands[si];
    const int seats = f.ac->seats;
    bool ga = f.airline < 0, small = ga || f.ac->code == 'A';
    bool jet = st.boarding == Boarding::Jetway && jetGeom(*ap, st, f.ac).ok;
    bool bus = !jet && st.boarding == Boarding::Bus;
    bool own = !jet && (st.boarding == Boarding::Walk || small);
    bool debDone = f.deb >= seats && now >= f.tDebEnd;
    bool agents = f.gateItem >= 0 && !ga;
    int booked = agents && f.paxInit ? f.paxDep - f.paxMissed : seats;
    double since = now - f.tSvc;
    char b[160];
    auto add = [&](const char* n, int state, const std::string& t, float frac) { out.push_back({n, state, t, std::max(0.0f, std::min(1.0f, frac))}); };
    auto veh = [&](const char* name, int v, int kind, float frac, bool done, bool due, const char* doneText, const char* laterText) {
        if (done) add(name, 2, doneText, 1);
        else if (v >= 0 && vehicles[v].state == 2) { snprintf(b, sizeof b, "%s AT THE AIRCRAFT  %d%%", vehName(kind), (int)(frac * 100)); add(name, 1, b, frac); }
        else if (v >= 0) add(name, 1, std::string(vehName(kind)) + " ON ITS WAY", frac);
        else if (!due) add(name, 0, laterText, frac);
        else add(name, 3, lackOf(kind), frac);
    };

    if (!ga) add("RAMP TEAM", f.ramp ? 2 : 3, f.ramp ? "AT THE AIRCRAFT" : "NO FREE RAMP TEAM (HR: HIRE RAMP AGENTS)", f.ramp ? 1.0f : 0.0f);
    if (jet) add("JETWAY", f.doorsClosed ? 2 : f.connected ? 2 : 1, f.doorsClosed ? "RETRACTED" : f.connected ? "DOCKED" : "DOCKING", f.bridge);
    else if (own) add("STAIRS", f.connected || f.doorsClosed ? 2 : 1, "THE AIRCRAFT'S OWN STAIRS", f.connected ? 1.0f : 0.0f);
    else if (f.doorsClosed) add("STAIR TRUCK", 2, "DRIVEN AWAY", 1);
    else if (f.connected) add("STAIR TRUCK", 2, "AT THE DOOR", 1);
    else if (f.vStairs >= 0) add("STAIR TRUCK", 1, "ON ITS WAY", 0.3f);
    else add("STAIR TRUCK", f.ramp || ga ? 3 : 0, f.ramp || ga ? lackOf(V_STAIRS) : "AFTER THE RAMP TEAM", 0);

    if (f.debTotal == 0) add("PASSENGERS OFF", 2, "IT STOOD HERE OVERNIGHT, EMPTY", 1);
    else if (f.deb >= seats) add("PASSENGERS OFF", debDone ? 2 : 1, debDone ? "ALL OFF" : "THE LAST ONES AND THE CREW ARE LEAVING", 1);
    else if (f.streamDeb >= 0) { snprintf(b, sizeof b, "%d / %d OFF%s", (int)f.deb, seats, bus ? " (INTO THE APRON BUS)" : ""); add("PASSENGERS OFF", 1, b, f.deb / seats); }
    else if (bus && f.vBus < 0) add("PASSENGERS OFF", 3, lackOf(V_BUS), 0);
    else if (bus && vehicles[f.vBus].state != 2) add("PASSENGERS OFF", 1, "APRON BUS ON ITS WAY", 0);
    else if (f.connected) add("PASSENGERS OFF", 1, "DOORS OPENING", 0);
    else if (jet || own || f.vStairs >= 0) add("PASSENGERS OFF", 0, jet ? "WHEN THE JETWAY HAS DOCKED" : "WHEN THE STAIRS ARE IN PLACE", 0);
    else add("PASSENGERS OFF", 3, "WAITING FOR A STAIR TRUCK", 0);

    if (small) add("BAGGAGE OFF", 2, "CARRIED BY HAND", 1);
    else veh("BAGGAGE OFF", f.bagOff < 1 ? f.vBags : -1, V_BAGS, f.bagOff, f.bagOff >= 1, f.ramp, "UNLOADED", "AFTER THE RAMP TEAM");
    veh("FUEL", f.vFuel, V_FUEL, f.fuel, f.fuel >= 1, since > 45 && (f.ramp || ga), "TANKS FULL", "IN A MOMENT");

    if (f.clean >= 1) add("CABIN CLEANING", 2, "DONE", 1);
    else if (!debDone) add("CABIN CLEANING", 0, "WHEN EVERYBODY IS OFF", 0);
    else if (f.cleanTeam || ga) { snprintf(b, sizeof b, "CLEANERS ABOARD  %d%%", (int)(f.clean * 100)); add("CABIN CLEANING", 1, b, f.clean); }
    else add("CABIN CLEANING", 3, "NO FREE CLEANING TEAM (HR: HIRE CLEANERS)", f.clean);

    bool aboard = (!agents || f.paxInit) && f.brd >= booked && (!bus || f.busIn || booked == 0);
    if (!f.brdOpen) {
        if (now < f.tBoardPlan || f.tBoardPlan == 0) add("BOARDING", 0, "OPENS " + hhmm(f.tBoardPlan), 0);
        else add("BOARDING", 3, !debDone ? "WAITING FOR THE ARRIVING PASSENGERS TO GET OFF" : f.clean < 1 ? "WAITING FOR THE CABIN CLEANING" : "WAITING FOR THE STAIRS / JETWAY", 0);
    } else if (aboard) {
        snprintf(b, sizeof b, "%d ABOARD%s", (int)f.brd, f.paxMissed > 0 ? TextFormat(", %d LEFT BEHIND", f.paxMissed) : "");
        add("BOARDING", 2, b, 1);
    } else if (bus && !f.busIn) {
        if (f.vBus < 0) add("BOARDING", 3, lackOf(V_BUS), 0);
        else { snprintf(b, sizeof b, "APRON BUS AT THE GATE: %d / %d THROUGH THE GATE", f.paxGate, booked); add("BOARDING", 1, b, booked > 0 ? (float)f.paxGate / booked : 0.0f); }
    } else {
        bool slow = agents && now > f.sdt - 240 && f.paxGate < booked;
        snprintf(b, sizeof b, "%d / %d ABOARD%s", (int)f.brd, booked, slow ? " - PASSENGERS STILL ON THEIR WAY TO THE GATE" : "");
        add("BOARDING", slow ? 3 : 1, b, booked > 0 ? f.brd / booked : 0.0f);
    }

    if (small) add("BAGGAGE ON", f.brdOpen ? 2 : 0, f.brdOpen ? "CARRIED BY HAND" : "WITH BOARDING", f.bagOn);
    else veh("BAGGAGE ON", f.bagOn < 1 && f.bagOff >= 1 ? f.vBags : -1, V_BAGS, f.bagOn, f.bagOn >= 1, f.bagOff >= 1 && now >= f.tBoardPlan - 240 && f.tBoardPlan > 0, "LOADED",
             "4 MIN BEFORE BOARDING");

    if (f.vTug >= 0) add("PUSHBACK TUG", vehicles[f.vTug].state == 2 ? 2 : 1, vehicles[f.vTug].state == 2 ? "COUPLED TO THE NOSE GEAR" : "ON ITS WAY", vehicles[f.vTug].state == 2 ? 1.0f : 0.4f);
    else if (f.ph == Phase::PushWait || (f.brdOpen && now >= f.sdt - 420)) add("PUSHBACK TUG", 3, lackOf(V_TUG), 0);
    else add("PUSHBACK TUG", 0, "CALLED AT " + hhmm(f.sdt - 420), 0);

    if (f.ph == Phase::PushWait) add("DEPARTURE", f.wait.empty() ? 1 : 3, f.wait.empty() ? "READY FOR PUSHBACK" : f.wait, 1);
    else if (f.doorsClosed) add("DEPARTURE", 1, "DOORS CLOSED", 1);
    else {
        bool loaded = f.brdOpen && aboard && f.bagOn >= 1 && f.fuel >= 1;
        bool lateNow = now > f.sdt;
        add("DEPARTURE", lateNow && !loaded ? 3 : 0, loaded ? "DOORS CLOSE AT " + hhmm(std::max(now, f.sdt - 240)) : lateNow ? "LATE: NOT EVERYTHING ABOVE IS FINISHED" : "PLANNED " + hhmm(f.sdt), 0);
    }
}

// ---------------------------------------------------------------- saved state

void Sim::saveState() const {
    if (savePath_.empty()) return;
    std::ofstream o(savePath_);
    if (!o) return;
    o << "OPS 2\n";
    o << "MONEY " << (long long)money << "\n";
    o << "COUNT " << handled << " " << goArounds << " " << diverted << "\n";
    o << "STARTER " << (starterDone ? 1 : 0) << "\n";
    o << "ACTIVE";
    for (size_t i = 0; i < offers.size(); i++) if (offers[i].active) o << " " << i;
    o << "\n";
    o << "SHIFT";
    for (size_t i = 0; i < offers.size(); i++) o << " " << offers[i].shift;
    o << "\n";
    o << "TIMES";
    for (int i = 0; i < OT_COUNT; i++) o << " " << opt[i];
    o << "\n";
    o << "STAFF " << (autoHire ? 1 : 0);
    for (int r = 0; r < SR_COUNT; r++) o << " " << hired[r];
    o << "\n";
    auto wb = [&](const char* tag, const DayBook& b) {
        o << tag << " " << b.day;
        for (int i = 0; i < L_COUNT; i++) o << " " << (long long)b.v[i];
        o << " " << b.flights << " " << b.late << " " << b.standChanges << " " << b.downgrades << " " << b.groundWaits << " " << b.skyHolds << " "
          << (long long)b.delayMin << " " << (long long)b.groundWaitMin << " " << (long long)b.skyHoldMin << "\n";
    };
    wb("TOTAL", total);
    for (auto& b : books) wb("DAY", b);
    for (int a = 0; a < 8; a++) {
        const AirlineBook& ab = airlineBook[a];
        o << "AIRLINE " << a << " " << ab.flights << " " << ab.late << " " << ab.downgrades << " " << (long long)ab.income << " " << (long long)ab.penalty << " "
          << (long long)ab.delayMin << "\n";
    }
}

void Sim::loadState() {
    std::ifstream in(savePath_);
    if (!in) return;
    std::string line, key;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        if (!(ls >> key)) continue;
        if (key == "MONEY") { long long m; if (ls >> m) money = (double)m; }
        else if (key == "COUNT") ls >> handled >> goArounds >> diverted;
        else if (key == "STARTER") { int v; if (ls >> v) starterDone = v != 0; }
        else if (key == "ACTIVE") { int v; while (ls >> v) if (v >= 0 && v < (int)offers.size()) offers[v].active = true; }
        else if (key == "SHIFT") { int v; for (size_t i = 0; i < offers.size() && (ls >> v); i++) offers[i].shift = std::max(-180, std::min(180, v)); }
        else if (key == "TIMES") { int v; for (int i = 0; i < OT_COUNT && (ls >> v); i++) opt[i] = std::max(kOpt[i].mn, std::min(kOpt[i].mx, v)); }
        else if (key == "STAFF") {
            int v;
            if (ls >> v) { autoHire = v != 0; hrInit = true; }
            for (int r = 0; r < SR_COUNT && (ls >> v); r++) hired[r] = std::max(0, v);
        } else if (key == "TOTAL" || key == "DAY") {
            DayBook b;
            long long x;
            ls >> b.day;
            for (int i = 0; i < L_COUNT && (ls >> x); i++) b.v[i] = (double)x;
            ls >> b.flights >> b.late >> b.standChanges >> b.downgrades >> b.groundWaits >> b.skyHolds;
            if (ls >> x) b.delayMin = (double)x;
            if (ls >> x) b.groundWaitMin = (double)x;
            if (ls >> x) b.skyHoldMin = (double)x;
            if (key == "TOTAL") total = b;
            else books.push_back(b);
        } else if (key == "AIRLINE") {
            int a = 0;
            long long x;
            if (!(ls >> a) || a < 0 || a > 7) continue;
            AirlineBook& ab = airlineBook[a];
            ls >> ab.flights >> ab.late >> ab.downgrades;
            if (ls >> x) ab.income = (double)x;
            if (ls >> x) ab.penalty = (double)x;
            if (ls >> x) ab.delayMin = (double)x;
        }
    }
    // the clock starts again at day 0: the days of earlier sessions lie before it
    for (size_t i = 0; i < books.size(); i++) books[i].day = (int)i - (int)books.size();
}
