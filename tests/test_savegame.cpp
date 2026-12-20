// test_savegame.cpp - the saved games: what is written comes back, to the last passenger, and the
// airport goes on as if nothing had happened.
#include "h5.h"
#include "kit.h"
#include "savegame.h"
#include "test.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

using namespace kit;

// A function that says why it failed, "" = it worked.
#define CHECK_OK(e) do { std::string why_ = (e); CHECK_MSG(why_.empty(), why_); } while (0)

namespace {

void run(Sim& s, double seconds) {
    double end = s.now + seconds;
    s.speedIdx = 3;
    while (s.now < end) s.update(0.1f);
}

int rowsOf(const h5::File& f, const char* group) {
    std::vector<int> n;
    return f.get(std::string(group) + "/rows", n) && !n.empty() ? n[0] : -1;
}

}  // namespace

// The file format itself: numbers of every kind, text, pictures, lists that are empty.
TEST(savegame_h5_files_keep_every_value) {
    h5::File f;
    f.put("a/int", std::vector<int>{1, -2, 2147483647});
    f.put("a/b/double", std::vector<double>{0.1, -1e300});
    f.put("a/b/float", std::vector<float>{1.5f, 2, 3, 4, 5, 6}, {2, 3});
    f.put("text", std::vector<std::string>{"SHORT", "", "A LONGER ONE"});
    f.put("empty", std::vector<double>{});
    f.put("bytes", std::vector<unsigned char>{0, 127, 255});
    CHECK_OK(f.save("build/values.h5"));
    h5::File g;
    CHECK_OK(g.load("build/values.h5"));
    CHECK_EQ((int)g.sets.size(), 6);
    for (auto& e : f.sets) CHECK_MSG(g.sets[e.first].raw == e.second.raw && g.sets[e.first].dims == e.second.dims, e.first);
    std::vector<std::string> t;
    CHECK(g.get("text", t) && t.size() == 3 && t[1].empty() && t[2] == "A LONGER ONE");
    h5::File part;   // only one branch
    CHECK_OK(part.load("build/values.h5", "a/"));
    CHECK(part.has("a/int") && part.has("a/b/float") && !part.has("text"));
    // a file that is cut off, or changed, is refused - and says so
    std::ifstream in("build/values.h5", std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(in)), {});
    { std::ofstream o("build/cut.h5", std::ios::binary); o << all.substr(0, all.size() / 2); }
    CHECK(!g.load("build/cut.h5").empty());
    all[all.size() - 20] ^= 1;
    { std::ofstream o("build/bad.h5", std::ios::binary); o << all; }
    CHECK(!g.load("build/bad.h5").empty());
    { std::ofstream o("build/none.h5", std::ios::binary); o << "AIRPORTCAD 1\n"; }
    CHECK(!g.load("build/none.h5").empty());
}

// A busy airport saved in the middle of the day and loaded into a game that has just been started.
TEST(savegame_a_running_airport_goes_on_where_it_was_saved) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    sim.signBest(12);
    sim.setOpen(true, true);
    sim.relate(3, 12, "A TEST");
    sim.borrow(2e6);
    sim.setTariff(1.1f);
    run(sim, 3.4 * 3600);
    // over midnight, so that there is a yesterday in the books
    run(sim, 16 * 3600);
    run(sim, 9.4 * 3600);
    auto onStand = [&]() { int n = 0; for (auto& f : sim.flights) n += f.ph == Phase::Parked; return n; };
    for (int i = 0; i < 60 && (onStand() < 3 || sim.paxCount().queuing < 5); i++) run(sim, 300);   // (the flights come in waves)
    PaxCount was = sim.paxCount();
    CHECK(was.inside > 50);
    CHECK_OK(saveGame("build/busy.h5", "BUSY", t.ap, sim));

    Airport ap;
    Sim got;
    CHECK_OK(loadGame("build/busy.h5", ap, got));
    CHECK_EQ((long long)got.now, (long long)sim.now);
    CHECK(got.clockText() == sim.clockText());
    CHECK(fabs(got.money - sim.money) < 1 && fabs(got.loan - sim.loan) < 1 && got.tariff == sim.tariff && got.opened);
    CHECK_EQ(got.handled, sim.handled);
    // every aircraft where it was, doing what it did
    CHECK_EQ(got.flights.size(), sim.flights.size());
    int parked = 0;
    for (size_t i = 0; i < sim.flights.size() && i < got.flights.size(); i++) {
        const Flight &a = sim.flights[i], &b = got.flights[i];
        CHECK_MSG(a.call == b.call && a.ph == b.ph && a.ac == b.ac && a.stand == b.stand && a.offer == b.offer, a.call + " changed");
        CHECK_MSG(dist(a.pose.pos, b.pose.pos) < 0.01f, a.call + " stands somewhere else");
        CHECK_MSG(a.brd == b.brd && a.deb == b.deb && a.fuelGot == b.fuelGot && a.sta == b.sta && a.sdt == b.sdt, a.call + ": its turnaround changed");
        if (a.ph == Phase::Parked) parked++;
    }
    CHECK(parked > 0);
    CHECK_EQ(got.vehicles.size(), sim.vehicles.size());
    for (size_t i = 0; i < sim.vehicles.size() && i < got.vehicles.size(); i++)
        CHECK(dist(sim.vehicles[i].pos, got.vehicles[i].pos) < 0.01f && sim.vehicles[i].flight == got.vehicles[i].flight);
    // everybody in the terminal, in the lines they stood in
    PaxCount is = got.paxCount();
    // (who was just walking out of a door is out, who was being served is done)
    CHECK_MSG(abs(is.inside - was.inside) <= 4 + was.inside / 50, TextFormat("%d were inside, %d are", was.inside, is.inside));
    CHECK_EQ(is.seated, was.seated);
    CHECK(is.queuing > 0 && is.queuing <= was.queuing && was.queuing - is.queuing <= 25);
    PaxAudit au = got.paxAudit();
    CHECK_EQ(au.lost, 0);
    CHECK_EQ(au.outside, 0);
    // yesterday's books, the contracts, how the airlines feel
    CHECK_EQ(got.books.size(), sim.books.size());
    CHECK(sim.books.size() >= 2);
    for (size_t i = 0; i < sim.books.size() && i < got.books.size(); i++)
        for (int k = 0; k < L_COUNT; k++) CHECK(fabs(sim.books[i].v[k] - got.books[i].v[k]) < 1e-6 && sim.books[i].day == got.books[i].day);
    int signedWas = 0, signedIs = 0;
    for (size_t i = 0; i < sim.offers.size(); i++) { signedWas += sim.offers[i].active; signedIs += got.offers[i].active; CHECK(sim.offers[i].active == got.offers[i].active); }
    CHECK(signedWas > 0 && signedWas == signedIs);
    for (int a = 0; a < kAirlineCount; a++) CHECK(got.relations[a].v == sim.relations[a].v && got.airlineBook[a].flights == sim.airlineBook[a].flights);

    // both go on: the same flights leave, nobody is lost
    int h0 = sim.handled;
    run(sim, 3 * 3600);
    run(got, 3 * 3600);
    printf("\n        %d people, %d flights; three hours later %d and %d flights handled", was.inside, (int)sim.flights.size(), sim.handled - h0, got.handled - h0);
    CHECK(got.handled > h0);
    CHECK(abs(got.handled - sim.handled) <= 2);
    CHECK_EQ(got.paxAudit().lost, 0);
    CHECK_EQ(got.paxAudit().outside, 0);
    CHECK(got.missedPax <= sim.missedPax + 5);
}

// Saving a loaded game gives the same file again (but for the people who were on their way somewhere).
TEST(savegame_saving_twice_changes_nothing) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    sim.signBest(6);
    sim.setOpen(true, true);
    run(sim, 2 * 3600);
    CHECK_OK(saveGame("build/twice1.h5", "ONE", t.ap, sim));
    Airport ap;
    Sim s2;
    CHECK_OK(loadGame("build/twice1.h5", ap, s2));
    CHECK_OK(saveGame("build/twice2.h5", "ONE", ap, s2));
    h5::File a, b;
    a.load("build/twice1.h5");
    b.load("build/twice2.h5");
    int differ = 0;
    std::string first;
    for (auto& e : a.sets) {
        if (e.first.rfind("sim/passengers", 0) == 0 || e.first.rfind("sim/terminals", 0) == 0 || e.first == "meta/savedAt") continue;
        if (!b.has(e.first) || b.sets[e.first].raw != e.second.raw) { differ++; if (first.empty()) first = e.first; }
    }
    CHECK_MSG(differ == 0, TextFormat("%d datasets differ, the first is %s", differ, first.c_str()));
    CHECK_EQ(rowsOf(a, "sim/passengers"), rowsOf(b, "sim/passengers"));
    CHECK_EQ(rowsOf(a, "sim/vehicles"), rowsOf(b, "sim/vehicles"));
}

// Saved on the design map after an edit that the operations have not seen yet.
TEST(savegame_an_edit_before_saving_is_taken_over_on_loading) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.newGame(60e6, false);
    sim.attach(&t.ap, "");
    sim.signBest(6);
    sim.setOpen(true, true);
    run(sim, 2 * 3600);
    Stand& moved = *t.ap.findStand(t.remoteStands[0]);
    const Flight* on = sim.flightOnStand(moved.id);
    t.ap.erase(EntType::Stand, moved.id);
    CHECK_OK(saveGame("build/edited.h5", "EDITED", t.ap, sim));
    Airport ap;
    Sim got;
    CHECK_OK(loadGame("build/edited.h5", ap, got));
    CHECK_EQ(ap.stands.size(), t.ap.stands.size());
    for (auto& f : got.flights) CHECK(f.stand < 0 || f.stand != t.remoteStands[0]);
    if (on) CHECK(got.flightById(on->id) != nullptr);
    run(got, 3600);
    CHECK_EQ(got.paxAudit().outside, 0);
    CHECK_EQ(got.paxAudit().lost, 0);
}

// A design that was never opened, the old files, and the list of saved games.
TEST(savegame_new_old_and_listed) {
    std::filesystem::remove_all("build/saves");
    std::filesystem::create_directories("build/saves");
    Airport ap = Airport::demo();
    Sim sim;
    sim.newGame(25e6, false);
    sim.setTariff(1.25f);
    std::string file = saveFileFor("build/saves", "My airport: 2nd / try");
    CHECK_MSG(file == "build/saves/My_airport__2nd___try.h5", file);
    std::vector<unsigned char> pic(4 * 2 * 3, 9);
    CHECK_OK(saveGame(file, "My airport: 2nd / try", ap, sim, pic, 4, 2));
    std::filesystem::copy_file("tests/data/user_lines.apt", "build/saves/airport.apt");
    std::filesystem::copy_file("tests/data/user_lines.apt.ops", "build/saves/airport.apt.ops");
    { std::ofstream o("build/saves/broken.h5"); o << "nothing"; }
    std::vector<SaveInfo> l = listSaves("build/saves");
    CHECK_EQ((int)l.size(), 3);
    int seen = 0;
    for (auto& i : l) {
        if (i.file == file) { seen++; CHECK(i.title == "My airport: 2nd / try" && i.picW == 4 && i.picH == 2 && i.pic == pic && fabs(i.money - 25e6) < 1 && i.problem.empty()); }
        else if (i.old) { seen++; CHECK(i.contracts > 0 && i.stands > 0); }
        else { seen++; CHECK(!i.problem.empty()); }
    }
    CHECK_EQ(seen, 3);
    Airport a2;
    Sim s2;
    CHECK_OK(loadGame(file, a2, s2));
    CHECK(s2.tariff == 1.25f && fabs(s2.money - 25e6) < 1 && !s2.opened);
    s2.attach(&a2, "");   // the operations start now
    CHECK_EQ(a2.stands.size(), ap.stands.size());
    // an old save: the design, the contracts and the books; its files stay as they are
    auto written = std::filesystem::last_write_time("build/saves/airport.apt.ops");
    CHECK_OK(loadGame("build/saves/airport.apt", a2, s2));
    s2.attach(&a2, "");
    int act = 0;
    for (auto& o : s2.offers) act += o.active;
    CHECK(act > 0);
    s2.setTariff(1.5f);
    CHECK(written == std::filesystem::last_write_time("build/saves/airport.apt.ops"));
    // a file that cannot be read changes nothing
    size_t stands = a2.stands.size();
    CHECK(!loadGame("build/saves/broken.h5", a2, s2).empty());
    CHECK_EQ(a2.stands.size(), stands);
}
