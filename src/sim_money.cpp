// sim_money.cpp - where the money comes from and where it goes.
//   The fees: an airline pays for every turnaround - a landing fee by the aircraft's weight, a fee
//   for every passenger who leaves (more for business and first class) and a smaller one for every
//   one who arrives, the stand (by its class) and the time on it, and the ground handling (ramp
//   team, stairs, buses, baggage, the tug). The CFO sets one fee level for all of it: higher fees
//   bring more per visit, but an airline whose limit is passed does not sign (and the signed ones
//   leave at the end of the day). Private aircraft (general aviation) pay a landing fee, parking by
//   the hour and the handling of their own terminal; how many come depends on the GA stands and on
//   their fee level. The shops pay rent, and a share of what the departing passengers spend.
//   The costs: wages, the upkeep of what is built (a part of its price every year, power for the
//   terminals, the vehicles), interest.
//   Building: the operations pay for what was built since the last time when they start again
//   (attach). Something pulled down brings a quarter of its price back.
//   The bank: a loan at a yearly rate, and cash below zero is an overdraft at a higher one. It lends
//   up to half of what the airport is worth plus a month of its fees. Past that nothing more is
//   bought or built.
#include "economy.h"
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// the list prices (fee level 1.0)
const double kLandPerT = 9.0;          // landing fee per tonne of take-off weight
const double kPaxDep = 22.0;           // per departing economy passenger (business x2, first x3.5)
const double kPaxArr = 8.0;            // per arriving one
const double kStandSeat[3] = {3.0, 1.6, 0.6};   // per seat and turnaround: jetway, contact, remote stand
const double kParkPerTh = 0.8;         // parking per tonne and hour
const double kParkBase = 15.0;         // ... and per hour whatever its size
const double kHandling = 300.0;        // ground handling per turnaround ...
const double kHandlingSeat = 5.0;      // ... and per seat
const double kGaLandPerT = 25.0, kGaLandMin = 150.0;    // general aviation
const double kGaParkPerTh = 6.0, kGaParkMin = 30.0;
const double kGaHandling = 400.0, kGaHandlingPax = 40.0;   // its own small terminal (FBO): lounge, crew room, customs
const double kGaIntoPlane = 0.40;      // what a private aircraft pays per kilogram on top of the day's price
const double kSpend = 14.0;            // what a departing passenger spends in shops and cafes when there are enough ...
const double kShare = kConcession;     // ... of which the airport gets this share (besides the rent)
const double kUpkeepYear = 0.025;      // upkeep of what is built: a part of its price every year
const double kNightBase = 300.0, kNightPerT = 5.0;   // a long stay (over five hours), for every twelve hours begun: security, power, water
const double kVehUpkeep = 120.0;       // per vehicle and day
const double kTermPower = 0.12;        // per square metre of terminal floor and day: power, heating, cleaning

double classFactorOf(const AircraftInfo* ac, int cabin) {
    CabinSeats cs = cabinSeats(ac, cabin);
    int t = cs.total();
    return t > 0 ? (cs.y + 2.0 * cs.c + 3.5 * cs.f) / t : 1.0;
}

}  // namespace

// From the size of the aircraft (fitted to known types: an A320 about 78 t, a 777-300ER about 350).
float mtowTonnes(const AircraftInfo* ac) {
    if (!ac) return 0;
    return 0.0137f * powf(std::max(1.0f, ac->L * ac->span), 1.2f);
}

double Sim::nightFee(const AircraftInfo* ac, double stayMin) {
    return ac && stayMin >= 300 ? ceil(stayMin / 720.0) * (kNightBase + kNightPerT * mtowTonnes(ac)) : 0.0;
}

double Sim::fuelSellPriceGA() const { return fuelPrice() + kGaIntoPlane; }

// ---------------------------------------------------------------- a new airport

void Sim::newGame(double budget, bool sand) {
    money = budget;
    sandbox = sand;
    paidValue = 0;
    loan = 0;
    tariff = gaTariff = 1.0f;
    handled = goArounds = diverted = 0;
    for (auto& o : offers) { o.active = false; o.shift = 0; o.visits = 0; }
    for (auto& r : relations) r = Relation();
    paxMood = kMoodNeutral;
    landUses.clear();
    for (int& h : hub) h = HUB_NONE;
    gaRequests.clear();
    news.clear();
    gaShare = true;
    gaAuto = false;
    secBreaches = borderBreaches = missedPax = trapped = respawned = 0;
    moneyNote.clear();
    starterDone = true;       // no contracts sign on their own: the player picks them (COO, CONTRACTS)
    opened = false;
    books.clear();
    total = DayBook();
    for (auto& b : airlineBook) b = AirlineBook();
    now = 6.5 * 3600;
    speedIdx = 0;
    paused = false;
    feeDay_ = -1;
    hrInit = false;
    autoHire = autoFleet = autoFuel = true;
    for (int r = 0; r < SR_COUNT; r++) hired[r] = 0;
    for (int k = 0; k < V_KINDS; k++) fleet[k] = 0;
    fleetInit = fuelInit = false;
    fuelStock = fuelStockCost = 0;
    rwyModes.clear();
    for (int i = 0; i < OT_COUNT; i++) opt[i] = optDef(i).def;
    fresh_ = true;
    planVer_++;
    saveState();
}

void Sim::bindSave(const std::string& savePath) {
    std::string p = savePath.empty() ? "" : savePath + ".ops";
    if (stateLoaded_ && p == savePath_) return;
    savePath_ = p;
    stateLoaded_ = true;
    loadState();
}

// ---------------------------------------------------------------- building

double Sim::unpaidBuild(const Airport& a) const {
    if (paidValue < 0) return 0;
    return airportCost(a).total() - paidValue;
}

std::string Sim::buildProblem(const Airport& a) const {
    double c = unpaidBuild(a);
    if (c <= 0 || sandbox) return "";
    double can = money + creditLeft();
    if (c <= can + 0.5) return "";
    return TextFormat("NOT ENOUGH MONEY: THE CHANGES COST %s, THE CASH AND WHAT THE BANK STILL LENDS COME TO %s. UNDO SOMETHING (OR EARN MORE FIRST).",
                      moneyText(c).c_str(), moneyText(std::max(0.0, can)).c_str());
}

void Sim::payBuild() {
    if (!ap) return;
    double value = airportCost(*ap).total();
    if (paidValue < 0) { paidValue = value; return; }   // built before building cost anything
    double d = value - paidValue;
    if (d > 0.5) book(L_BUILD, d);
    else if (d < -0.5) book(L_SALVAGE, -d * kSalvage);
    paidValue = value;
    if (fabs(d) > 0.5) { upkeep_ = 0; mgmtReset(); saveState(); }
}

// ---------------------------------------------------------------- fees

void Sim::setTariff(float v) {
    float t = std::max(0.5f, std::min(2.5f, roundf(v * 20.0f) / 20.0f));
    if (t == tariff) return;
    tariff = t;
    planVer_++;   // offers that cannot pay it any more say so
    saveState();
}

void Sim::setGaTariff(float v) {
    gaTariff = std::max(0.5f, std::min(3.0f, roundf(v * 20.0f) / 20.0f));
    saveState();
}

Sim::Fees Sim::turnFees(const AircraftInfo* ac, int cabin, int paxIn, int paxOut, int standCls, double stayMin, float fuelKg) const {
    Fees f;
    if (!ac) return f;
    double t = mtowTonnes(ac), cf = classFactorOf(ac, cabin), k = tariff;
    standCls = std::max(0, std::min(2, standCls));
    f.landing = kLandPerT * t * k;
    f.pax = (kPaxDep * paxOut + kPaxArr * paxIn) * cf * k;
    f.stand = kStandSeat[standCls] * ac->seats * k;
    f.parking = stayMin / 60.0 * (kParkBase + kParkPerTh * t) * k;
    f.handling = (kHandling + kHandlingSeat * ac->seats) * k;
    f.night = nightFee(ac, stayMin) * k;
    f.fuel = fuelKg * fuelSellPrice();
    return f;
}

Sim::Fees Sim::gaFees(const AircraftInfo* ac, double stayMin, float fuelKg) const {
    Fees f;
    if (!ac) return f;
    double t = mtowTonnes(ac), k = gaTariff;
    int pax = std::min(ac->seats, 12);   // a private cabin: a dozen at most
    f.landing = std::max(kGaLandMin, kGaLandPerT * t) * k;
    f.parking = std::max(kGaParkMin, kGaParkPerTh * t) * stayMin / 60.0 * k;
    f.handling = (kGaHandling + kGaHandlingPax * pax) * k;
    f.fuel = fuelKg * fuelSellPriceGA();
    return f;
}

// Visits a day: a small GA stand sees more short visits, a big one fewer but bigger aircraft. A fee
// level above the list prices sends some elsewhere, a lower one brings more.
double Sim::gaDemand() const {
    if (!ap) return 0;
    double d = 0;
    for (size_t i = 0; i < ap->stands.size(); i++) {
        const Stand& s = ap->stands[i];
        if (s.use != 1 || (i < standNode.size() && standNode[i] < 0)) continue;
        d += s.code <= 'B' ? 7.0 : s.code == 'C' ? 5.0 : 4.0;
    }
    if (gaShare) d += std::min(8.0, 0.6 * gaSharedStands());   // on airline stands that are free for a while
    return d * pow(std::max(0.3f, gaTariff), -1.3);
}

double Sim::concessionPerPax() const {
    // as it was the last two days, once there is something to go by
    DayBook d = sumDays(2);
    if (d.mood.n > 600) return d.mood.spent * kConcession / std::max(1.0, d.mood.n * 0.5);
    double area = pw ? shopArea() : 0.0;
    return kSpend * kShare * area / (area + 400.0);   // more shops: more is spent, less and less for each one more
}

// ---------------------------------------------------------------- the bank

double Sim::loanRate() { return 0.06; }
double Sim::overdraftRate() { return 0.14; }

double Sim::creditLimit() const {
    if (sandbox) return 1e12;
    double value = paidValue > 0 ? paidValue : (ap ? airportCost(*ap).total() : 0.0);
    DayBook w = sumDays(7);
    int days = std::max(1, std::min(7, (int)books.size()));
    double fees = std::max(0.0, w.opIncome() / days);
    return 0.5 * value + 30.0 * fees + 2e6;
}

double Sim::creditLeft() const { return std::max(0.0, creditLimit() - loan - std::max(0.0, -money)); }

bool Sim::broke() const { return !sandbox && creditLeft() <= 0 && money < 0; }

std::string Sim::borrow(double amount) {
    amount = std::min(amount, creditLeft());
    if (amount < 1000) return "THE BANK LENDS NO MORE: IT GOES UP TO HALF OF WHAT THE AIRPORT IS WORTH AND A MONTH OF ITS FEES";
    loan += amount;
    money += amount;
    today().borrowed += amount;
    saveState();
    return "BORROWED " + moneyText(amount) + TextFormat(" AT %.0f %% A YEAR. OWED NOW: ", loanRate() * 100) + moneyText(loan);
}

std::string Sim::repay(double amount) {
    amount = std::min({amount, loan, std::max(0.0, money)});
    if (loan <= 0) return "NOTHING OWED TO THE BANK";
    if (amount < 1) return "NO CASH TO PAY BACK WITH";
    loan -= amount;
    money -= amount;
    today().repaid += amount;
    saveState();
    return "PAID BACK " + moneyText(amount) + ". OWED NOW: " + moneyText(loan);
}

// Interest every moment, on the loan and on cash below zero. A sandbox has none.
void Sim::moneyTick(float h, bool tick) {
    // at midnight the airlines whose limit the fees have passed end their contracts
    int day = (int)(now / 86400);
    if (tick && day != feeDay_ && feeDay_ >= 0) dayClose(day);
    if (tick && day != feeDay_) {
        bool first = feeDay_ < 0;
        feeDay_ = day;
        int gone = 0;
        std::string names;
        for (auto& o : offers) {
            if (!o.active || maxTariffOf(o) + 1e-4f >= tariff || first) continue;
            o.active = false;
            relate(o.airline, -4, "YOUR FEES PASSED ITS LIMIT");
            gone++;
            if (names.size() < 80) names += std::string(names.empty() ? "" : ", ") + airline(o.airline).name + " " + o.type;
        }
        if (gone) {
            moneyNote = TextFormat("THE FEES ARE TOO HIGH: %d CONTRACT(S) ENDED AT MIDNIGHT (%s)", gone, names.c_str());
            tell(NW_BAD, moneyNote);
            planVer_++;
            if (ap && opened) planFlights(now);
            saveState();
        }
    }
    if (sandbox) return;
    double i = loan * loanRate() + std::max(0.0, -money) * overdraftRate();
    if (i > 0) book(L_INTEREST, i * h / (365.0 * 86400.0));
}

// ---------------------------------------------------------------- the forecast

Sim::Forecast Sim::forecastDay() const {
    Forecast f;
    for (size_t i = 0; i < offers.size(); i++) {
        const Offer& o = offers[i];
        if (!o.active) continue;
        const AircraftInfo* ac = aircraftById(o.type);
        if (!ac) continue;
        int pax = offerPax((int)i);
        Fees fe = turnFees(ac, o.cabin, pax, pax, o.want, o.stayMin, 0);
        f.airlines += o.perDay * fe.total();
        f.shops += o.perDay * pax * concessionPerPax();
        if (!depots_.empty()) f.fuel += o.perDay * fuelUplift(ac, (float)o.distKm) * (fuelSellPrice() - fuelPrice());
    }
    // general aviation: a King Air for two hours stands for the average visit
    if (const AircraftInfo* ga = aircraftById("BE20")) f.ga = gaDemand() * gaFees(ga, 150, 0).total() * 0.6;   // not every slot is taken
    for (int a = 0; a < kAirlineCount; a++) if (hub[a] == HUB_SIGNED) f.hubs += hubPay(a);
    f.rent = rentPerDay();
    f.wages = wagesPerDay();
    f.upkeep = upkeepPerDay();
    if (!sandbox) f.interest = (loan * loanRate() + std::max(0.0, -money) * overdraftRate()) / 365.0;
    return f;
}

// The upkeep of what is built (see the top of the file).
double Sim::upkeepFor(const Airport& a) const {
    double u = airportCost(a).total() * kUpkeepYear / 365.0;
    for (auto& t : a.terminals)
        for (int fi = 0; fi < std::max(1, (int)t.floors.size()); fi++) u += kTermPower * floorArea(t, fi);
    u += kVehUpkeep * (double)vehicles.size();
    return u;
}
