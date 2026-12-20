// test_lane.cpp - a player's apron: one taxi lane between two rows of stands, the stands' lead-ins
// joining it 10-60 m apart (less than an aircraft is long). Aircraft taxiing along it, pushing back
// onto it and turning in must never lock each other: nobody waits for a junction for ever.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

using namespace kit;

namespace {
void copyFile(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
}

// The longest a flight has stood still for other traffic: giving way at a junction, or behind
// another aircraft (waiting for a stand or for the runway is not counted).
struct Waits {
    std::map<int, double> since;   // flight id -> when it stopped
    double longest = 0;
    std::string what;
    void look(const Sim& sim) {
        for (auto& f : sim.flights) {
            bool ground = f.ph == Phase::TaxiIn || f.ph == Phase::TaxiOut || f.ph == Phase::Pushback;
            bool traffic = f.wait.find("AT A TAXI JUNCTION") != std::string::npos || f.wait.find("ON THE TAXI PATH") != std::string::npos;
            if (!ground || f.v > 0.05f || !traffic) { since.erase(f.id); continue; }
            auto it = since.find(f.id);
            if (it == since.end()) { since[f.id] = sim.now; continue; }
            double w = sim.now - it->second;
            if (w > longest) { longest = w; what = f.call + " " + f.ac->id + ": " + f.wait; }
        }
    }
};
}  // namespace

TEST(lane_stands_close_together_never_lock) {
    // LANEAPT=file.apt: a saved airport with its contracts (file.apt.ops) instead
    const char* file = getenv("LANEAPT");
    std::string path = file ? file : "tests/data/user_lane.apt";
    Airport ap;
    CHECK(ap.load(path));
    if (file) copyFile(path + ".ops", "build/lane.apt.ops");
    else remove("build/lane.apt.ops");
    Sim sim;
    sim.attach(&ap, "build/lane.apt");
    sim.setOpen(true, true);   // every stand taken at once: the busiest start there is
    sim.speedIdx = 4;
    sim.update(0.1f);
    if (!file) {   // the contracts the COO page lets the player sign: every flight finds a stand
        for (size_t i = 0; i < sim.offers.size(); i++) sim.setOffer((int)i, false);
        int perDay = 0;
        for (size_t i = 0; i < sim.offers.size(); i++) {
            int c = 0;
            if (!sim.offerProblem((int)i, &c).empty() || c > 0) continue;
            sim.setOffer((int)i, true);
            perDay += sim.offers[i].perDay;
        }
        printf("\n        %d flights a day signed", perDay);
        CHECK(perDay >= 60);
    }
    Waits w;
    int shown = 0;
    int hours = getenv("LANEHOURS") ? atoi(getenv("LANEHOURS")) : 12;
    for (int i = 0; i < hours * 600; i++) {
        sim.update(0.1f);
        if (i % 5 == 0) w.look(sim);
        if (getenv("LANEHOLD") && i % 600 == 300) {
            std::map<std::string, int> why;
            for (auto& f : sim.flights) if (f.ph == Phase::Holding) why[f.wait.substr(0, 70)]++;
            printf("\n  %s ground %d:", Sim::hhmm(sim.now).c_str(), (int)std::count_if(sim.flights.begin(), sim.flights.end(), [&](const Flight& f) { return sim.onGround(f) && f.ph != Phase::Parked; }));
            for (auto& [k, v] : why) printf(" [%d x %s]", v, k.c_str());
        }
        if (getenv("LANEDBG") && w.longest > 900 && !shown++) {
            printf("\n  -- %s", Sim::hhmm(sim.now).c_str());
            for (auto& f : sim.flights)
                if (!f.wait.empty() && f.v < 0.05f && (f.ph == Phase::TaxiIn || f.ph == Phase::TaxiOut || f.ph == Phase::Pushback))
                    printf("\n     %s %s %s at (%.0f,%.0f): %s\n        %s", f.call.c_str(), f.ac->id, phaseName(f.ph), f.pose.pos.x, f.pose.pos.y, f.wait.c_str(),
                           sim.groundDump(f.id).c_str());
        }
    }
    printf("\n        handled %d, diverted %d, longest wait on the ground %.0f min (%s)", sim.handled, sim.diverted, w.longest / 60, w.what.c_str());
    CHECK_MSG(w.longest < 15 * 60, TextFormat("%s waited %.0f min", w.what.c_str(), w.longest / 60));
    if (!file) CHECK_MSG(sim.diverted <= 5, TextFormat("%d diverted", sim.diverted));   // the first wave: every stand taken at once
    CHECK(sim.handled >= hours * 4);
}

// Two parallel runways: the aircraft from one side take off on the runway that those from the other side cross
// and use as well. Both wait at the two ends of one taxi path over it. Nobody takes the junction in the middle
// of the runway before he has the runway, and nobody is cleared to cross while another one stands before him.
TEST(lane_two_sides_of_one_runway_do_not_lock) {
    Airport ap;
    runway(ap, {-1500, 0}, {1500, 0});
    runway(ap, {-1500, -500}, {1500, -500});
    area(ap, EntType::Apron, box(-400, 160, 400, 330));
    area(ap, EntType::Apron, box(-400, -330, 400, -160));
    std::vector<int> st;
    for (int i = 0; i < 8; i++) { st.push_back(stand(ap, {-330.0f + i * 92, 280}, 90)); }
    for (int i = 0; i < 8; i++) { st.push_back(stand(ap, {-330.0f + i * 92, -290}, -90)); }
    path(ap, {{-1000, 190}, {1000, 190}}, 23);
    path(ap, {{-1000, -200}, {1000, -200}}, 23);
    for (float x : {-1000.0f, 1000.0f}) { path(ap, {{x, 190}, {x, 0}}, 23); path(ap, {{x, 0}, {x, -200}}, 23); path(ap, {{x, -200}, {x, -500}}, 23); }
    for (size_t i = 0; i < st.size(); i++) { const Stand* s = ap.findStand(st[i]); path(ap, {s->entrance(), {s->pos.x, i < 8 ? 190.0f : -200.0f}}, 23); }
    ap.normalizeJoins();
    ap.resolve();
    Sim sim;
    sim.newGame(60e6, true);
    sim.attach(&ap, "");
    CHECK_MSG(sim.openProblem().empty() || sim.offers.size() > 0, sim.openProblem());
    sim.setRwyMode(0, Sim::RM_DEP);
    sim.setRwyMode(1, Sim::RM_ARR);
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size() && perDay < 110; i++) {
        int c = 0;
        if (sim.offers[i].night || sim.offers[i].hubOnly || !sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        perDay += sim.offers[i].perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    double longest = 0;
    std::string what;
    for (double end = sim.now + 14 * 3600; sim.now < end;) {
        sim.update(0.1f);
        for (auto& f : sim.flights)
            if ((f.ph == Phase::TaxiIn || f.ph == Phase::TaxiOut || f.ph == Phase::HoldShort || f.ph == Phase::LineUp) && !f.wait.empty() && f.v < 0.1f && sim.now - f.waitSince > longest) {
                longest = sim.now - f.waitSince;
                what = f.call + " " + f.wait;
            }
    }
    printf("   %d flights a day, %d handled, %d diverted, the longest wait on the ground %.0f min (%s)", perDay, sim.handled, sim.diverted, longest / 60, what.c_str());
    if (getenv("LANEDBG")) printf("\n%s\n", sim.dump().c_str());
    CHECK(perDay >= 60);
    CHECK(sim.handled >= perDay / 2);
    CHECK(longest < 20 * 60);
}

// REMOVE: the aircraft flies away from where it stands, and the visit counts as a perfect one.
TEST(lane_a_stuck_aircraft_is_taken_out_of_the_game) {
    Tut2 k = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&k.ap, "");
    sim.signBest(12);
    sim.setOpen(true);
    sim.speedIdx = 3;
    int done = 0;
    for (double end = sim.now + 12 * 3600; sim.now < end && done < 12;) {
        for (int i = 0; i < 100; i++) sim.update(0.1f);
        for (auto& f : sim.flights) {
            // at the stand in the middle of it, on the taxi path, in the hold: one of each in turn
            bool take = done % 2 == 0 ? f.ph == Phase::Parked && f.brdOpen && !f.doorsClosed : f.ph == Phase::TaxiIn || f.ph == Phase::TaxiOut || f.ph == Phase::Holding;
            if (!take || f.airline < 0) continue;
            int id = f.id, al = f.airline, missed = sim.missedPax, handled = sim.handled, late = sim.airlineBook[al].late;
            bool paid = f.paid;
            double money = sim.money;
            float rel = sim.relations[al].v;
            sim.flyAway(id);
            done++;
            CHECK(sim.missedPax <= missed && sim.airlineBook[al].late == late && sim.relations[al].v >= rel);
            CHECK_EQ(sim.handled, handled + (paid ? 0 : 1));
            if (!paid) CHECK(sim.money > money);
            CHECK(!sim.flyAway(id).empty());   // twice does nothing
            CHECK_EQ(sim.handled, handled + (paid ? 0 : 1));
            for (auto& v : sim.vehicles) CHECK(v.flight != id);
            break;
        }
    }
    for (int i = 0; i < 2000; i++) sim.update(0.1f);
    for (auto& f : sim.flights) CHECK(!f.lifted || f.ph == Phase::Done);
    CHECK_EQ(done, 12);
    CHECK_EQ(sim.paxAudit().lost, 0);
    CHECK(sim.handled > 12);
}
