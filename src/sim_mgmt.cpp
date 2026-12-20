// sim_mgmt.cpp - the three offices that run the airport.
//   COO  operations: the operating times, changes to single flights and whole contracts, and the
//        list of what a parked aircraft needs and is waiting for.
//   CFO  finance: every amount that comes in or goes out is booked under a heading, day by day.
//   HR   staff: how many people of each kind are hired. A position without a person stays closed,
//        a vehicle without a driver stays parked.
#include "economy.h"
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
    {"CHECK-IN OPENS", "SO LONG BEFORE DEPARTURE, AND THE FIRST PASSENGERS COME THEN. EARLIER = SHORTER LINES AND MORE TIME FOR SHOPS AND CAFES, BUT DESKS AND SEATS ARE NEEDED LONGER.", 130, 60, 180, 5},
    {"CHECK-IN CLOSES", "SO LONG BEFORE DEPARTURE. WHOEVER COMES LATER GOES STRAIGHT TO SECURITY.", 30, 15, 40, 5},
    {"WAIT FOR LATE PASSENGERS", "AFTER ITS DEPARTURE TIME A FLIGHT WAITS THIS LONG FOR PASSENGERS WHO HAVE CHECKED IN AND ARE NOT AT THE GATE YET, TEN MINUTES AT MOST. WHO HAS NOT CHECKED IN IS NOT WAITED FOR. LEFT BEHIND = A PENALTY: 40 EACH, 90 WHEN CHECKED IN.", 10, 0, 10, 1},
    {"DIVERT AFTER", "AN ARRIVAL THAT CANNOT LAND AT ALL GIVES UP AFTER THIS LONG IN THE HOLD AND FLIES ELSEWHERE.", 25, 10, 60, 5},
};

const char* const kLedger[L_COUNT] = {
    "PASSENGER FEES", "STAND FEES", "PARKING (TIME ON STAND)", "GENERAL AVIATION", "RENT FROM SHOPS, CAFES ...",
    "FUEL SOLD INTO AIRCRAFT", "VEHICLES SOLD", "LANDING FEES", "GROUND HANDLING", "SHOPS AND CAFES: SHARE OF SALES",
    "SALVAGE: WHAT WAS PULLED DOWN", "OVERNIGHT AND LONG PARKING", "HUB AIRLINES: THEIR BASE HERE", "CAR PARKS, TAXIS, PUBLIC TRANSPORT",
    "WAGES", "UPKEEP: WHAT IS BUILT, VEHICLES, POWER", "FUEL: WHAT THE FUEL SOLD COST", "VEHICLES BOUGHT",
    "COMPENSATION: WORSE STAND THAN CONTRACTED", "COMPENSATION: PASSENGERS LEFT BEHIND",
    "DIVERTED FLIGHTS", "SECURITY BREACH FINES", "COMPENSATION: BAGS LEFT BEHIND", "CONSTRUCTION", "INTEREST TO THE BANK",
    "FUEL INTO STOCK (BOUGHT LESS USED)",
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
const double kPaxFee = 12.0;           // per economy passenger and turnaround (half for each way)
const double kFuelBase = 0.70;         // the usual price of a kilogram of fuel, bought in bulk
const double kIntoPlane = 0.08;        // what the airlines pay on top of the day's price, per kilogram in the wing
const int kVehPrice[V_KINDS] = {20000, 60000, 50000, 25000, 40000};   // stairs, bus, fuel truck, baggage train, tug

// The order of the ledger columns in files written before the fuel and the fleet were added (2), and
// before building cost money (3).
const int kLedgerV2[11] = {L_PAX, L_STAND, L_PARKING, L_GA, L_RENT, L_WAGES, L_UPKEEP, L_PEN_STAND, L_PEN_MISSED, L_PEN_DIVERT, L_PEN_BREACH};
const int kLedgerV5 = 11;   // version 5 had this many headings of income; two more came after them (6)
const int kIncomeV6 = 13, kCountV6 = 24;   // version 6: this many of income, of all; then came the car parks, and the bags left behind (7)
// The heading number i of a version 6 file.
int from6(int i) { return i < kIncomeV6 ? i : i + 1 + (i + 1 >= L_PEN_BAGS ? 1 : 0); }
const int kLedgerV3[15] = {L_PAX, L_STAND, L_PARKING, L_GA, L_RENT, L_FUEL, L_VEHSOLD,
                           L_WAGES, L_UPKEEP, L_FUELBUY, L_VEHBUY, L_PEN_STAND, L_PEN_MISSED, L_PEN_DIVERT, L_PEN_BREACH};

float hashDay(int day, unsigned salt) {
    unsigned x = (unsigned)(day + 1000) * 2654435761u + salt;
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (x & 0xffffff) / 16777216.0f;
}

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
    fuelKg += o.fuelKg; pax += o.pax;
    borrowed += o.borrowed; repaid += o.repaid; gaPax += o.gaPax;
    flights += o.flights; late += o.late; standChanges += o.standChanges; downgrades += o.downgrades;
    groundWaits += o.groundWaits; skyHolds += o.skyHolds;
    delayMin += o.delayMin; groundWaitMin += o.groundWaitMin; skyHoldMin += o.skyHoldMin;
    for (int i = 0; i < V_KINDS; i++) vehWait[i] += o.vehWait[i];
    for (int i = 0; i < 2; i++) teamWait[i] += o.teamWait[i];
    mood.add(o.mood);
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

// A stand of that class for one turnaround, at today's fee level (the stand part of turnFees).
float Sim::standFee(const AircraftInfo* ac, int cls) const {
    if (!ac) return 0;
    return (float)turnFees(ac, CAB_STANDARD, 0, 0, cls, 0, 0).stand;
}

float Sim::downgradeFee(const AircraftInfo* ac, int steps) const { return ac ? 3.0f * (float)ac->seats * (float)std::max(0, steps) : 0.0f; }

double Sim::missedPenalty(const Flight& f) {
    // a new booking for everybody; one who had checked in is also looked after, and the bag comes off again
    return 40.0 * f.paxNoShow + 90.0 * std::max(0, f.paxMissed - f.paxNoShow);
}

// The airline pays when its aircraft is pushed back (sim_money.cpp: the fees): landing, the
// passengers, the stand - at the rate of the class it asked for, or of the cheaper class it got -
// the time on it and the handling. A worse stand than contracted costs the airport a compensation on
// top. The departing passengers have spent in the shops meanwhile: the airport's share is booked too.
// A private aircraft pays the general-aviation fees.
void Sim::settle(Flight& f) {
    DayBook& d = today();
    double late = std::max(0.0, (now - (f.sdt0 > 0 ? f.sdt0 : f.sdt)) / 60.0);
    d.flights++;
    d.delayMin += late;
    if (late > 15) d.late++;
    double stayMin = std::max(10.0, (now - (f.tPark > 0 ? f.tPark : f.sta)) / 60.0);
    if (f.offer < 0) {
        Fees g = gaFees(f.ac, stayMin, 0);
        book(L_GA, g.landing + g.parking + g.handling);
        if (stayMin >= 300) book(L_NIGHT, nightFee(f.ac, stayMin) * gaTariff);
        d.gaPax += 1;
        return;
    }
    const Offer& o = offers[f.offer];
    int si = standIndex(f.stand);
    int cls = si >= 0 ? ap->stands[si].cls() : o.want;
    double inc = 0, pen = 0;
    auto in = [&](int cat, double a) { book(cat, a); inc += a; };
    int boarded = (int)std::lround(f.brd);
    Fees fe = turnFees(f.ac, o.cabin, f.paxIn, boarded, std::max(cls, o.want), o.stayMin, 0);
    in(L_LANDING, fe.landing);
    in(L_PAX, fe.pax);
    const bool twoDoors = si >= 0 && ap->stands[si].bridges == 2 && doorsFor(f, ap->stands[si]) > 1;
    in(L_STAND, fe.stand * (twoDoors ? 1.0 + kDoubleBridgeFee : 1.0));   // a double bridge costs the airline more - and it likes it
    in(L_PARKING, fe.parking);
    in(L_HANDLING, fe.handling);
    if (fe.night > 0) in(L_NIGHT, fe.night);
    bool worse = cls > o.want && f.debTotal > 0;   // an aircraft that only stood here overnight did not ask for anything
    if (worse) {
        double a = downgradeFee(f.ac, cls - o.want);
        book(L_PEN_STAND, a);
        pen += a;
        d.downgrades++;
    }
    if (f.bagMiss > 0) {   // they are sent after their owners
        double a = 45.0 * f.bagMiss;
        book(L_PEN_BAGS, a);
        pen += a;
        float by[MR_COUNT] = {};
        by[MR_BAGLOST] = -42;
        for (int i = 0; i < f.bagMiss; i++) opinion(kMoodBase - 42, by);
    }
    if (f.paxMissed > 0) {
        double a = missedPenalty(f);
        book(L_PEN_MISSED, a);
        pen += a;
    }
    AirlineBook& ab = airlineBook[std::max(0, std::min(kAirlineCount - 1, o.airline))];
    ab.flights++;
    ab.income += inc;
    ab.penalty += pen;
    ab.delayMin += late;
    if (late > 15) ab.late++;
    if (worse) ab.downgrades++;
    ab.missed += f.paxMissed;
    offers[f.offer].visits++;
    // what the airline thinks of this visit (the better it knows the airport, the less one more visit adds)
    float up = 0, down = 0;
    std::string why;
    auto bad = [&](float v, const std::string& w) { down += v; why += (why.empty() ? "" : ", ") + w; };
    if (late <= 5) up = 1.3f;
    else if (late <= 15) up = 0.6f;
    else bad(late <= 30 ? 1.0f : late <= 60 ? 2.5f : 5.0f, TextFormat("%d MIN LATE", (int)late));
    if (f.paxMissed > 0) bad(std::min(5.0f, 0.4f + 0.12f * f.paxMissed), TextFormat("%d PASSENGERS LEFT BEHIND", f.paxMissed));
    if (f.bagMiss > 0) bad(std::min(2.5f, 0.3f + 0.03f * f.bagMiss), TextFormat("%d BAGS LEFT BEHIND", f.bagMiss));
    if (worse) bad(1.5f, std::string("A ") + standClassName(cls) + " STAND INSTEAD OF " + standClassName(o.want));
    if (tariff > 1.2f) bad((tariff - 1.2f) * 2.0f, "HIGH FEES");
    else if (tariff < 0.95f) up += (1.0f - tariff) * 1.5f;
    if (twoDoors) up += 0.4f;
    up *= 1.4f * std::max(0.0f, 1.0f - relations[o.airline].v / 110.0f);
    relate(o.airline, up - down, why.empty() ? f.call + " LEFT ON TIME" : f.call + ": " + why);
    hubCheck(o.airline);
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
        if (f.airline < 0 || f.rest) continue;   // private aircraft are handled by their own crews; at one that sleeps here nobody works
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

// Why acquire() gave no vehicle: all of them are out, nobody is left to drive one, or (fuel) the
// trucks and the depot are empty.
const char* Sim::lackOf(int kind) const {
    static const char* none[V_KINDS] = {"NO FREE STAIR TRUCK", "NO FREE APRON BUS", "NO FREE FUEL TRUCK", "NO FREE BAGGAGE TRAIN", "NO FREE PUSHBACK TUG"};
    static const char* drv[V_KINDS] = {"NO FREE DRIVER FOR A STAIR TRUCK", "NO FREE DRIVER FOR AN APRON BUS", "NO FREE DRIVER FOR A FUEL TRUCK",
                                       "NO FREE DRIVER FOR A BAGGAGE TRAIN", "NO FREE DRIVER FOR A PUSHBACK TUG"};
    static const char* own[V_KINDS] = {"THE AIRPORT OWNS NO STAIR TRUCK (OPERATIONS: VEHICLES)", "THE AIRPORT OWNS NO APRON BUS (OPERATIONS: VEHICLES)", "THE AIRPORT OWNS NO FUEL TRUCK (OPERATIONS: VEHICLES)",
                                       "THE AIRPORT OWNS NO BAGGAGE TRAIN (OPERATIONS: VEHICLES)", "THE AIRPORT OWNS NO PUSHBACK TUG (OPERATIONS: VEHICLES)"};
    kind = std::max(0, std::min(kind, V_KINDS - 1));
    int have = 0, idle = 0, fuelled = 0;
    for (auto& v : vehicles) {
        if (v.kind != kind) continue;
        have++;
        if (v.flight >= 0 || v.pauseIdx >= 0) continue;
        idle++;
        if (v.tank >= 500) fuelled++;
    }
    if (!have) return own[kind];
    if (kind == V_FUEL && fuelled == 0)
        return fuelStock < 500 ? "NO FUEL: THE DEPOT IS EMPTY (FINANCE: FUEL)" : idle ? "FUEL TRUCKS ARE EMPTY: THEY FILL UP AT THE DEPOT" : none[kind];
    return idle > 0 ? drv[kind] : none[kind];
}

void Sim::mgmtReset() {
    // what the design asks for: one person for every position
    for (int r = 0; r < SR_COUNT; r++) need_[r] = 0;
    paxStaffNeed(need_);
    int airlineStands = 0;
    for (size_t i = 0; i < ap->stands.size(); i++)
        if (ap->stands[i].use == 0 && standNode[i] >= 0) airlineStands++;
    need_[SR_RAMP] = 2 * airlineStands;
    need_[SR_CLEANER] = airlineStands > 0 ? 2 * ((airlineStands + 2) / 3) : 0;
    need_[SR_DRIVER] = (int)vehicles.size();
    upkeep_ = upkeepFor(*ap);
    if (!hrInit) {
        hrInit = true;
        for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
    }
    if (autoHire) for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
}

void Sim::mgmtTick(float h, bool tick) {
    // an airport that is closed and empty costs nothing: it is still being built
    if (opened || !flights.empty()) {
        book(L_WAGES, wagesPerDay() * h / 86400.0);
        book(L_UPKEEP, upkeep_ * h / 86400.0);
        for (int a = 0; a < kAirlineCount; a++) if (hub[a] == HUB_SIGNED) book(L_HUB, hubPay(a) * h / 86400.0);
    }
    moneyTick(h, tick);
    if (!tick) return;
    bagTick();
    fleetTick();
    fuelTick();
    if ((int)now % 600 == 0) marketTick();
    if (autoHire) for (int r = 0; r < SR_COUNT; r++) hired[r] = need_[r];
    int day = (int)(now / 86400);
    if (day != peakDay) { peakDay = day; for (int r = 0; r < SR_COUNT; r++) staffPeak[r] = 0; }
    for (int r = 0; r < SR_COUNT; r++) staffPeak[r] = std::max(staffPeak[r], staffBusy(r));
}

// ---------------------------------------------------------------- COO

void Sim::setOpt(int i, int v) {
    if (i < 0 || i >= OT_COUNT) return;
    opt[i] = std::max(kOpt[i].mn, std::min(kOpt[i].mx, v));
    planVer_++;
    if (opt[OT_CIOPEN] < opt[OT_CICLOSE] + 30) opt[i == OT_CIOPEN ? OT_CICLOSE : OT_CIOPEN] = i == OT_CIOPEN ? opt[OT_CIOPEN] - 30 : opt[OT_CICLOSE] + 30;
    saveState();
}

bool Sim::shiftOffer(int i, int minutes) {
    if (i < 0 || i >= (int)offers.size()) return false;
    int v = std::max(-180, std::min(180, offers[i].shift + minutes));
    if (v == offers[i].shift) return false;
    offers[i].shift = v;
    planVer_++;
    if (offers[i].active) planFlights(now + 420);   // its flights that have not called in yet are planned again at the new times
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
    const int paxIn = f.paxIn, paxOut = f.paxOut;
    bool ga = f.airline < 0, hand = ga || f.ac->seats <= 19;
    bool jet = st.boarding == Boarding::Jetway && jetGeom(*ap, st, f.ac).ok;
    bool bus = !jet && !ga && st.boarding == Boarding::Bus;
    bool own = !jet && (st.boarding == Boarding::Walk || ga || ownStairs(f.ac));
    if (f.rest) {   // it sleeps: nothing to do until shortly before it leaves
        out.push_back({"PARKED", 2, "EVERYTHING IS DONE: IT STAYS UNTIL " + hhmm(f.sdt), 1});
        out.push_back({"THE CREWS COME BACK", 0, "AT " + hhmm(std::min(f.sdt, f.tBoardPlan > 0 ? f.tBoardPlan - 1500 : f.sdt)), 0});
        return;
    }
    bool debDone = f.deb >= paxIn && now >= f.tDebEnd && (!bus || f.debBase >= paxIn || paxIn == 0);
    bool agents = f.gateItem >= 0 && !ga;
    int booked = agents && f.paxInit ? f.paxDep - f.paxMissed : paxOut;
    double since = now - f.tSvc;
    char b[200];
    auto add = [&](const char* n, int state, const std::string& t, float frac) { out.push_back({n, state, t, std::max(0.0f, std::min(1.0f, frac))}); };
    auto veh = [&](const char* name, int v, int kind, float frac, bool done, bool due, const char* doneText, const char* laterText) {
        if (done) add(name, 2, doneText, 1);
        else if (v >= 0 && vehicles[v].state == 2) { snprintf(b, sizeof b, "%s AT THE AIRCRAFT  %d%%", vehicleName(kind), (int)(frac * 100)); add(name, 1, b, frac); }
        else if (v >= 0) add(name, 1, std::string(vehicleName(kind)) + " ON ITS WAY", frac);
        else if (!due) add(name, 0, laterText, frac);
        else add(name, 3, lackOf(kind), frac);
    };

    if (!ga) add("RAMP TEAM", f.ramp ? 2 : 3, f.ramp ? "AT THE AIRCRAFT" : "NO FREE RAMP TEAM (STAFF: HIRE RAMP AGENTS)", f.ramp ? 1.0f : 0.0f);
    if (jet) add(f.more.empty() ? "JETWAY" : "DOUBLE JETWAY", f.doorsClosed ? 2 : f.connected ? 2 : 1, f.doorsClosed ? "RETRACTED" : f.connected ? "DOCKED" : "DOCKING", f.bridge);
    else if (own) add("STAIRS", f.connected || f.doorsClosed ? 2 : 1, "THE AIRCRAFT'S OWN STAIRS", f.connected ? 1.0f : 0.0f);
    else if (f.doorsClosed) add("STAIR TRUCK", 2, "DRIVEN AWAY", 1);
    else if (f.connected) {
        int at = 1, coming = 0;
        for (auto& d : f.more) { if (d.up) at++; else if (d.vStairs >= 0) coming++; }
        snprintf(b, sizeof b, at + coming > 1 ? "%d AT THE DOORS%s" : "AT THE DOOR", at, coming ? TextFormat(", %d ON THE WAY", coming) : "");
        add(at + coming > 1 ? "STAIR TRUCKS" : "STAIR TRUCK", 2, b, 1);
    }
    else if (f.vStairs >= 0) add("STAIR TRUCK", 1, "ON ITS WAY", 0.3f);
    else add("STAIR TRUCK", f.ramp || ga ? 3 : 0, f.ramp || ga ? lackOf(V_STAIRS) : "AFTER THE RAMP TEAM", 0);

    int loadsIn = (paxIn + kBusSeats - 1) / kBusSeats, loadsOut = (booked + kBusSeats - 1) / kBusSeats;
    float debFrac = paxIn > 0 ? f.deb / paxIn : 1.0f;
    if (f.debTotal == 0) add("PASSENGERS OFF", 2, "IT STOOD HERE OVERNIGHT, EMPTY", 1);
    else if (debDone) { snprintf(b, sizeof b, "ALL %d OFF", paxIn); add("PASSENGERS OFF", 2, b, 1); }
    else if (bus) {
        int load = std::min(loadsIn, f.debBase / kBusSeats + 1), loading = f.streamDeb >= 0 ? 1 : 0;
        for (auto& d : f.more) if (d.stream >= 0) loading++;
        if (loading > 1) { snprintf(b, sizeof b, "%d / %d OFF - %d BUSES ARE LOADING (%d LOADS IN ALL)", (int)f.deb, paxIn, loading, loadsIn); add("PASSENGERS OFF", 1, b, debFrac); }
        else if (loading) { snprintf(b, sizeof b, "%d / %d OFF - BUS %d OF %d IS LOADING (%d SEATS A BUS)", (int)f.deb, paxIn, load, loadsIn, kBusSeats); add("PASSENGERS OFF", 1, b, debFrac); }
        else if (f.debBase >= paxIn) add("PASSENGERS OFF", 1, "THE LAST BUS IS LEAVING", 1);
        else if (f.vBus < 0) { snprintf(b, sizeof b, "%d / %d OFF - %s", (int)f.deb, paxIn, lackOf(V_BUS)); add("PASSENGERS OFF", 3, b, debFrac); }
        else if (!f.connected) add("PASSENGERS OFF", 0, "WHEN THE STAIRS ARE IN PLACE", debFrac);
        else { snprintf(b, sizeof b, "%d / %d OFF - BUS %d OF %d ON ITS WAY", (int)f.deb, paxIn, load, loadsIn); add("PASSENGERS OFF", 1, b, debFrac); }
    }
    else if (f.deb >= paxIn) add("PASSENGERS OFF", 1, "THE LAST ONES AND THE CREW ARE LEAVING", 1);
    else if (f.streamDeb >= 0) { snprintf(b, sizeof b, "%d / %d OFF", (int)f.deb, paxIn); add("PASSENGERS OFF", 1, b, debFrac); }
    else if (f.connected) add("PASSENGERS OFF", 1, "DOORS OPENING", 0);
    else if (jet || own || f.vStairs >= 0) add("PASSENGERS OFF", 0, jet ? "WHEN THE JETWAY HAS DOCKED" : "WHEN THE STAIRS ARE IN PLACE", 0);
    else add("PASSENGERS OFF", 3, "WAITING FOR A STAIR TRUCK", 0);

    if (hand) add("BAGGAGE OFF", 2, "CARRIED BY HAND", 1);
    else veh("BAGGAGE OFF", f.bagOff < 1 ? f.vBags : -1, V_BAGS, f.bagOff, f.bagOff >= 1, f.ramp, "UNLOADED", "AFTER THE RAMP TEAM");

    if (f.fuelKg <= 0 && f.fuelGot <= 0) add("FUEL", 2, depots_.empty() ? "NOT TAKEN HERE: THE AIRPORT HAS NO FUEL DEPOT" : "NONE NEEDED", 1);
    else if (f.fuel >= 1) { snprintf(b, sizeof b, "%.1f T IN THE TANKS%s", f.fuelGot / 1000, f.fuelTrucks > 1 ? TextFormat(" (%d TRUCK LOADS)", f.fuelTrucks) : ""); add("FUEL", 2, b, 1); }
    else if (f.vFuel >= 0 && vehicles[f.vFuel].state == 2) { snprintf(b, sizeof b, "PUMPING  %.1f / %.1f T   (TRUCK: %.1f T LEFT)", f.fuelGot / 1000, f.fuelKg / 1000, vehicles[f.vFuel].tank / 1000); add("FUEL", 1, b, f.fuel); }
    else if (f.vFuel >= 0) { snprintf(b, sizeof b, "FUEL TRUCK ON ITS WAY  (%.1f / %.1f T)", f.fuelGot / 1000, f.fuelKg / 1000); add("FUEL", 1, b, f.fuel); }
    else if (!(since > 45 && (f.ramp || ga))) { snprintf(b, sizeof b, "%.1f T, IN A MOMENT", f.fuelKg / 1000); add("FUEL", 0, b, f.fuel); }
    else { snprintf(b, sizeof b, "%.1f / %.1f T - %s", f.fuelGot / 1000, f.fuelKg / 1000, lackOf(V_FUEL)); add("FUEL", 3, b, f.fuel); }

    if (f.clean >= 1) add("CABIN CLEANING", 2, "DONE", 1);
    else if (!debDone) add("CABIN CLEANING", 0, "WHEN EVERYBODY IS OFF", 0);
    else if (f.cleanTeam || ga) { snprintf(b, sizeof b, "CLEANERS ABOARD  %d%%", (int)(f.clean * 100)); add("CABIN CLEANING", 1, b, f.clean); }
    else add("CABIN CLEANING", 3, "NO FREE CLEANING TEAM (STAFF: HIRE CLEANERS)", f.clean);

    bool busBusy = f.vBus >= 0;
    for (auto& t : f.busTrips) if (t.board) busBusy = true;
    bool aboard = (!agents || f.paxInit) && f.brd >= booked && (!bus || !busBusy || booked == 0);
    if (!f.brdOpen) {
        if (now < f.tBoardPlan || f.tBoardPlan == 0) add("BOARDING", 0, "OPENS " + hhmm(f.tBoardPlan), 0);
        else add("BOARDING", 3, !debDone ? "WAITING FOR THE ARRIVING PASSENGERS TO GET OFF" : f.clean < 1 ? "WAITING FOR THE CABIN CLEANING" : "WAITING FOR THE STAIRS / JETWAY", 0);
    } else if (aboard) {
        snprintf(b, sizeof b, "%d ABOARD%s", (int)f.brd, f.paxMissed > 0 ? TextFormat(", %d LEFT BEHIND", f.paxMissed) : "");
        add("BOARDING", 2, b, 1);
    } else if (bus) {
        int sent = f.gateBase / kBusSeats;
        float frac = booked > 0 ? f.brd / booked : 0.0f;
        if (f.vBus >= 0 && vehicles[f.vBus].atPause) {
            snprintf(b, sizeof b, "%d / %d ABOARD - BUS %d OF %d AT THE GATE: %d IN IT", (int)f.brd, booked, std::min(loadsOut, sent + 1), loadsOut, vehicles[f.vBus].aboard);
            add("BOARDING", 1, b, frac);
        } else if (f.vBus < 0 && !busBusy && booked - f.paxPre - f.gateBase > 0) { snprintf(b, sizeof b, "%d / %d ABOARD - %s", (int)f.brd, booked, lackOf(V_BUS)); add("BOARDING", 3, b, frac); }
        else { snprintf(b, sizeof b, "%d / %d ABOARD - BUS ON ITS WAY (%d SEATS A BUS, %d LOADS)", (int)f.brd, booked, kBusSeats, loadsOut); add("BOARDING", 1, b, frac); }
    } else {
        bool slow = agents && now > f.sdt - 240 && f.paxGate < booked;
        snprintf(b, sizeof b, "%d / %d ABOARD%s", (int)f.brd, booked, !slow ? "" : f.cutDone ? " - THE LAST ONES ARE AT THE GATE" : TextFormat(" - %d STILL ON THEIR WAY (IT WAITS UNTIL %s)", booked - f.paxGate, hhmm(paxWaitUntil(f)).c_str()));
        add("BOARDING", slow ? 3 : 1, b, booked > 0 ? f.brd / booked : 0.0f);
    }

    if (hand) add("BAGGAGE ON", f.brdOpen ? 2 : 0, f.brdOpen ? "CARRIED BY HAND" : "WITH BOARDING", f.bagOn);
    else {
        const bool due = f.bagOff >= 1 && now >= f.tBoardPlan - 420 && f.tBoardPlan > 0, known = agents && f.paxInit;
        const int all = known ? f.bagChk : (int)(paxOut * kBagShare), ready = known ? (int)f.bagSort : all, in = f.bagLoad + (int)f.bagMove;
        if (f.bagOn >= 1) add("BAGGAGE ON", f.bagMiss ? 3 : 2, f.bagMiss ? TextFormat("%d BAGS LOADED, %d LEFT BEHIND", f.bagLoad, f.bagMiss) : TextFormat("ALL %d BAGS LOADED", f.bagLoad), 1);
        else if (f.vBags >= 0 && f.bagOff >= 1)
            add("BAGGAGE ON", 1, TextFormat(vehicles[f.vBags].state == 2 ? "%d / %d BAGS LOADED" : vehicles[f.vBags].atPause ? "%d / %d BAGS - THE TRAIN LOADS AT THE BAGGAGE HALL" : "%d / %d BAGS - THE TRAIN IS ON ITS WAY", in, all), f.bagOn);
        else if (!due) add("BAGGAGE ON", 0, known && all ? TextFormat("%d CHECKED IN, %d SORTED", all, ready) : "7 MIN BEFORE BOARDING", f.bagOn);
        else if (ready > f.bagLoad && ready >= all) add("BAGGAGE ON", 3, TextFormat("%d / %d BAGS - %s", in, all, lackOf(V_BAGS)), f.bagOn);
        else add("BAGGAGE ON", now > f.sdt - 300 && ready < all ? 3 : 1, TextFormat("%d / %d BAGS LOADED, %d ARE STILL BEING SORTED", in, all, std::max(0, all - ready)), f.bagOn);
    }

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

// ---------------------------------------------------------------- the fleet

int Sim::vehiclePrice(int kind) { return kVehPrice[std::max(0, std::min(kind, V_KINDS - 1))]; }
const char* Sim::vehicleName(int kind) { return vehName(kind); }

// What the stands ask for: enough that a full apron is served without waiting.
int Sim::fleetNeed(int kind) const {
    if (!ap) return 0;
    int air = 0, stair = 0, buses = 0, big = 0;
    for (auto& s : ap->stands) {
        if (s.use != 0) continue;
        air++;
        int g = sizeGroup(standCodeForSize(s.width, s.length));
        if (s.boarding == Boarding::StairCar || s.boarding == Boarding::Bus) stair += svcStairs[g];
        if (s.boarding == Boarding::Bus) { buses += svcBuses[g]; if (g) big += svcBuses[g]; }
    }
    if (!air) return 0;
    switch (kind) {
        case V_STAIRS: return stair ? (stair * 3 + 3) / 4 + 1 : 0;
        case V_BUS: return buses ? std::min(buses, std::max({6 * svcBuses[0], big, (int)(buses * 0.45 + 0.5)})) : 0;   // not every stand is at it at the same time
        case V_FUEL: return depots_.empty() ? 0 : (air + 2) / 3 + 1;
        case V_BAGS: return (air * 2 + 2) / 3 + 1;
        default: return (air * 2 + 2) / 3 + 1;
    }
}

std::string Sim::setService(int g, int stairs, int buses) {
    g = std::max(0, std::min(g, 2));
    svcStairs[g] = std::max(1, std::min(stairs, maxStairs(g)));
    svcBuses[g] = std::max(1, std::min(buses, kMaxBuses));
    static const char* const who[3] = {"AIRCRAFT UP TO CODE C", "WIDE-BODIES (CODE D, E)", "GIANTS (CODE F)"};
    std::string r = TextFormat("%s: UP TO %d STAIR TRUCK%s AND %d BUS%s AT A TIME", who[g], svcStairs[g], svcStairs[g] > 1 ? "S" : "", svcBuses[g], svcBuses[g] > 1 ? "ES" : "");
    if (svcBuses[g] < svcStairs[g]) r += " - FEWER BUSES THAN STAIRS: ON REMOTE STANDS SOME STAIRS WILL WAIT";
    for (int k : {V_STAIRS, V_BUS}) if (!bays_.empty() && fleetParked(k) < fleetNeed(k)) r += std::string(". THE STANDS NEED ") + std::to_string(fleetNeed(k) - fleetParked(k)) + " MORE " + vehName(k) + (autoFleet ? " (THEY ARE BOUGHT BY AND BY)" : "");
    saveState();
    return r;
}

int Sim::fleetParked(int kind) const {
    int n = 0;
    for (auto& v : vehicles) if (v.kind == kind) n++;
    return n;
}

int Sim::parkBays() const { return (int)bays_.size(); }

std::string Sim::buyVehicle(int kind) {
    if (kind < 0 || kind >= V_KINDS) return "";
    if (bays_.empty()) return "NO VEHICLE PARK: DRAW ONE ON THE DESIGN MAP FIRST (EVERY STAND KEEPS ITS OWN EQUIPMENT UNTIL THEN)";
    if (!sandbox && kVehPrice[kind] > money + creditLeft()) return std::string("NOT ENOUGH MONEY FOR A ") + vehName(kind) + " (" + moneyText(kVehPrice[kind]) + ") - NOR DOES THE BANK LEND IT";
    if (!addFleetVehicle(kind)) return std::string("NO FREE BAY LONG ENOUGH FOR ANOTHER ") + vehName(kind) + ": MAKE A VEHICLE PARK BIGGER OR DRAW ANOTHER ONE";
    fleet[kind] = fleetParked(kind);
    book(L_VEHBUY, kVehPrice[kind]);
    need_[SR_DRIVER] = (int)vehicles.size();
    upkeep_ += 120.0;
    saveState();
    return std::string("BOUGHT: 1 ") + vehName(kind) + " FOR " + TextFormat("%d", kVehPrice[kind]);
}

// Only a vehicle that stands in its bay can be sold; it brings half its price.
std::string Sim::sellVehicle(int kind) {
    if (kind < 0 || kind >= V_KINDS) return "";
    int pick = -1;
    for (size_t i = 0; i < vehicles.size(); i++) {
        const SimVehicle& v = vehicles[i];
        if (v.kind == kind && v.bay >= 0 && v.state == 0 && v.flight < 0 && v.pauseIdx < 0) pick = (int)i;
    }
    if (pick < 0) return fleetParked(kind) ? std::string("EVERY ") + vehName(kind) + " IS OUT AT WORK: SELL ONE WHEN IT STANDS IN ITS BAY" : std::string("THE AIRPORT OWNS NO ") + vehName(kind);
    eraseVehicle(pick);
    fleet[kind] = fleetParked(kind);
    book(L_VEHSOLD, kVehPrice[kind] * 0.5);
    need_[SR_DRIVER] = (int)vehicles.size();
    upkeep_ -= 120.0;
    autoFleet = false;   // otherwise the COO would buy it back at once
    saveState();
    return std::string("SOLD: 1 ") + vehName(kind) + " FOR " + TextFormat("%d", kVehPrice[kind] / 2);
}

std::string Sim::fleetWarning() const {
    if (bays_.empty() || !ap) return "";
    char b[200];
    for (int k = 0; k < V_KINDS; k++) {
        int have = fleetParked(k), need = fleetNeed(k);
        if (fleet[k] > have) {
            snprintf(b, sizeof b, "%d %s HAVE NO BAY IN A VEHICLE PARK: MAKE A PARK BIGGER", fleet[k] - have, have + 1 == fleet[k] ? vehName(k) : "VEHICLES");
            return b;
        }
        if (need > 0 && have == 0) {
            snprintf(b, sizeof b, "THE AIRPORT OWNS NO %s: AIRCRAFT WILL WAIT (OPERATIONS: VEHICLES)", vehName(k));
            return b;
        }
    }
    for (int k = 0; k < V_KINDS; k++) {
        int have = fleetParked(k), need = fleetNeed(k);
        if (have * 2 < need) {
            snprintf(b, sizeof b, "ONLY %d %s FOR STANDS THAT ASK FOR %d: AIRCRAFT WILL WAIT WHEN IT GETS BUSY (OPERATIONS: VEHICLES)", have, vehName(k), need);
            return b;
        }
    }
    return "";
}

// The COO keeps the fleet at what the stands ask for, one vehicle at a time, when the cash allows.
void Sim::fleetTick() {
    if (!autoFleet || bays_.empty() || ((int)now % 20) != 0) return;
    for (int k = 0; k < V_KINDS; k++) {
        if (fleetParked(k) >= fleetNeed(k) || (!sandbox && money < kVehPrice[k] + 30000)) continue;
        bool keep = autoFleet;
        std::string r = buyVehicle(k);
        autoFleet = keep;
        if (r.rfind("BOUGHT", 0) == 0) return;
    }
}

// ---------------------------------------------------------------- fuel

double Sim::fuelCapacity() const {
    double c = 0;
    if (!ap) return 0;
    for (int di : depots_) c += depotTanks(ap->vparks[di].pts) * kTankKg;
    return c;
}

// The price moves from day to day, 15 % either side of the usual.
double Sim::fuelPriceOn(int day) { return kFuelBase * (0.85 + 0.30 * hashDay(day, 77u)); }
double Sim::fuelPrice() const { return fuelPriceOn((int)(now / 86400)); }
double Sim::fuelSellPrice() const { return fuelPrice() + kIntoPlane; }

// Fuel out of a truck into an aircraft (already taken from the truck): the sale, and what it was
// bought for - the average of what the depot and the trucks hold - becomes a cost now.
void Sim::sellFuel(double kg, bool ga) {
    if (kg <= 0) return;
    double held = fuelStock + kg;
    for (auto& v : vehicles) if (v.kind == V_FUEL) held += v.tank;
    double cost = std::min(fuelStockCost, fuelStockCost * kg / std::max(1.0, held));
    fuelStockCost -= cost;
    book(L_FUEL, kg * (ga ? fuelSellPriceGA() : fuelSellPrice()));
    book(L_FUELBUY, cost);
    book(L_FUELSTOCK, -cost);
    today().fuelKg += kg;
}

std::string Sim::buyFuel(double kg) {
    double room = fuelCapacity() - fuelStock;
    if (fuelCapacity() <= 0) return "NO FUEL DEPOT: DRAW ONE ON THE DESIGN MAP (APRON TOOLS: FUEL DEPOT)";
    if (room < 1000) return "THE DEPOT IS FULL";
    kg = std::min(kg, room);
    if (!sandbox) kg = std::min(kg, std::max(0.0, money + creditLeft()) / fuelPrice());
    if (kg < 1000) return "NOT ENOUGH MONEY TO BUY FUEL - NOR DOES THE BANK LEND IT";
    double cost = kg * fuelPrice();
    fuelStock += kg;
    fuelStockCost += cost;
    book(L_FUELSTOCK, cost);   // into the stock; its cost is booked as the fuel is sold (sellFuel)
    saveState();
    return TextFormat("BOUGHT %.0f T OF FUEL FOR %.0f (%.2f A KILOGRAM)", kg / 1000, cost, fuelPrice());
}

std::string Sim::fuelWarning() const {
    if (depots_.empty()) return "";
    double cap = fuelCapacity();
    if (fuelStock < 500) return "THE FUEL DEPOT IS EMPTY: AIRCRAFT WAIT FOR FUEL (FINANCE: FUEL)";
    if (fuelStock < cap * 0.10) return TextFormat("THE FUEL DEPOT IS NEARLY EMPTY: %.0f T LEFT (FINANCE: FUEL)", fuelStock / 1000);
    return "";
}

// The CFO orders fuel when the depots run low, and sends idle trucks that are low to fill up.
void Sim::fuelTick() {
    if (depots_.empty()) return;
    double cap = fuelCapacity();
    if (autoFuel && fuelStock < cap * 0.25 && now >= autoBuyAt_) {
        autoBuyAt_ = now + 1800;   // a delivery every half hour at most
        buyFuel(cap * 0.70 - fuelStock);
    }
    if (((int)now % 5) != 0 || fuelStock < 500) return;
    for (auto& o : vehicles) if (o.refuel) return;   // the loading bay is taken
    int drivers = 0;
    for (auto& v : vehicles) if (v.flight >= 0 || v.state != 0) drivers++;
    if (drivers >= hired[SR_DRIVER]) return;
    int pick = -1;
    for (size_t i = 0; i < vehicles.size(); i++) {
        const SimVehicle& v = vehicles[i];
        if (v.kind != V_FUEL || v.state != 0 || v.flight >= 0 || v.tank > kTruckTank * 0.5f) continue;
        if (pick < 0 || v.tank < vehicles[pick].tank) pick = (int)i;
    }
    if (pick >= 0) sendToDepot(pick);
}

// ---------------------------------------------------------------- saved state

void Sim::saveState() const {
    if (savePath_.empty()) return;
    std::ofstream o(savePath_);
    if (!o) return;
    o << "OPS 7\n";
    o << "MOOD " << paxMood << "\n";
    o << "BANK " << (long long)loan << " " << (long long)paidValue << " " << (sandbox ? 1 : 0) << "\n";
    o << "TARIFF " << tariff << " " << gaTariff << "\n";
    o << "MONEY " << (long long)money << "\n";
    o << "COUNT " << handled << " " << goArounds << " " << diverted << "\n";
    o << "STARTER " << (starterDone ? 1 : 0) << "\n";
    o << "OPEN " << (opened ? 1 : 0) << "\n";
    o << "YEAR " << year << "\n";
    for (auto& of : offers)
        if (of.active || of.shift) o << "CONTRACT " << of.key << " " << (of.active ? 1 : 0) << " " << of.shift << " " << of.perDay << "\n";
    o << "TIMES";
    for (int i = 0; i < OT_COUNT; i++) o << " " << opt[i];
    o << "\n";
    o << "STAFF " << (autoHire ? 1 : 0);
    for (int r = 0; r < SR_COUNT; r++) o << " " << hired[r];
    o << "\n";
    o << "FLEET " << (autoFleet ? 1 : 0) << " " << (fleetInit ? 1 : 0);
    for (int k = 0; k < V_KINDS; k++) o << " " << fleet[k];
    o << "\n";
    o << "FUEL " << (autoFuel ? 1 : 0) << " " << (fuelInit ? 1 : 0) << " " << (long long)fuelStock << " " << (long long)fuelStockCost << "\n";
    for (auto& m : rwyModes) o << "RWYMODE " << m.first << " " << m.second << "\n";
    auto wb = [&](const char* tag, const DayBook& b) {
        o << tag << " " << b.day;
        for (int i = 0; i < L_COUNT; i++) o << " " << (long long)b.v[i];
        o << " " << b.flights << " " << b.late << " " << b.standChanges << " " << b.downgrades << " " << b.groundWaits << " " << b.skyHolds << " "
          << (long long)b.delayMin << " " << (long long)b.groundWaitMin << " " << (long long)b.skyHoldMin << " " << (long long)b.fuelKg << " " << b.pax << " "
          << (long long)b.borrowed << " " << (long long)b.repaid << " " << (long long)b.gaPax << "\n";
    };
    wb("TOTAL", total);
    for (auto& b : books) wb("DAY", b);
    for (int a = 0; a < kAirlineCount; a++) {
        const AirlineBook& ab = airlineBook[a];
        if (!ab.flights && ab.income == 0 && ab.penalty == 0) continue;
        o << "AIRLINE " << a << " " << ab.flights << " " << ab.late << " " << ab.downgrades << " " << (long long)ab.income << " " << (long long)ab.penalty << " "
          << (long long)ab.delayMin << "\n";
    }
}

void Sim::loadState() {
    std::ifstream in(savePath_);
    if (!in) return;
    std::string line, key;
    int version = 2;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        if (!(ls >> key)) continue;
        if (key == "OPS") ls >> version;
        else if (key == "MONEY") { long long m; if (ls >> m) money = (double)m; }
        else if (key == "BANK") {
            long long l = 0, pv = -1;
            int sb = 0;
            if (ls >> l >> pv) { loan = (double)std::max(0LL, l); paidValue = (double)pv; }
            if (ls >> sb) sandbox = sb != 0;
        } else if (key == "TARIFF") {
            float t = 1, g = 1;
            if (ls >> t) tariff = std::max(0.5f, std::min(2.5f, t));
            if (ls >> g) gaTariff = std::max(0.5f, std::min(3.0f, g));
        }
        else if (key == "MOOD") { float v; if (ls >> v) paxMood = std::max(0.0f, std::min(100.0f, v)); }
        else if (key == "COUNT") ls >> handled >> goArounds >> diverted;
        // a file from before the aircraft market: its contracts are numbers of a list that is gone,
        // so the first airlines sign again, and the airport waits to be opened
        else if (key == "STARTER") { int v; if (ls >> v) starterDone = v != 0 && version >= 3; }
        else if (key == "OPEN") { int v; if (ls >> v) opened = v != 0; }
        else if (key == "YEAR") { int v; if (ls >> v) { year = std::max(1950, std::min(2035, v)); buildMarket(); } }
        else if (key == "CONTRACT") {
            std::string k;
            int a = 0, sh = 0;
            if (!(ls >> k >> a >> sh)) continue;
            int i = offerByKey(k);
            int n = 0;
            ls >> n;   // (since the market moves: the flights a day as agreed)
            if (i >= 0) { offers[i].active = a != 0; offers[i].open = true; offers[i].shift = std::max(-180, std::min(180, sh)); if (n > 0) offers[i].perDay = std::min(12, n); }
        }
        else if (key == "TIMES") { int v; for (int i = 0; i < OT_COUNT && (ls >> v); i++) opt[i] = std::max(kOpt[i].mn, std::min(kOpt[i].mx, version < 7 && i == OT_CIOPEN && v == 90 ? kOpt[i].def : v)); }
        else if (key == "STAFF") {
            int v;
            if (ls >> v) { autoHire = v != 0; hrInit = true; }
            for (int r = 0; r < SR_COUNT && (ls >> v); r++) hired[r] = std::max(0, v);
        } else if (key == "FLEET") {
            int a = 1, init = 0, v;
            if (ls >> a >> init) { autoFleet = a != 0; fleetInit = init != 0; }
            for (int k = 0; k < V_KINDS && (ls >> v); k++) fleet[k] = std::max(0, std::min(200, v));
        } else if (key == "FUEL") {
            int a = 1, init = 0;
            long long st = 0;
            if (ls >> a >> init >> st) { autoFuel = a != 0; fuelInit = init != 0; fuelStock = (double)std::max(0LL, st); }
            long long sc = 0;
            fuelStockCost = ls >> sc ? (double)std::max(0LL, sc) : fuelStock * kFuelBase;
        } else if (key == "RWYMODE") {
            int id = 0, m = 0;
            if (ls >> id >> m && m > RM_AUTO && m < RM_COUNT) rwyModes[id] = m;
        } else if (key == "TOTAL" || key == "DAY") {
            DayBook b;
            long long x;
            ls >> b.day;
            auto from5 = [](int i) { return from6(i < kLedgerV5 ? i : i + (kIncomeV6 - kLedgerV5)); };
            if (version == 6) { for (int i = 0; i < kCountV6 && (ls >> x); i++) b.v[from6(i)] = (double)x; }
            else if (version >= 7) { for (int i = 0; i < L_COUNT && (ls >> x); i++) b.v[i] = (double)x; }
            else if (version >= 4) {   // (version 4 had no fuel stock, the last column)
                int n = kCountV6 - (kIncomeV6 - kLedgerV5) - (version == 4 ? 1 : 0);
                for (int i = 0; i < n && (ls >> x); i++) b.v[from5(i)] = (double)x;
            }
            else if (version == 3) { for (int i = 0; i < 15 && (ls >> x); i++) b.v[kLedgerV3[i]] = (double)x; }
            else for (int i = 0; i < 11 && (ls >> x); i++) b.v[kLedgerV2[i]] = (double)x;
            ls >> b.flights >> b.late >> b.standChanges >> b.downgrades >> b.groundWaits >> b.skyHolds;
            if (ls >> x) b.delayMin = (double)x;
            if (ls >> x) b.groundWaitMin = (double)x;
            if (ls >> x) b.skyHoldMin = (double)x;
            if (ls >> x) b.fuelKg = (double)x;
            if (ls >> x) b.pax = (int)x;
            if (ls >> x) b.borrowed = (double)x;
            if (ls >> x) b.repaid = (double)x;
            if (ls >> x) b.gaPax = (double)x;
            if (key == "TOTAL") total = b;
            else books.push_back(b);
        } else if (key == "AIRLINE") {
            int a = 0;
            long long x;
            if (!(ls >> a) || a < 0 || a >= kAirlineCount) continue;
            AirlineBook& ab = airlineBook[a];
            ls >> ab.flights >> ab.late >> ab.downgrades;
            if (ls >> x) ab.income = (double)x;
            if (ls >> x) ab.penalty = (double)x;
            if (ls >> x) ab.delayMin = (double)x;
        }
    }
    planVer_++;
    // the clock starts again at day 0: the days of earlier sessions lie before it
    for (size_t i = 0; i < books.size(); i++) books[i].day = (int)i - (int)books.size();
}
