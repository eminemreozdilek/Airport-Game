// test_passengers.cpp - what passengers do besides standing in lines: how they get to the airport and away
// (car parks, stations), where they spend their waiting time, what they think of it all, and their bags.
#include "economy.h"
#include "kit.h"
#include "landside.h"
#include "savegame.h"
#include "test.h"
#include <algorithm>
#include <cmath>

using namespace kit;

namespace {

PolyArea zoneOf(int kind, float L, float W, float rot = 0, Vec2 at = {0, 0}) {
    PolyArea p;
    p.id = 1;
    p.name = "X";
    p.kind = kind;
    p.height = 15;
    Vec2 f = {cosf(rot), sinf(rot)}, s = {-sinf(rot), cosf(rot)};
    p.pts = {at - f * (L / 2) - s * (W / 2), at + f * (L / 2) - s * (W / 2), at + f * (L / 2) + s * (W / 2), at - f * (L / 2) + s * (W / 2)};
    return p;
}

int freeArea(Airport& ap, int kind, const std::vector<Vec2>& pts) { return area(ap, EntType::FreeZone, pts, kind); }

// A closed room with a use on the secured side, w x d metres, its door in the north wall.
void room(Airport& ap, int t, int fl, TZoneType use, float x, float y, float w, float d) {
    wall(ap, t, fl, {{x, y}, {x + w, y}, {x + w, y + d}, {x, y + d}, {x, y}});
    item(ap, t, fl, ItemType::Door, {x + w * 0.5f, y + d}, 90);
    zone(ap, t, fl, use, {{x + w * 0.5f, y + d * 0.5f}});
}

// One long terminal, remote stands south of it, the landside north of it.
struct Field { Airport ap; int term = -1; };
Field field(int stands, int security = 5, int desks = 14) {
    Field r;
    Airport& ap = r.ap;
    runway(ap, {-1000, -700}, {2400, -700}, 45);
    r.term = area(ap, EntType::Terminal, box(0, 0, 260, 90));
    floors(ap, r.term, 1);
    item(ap, r.term, 0, ItemType::Entrance, {60, 90});
    item(ap, r.term, 0, ItemType::Entrance, {200, 90});
    wall(ap, r.term, 0, {{0, 56}, {260, 56}});
    zone(ap, r.term, 0, TZoneType::Secured, box(0, 0, 260, 56));
    for (int i = 0; i < security; i++) item(ap, r.term, 0, ItemType::Security, {110.0f + 8 * i, 56});
    item(ap, r.term, 0, ItemType::ExitDoor, {230, 56}, -90);
    item(ap, r.term, 0, ItemType::ExitDoor, {240, 56}, -90);
    for (int i = 0; i < desks; i++) item(ap, r.term, 0, ItemType::CheckIn, {30.0f + 6.0f * i, 80}, 90);
    item(ap, r.term, 0, ItemType::Baggage, {226, 34});
    item(ap, r.term, 0, ItemType::Baggage, {250, 34}, 0);
    for (int i = 0; i < 4; i++) {
        int g = item(ap, r.term, 0, ItemType::BusGate, {25.0f + i * 45.0f, 0}, -90);
        gateKit(ap, term(ap, r.term), 0, g, nullptr, 1);
    }
    area(ap, EntType::Apron, box(-40, -420, 420, 0));
    for (int i = 0; i < stands; i++) {
        int id = stand(ap, {0.0f + i * 50.0f, -200}, 90, 'C');
        (void)id;
    }
    path(ap, {{-60, -290}, {400, -290}}, 18);
    path(ap, {{-60, -290}, {-60, -700}}, 18);
    for (auto& s : ap.stands) path(ap, {{s.pos.x, -290}, s.entrance()}, 18);
    area(ap, EntType::VehiclePark, box(420, -300, 480, -200), VP_GSE);
    area(ap, EntType::VehiclePark, box(420, -190, 470, -150), VP_DEPOT);
    ap.resolve();
    return r;
}

// Signs short flights until there are n a day; opens.
int start(Sim& sim, const Airport& ap, int perDay) {
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&ap, "");
    int n = 0;
    for (size_t i = 0; i < sim.offers.size() && n < perDay; i++) {
        Offer& o = sim.offers[i];
        int c = 0;
        if (o.night || o.hubOnly) continue;
        o.intl = false;
        if (!sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        n += o.perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    return n;
}

struct Seen { int inside = 0, visiting = 0, outside = 0, seated = 0, strayed = 0, lost = 0; };
Seen run(Sim& sim, const Airport& ap, double hours) {
    Seen s;
    double next = sim.now;
    for (double end = sim.now + hours * 3600; sim.now < end;) {
        sim.update(0.1f);
        if (sim.now < next) continue;
        next = sim.now + 120;
        PaxCount c = sim.paxCount();
        s.inside = std::max(s.inside, c.inside);
        s.visiting = std::max(s.visiting, c.visiting);
        s.outside = std::max(s.outside, c.outside);
        s.seated = std::max(s.seated, c.seated);
        PaxAudit a = sim.paxAudit();
        s.strayed += a.outside;
        s.lost += a.lost;
        std::vector<SimPerson> l;
        sim.people(l);
        for (auto& p : l)   // who is outdoors walks round the buildings, and never on the apron (passengers on their way to a car)
            if (p.pax >= 0 && p.floor < 0) {
                for (auto& t : ap.terminals) { Vec2 on, out; if (pointInPoly(p.pos, t.pts) && nearestWall(t, p.pos, on, out) && dist(on, p.pos) > 1.5f) s.strayed++; }
                for (auto& q : ap.aprons) if (pointInPoly(p.pos, q.pts)) s.strayed++;
            }
    }
    return s;
}

}  // namespace

TEST(landside_every_kind_fits_into_its_place) {
    for (int k = FK_CARPARK; k < FK_KINDS; k++)
        for (float rot : {0.0f, 0.6f, 1.5708f, 2.9f}) {
            const FreeKindDef& d = freeKind(k);
            PolyArea good = zoneOf(k, d.l0, d.w0, rot, {100, 50}), least = zoneOf(k, d.minL, d.minW, rot), small = zoneOf(k, d.minL - 3, d.minW, rot);
            const LandLayout& g = landLayout(good);
            CHECK(g.ok && g.problem.empty() && g.perHour > 0);
            for (auto* v : {&g.bays, &g.wait, &g.tracks}) for (auto& b : *v) CHECK(pointInPoly(b.pos, good.pts));
            CHECK(landCars(k) == (g.cars > 0));
            CHECK(landStation(k) == (g.period > 0));
            CHECK(landLayout(least).ok);
            CHECK(!landLayout(small).ok && landLayout(small).problem.find("DO THIS") != std::string::npos);
            // cars do not stand in one another
            if (landCars(k))
                for (size_t i = 0; i < g.bays.size(); i++) for (size_t j = i + 1; j < g.bays.size(); j++) CHECK(dist(g.bays[i].pos, g.bays[j].pos) > 2.45f);
        }
    PolyArea big = zoneOf(FK_CARPARK, 150, 100), house = zoneOf(FK_GARAGE, 70, 38);
    int one = 0;
    house.height = 6;
    one = landLayout(house).cars;
    house.height = 24;
    printf("   car park 150 x 100 m: %d cars; garage 70 x 38 m: %d on two levels, %d on eight", landLayout(big).cars, one, landLayout(house).cars);
    CHECK(landLayout(big).cars > 350 && landLayout(big).cars < 750);
    CHECK_EQ(landLayout(house).cars, one * 4);
    CHECK(landsidePrice(house) > landsidePrice(zoneOf(FK_CARPARK, 70, 38)) * 4);
    CHECK_EQ(landsidePrice(zoneOf(FK_PLAIN, 100, 100)), 0.0);
}

TEST(landside_the_timetable) {
    PolyArea p = zoneOf(FK_TRAIN, 130, 24);
    const LandLayout& l = landLayout(p);
    CHECK_EQ(l.lanes(), 2);
    for (double t = 1000; t < 9000; t += 77)
        for (int lane = 0; lane < 2; lane++) {
            double a = landArrival(l, 5, lane, t), d = landDeparture(l, 5, lane, t);
            CHECK(a <= t && a > t - l.period);
            CHECK(d > t && d <= t + l.period);
        }
}

TEST(landside_ways_go_round_what_is_built) {
    Field f = field(4);
    int car = freeArea(f.ap, FK_CARPARK, box(0, 150, 110, 220)), metro = freeArea(f.ap, FK_METRO, box(180, 130, 204, 146));
    int side = freeArea(f.ap, FK_BUS, box(-120, 0, -60, 30)), far = freeArea(f.ap, FK_TAXI, box(2000, 900, 2060, 920));
    const LandPlan& pl = landPlan(f.ap);
    CHECK_EQ((int)pl.places.size(), 4);
    for (auto& k : pl.places) {
        if (k.id == far) { CHECK(k.ways.empty() && k.problem.find("DO THIS") != std::string::npos); continue; }
        CHECK(k.problem.empty());
        CHECK_EQ((int)k.ways.size(), 2);
        for (auto& w : k.ways) {
            CHECK(w.len > 10 && w.len < kLandWalk);
            for (size_t i = 0; i + 1 < w.pts.size(); i++)
                for (float u = 0; u <= 1; u += 0.1f) {
                    Vec2 q = lerp(w.pts[i], w.pts[i + 1], u);
                    for (auto& t : f.ap.terminals) CHECK(!pointInPoly(q, t.pts));
                    for (auto& t : f.ap.aprons) CHECK(!pointInPoly(q, t.pts));
                }
            CHECK(insideOrOn(w.pts.back(), f.ap.findPoly(EntType::FreeZone, k.id)->pts, 0.5f));
        }
        if (k.id == metro) CHECK(k.nearest() < 45);
        if (k.id == side) CHECK(k.nearest() > 100);
    }
    (void)car;
    // what it is, and the number of levels, are kept in the design
    f.ap.findPoly(EntType::FreeZone, car)->kind = FK_GARAGE;
    f.ap.findPoly(EntType::FreeZone, car)->height = 21;
    Airport b;
    CHECK(f.ap.save("bin/test_land.apt"));
    CHECK(b.load("bin/test_land.apt"));
    remove("bin/test_land.apt");
    CHECK_EQ((int)b.freezones.size(), 4);
    for (size_t i = 0; i < 4; i++) CHECK_EQ(b.freezones[i].kind, f.ap.freezones[i].kind);
    CHECK_EQ(garageLevels(b.freezones[0]), 7);
}

// The same airport three times: bare, with rooms to spend the time in, and with stations and car parks besides.
TEST(passengers_spend_their_time_and_like_it) {
    float mood[3];
    double spent[3], transport[3];
    for (int k = 0; k < 3; k++) {
        Field f = field(8);
        if (k >= 1) {
            room(f.ap, f.term, 0, TZoneType::Cafe, 4, 36, 18, 14);
            room(f.ap, f.term, 0, TZoneType::Shop, 24, 36, 18, 14);
            room(f.ap, f.term, 0, TZoneType::WC, 44, 36, 14, 14);
            room(f.ap, f.term, 0, TZoneType::Restaurant, 60, 36, 18, 14);
            item(f.ap, f.term, 0, ItemType::Vending, {100, 40}, 90);
            item(f.ap, f.term, 0, ItemType::Water, {104, 40}, 90);
        }
        if (k == 2) {
            freeArea(f.ap, FK_CARPARK, box(0, 150, 110, 220));
            freeArea(f.ap, FK_METRO, box(180, 130, 204, 146));
            freeArea(f.ap, FK_BUS, box(120, 130, 170, 146));
            freeArea(f.ap, FK_TAXI, box(210, 118, 250, 128));
            freeArea(f.ap, FK_TRAIN, box(120, 170, 250, 194));
        }
        f.ap.resolve();
        for (auto& i : nav(f.ap, f.term).rooms) CHECK(i.problem.empty());
        Sim sim;
        int n = start(sim, f.ap, 34);
        Seen s = run(sim, f.ap, 15);
        DayBook d = sim.sumDays(0);
        mood[k] = d.mood.avg();
        spent[k] = d.mood.spent;
        transport[k] = d.v[L_TRANSPORT];
        printf("\n        %d flights a day, %d handled, %d opinions, mood %.1f; at most %d inside, %d in shops, %d outdoors, %d seated; spent %.0f, transport %.0f, missed %d, bags %d loaded %d missed, %d delivered after %.1f min",
               n, sim.handled, d.mood.n, mood[k], s.inside, s.visiting, s.outside, s.seated, spent[k], transport[k], sim.missedPax, d.mood.bagsOut, d.mood.bagsMissed, d.mood.bagsIn, d.mood.bagWaits ? d.mood.bagWait / d.mood.bagWaits : 0.0);
        CHECK(n >= 20 && sim.handled >= 10);
        CHECK_EQ(s.lost, 0);
        CHECK_EQ(s.strayed, 0);
        CHECK_EQ(sim.trapped, 0);
        CHECK_EQ(sim.offroad, 0);
        CHECK(sim.missedPax * 50 < d.mood.n);
        CHECK(d.mood.bagsOut > 300 && d.mood.bagsIn > 300);
        CHECK(d.mood.bagsMissed * 50 <= d.mood.bagsOut);
        int other = 0;
        for (int m = 1; m < kAccessModes; m++) other += d.mood.mode[m];
        if (k == 2) {
            for (int m : {FK_CARPARK, FK_BUS, FK_METRO, FK_TRAIN, FK_TAXI}) CHECK(d.mood.mode[m] > 60);
            CHECK(other > d.mood.mode[0]);
            CHECK(s.outside > 5);
        } else CHECK_EQ(other, 0);
        if (k >= 1) {
            for (int p : {PL_WC, PL_CAFE, PL_SHOP, PL_RESTAURANT, PL_VENDING}) CHECK(d.mood.visits[p] > 40);
            CHECK(s.visiting > 15);
            CHECK(d.v[L_CONCESSION] > 0 && std::fabs(d.v[L_CONCESSION] - spent[k] * kConcession) < 1);
        } else CHECK_EQ(spent[k], 0.0);
        if (k == 2) {   // a saved game goes on just there
            std::vector<SimPerson> before, after;
            sim.people(before);
            CHECK(saveGame("bin/test_land.h5", "x", f.ap, sim).empty());
            Airport ap2;
            Sim sim2;
            CHECK(loadGame("bin/test_land.h5", ap2, sim2).empty());
            remove("bin/test_land.h5");
            sim2.attach(&ap2, "");
            CHECK(std::fabs(sim2.paxMood - sim.paxMood) < 0.01f);
            CHECK_EQ((int)sim2.landUses.size(), (int)sim.landUses.size());
            CHECK_EQ(sim2.sumDays(0).mood.n, d.mood.n);
            CHECK(std::abs(sim2.paxCount().inside - sim.paxCount().inside) <= 3);
            CHECK(std::abs(sim2.paxCount().visiting - sim.paxCount().visiting) <= 2);
            run(sim2, ap2, 1);
            CHECK_EQ(sim2.paxAudit().lost, 0);
        }
    }
    CHECK(mood[1] > mood[0] + 5);
    CHECK(mood[2] > mood[1] + 3);
    CHECK(transport[2] > 500 && transport[0] == 0);
}

// Happy passengers come back: more seats are sold; and what spoils it is named, with what to do.
TEST(passengers_mood_moves_the_demand) {
    Field f = field(8);
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&f.ap, "");
    CHECK(std::fabs(sim.demand() - 1) < 0.001);
    double seats[2];
    for (int k = 0; k < 2; k++) {
        Sim s;
        s.newGame(60e6, true);
        s.gaShare = false;
        s.paxMood = k ? 92.0f : 35.0f;
        s.attach(&f.ap, "");
        start(s, f.ap, 30);
        s.paxMood = k ? 92.0f : 35.0f;
        s.setOpen(false);
        s.setOpen(true);
        for (int i = 0; i < 40; i++) s.update(0.1f);
        double out = 0, all = 0;
        for (auto& g : s.flights) if (g.airline >= 0) { out += g.paxOut; all += g.ac->seats; }
        CHECK(all > 500);
        seats[k] = out / all;
    }
    printf("   seats sold: %.0f %% when they hate it, %.0f %% when they love it", seats[0] * 100, seats[1] * 100);
    CHECK(seats[1] > seats[0] * 1.15);
    float by[MR_COUNT] = {};
    by[MR_WC] = -6;
    for (int i = 0; i < 100; i++) sim.opinion(68, by);
    int r = -1;
    std::string a = sim.moodAdvice(&r);
    CHECK_EQ(r, (int)MR_WC);
    CHECK(a.find("DO THIS") != std::string::npos);
}

// Bags that the hall cannot sort in time stay behind and cost money; a sorting machine puts that right.
TEST(passengers_baggage_hall) {
    int missed[2];
    for (int k = 0; k < 2; k++) {
        Field f = field(8, 8, 4);
        for (int i = 0; i < 10; i++) item(f.ap, f.term, 0, ItemType::Kiosk, {60.0f + 4 * i, 74}, 90);
        for (int i = 0; i < 4; i++) item(f.ap, f.term, 0, ItemType::BagDrop, {110.0f + 4 * i, 82}, 90);
        if (k) item(f.ap, f.term, 0, ItemType::BagSort, {200, 20});
        f.ap.resolve();
        Sim sim;
        start(sim, f.ap, 34);
        CHECK_EQ(sim.sortPerHour(0), 250 + 20 * 8 + (k ? 900 : 0));
        // a holiday: everybody brings more bags than the hall is used to
        std::vector<int> seen;
        bool warned = false;
        for (double end = sim.now + 9 * 3600; sim.now < end;) {
            for (auto& g : sim.flights)
                if (g.airline >= 0 && g.paxInit && g.bagChk > 10 && std::find(seen.begin(), seen.end(), g.id) == seen.end()) { seen.push_back(g.id); g.bagChk += 320; }
            sim.update(0.1f);
            warned = warned || !sim.bagWarning().empty();
        }
        DayBook d = sim.sumDays(0);
        missed[k] = d.mood.bagsMissed;
        printf("\n        %s: %d an hour; %d bags loaded, %d left behind, penalty %.0f, %d late of %d%s", k ? "with a sorting machine" : "sorted by hand", sim.sortPerHour(0), d.mood.bagsOut, missed[k], d.v[L_PEN_BAGS], d.late, d.flights, warned ? ", warned" : "");
        CHECK(d.flights >= 6 && d.mood.bagsOut > 200);
        CHECK(std::fabs(d.v[L_PEN_BAGS] - 45.0 * missed[k]) < 0.5);
        if (!k) CHECK(warned);
    }
    CHECK(missed[0] > 50);
    CHECK(missed[1] * 4 <= missed[0]);
}
