// test_airlines.cpp - relations, hubs, night stops, private aircraft, and the ground gates that
// belong to nobody.
#include "kit.h"
#include "savegame.h"
#include "test.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#define CHECK_OK(e) do { std::string why_ = (e); CHECK_MSG(why_.empty(), why_); } while (0)

using namespace kit;

namespace {

void run(Sim& s, double seconds) {
    double end = s.now + seconds;
    s.speedIdx = 3;
    while (s.now < end) s.update(0.1f);
}

// A remote apron: n stands served by bus, and g ground gates in the terminal, none of them linked.
struct Remote {
    Airport ap;
    std::vector<int> stands, gates;
    int term = -1;
};
Remote remoteApron(int n, int g) {
    Remote r;
    Airport& ap = r.ap;
    runway(ap, {-600, -400}, {1900, -400});
    r.term = area(ap, EntType::Terminal, box(0, 0, 160, 40));
    floors(ap, r.term, 1);
    item(ap, r.term, 0, ItemType::Entrance, {80, 40});
    wall(ap, r.term, 0, {{0, 22}, {160, 22}});
    zone(ap, r.term, 0, TZoneType::Secured, box(0, 0, 160, 22));
    for (float x : {50.0f, 60.0f, 70.0f, 80.0f, 90.0f}) item(ap, r.term, 0, ItemType::Security, {x, 22});
    item(ap, r.term, 0, ItemType::ExitDoor, {120, 22}, -90);
    for (int i = 0; i < 10; i++) item(ap, r.term, 0, ItemType::CheckIn, {12.0f + 6.0f * i, 34}, 90);
    item(ap, r.term, 0, ItemType::Baggage, {125, 12});
    for (int i = 0; i < g; i++) r.gates.push_back(item(ap, r.term, 0, ItemType::BusGate, {14.0f + i * 22.0f, 0}, -90));
    area(ap, EntType::Apron, box(-10, -330, 50.0f * n + 10, 0));
    for (int i = 0; i < n; i++) {
        int id = stand(ap, {25.0f + i * 50.0f, -200}, 90);   // far from the terminal
        ap.findStand(id)->boarding = Boarding::Bus;
        r.stands.push_back(id);
    }
    std::vector<Vec2> line = {{-60, -260}, {50.0f * n + 10, -260}};
    path(ap, line);
    path(ap, {{-60, -260}, {-60, -400}});
    for (int i = 0; i < n; i++) path(ap, {{25.0f + i * 50.0f, -260}, ap.findStand(r.stands[i])->entrance()});
    ap.resolve();
    return r;
}

}  // namespace

// Flights on remote stands get the ground gates one after the other: no gate takes a second flight
// before every gate has one.
TEST(airlines_ground_gates_are_shared_out_like_check_in_desks) {
    Remote r = remoteApron(6, 3);
    for (int s : r.stands) {
        const Stand& st = *r.ap.findStand(s);
        CHECK_EQ(st.gateId, -1);
        CHECK_EQ((int)r.ap.groundGates(st).size(), 3);
        CHECK_EQ(r.ap.standServes(st), 1);   // domestic: no gate is in an international zone
    }
    Sim sim;
    sim.newGame(60e6, false);
    sim.gaShare = false;
    sim.attach(&r.ap, "");
    sim.signBest(12);
    sim.setOpen(true);
    int most = 0, given = 0, unfair = 0, boarded = 0;
    std::set<int> used;
    std::map<int, int> had;   // per flight: the gate it had a moment ago
    sim.speedIdx = 3;
    for (double end = sim.now + 14 * 3600; sim.now < end;) {   // fourteen hours, looked at after every step
        sim.update(0.1f);
        std::map<int, int> n;
        for (int g : r.gates) n[g] = 0;
        int flights = 0;
        for (auto& f : sim.flights)
            if (f.ph <= Phase::PushWait && !f.doorsClosed && f.gateItem >= 0) { flights++; n[f.gateItem]++; used.insert(f.gateItem); CHECK_EQ(f.arrGate, f.gateItem); }
        most = std::max(most, flights);
        for (auto& f : sim.flights) {
            if (f.ph > Phase::PushWait || f.doorsClosed) continue;
            int was = had.count(f.id) ? had[f.id] : -1;
            if (f.gateItem >= 0 && f.gateItem != was) {   // a gate has just been given: no other one had fewer flights
                given++;
                for (auto& e : n) if (e.first != f.gateItem && e.second < n[f.gateItem] - 1) unfair++;
            }
            had[f.id] = f.gateItem;
        }
    }
    CHECK_EQ(unfair, 0);
    DayBook d = sim.sumDays(0);
    boarded = d.pax;
    printf("\n        %d flights handled, a gate given out %d times, at most %d flights had one at once, %d passengers, %d left behind", sim.handled, given, most, boarded, sim.missedPax);
    CHECK(given > 20 && most > 3);   // (more flights than gates: some gates did take a second one)
    CHECK(sim.missedPax * 100 < boarded);
    CHECK_EQ((int)used.size(), 3);
    CHECK(sim.handled > 12);
    CHECK_EQ(sim.paxAudit().lost, 0);
    CHECK_EQ(sim.paxAudit().outside, 0);
}

// International flights only get gates in an international zone, domestic ones only the others.
TEST(airlines_ground_gates_by_zone) {
    Remote r = remoteApron(4, 4);
    // the last gate lies in an international zone of its own
    zone(r.ap, r.term, 0, TZoneType::Intl, box(70, 0, 100, 18));
    r.ap.resolve();
    const Stand& s = *r.ap.findStand(r.stands[0]);
    std::vector<Airport::GroundGate> dom = r.ap.groundGates(s, 0), intl = r.ap.groundGates(s, 1);
    CHECK_EQ((int)dom.size(), 3);
    CHECK_EQ((int)intl.size(), 1);
    CHECK_EQ(intl[0].gate->id, r.gates[3]);
    CHECK_EQ(r.ap.standServes(s), 3);   // such a stand takes both kinds of flight
    // a stand for private aircraft, or with a bridge, uses no ground gate
    Stand p = s;
    p.use = 1;
    CHECK(r.ap.groundGates(p).empty());
}

// Good visits bring an airline closer, bad ones drive it away; from 80 % on it wants its hub here.
TEST(airlines_relations_and_a_hub) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    sim.signBest(10);
    sim.setOpen(true);
    run(sim, 30 * 3600);
    int better = 0, with = 0;
    for (int a = 0; a < kAirlineCount; a++)
        if (sim.airlineBook[a].flights >= 3) {
            with++;
            CHECK(!sim.relations[a].log.empty());
            if (sim.airlineBook[a].late == 0 && sim.airlineBook[a].missed == 0 && sim.airlineBook[a].downgrades == 0) CHECK(sim.relations[a].v > 50);
            if (sim.relations[a].v > 50) better++;
        }
    printf("\n        %d airlines came often, %d of them like the airport better than before", with, better);
    CHECK(with > 0 && better * 2 > with);

    // one that has everything asks for a hub
    int al = -1;
    std::map<int, int> n;
    for (auto& o : sim.offers) if (o.active) n[o.airline]++;
    for (size_t i = 0; i < sim.offers.size() && al < 0; i++)
        if (!sim.offers[i].active && n[sim.offers[i].airline] == 1 && sim.offerProblem((int)i).empty()) { al = sim.offers[i].airline; sim.setOffer((int)i, true); }
    CHECK(al >= 0);
    sim.airlineBook[al].flights = std::max(sim.airlineBook[al].flights, 20);
    sim.airlineBook[al].late = 0;
    CHECK(!sim.hubNeeds(al).empty());
    sim.relate(al, 100, "A TEST");
    CHECK_MSG(sim.hubNeeds(al).empty(), sim.hubNeeds(al));
    double day = floor(sim.now / 86400);
    while (floor(sim.now / 86400) == day) run(sim, 600);   // it asks at midnight (or after its next flight)
    run(sim, 60);
    CHECK_EQ(sim.hub[al], (int)HUB_OFFERED);
    int locked = 0, open = 0;
    for (size_t i = 0; i < sim.offers.size(); i++)
        if (sim.offers[i].hubOnly && sim.offers[i].airline == al) { CHECK(has(sim.offerProblem((int)i), "HUB")); locked++; }
    CHECK(locked >= 3);
    CHECK(has(sim.answerHub(al, true), "HUB"));
    CHECK_EQ(sim.hub[al], (int)HUB_SIGNED);
    for (size_t i = 0; i < sim.offers.size(); i++)
        if (sim.offers[i].hubOnly && sim.offers[i].airline == al && !has(sim.offerProblem((int)i), "ONLY FROM A HUB")) open++;
    CHECK_EQ(open, locked);
    double before = sim.sumDays(0).v[L_HUB];
    run(sim, 12 * 3600);
    double paid = sim.sumDays(0).v[L_HUB] - before;
    CHECK(fabs(paid - sim.hubPay(al) * 0.5) < sim.hubPay(al) * 0.05);
    // the relation breaks: the hub is given up at midnight
    sim.relate(al, -60, "A TEST");
    day = floor(sim.now / 86400);
    while (floor(sim.now / 86400) == day) run(sim, 600);
    run(sim, 60);
    CHECK_EQ(sim.hub[al], (int)HUB_NONE);
    for (auto& o : sim.offers) CHECK(!(o.airline == al && o.hubOnly && o.active));
}

// A night stop: it comes in the evening, sleeps without stairs and crews, pays for the night, leaves
// in the morning.
TEST(airlines_a_night_stop_sleeps_and_pays) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.gaShare = false;
    sim.attach(&t.ap, "");
    int pick = -1;
    for (size_t i = 0; i < sim.offers.size(); i++) {
        const Offer& o = sim.offers[i];
        if (!o.night) continue;
        CHECK_EQ(o.perDay, 1);
        CHECK(o.firstMin >= 1230 && o.stayMin > 360);
        int conf = 0;
        if (pick < 0 && !o.hubOnly && o.want != SC_JETWAY && sim.offerProblem((int)i, &conf).empty() && !conf) pick = (int)i;
    }
    CHECK(pick >= 0);
    if (pick < 0) return;
    sim.setOffer(pick, true);
    sim.setOpen(true);
    bool slept = false, crewAtNight = false, left = false;
    for (int k = 0; k < 28 * 12; k++) {   // until the next morning, every five minutes
        run(sim, 300);
        for (auto& f : sim.flights) {
            if (f.offer != pick) continue;
            double h = fmod(sim.now / 3600, 24);
            if (f.rest) {
                slept = true;
                if (f.vStairs >= 0 || f.vBus >= 0) crewAtNight = true;
            }
            if (h > 2 && h < 4) CHECK_MSG(f.ph == Phase::Scheduled || f.rest, f.call + ": " + f.status);
            if (f.ph >= Phase::Pushback && sim.now > 86400) left = true;
        }
    }
    DayBook d = sim.sumDays(0);
    printf("\n        %s: night fee %.0f, parking %.0f, %d handled", sim.offers[pick].key.c_str(), d.v[L_NIGHT], d.v[L_PARKING], sim.handled);
    CHECK(slept && !crewAtNight && left);
    CHECK(d.v[L_NIGHT] > 300);
    CHECK_EQ(sim.missedPax, 0);
    // a second one needs a stand of its own: the stand is taken over midnight
    CHECK_EQ(sim.plannedStands(), 1);
}

// Private aircraft without stands of their own: they use a remote stand while no airline needs it, and
// never keep an airline waiting. Requests for a longer stay are answered by the player.
TEST(airlines_private_aircraft_on_free_airline_stands) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    CHECK_EQ(sim.gaStands(), 0);
    CHECK_EQ(sim.gaSharedStands(), 4);
    CHECK(sim.gaProblem().empty());
    CHECK(sim.gaDemand() > 1);
    sim.signBest(5);
    sim.setOpen(true);
    std::set<int> seen;
    int asked = 0, accepted = 0;
    double stay = 0;
    for (int k = 0; k < 40 * 12; k++) {
        run(sim, 300);
        for (auto& f : sim.flights) {
            if (f.airline >= 0) { CHECK_MSG(!has(f.wait, "STILL OCCUPIED BY TC-"), f.call + " waits for a private aircraft"); continue; }
            const Stand* s = t.ap.findStand(f.stand);
            CHECK(s && s->boarding != Boarding::Jetway);
            if (f.ph >= Phase::Parked) seen.insert(f.id);
        }
        while (!sim.gaRequests.empty()) {
            GaRequest r = sim.gaRequests[0];
            asked++;
            CHECK(r.ac && r.sdt - r.sta > 3 * 3600 && sim.gaRequestFee(r) > 500);
            std::string a = sim.answerGa(r.id, asked % 3 != 0);
            if (asked % 3 != 0 && has(a, "COMES AT")) { accepted++; stay = std::max(stay, r.sdt - r.sta); }
            if (!sim.gaRequests.empty() && sim.gaRequests[0].id == r.id) sim.answerGa(r.id, false);
        }
    }
    printf("\n        %d private aircraft came, %d asked for longer, %d were accepted (the longest stay %.0f h), income %.0f", (int)seen.size(), asked, accepted, stay / 3600, sim.sumDays(0).v[L_GA]);
    CHECK(seen.size() >= 2);
    CHECK(asked >= 1);
    CHECK(sim.sumDays(0).v[L_GA] > 500);
    sim.gaShare = false;
    CHECK(has(sim.gaProblem(), "DO THIS"));
}

// Stands without a taxi path: nobody can get there. The game says so, and one command joins them.
TEST(airlines_stands_without_a_path_are_joined_in_one_go) {
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    Sim sim;
    sim.attach(&ap, "");
    size_t before = ap.paths.size();
    // take the lead-in paths of eight stands away, and make two of them private
    int gone = 0;
    for (size_t i = 0; i < ap.stands.size() && gone < 8; i++) {
        Vec2 e = ap.stands[i].entrance();
        for (size_t k = 0; k < ap.paths.size(); k++)
            if (dist(ap.paths[k].pts.front(), e) < 1 || dist(ap.paths[k].pts.back(), e) < 1) {
                ap.stands[i].use = gone < 2 ? 1 : 0;
                ap.paths.erase(ap.paths.begin() + (long)k);
                gone++;
                break;
            }
    }
    CHECK(gone >= 4);
    ap.resolve();
    sim.attach(&ap, "");
    int linked = 0;
    CHECK_EQ(sim.gaStands(&linked), 2);
    CHECK_EQ(linked, 0);
    CHECK(has(sim.gaProblem(), "NO TAXI PATH"));
    std::vector<std::string> left;
    int n = linkStands(ap, &left);
    sim.attach(&ap, "");
    sim.gaStands(&linked);
    printf("\n        %d of %d stands joined again (%zu paths before, %zu now)", n, gone, before, ap.paths.size());
    CHECK(n >= gone - 1);
    CHECK_EQ(linked, 2);
    CHECK_EQ(linkStands(ap, nullptr), 0);   // nothing left to do
    // and aircraft do come over the new paths
    for (auto& s : ap.stands) if (s.use == 1) { CHECK(!has(sim.typeProblem(aircraftById("BE20"), 500), "NO TAXI PATH")); break; }
}

// The one-click buttons sign only what the stands and the runways take, and move slots to get there.
TEST(airlines_signing_the_best_never_overloads_the_runway) {
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&ap, "");
    CHECK_EQ(sim.hourlyCapacity(), 30 * (int)ap.runways.size());
    double last = 1e18;
    int n = 0, moved = 0, perDay = 0;
    for (; n < 80; n++) {
        Sim::Pick p = sim.bestOffer();
        if (p.offer < 0) break;
        double v = sim.offerIncome(p.offer) * sim.offers[p.offer].perDay;
        CHECK(v <= last * 1.7);   // (about from the best down)
        last = std::min(last, v);
        sim.signBest(1);
        CHECK(sim.offers[p.offer].active);
        CHECK(sim.busiestHour() <= sim.hourlyCapacity());
    }
    int conf = 0, none = 0;
    for (size_t i = 0; i < sim.offers.size(); i++) {
        if (!sim.offers[i].active) continue;
        perDay += sim.offers[i].perDay;
        moved += sim.offers[i].shift != 0;
        sim.offerProblem((int)i, &conf);
        none += conf;
    }
    printf("\n        %d contracts, %d flights a day, busiest hour %d of %d, %d with moved slots, %d flights without a stand", n, perDay, sim.busiestHour(), sim.hourlyCapacity(), moved, none);
    CHECK(n >= 10);
    CHECK(none <= 2);   // (a contract signed later may take a stand an earlier one had in the plan)
    CHECK(!sim.signBest(1).empty());
    sim.setOpen(true);
    run(sim, 24 * 3600);
    printf("\n        a day: %d handled, %d diverted, %d waited in the air", sim.handled, sim.diverted, sim.sumDays(0).skyHolds);
    CHECK(sim.diverted <= 2);
}

// The market moves: routes come and go, with more or fewer flights a day. Whoever is content with the
// airport asks for more flights, whoever is not flies less - and a saved game keeps all of it.
TEST(airlines_the_market_moves) {
    CHECK_EQ(kAirlineCount, 240);
    std::set<std::string> names, codes;
    for (int a = 0; a < kAirlineCount; a++) { names.insert(Sim::airline(a).name); codes.insert(Sim::airline(a).code); CHECK_EQ(Sim::airline(a).livery, a); }
    CHECK_EQ((int)names.size(), kAirlineCount);
    CHECK_EQ((int)codes.size(), kAirlineCount);
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, true);
    sim.attach(&t.ap, "");
    sim.signBest(10);
    auto table = [&]() { std::map<std::string, int> m; for (auto& o : sim.offers) if (o.open && !o.active) m[o.key] = o.perDay; return m; };
    std::map<std::string, int> was = table();
    int total = (int)sim.offers.size();
    CHECK(total > 5000 && (int)was.size() > total / 3 && (int)was.size() < total * 2 / 3);
    sim.setOpen(true);
    run(sim, 24 * 3600);
    std::map<std::string, int> is = table();
    int fresh = 0, gone = 0, more = 0, fewer = 0;
    for (auto& e : is) { auto it = was.find(e.first); if (it == was.end()) fresh++; else if (e.second > it->second) more++; else if (e.second < it->second) fewer++; }
    for (auto& e : was) if (!is.count(e.first)) gone++;
    printf("\n        %d routes of 240 airlines, %d on the table; a day later %d new, %d gone, %d with more flights, %d with fewer", total, (int)was.size(), fresh, gone, more, fewer);
    CHECK(fresh > 100 && gone > 100 && more > 30 && fewer > 30);
    CHECK(abs((int)is.size() - (int)was.size()) < (int)was.size() / 4);   // it neither dries up nor overflows
    CHECK(sim.marketNo > 300 && !sim.market.empty());
    // an offer that is off the table cannot be signed
    int off = -1;
    for (size_t i = 0; i < sim.offers.size() && off < 0; i++) if (!sim.offers[i].open && !sim.offers[i].active) off = (int)i;
    CHECK(has(sim.offerProblem(off), "DOES NOT OFFER THIS"));
    // a contract: the airline is content and asks for more
    int c = -1;
    for (size_t i = 0; i < sim.offers.size() && c < 0; i++) if (sim.offers[i].active && !sim.offers[i].night && sim.offers[i].visits >= 2) c = (int)i;
    CHECK(c >= 0);
    int al = sim.offers[c].airline;
    for (int k = 0; k < 40 && !sim.offers[c].ask; k++) { sim.relations[al].v = 90; run(sim, 4 * 3600); }
    CHECK(sim.offers[c].ask > sim.offers[c].perDay);
    CHECK(sim.asking() >= 1);
    int ask = sim.offers[c].ask, n0 = sim.offers[c].perDay;
    // saved and loaded: the same offers on the table, the same question open
    CHECK_OK(saveGame("build/market.h5", "MARKET", t.ap, sim));
    Airport ap;
    Sim got;
    CHECK_OK(loadGame("build/market.h5", ap, got));
    int differ = 0;
    for (size_t i = 0; i < sim.offers.size(); i++) differ += sim.offers[i].open != got.offers[i].open || sim.offers[i].perDay != got.offers[i].perDay || sim.offers[i].ask != got.offers[i].ask;
    CHECK_EQ(differ, 0);
    CHECK_EQ(got.market.size(), sim.market.size());
    sim.answerAsk(c, true);
    CHECK_EQ(sim.offers[c].perDay, ask);
    CHECK_EQ(sim.offers[c].ask, 0);
    // and one that is not content cuts its flights by itself
    n0 = sim.offers[c].perDay;
    for (int k = 0; k < 60 && sim.offers[c].active && sim.offers[c].perDay >= n0; k++) { sim.relations[al].v = 30; run(sim, 3 * 3600); }
    CHECK(sim.offers[c].active);
    CHECK_MSG(sim.offers[c].perDay < n0, TextFormat("%d flights a day, before %d", sim.offers[c].perDay, n0));
}
