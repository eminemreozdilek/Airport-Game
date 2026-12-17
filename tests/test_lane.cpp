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
    if (!file) CHECK_MSG(sim.diverted <= 3, TextFormat("%d diverted", sim.diverted));   // the first wave: every stand taken at once
    CHECK(sim.handled >= hours * 4);
}
