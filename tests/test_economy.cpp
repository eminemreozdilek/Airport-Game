// test_economy.cpp - money: what building costs, what the airlines and private aircraft pay, the
// bank, and the cash a new airport starts with.
#include "economy.h"
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <cmath>
#include <cstring>
#include <set>

using namespace kit;

namespace {
void printCost(const char* name, const Airport& ap) {
    BuildCost c = airportCost(ap);
    printf("\n        %-14s %s:", name, moneyText(c.total()).c_str());
    for (int i = 0; i < CC_COUNT; i++) if (c.v[i] > 0) printf("  %s %s", costCatName(i), moneyText(c.v[i]).c_str());
}

// Signs what can come without a slot that finds no stand, until the stands are full.
int signAll(Sim& sim) {
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size(); i++) {
        int c = 0;
        if (sim.offers[i].active || !sim.offerProblem((int)i, &c).empty() || c > 0) continue;
        sim.setOffer((int)i, true);
        perDay += sim.offers[i].perDay;
    }
    return perDay;
}
}  // namespace

TEST(economy_prices_of_known_airports) {
    Tut2 t = tutorial2();
    printCost("TUTORIAL 2", t.ap);
    Airport demo = Airport::demo();
    printCost("DEMO", demo);
    Airport pier;
    if (pier.load("tests/data/user_pier.apt")) printCost("USER PIER", pier);
    Simple s = simpleTerminal();
    printCost("SIMPLE", s.ap);
    CHECK(airportCost(t.ap).total() > 0);
}

// A new airport pays for what is built when the operations start, and again for what is added.
TEST(economy_building_is_paid_when_operations_start) {
    Tut2 t = tutorial2();
    double value = airportCost(t.ap).total();
    Sim sim;
    sim.newGame(60e6, false);
    CHECK(sim.buildProblem(t.ap).empty());
    CHECK(fabs(sim.unpaidBuild(t.ap) - value) < 1);
    sim.attach(&t.ap, "");
    CHECK(fabs(sim.money - (60e6 - value - sim.today().v[L_FUELSTOCK])) < 1);   // and the depot's first fuel
    CHECK(fabs(sim.today().v[L_BUILD] - value) < 1);
    CHECK(fabs(sim.paidValue - value) < 1);
    CHECK(fabs(sim.unpaidBuild(t.ap)) < 1);
    // a stand more: only the stand is paid
    double before = sim.money;
    Stand st = t.ap.stands[0];
    st.id = 9999;
    st.name = "X1";
    st.pos = st.pos + Vec2{0, 400};
    t.ap.stands.push_back(st);
    double added = airportCost(t.ap).total() - value;
    CHECK(added > 10000);
    sim.attach(&t.ap, "");
    CHECK(fabs(before - sim.money - added) < 1);
    // taken away again: a quarter comes back
    t.ap.stands.pop_back();
    before = sim.money;
    sim.attach(&t.ap, "");
    CHECK(fabs(sim.money - before - added * kSalvage) < 1);
    CHECK(sim.today().v[L_SALVAGE] > 0);
}

// What the cash and the bank together cannot pay for is refused, with the sums in the message.
TEST(economy_too_costly_design_is_refused) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(10e6, false);
    std::string p = sim.buildProblem(t.ap);
    CHECK_MSG(p.find("NOT ENOUGH MONEY") != std::string::npos, p);
    Sim rich;
    rich.newGame(10e6, true);   // a sandbox builds anything
    CHECK(rich.buildProblem(t.ap).empty());
}

// The bank lends up to its limit, charges interest by the hour, and takes the money back.
TEST(economy_loans_and_interest) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    double limit = sim.creditLimit();
    CHECK(limit > 2e6);
    std::string m = sim.borrow(5e6);
    CHECK_MSG(sim.loan == 5e6, m);
    double cash = sim.money;
    sim.borrow(1e12);   // no more than it lends
    CHECK(sim.loan <= limit + 1);
    CHECK(sim.creditLeft() < 1000);
    CHECK(sim.money - cash <= limit - 5e6 + 1);
    sim.repay(1e12);
    CHECK(sim.loan == 0);
    sim.borrow(10e6);
    sim.speedIdx = 4;
    double t0 = sim.now;
    for (int i = 0; i < 600; i++) sim.update(0.1f);   // an hour
    double hours = (sim.now - t0) / 3600.0;
    double want = 10e6 * Sim::loanRate() * hours / (365.0 * 24.0);
    double got = sim.sumDays(0).v[L_INTEREST];
    CHECK_MSG(fabs(got - want) < want * 0.05 + 1, TextFormat("interest %.1f, expected %.1f", got, want));
    // cash below zero costs the overdraft rate on top
    sim.repay(1e12);
    sim.money = -1e6;
    double i0 = sim.sumDays(0).v[L_INTEREST];
    t0 = sim.now;
    for (int i = 0; i < 600; i++) sim.update(0.1f);
    hours = (sim.now - t0) / 3600.0;
    double od = sim.sumDays(0).v[L_INTEREST] - i0;
    double wantOd = (1e6 * Sim::overdraftRate() + sim.loan * Sim::loanRate()) * hours / (365.0 * 24.0);
    CHECK_MSG(fabs(od - wantOd) < wantOd * 0.1 + 1, TextFormat("overdraft interest %.1f, expected %.1f", od, wantOd));
}

// About ten times the offers of one-per-type, from more airlines of every business.
TEST(economy_market_has_many_more_offers) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.attach(&t.ap, "");
    std::set<std::string> types;
    std::set<int> airlines, kinds;
    for (auto& o : sim.offers) {
        types.insert(o.type);
        airlines.insert(o.airline);
        kinds.insert(Sim::airline(o.airline).kind);
    }
    printf("\n        %d offers of %d types from %d airlines", (int)sim.offers.size(), (int)types.size(), (int)airlines.size());
    CHECK(sim.offers.size() >= types.size() * 8);
    CHECK(airlines.size() >= 40);
    CHECK_EQ((int)kinds.size(), (int)CR_KINDS);
    // every key is its own, and the flight numbers of one airline do not overlap
    std::set<std::string> keys;
    for (auto& o : sim.offers) keys.insert(o.key);
    CHECK_EQ(keys.size(), sim.offers.size());
}

// Fees above an airline's limit: it does not sign, and a signed one ends at midnight.
TEST(economy_high_fees_send_airlines_away) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    int a = -1, b = -1;
    for (size_t i = 0; i < sim.offers.size() && b < 0; i++) {
        if (!sim.offerProblem((int)i).empty()) continue;
        if (a < 0) a = (int)i;
        else if (sim.offers[i].maxTariff < 1.6f) b = (int)i;
    }
    CHECK(a >= 0 && b >= 0);
    sim.setOffer(a, true);
    sim.setOffer(b, true);
    float high = sim.offers[b].maxTariff + 0.1f;
    sim.setTariff(high);
    // an unsigned offer below the level says why it does not sign
    int refused = 0;
    for (size_t i = 0; i < sim.offers.size(); i++)
        if (!sim.offers[i].active && sim.offers[i].maxTariff < sim.tariff && sim.offerProblem((int)i).find("FEES ARE TOO HIGH") != std::string::npos) refused++;
    CHECK(refused > 10);
    // the signed one stays until midnight, then goes; the one that pays enough stays
    sim.speedIdx = 4;
    sim.update(0.1f);
    CHECK(sim.offers[b].active);
    sim.now = floor(sim.now / 86400 + 1) * 86400 - 30;
    for (int i = 0; i < 20; i++) sim.update(0.1f);
    CHECK(!sim.offers[b].active);
    CHECK_EQ(sim.offers[a].active, sim.offers[a].maxTariff >= sim.tariff);
    CHECK_MSG(sim.moneyNote.find("FEES ARE TOO HIGH") != std::string::npos, sim.moneyNote);
    // and the fees themselves went up by the level
    const AircraftInfo* ac = aircraftById("A320");
    Sim::Fees f1 = sim.turnFees(ac, 1, 150, 150, 1, 45, 0);
    sim.setTariff(1.0f);
    Sim::Fees f0 = sim.turnFees(ac, 1, 150, 150, 1, 45, 0);
    CHECK(fabs(f1.total() / f0.total() - sim.offers[b].maxTariff - 0.1f) < 0.06);
    printf("\n        A320 TURNAROUND AT THE LIST PRICES: %s (LANDING %s, PASSENGERS %s, STAND %s, PARKING %s, HANDLING %s)", moneyText(f0.total()).c_str(),
           moneyText(f0.landing).c_str(), moneyText(f0.pax).c_str(), moneyText(f0.stand).c_str(), moneyText(f0.parking).c_str(), moneyText(f0.handling).c_str());
}

// General-aviation stands bring private aircraft, and they pay.
TEST(economy_general_aviation_stands_bring_private_aircraft) {
    Tut2 t = tutorial2();
    int ga = 0;
    for (auto& s : t.ap.stands)
        if (s.use == 0 && ga < 2 && s.boarding != Boarding::Jetway) { s.use = 1; ga++; }
    CHECK_EQ(ga, 2);
    Sim sim;
    sim.newGame(60e6, false);
    sim.gaShare = false;   // only on their own stands (test_airlines.cpp: on the airlines' as well)
    sim.attach(&t.ap, "");
    CHECK(sim.gaDemand() > 5);
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    std::set<int> seen;
    for (int i = 0; i < 12 * 600; i++) {   // twelve hours
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.airline >= 0) continue;
            const Stand* s = t.ap.findStand(f.stand);
            CHECK(s && s->use == 1);   // private aircraft only on GA stands
            seen.insert(f.id);
        }
    }
    DayBook all = sim.sumDays(0);
    printf("\n        %d private aircraft, %d visits paid, GA income %s", (int)seen.size(), (int)all.gaPax, moneyText(all.v[L_GA]).c_str());
    CHECK(seen.size() >= 3);
    CHECK(all.gaPax >= 2);
    CHECK(all.v[L_GA] > 2000);
    // a higher GA fee level: fewer come
    double d1 = sim.gaDemand();
    sim.setGaTariff(2.0f);
    CHECK(sim.gaDemand() < d1 * 0.5);
}

// One full day of a busy tutorial airport: what it earns against what it cost to build.
TEST(economy_a_day_of_the_tutorial_airport) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    double built = sim.paidValue;
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    sim.update(0.1f);
    int perDay = signAll(sim);
    Sim::Forecast fc = sim.forecastDay();
    // the second day: the first one also buys the depot's first fuel
    for (int i = 0; i < 24 * 600; i++) sim.update(0.1f);
    DayBook first = sim.sumDays(0);
    int handled0 = sim.handled;
    for (int i = 0; i < 24 * 600; i++) sim.update(0.1f);
    DayBook all = sim.sumDays(0);
    for (int i = 0; i < L_COUNT; i++) all.v[i] -= first.v[i];
    double op = all.opIncome() - all.opCost();
    printf("\n        BUILT FOR %s, %d FLIGHTS A DAY SIGNED, %d HANDLED ON THE SECOND DAY", moneyText(built).c_str(), perDay, sim.handled - handled0);
    printf("\n        FORECAST A DAY: IN %s  OUT %s", moneyText(fc.in()).c_str(), moneyText(fc.out()).c_str());
    printf("\n        THE SECOND DAY:");
    for (int i = 0; i < L_COUNT; i++) if (all.v[i] > 0.5 && !ledgerInvest(i)) printf(" %s %s,", Sim::ledgerName(i), moneyText(all.v[i]).c_str());
    printf("\n        OPERATING PROFIT %s A DAY: THE AIRPORT PAYS FOR ITSELF IN %.0f DAYS", moneyText(op).c_str(), op > 0 ? built / op : -1.0);
    CHECK(op > 0);
    CHECK(all.v[L_LANDING] > 0 && all.v[L_PAX] > 0 && all.v[L_HANDLING] > 0);
    CHECK(all.v[L_WAGES] > 0 && all.v[L_UPKEEP] > 0);
    CHECK(fc.in() > 0);
}
