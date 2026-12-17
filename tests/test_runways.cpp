// test_runways.cpp - several runways at once: the names of parallel runways, how runways depend on
// each other, what AUTO uses each one for, the ATC tower's view, and the case where one runway can
// only be reached across another: every crossing cleared by the tower, nobody crossing in front of a
// take-off, and the traffic still flows.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <algorithm>

using namespace kit;

namespace {
// Signs contracts that find their stands until there are `perStand` flights a day per airline stand.
void signBusy(Sim& sim, const Airport& ap, int perStand) {
    int stands = 0, perDay = 0;
    for (auto& s : ap.stands) if (s.use == 0) stands++;
    for (auto& o : sim.offers) if (o.active) perDay += o.perDay;
    for (size_t i = 0; i < sim.offers.size() && perDay < stands * perStand; i++) {
        int c = 0;
        if (sim.offers[i].active || !sim.offerProblem((int)i, &c).empty() || c > 0) continue;
        sim.setOffer((int)i, true);
        perDay += sim.offers[i].perDay;
    }
}
bool onStrip(const Runway& r, Vec2 p, float extra = 0) { return distPointSeg(p, r.a, r.b) < r.width * 0.5f + extra; }
}  // namespace

TEST(runway_parallel_designators) {
    Airport ap;
    runway(ap, {-1200, 0}, {1200, 0});
    runway(ap, {1200, 900}, {-1200, 900});   // drawn the other way round
    // looking east (09) the north runway is on the left
    CHECK_MSG(ap.runways[0].name == "09R/27L", ap.runways[0].name);
    CHECK_MSG(ap.runways[1].name == "27R/09L", ap.runways[1].name);
    runway(ap, {-1200, 450}, {1200, 450});
    CHECK_MSG(ap.runways[0].name == "09R/27L" && ap.runways[1].name == "27R/09L" && ap.runways[2].name == "09C/27C",
              ap.runways[0].name + " " + ap.runways[1].name + " " + ap.runways[2].name);
    // one runway alone keeps its plain name, saved and loaded the same
    Airport one;
    runway(one, {0, -1000}, {0, 1000});
    CHECK_MSG(one.runways[0].name == "36/18", one.runways[0].name);
}

TEST(runway_relations) {
    Airport ap;
    runway(ap, {-1200, 0}, {1200, 0});        // 0
    runway(ap, {-1200, 500}, {1200, 500});    // 1: 500 m beside 0
    runway(ap, {-1200, 1400}, {1200, 1400});  // 2: 900 m beside 1
    runway(ap, {-1200, 2600}, {1200, 2600});  // 3: 1200 m beside 2
    runway(ap, {0, -800}, {600, 800});        // 4: across 0 and 1
    Sim sim;
    sim.attach(&ap, "");
    CHECK_EQ(sim.rwyRelation(0, 1), 2);
    CHECK_EQ(sim.rwyRelation(1, 2), 3);
    CHECK_EQ(sim.rwyRelation(2, 3), 4);
    CHECK_EQ(sim.rwyRelation(0, 4), 1);
    CHECK_EQ(sim.rwyRelation(1, 4), 1);
    CHECK_EQ(sim.rwyRelation(3, 4), 0);
}

TEST(runway_wake_spacing_table) {
    CHECK_EQ(wakeCat(aircraftById("A320")), 1);
    CHECK_EQ(wakeCat(aircraftById("B77W")), 2);
    CHECK(arrivalSpacing(2, 1) > arrivalSpacing(1, 1));    // a medium behind a heavy waits longer
    CHECK(arrivalSpacing(1, 2) == arrivalSpacing(1, 1));   // a heavy behind a medium does not
    CHECK(departureSpacing(2, 1) > departureSpacing(1, 1));
}

TEST(tower_must_see_the_runway_ends) {
    Airport ap;
    runway(ap, {-1500, 0}, {1500, 0});
    CHECK_MSG(has(towerProblems(ap).empty() ? "" : towerProblems(ap)[0], "NO ATC TOWER"), "a runway and no tower");
    int t = area(ap, EntType::Terminal, box(-200, 200, 200, 280));
    ap.findPoly(EntType::Terminal, t)->height = 30;
    // a low tower right behind the terminal: the terminal hides the runway
    int tw = area(ap, EntType::Tower, box(-10, 300, 10, 320));
    PolyArea* tower = ap.findPoly(EntType::Tower, tw);
    tower->height = 22;
    std::vector<std::string> p = towerProblems(ap);
    CHECK_MSG(!p.empty() && has(p[0], "BEHIND"), p.empty() ? "(nothing)" : p[0]);
    // raised, it looks over the roof
    tower->height = 60;
    p = towerProblems(ap);
    CHECK_MSG(p.empty(), p.empty() ? "" : p[0]);
    // too far from a runway end
    runway(ap, {-1500, -3000}, {-9000, -3000});
    p = towerProblems(ap);
    CHECK_MSG(!p.empty() && has(p[0], "TOO FAR"), p.empty() ? "(nothing)" : p[0]);
    // saved and loaded with the airport
    std::string f = "build/test_tower.apt";
    CHECK(ap.save(f));
    Airport b;
    CHECK(b.load(f));
    CHECK_EQ((int)b.towers.size(), 1);
    if (!b.towers.empty()) CHECK(fabsf(b.towers[0].height - 60) < 0.01f);
    remove(f.c_str());
}

TEST(runway_auto_parallels_split_arrivals_and_departures) {
    // the tutorial airport: two parallel runways 900 m apart. AUTO: the south one, nearer the
    // stands, takes the departures, the north one the arrivals.
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    CHECK_EQ(sim.rwyRelation(0, 1), 3);
    CHECK_EQ(sim.rwyUse[0], 2);
    CHECK_EQ(sim.rwyUse[1], 1);
    // the COO closes the north runway: the south one does both
    sim.setRwyMode(1, Sim::RM_CLOSED);
    CHECK_EQ(sim.rwyUse[0], 3);
    CHECK_EQ(sim.rwyUse[1], 0);
    // ... or makes it the departure runway: the other AUTO one takes the arrivals
    sim.setRwyMode(1, Sim::RM_DEP);
    CHECK_EQ(sim.rwyUse[1], 2);
    CHECK(sim.rwyUse[0] & 1);
}

TEST(runway_crossing_to_the_outer_parallel) {
    // The tutorial airport with its second runway moved south of the first, 400 m out: the only way
    // from it to the aprons crosses the inner runway. Arrivals land on the outer runway and cross the
    // inner one, where the departures take off.
    Tut2 k = tutorial2();
    Airport& ap = k.ap;
    ap.runways[1].a = {-1200, -400};
    ap.runways[1].b = {1200, -400};
    ap.resolve();
    ap.normalizeJoins();
    bool crossesInner = false;
    for (auto& p : ap.paths)
        if (p.pts.size() >= 2 && fabsf(p.pts.front().y + 400) < 1 && p.pts.back().y > 100) crossesInner = true;
    CHECK_MSG(crossesInner, "the link path should now run from the outer runway across the inner one");
    ap.save("build/rwy_cross.apt");   // for pictures: Aerodrome --load build/rwy_cross.apt --shot ...
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    sim.update(0.1f);
    CHECK_EQ(sim.rwyRelation(0, 1), 2);
    CHECK_EQ(sim.rwyUse[0], 2);   // inner: departures
    CHECK_EQ(sim.rwyUse[1], 1);   // outer: arrivals
    signBusy(sim, ap, 8);
    const Runway& inner = ap.runways[0];
    int unsafe = 0, crossed = 0, landedOuter = 0, departedInner = 0;
    std::string first;
    std::vector<int> seenCross, seenLand, seenDep;
    auto seen = [](std::vector<int>& v, int id) {
        if (std::find(v.begin(), v.end(), id) != v.end()) return false;
        v.push_back(id);
        return true;
    };
    for (int i = 0; i < 6 * 600; i++) {   // six hours
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.ph == Phase::Rollout && f.rwy == 1 && seen(seenLand, f.id)) landedOuter++;
            if (f.ph == Phase::Takeoff && f.rwy == 0 && seen(seenDep, f.id)) departedInner++;
            for (auto& x : f.xings)
                if (x.rwy == 0 && x.cleared && seen(seenCross, f.id)) crossed++;
        }
        // nobody on the inner runway's strip while an aircraft rolls for take-off or lands there
        for (auto& a : sim.flights) {
            if (!((a.ph == Phase::Takeoff && a.pose.alt < 5) || a.ph == Phase::Rollout) || a.rwy != 0) continue;
            for (auto& b : sim.flights) {
                if (b.id == a.id || !sim.onGround(b) || b.ph == Phase::LineUp || b.rwy == 0) continue;
                if (!onStrip(inner, b.pose.pos, 10)) continue;
                unsafe++;
                if (first.empty()) first = sim.clockText() + " " + b.call + " (" + phaseName(b.ph) + ") on the strip while " + a.call + " " + phaseName(a.ph);
            }
        }
    }
    char b[200];
    snprintf(b, sizeof b, "landed on the outer runway %d, crossed the inner one %d, took off from it %d, handled %d, diverted %d, go-arounds %d",
             landedOuter, crossed, departedInner, sim.handled, sim.diverted, sim.goArounds);
    CHECK_MSG(unsafe == 0, std::string(b) + "\n           " + first);
    CHECK_MSG(landedOuter >= 8 && crossed >= 8, b);
    CHECK_MSG(departedInner >= 8, b);
    CHECK_MSG(sim.diverted <= 1, b);
    printf("\n        %s", b);
}

TEST(landing_roll_three_segments) {
    // ICAO Doc 9157 Part 2, 1.3.12, for an A330-300 (about 142 kt over the threshold): touchdown 450 m,
    // transition 5 x (Vth - 10 kt) = about 660 m, braking at 1.5 m/s2 from Vth - 15 kt to 30 kt.
    const AircraftInfo* a = aircraftById("A333");
    float kt = 0.5144f, vth = a->vapp / kt;
    LandingRoll r = landingRoll(a->vapp, 3500);
    CHECK_EQ(r.td, 450.0f);
    CHECK(fabsf(r.trans - 5 * (vth - 10) * kt * 2) < 15);   // 5 x (Vth-10) in kt gives metres
    float icao = 450 + 5 * (vth - 10) + ((vth - 15) * (vth - 15) - 30 * 30) / (8 * 1.5f);
    float ours = landingExitDist(a->vapp, 3500, 1.5f, 30 * kt, 0);
    CHECK_MSG(fabsf(ours - 20 - icao) < 0.05f * icao,   // ICAO's knot form rounds 1/7.56 to 1/8
               TextFormat("ICAO %.0f m, ours %.0f m", icao, ours));
    // an A330 can never turn off before about 1 800 m, even braking firmly
    CHECK(landingExitDist(a->vapp, 3500, kBrakeFirm, 15, a->L) > 1800);
    // slower types: touchdown 250 m (approach category A or B)
    CHECK_EQ(landingRoll(aircraftById("AT76")->vapp, 2000).td, 250.0f);
    CHECK(landingRoll(aircraftById("AT76")->vapp, 600).td < 200);   // a short strip: earlier
    // the table, for the README and the help screen
    const char* ids[] = {"AT76", "DH8D", "E190", "A320", "B737", "A20N", "A333", "A339", "B77W", "A388"};
    printf("\n        first exit past the threshold: normal (2.2 / 1.5 m/s2) and firm (3 m/s2), turning off at taxi speed");
    for (const char* id : ids) {
        const AircraftInfo* ac = aircraftById(id);
        if (!ac) continue;
        float vex = ac->code >= 'D' ? 10.0f : 12.0f;
        printf("\n        %-5s %-22s %3.0f kt  normal %4.0f-%4.0f m  firm %4.0f m", id, ac->name, ac->vapp / kt,
               landingExitDist(ac->vapp, 3500, kBrakeNormal, vex, ac->L), landingExitDist(ac->vapp, 3500, kBrakeNormalMin, vex, ac->L),
               landingExitDist(ac->vapp, 3500, kBrakeFirm, vex, ac->L));
    }
}

namespace {
// Runs a busy airport for `hours` and checks every arrival that turns off (rather than backtracking)
// leaves the runway no earlier than firm braking allows for its type.
void landingsObeyTheRule(Airport& ap, int hours, const char* label) {
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    sim.update(0.1f);
    signBusy(sim, ap, 8);
    struct Roll { int id; Vec2 td; int rwy; bool done; };
    std::vector<Roll> rolls;
    int landed = 0, early = 0, back = 0;
    std::string worst, table;
    for (int i = 0; i < hours * 600; i++) {
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            Roll* r = nullptr;
            for (auto& x : rolls) if (x.id == f.id) r = &x;
            if (f.ph == Phase::Rollout && !r) { rolls.push_back({f.id, f.pose.pos, f.rwy, false}); continue; }
            if (!r || r->done || f.rwy != r->rwy) continue;
            const Runway& rw = ap.runways[r->rwy];
            if (onStrip(rw, f.pose.pos, -rw.width * 0.25f)) continue;
            r->done = true;
            landed++;
            if (f.backtrack) { back++; if (table.size() < 1400) table += TextFormat("\n        %-8s %-24s backtracked", f.call.c_str(), f.ac->name); continue; }
            Vec2 thr = dist(r->td, rw.a) < dist(r->td, rw.b) ? rw.a : rw.b;
            Vec2 d = normalize(rw.a + rw.b - thr * 2);
            float at = dot(f.pose.pos - thr, d), need = landingExitDist(f.ac->vapp, rw.length(), kBrakeFirm, 15, f.ac->L) - 0.25f * f.ac->L - 20;
            if (table.size() < 1400) table += TextFormat("\n        %-8s %-24s left at %4.0f m (firm braking needs %4.0f)", f.call.c_str(), f.ac->name, at, need);
            if (at < need) { early++; if (worst.empty()) worst = TextFormat("%s %s left at %.0f m, needs %.0f", f.call.c_str(), f.ac->name, at, need); }
        }
    }
    CHECK_MSG(landed >= 8, TextFormat("%s: only %d landings", label, landed));
    CHECK_MSG(early == 0, worst);
    printf("\n        %s: %d landings, %d backtracked, handled %d%s", label, landed, back, sim.handled, table.c_str());
}
}  // namespace

TEST(landing_aircraft_turn_off_no_earlier_than_the_rule) {
    Tut2 k = tutorial2();
    landingsObeyTheRule(k.ap, 5, "TUTORIAL 2");
    Airport demo = Airport::demo();
    landingsObeyTheRule(demo, 5, "DEMO");
}
