// test_pier.cpp - a player's airport (tests/data/user_pier.apt, with its contracts in the .ops file):
// two long piers, 68 stands, every stand row pushing back onto a lane between two rows. Stands that
// face each other across a lane (B10 and B11) join it at the same point; both were cleared to push
// back at once, each stopped for the other's wings, and the whole lane locked for two hours.
#include "cad.h"
#include "kit.h"
#include "sim.h"
#include "termnav.h"
#include "test.h"
#include <cstdio>
#include <fstream>
#include <map>

namespace {
void copyFile(const char* from, const char* to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
}
}  // namespace

TEST(pier_two_pushbacks_onto_one_junction) {
    // B10 and B11 face each other across the lane; their stand paths join it at the same point.
    // Both aircraft get their tugs at the same moment: the second waits until the first has gone.
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    copyFile("tests/data/user_pier.apt.ops", "build/pier_force.apt.ops");
    Sim sim;
    sim.attach(&ap, "build/pier_force.apt");
    sim.speedIdx = 4;
    int sB10 = -1, sB11 = -1;
    for (auto& s : ap.stands) {
        if (s.name == "B10") sB10 = s.id;
        if (s.name == "B11") sB11 = s.id;
    }
    int a = -1, b = -1;
    for (int i = 0; i < 12 * 600 && (a < 0 || b < 0); i++) {
        sim.update(0.1f);
        a = b = -1;
        for (auto& f : sim.flights) {
            if (f.ph != Phase::Parked) continue;
            if (f.stand == sB10) a = f.id;
            if (f.stand == sB11) b = f.id;
        }
    }
    CHECK_MSG(a >= 0 && b >= 0, "B10 and B11 were never both occupied");
    if (a < 0 || b < 0) return;
    // ready, and a tug at each nose: the second one `delay` seconds after the first
    const int delay = 20;   // without the rule the two lock at any delay from 0 to 40 s
    for (int id : {a, b}) {
        if (id == b) for (int i = 0; i < delay; i++) sim.update(1.0f / 60);   // at 60x: one simulated second a step
        Flight* f = nullptr;
        for (auto& g : sim.flights) if (g.id == id) f = &g;
        int tug = -1;
        for (size_t v = 0; v < sim.vehicles.size() && tug < 0; v++)
            if (sim.vehicles[v].kind == V_TUG && sim.vehicles[v].flight < 0 && sim.vehicles[v].state == 0) tug = (int)v;
        CHECK(tug >= 0);
        if (tug < 0) return;
        f->ac = aircraftById(id == a ? "B789" : "A338");   // the two wide-bodies of the screenshot
        sim.vehicles[tug].flight = id;
        sim.vehicles[tug].state = 2;
        f->vTug = tug;
        f->ph = Phase::PushWait;
    }
    std::string waitB;
    bool bothOut = false;
    for (int i = 0; i < 600 && !bothOut; i++) {   // an hour
        sim.update(0.1f);
        int out = 0;
        for (auto& f : sim.flights) {
            if ((f.id == a || f.id == b) && (f.ph >= Phase::TaxiOut)) out++;
            if ((f.id == a || f.id == b) && f.wait.find("WAITING FOR") != std::string::npos) waitB = f.call + ": " + f.wait;
        }
        bothOut = out == 2;
    }
    CHECK_MSG(bothOut, "the two pushbacks locked each other");
    CHECK_MSG(!waitB.empty(), "the second push should have waited for the first");
    printf("\n        %s", waitB.c_str());
}

TEST(pier_autogates_rebuilds_the_bridges_and_names_the_gates) {
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    CHECK_EQ((int)ap.terminals.size(), 1);
    PolyArea& t = ap.terminals[0];
    // what the player linked by hand
    std::map<int, std::pair<int, int>> byHand;
    for (auto& s : ap.stands)
        if (s.boarding == Boarding::Jetway) byHand[s.id] = {std::min(s.gateId, s.gate2Id < 0 ? s.gateId : s.gate2Id), std::max(s.gateId, s.gate2Id)};
    CHECK((int)byHand.size() >= 20);
    // unlink everything, then AUTOGATES
    for (auto& s : ap.stands)
        if (s.boarding == Boarding::Jetway) { s.gateId = s.gate2Id = -1; s.boarding = Boarding::StairCar; }
    ap.resolve();
    int linked = 0, renamed = 0;
    std::string msg = autoGates(ap, t, &linked, &renamed);
    int same = 0, two = 0;
    std::string diff;
    for (auto& s : ap.stands) {
        auto it = byHand.find(s.id);
        if (it == byHand.end()) continue;
        std::pair<int, int> now = {std::min(s.gateId, s.gate2Id < 0 ? s.gateId : s.gate2Id), std::max(s.gateId, s.gate2Id)};
        if (now == it->second) same++;
        else if (diff.empty()) diff = s.name;
        if (s.gate2Id >= 0) two++;
    }
    CHECK_MSG(same == (int)byHand.size(), TextFormat("%d of %d stands got the bridge they had (first different: %s). %s", same, (int)byHand.size(), diff.c_str(), msg.c_str()));
    // the gates carry their stand's name. This player's bridges are domestic / international: the
    // domestic gate B11, the international one B11I. Set to departures / arrivals: B11 and B11A.
    for (auto& s : ap.stands) {
        if (s.name != "B11") continue;
        CHECK_EQ(s.bridgeUse, (int)BU_DOM_INTL);
        const TermItem* dom = ap.gateOfStand(s, nullptr, nullptr, false, 0);
        const TermItem* intl = ap.gateOfStand(s, nullptr, nullptr, false, 1);
        CHECK(dom && intl && dom != intl);
        if (dom && intl) CHECK_MSG(dom->name == "B11" && intl->name == "B11I", dom->name + " / " + intl->name);
        s.bridgeUse = BU_DEP_UP;
        autoGates(ap, t);
        const TermItem* dep = ap.gateOfStand(s, nullptr, nullptr, false);
        const TermItem* arr = ap.gateOfStand(s, nullptr, nullptr, true);
        if (dep && arr) CHECK_MSG(dep->name == "B11" && arr->name == "B11A", dep->name + " / " + arr->name);
        s.bridgeUse = BU_DOM_INTL;
        autoGates(ap, t);
    }
    // a second run changes nothing
    int l2 = 0, r2 = 0;
    autoGates(ap, t, &l2, &r2);
    CHECK_EQ(l2, 0);
    CHECK_EQ(r2, 0);
    printf("\n        %s (%d stands, %d with two floors)", msg.c_str(), (int)byHand.size(), two);
}

TEST(pier_gate_kits_give_big_stands_more_desks) {
    // GATEKITS on both gate floors: every gate gets the standard desks for its biggest stand (code C
    // one desk, D-E two, F three, two agents each), each agent a drawn line of its own
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    PolyArea& t = ap.terminals[0];
    std::string said;
    for (int fi = 1; fi <= 2 && fi < (int)t.floors.size(); fi++) said += gateKits(ap, t, fi) + " ";
    const TermNav& nav = navFor(t);
    int gates = 0, full = 0, agents = 0, drawn = 0, short_ = 0;
    std::string firstShort;
    std::map<char, int> byCode;
    for (int fi = 1; fi <= 2 && fi < (int)t.floors.size(); fi++)
        for (auto& g : t.floors[fi].items) {
            if (!isGate(g.type)) continue;
            char code = 0;
            for (auto& s : ap.stands) if (s.gateId == g.id || s.gate2Id == g.id) code = std::max(code, standCodeForSize(s.width, s.length));
            int want = 2 * gateKitDesks(code ? code : 'C'), n = 0;
            for (auto& sv : nav.services)
                if (sv.kind == SV_GATEDESK && sv.gate == g.id && sv.item != g.id) {
                    n++;
                    if (sv.queue >= 0 && nav.queues[sv.queue].wall >= 0) drawn++;
                }
            gates++;
            agents += n;
            byCode[code ? code : 'C']++;
            if (n >= want) full++;
            else if (firstShort.empty()) firstShort = g.name + TextFormat(" %d of %d agents", n, want);
            short_ += n < want;
        }
    CHECK_MSG(full >= gates * 9 / 10, TextFormat("%d of %d gates got all their desks (first short: %s). %s", full, gates, firstShort.c_str(), said.c_str()));
    CHECK_MSG(drawn == agents, TextFormat("%d of %d gate agents have a drawn line of their own", drawn, agents));
    // a second run gives the same: the old desks are replaced, no seats are added twice
    size_t items = 0, walls = 0;
    for (auto& f : t.floors) { items += f.items.size(); walls += f.walls.size(); }
    for (int fi = 1; fi <= 2 && fi < (int)t.floors.size(); fi++) gateKits(ap, t, fi);
    size_t items2 = 0, walls2 = 0;
    for (auto& f : t.floors) { items2 += f.items.size(); walls2 += f.walls.size(); }
    CHECK_EQ((int)items2, (int)items);
    CHECK_EQ((int)walls2, (int)walls);
    printf("\n        %d gates (C %d, D %d, E %d, F %d): %d agents, %d short", gates, byCode['C'], byCode['D'], byCode['E'], byCode['F'], agents, short_);
    ap.save("build/pier_kits.apt");   // to look at: --load build/pier_kits.apt --shot cadt_1_...
    for (auto& g : t.floors[1].items) if (g.name == "B11" || g.name == "A1") printf("\n        %s at %.0f %.0f", g.name.c_str(), g.pos.x, g.pos.y);
}

TEST(pier_stands_ten_metres_longer) {
    // STANDS+ on the player's airport: every stand 10 m longer at its tail, the front kept at the
    // terminal, the taxi paths still on the stand entrances. The 747-400 then stops 10 m short of the
    // front instead of 1 m.
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    std::map<int, std::pair<Vec2, float>> before;
    for (auto& s : ap.stands) before[s.id] = {s.front(), s.length};
    const AircraftInfo* b744 = aircraftById("B744");
    const Stand* b12 = nullptr;
    for (auto& s : ap.stands) if (s.name == "B12") b12 = &s;
    CHECK(b12 != nullptr);
    if (!b12 || !b744) return;
    float roomBefore = dot(b12->front() - b12->parkPos(b744->L), b12->nose()) - b744->L * 0.5f;
    CadEditor cad;
    cad.open(&ap, "");
    std::string said = cad.debugCommand("STANDS+");
    int longer = 0, moved = 0;
    for (auto& s : ap.stands) {
        if (fabsf(s.length - before[s.id].second - 10) < 0.01f) longer++;
        if (dist(s.front(), before[s.id].first) > 0.01f) moved++;
    }
    CHECK_MSG(longer == (int)ap.stands.size(), said);
    CHECK_EQ(moved, 0);
    for (auto& p : ap.paths)   // every stand path still ends on its stand's entrance
        for (const Anchor* a : {&p.start, &p.end})
            if (a->type == AnchorType::StandEntry)
                if (const Stand* s = ap.findStand(a->ref)) CHECK(dist(a == &p.start ? p.pts.front() : p.pts.back(), s->entrance()) < 0.5f);
    for (auto& s : ap.stands) if (s.name == "B12") b12 = &s;
    float roomAfter = dot(b12->front() - b12->parkPos(b744->L), b12->nose()) - b744->L * 0.5f;
    CHECK_MSG(roomBefore < 9.5f && fabsf(roomAfter - 10) < 0.01f, TextFormat("747-400 nose room %.1f m -> %.1f m", roomBefore, roomAfter));
    printf("\n        %s\n        747-400 on B12: %.1f m -> %.1f m in front of the nose", said.c_str(), roomBefore, roomAfter);
}
