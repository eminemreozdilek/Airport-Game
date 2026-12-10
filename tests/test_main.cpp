// test_main.cpp - runs the tests.
//   bin\tests.exe              every test
//   bin\tests.exe <filter>     the tests whose name contains <filter>
//   bin\tests.exe --diag <file.apt>   what the walking grid finds in a saved airport, with the advice
#include "test.h"
#include "airport.h"
#include "termnav.h"
#include <chrono>
#include <cstring>

int U = 1;   // UI scale (main.cpp defines it in the game)
int gChecks = 0, gFails = 0;

std::vector<TestCase>& testRegistry() {
    static std::vector<TestCase> r;
    return r;
}

static int diag(const char* file) {
    Airport ap;
    if (!ap.load(file)) { printf("cannot load %s\n", file); return 2; }
    printf("%s: %zu runways, %zu stands, %zu terminals\n", file, ap.runways.size(), ap.stands.size(), ap.terminals.size());
    for (auto& t : ap.terminals) {
        TermNav& nav = navFor(t);
        int joins = 0;
        for (auto& L : nav.links) if (L.kind != 2) joins++;
        printf("TERMINAL %s: %zu floors, %d stair/escalator/lift joins, %zu gates, %zu entrances, %zu belts, %zu problems\n", t.name.c_str(),
               t.floors.size(), joins, nav.gates.size(), nav.doors.size(), nav.belts.size(), nav.issues.size());
        for (auto& is : nav.issues) printf("  F%d %6.0f,%-6.0f %s\n", is.floor, is.at.x, is.at.y, is.text.c_str());
    }
    for (auto& s : ap.stands)
        if (s.use == 0 && !ap.gateOfStand(s)) printf("STAND %s (%s) has no gate for its passengers\n", s.name.c_str(), boardingName(s.boarding));
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 3 && !strcmp(argv[1], "--diag")) return diag(argv[2]);
    const char* filter = argc >= 2 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (auto& t : testRegistry()) {
        if (filter && !strstr(t.name, filter)) continue;
        int before = gFails;
        auto s0 = std::chrono::steady_clock::now();
        printf("%-52s", t.name);
        fflush(stdout);
        t.fn();
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count();
        run++;
        if (gFails > before) { failed++; printf("  ... FAILED (%.0f ms)\n", ms); }
        else printf("  ok  (%.0f ms)\n", ms);
        fflush(stdout);
    }
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("\n%d test(s), %d check(s), %d failed check(s), %d failed test(s)  [%.1f s]\n", run, gChecks, gFails, failed, sec);
    return failed ? 1 : 0;
}
