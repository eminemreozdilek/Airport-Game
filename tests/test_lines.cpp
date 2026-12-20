// test_lines.cpp - a player's airport (tests/data/user_lines.apt, its contracts in the .ops file): five
// security lanes without a drawn line for 2,500 passengers an hour. The lines ran straight out of the
// building; whoever stood at their end was lost, was never counted as left behind, and flights waited
// for them for hours ("BOARDING 167/168", 412 minutes). And: an edit of the terminal while it runs.
#include "kit.h"
#include "sim.h"
#include "termnav.h"
#include "test.h"
#include <algorithm>
#include <cstdio>
#include <fstream>

namespace {
void copyFile(const char* from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
}

struct Watch {
    int outside = 0, lost = 0;
    double longest = 0;        // minutes a flight still waited for passengers after its departure time
    std::string who;
    void look(const Sim& sim) {
        PaxAudit a = sim.paxAudit();
        outside = std::max(outside, a.outside);
        lost = std::max(lost, a.lost);
        for (auto& f : sim.flights)
            if (f.ph == Phase::Parked && f.wait.find("STILL ON THEIR WAY") != std::string::npos && (sim.now - f.sdt) / 60 > longest) {
                longest = (sim.now - f.sdt) / 60;
                who = f.call;
            }
    }
};
}  // namespace

TEST(lines_stay_on_the_floor) {
    // however long a line gets: every place in it is floor that can be walked, joined to where people join
    for (const char* file : {"tests/data/user_lines.apt", "tests/data/two_floors_unjoined.apt", "tests/data/user_pier.apt", "demo", "tut2"}) {
        Airport ap;
        if (std::string(file) == "demo") ap = Airport::demo();
        else if (std::string(file) == "tut2") ap = kit::tutorial2().ap;
        else CHECK(ap.load(file));
        int lines = 0, bad = 0;
        float shortest = 1e9f;
        for (auto& t : ap.terminals) {
            TermNav& nav = navFor(t);
            for (auto& q : nav.queues) {
                int reg = nav.regionAt(q.floor, q.join);
                if (reg < 0) continue;   // walled in: the design says so
                lines++;
                shortest = std::min(shortest, q.room());
                for (float s = q.length() + 0.9f; s < q.room() + 50; s += 0.4f) {
                    Vec2 p = q.at(s);
                    if (!insideOrOn(p, floorPts(t, q.floor), 0.05f)) { bad++; break; }
                    if (s > q.length() + 2 && nav.regionAt(q.floor, nav.freeNear(q.floor, p, 1.5f)) != reg) { bad++; break; }
                }
            }
        }
        CHECK_MSG(bad == 0, TextFormat("%s: %d of %d lines leave the floor", file, bad, lines));
        printf("\n        %s: %d lines, the shortest has floor for %.0f people", file, lines, shortest / kQueuePitch);
    }
}

TEST(lines_nobody_leaves_the_building_and_no_flight_waits) {
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    std::string save = "build/lines_run.apt";
    copyFile("tests/data/user_lines.apt.ops", save + ".ops");
    Sim sim;
    sim.attach(&ap, save);
    sim.speedIdx = 4;
    Watch w;
    int longest = 0;
    bool advice = false;
    for (int i = 0; i < 7 * 600; i++) {   // 06:30 to 13:30, the morning peak
        sim.update(0.1f);
        if (i % 10) continue;
        w.look(sim);
        std::vector<QueueReport> r;
        sim.queueReports(r);
        for (auto& q : r) if (q.kind == SV_SECURITY) longest = std::max(longest, q.inLine);
        if (has(sim.paxWarning(), "PEOPLE IN LINE") && has(sim.paxWarning(), "DO THIS")) advice = true;
    }
    printf("\n        %d flights, %d people in the security lines at the worst, %d passengers left behind", sim.handled, longest, sim.missedPax);
    CHECK(longest > 500);                     // the lines are as long as before ...
    CHECK_EQ(w.outside, 0);                   // ... but inside (there were 2,200 people on the stands)
    CHECK_EQ(w.lost, 0);                      // every booked passenger is accounted for
    CHECK_EQ(sim.trapped, 0);
    CHECK_MSG(w.longest <= 10.6, TextFormat("%s waited %.0f min for passengers", w.who.c_str(), w.longest));
    CHECK(sim.missedPax > 0);                 // five lanes are too few: that costs money
    CHECK(sim.sumDays(0).v[L_PEN_MISSED] >= 0 && sim.today().v[L_PEN_MISSED] > 0);
    CHECK_MSG(advice, "the line is far too long: the status line must say to build more lanes");
}

TEST(lines_an_edit_far_away_moves_nobody) {
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    std::string save = "build/lines_edit.apt";
    copyFile("tests/data/user_lines.apt.ops", save + ".ops");
    Sim sim;
    sim.attach(&ap, save);
    sim.speedIdx = 4;
    int tid = ap.terminals[0].id;
    std::vector<int> lanes;
    for (auto& it : ap.terminals[0].floors[0].items) if (it.type == ItemType::Security) lanes.push_back(it.id);
    for (int i = 0; i < 3600 && sim.lineAt(tid, lanes[0]) < 240; i++) sim.update(0.1f);
    std::vector<int> before;
    for (int id : lanes) before.push_back(sim.lineAt(tid, id));
    PaxCount c0 = sim.paxCount();
    CHECK(before[0] >= 240);   // longer than the hall has floor for
    // a vending machine in the far corner, then the same again and taken back (UNDO)
    Airport was = ap;
    std::string why;
    CHECK(placeItem(ap, ap.terminals[0], 0, ItemType::Vending, {430, 132.5f}, 0, &why) >= 0);
    sim.attach(&ap, save);
    sim.update(0.001f);
    PaxCount c1 = sim.paxCount();
    for (size_t k = 0; k < lanes.size(); k++)
        CHECK_MSG(abs(sim.lineAt(tid, lanes[k]) - before[k]) <= 1, TextFormat("lane %d: %d people before, %d after", (int)k, before[k], sim.lineAt(tid, lanes[k])));
    CHECK_MSG(abs(c1.standing - c0.standing) <= 2, TextFormat("standing at the gates: %d before, %d after", c0.standing, c1.standing));
    CHECK_EQ(sim.respawned, 0);
    ap = was;
    sim.attach(&ap, save);
    navFor(ap.terminals[0]);
    // edited and undone without the operations seeing it: the walking grid was built twice meanwhile
    placeItem(ap, ap.terminals[0], 0, ItemType::Vending, {430, 132.5f}, 0, &why);
    navFor(ap.terminals[0]);
    ap = was;
    navFor(ap.terminals[0]);
    sim.attach(&ap, save);
    Watch w;
    for (int i = 0; i < 1200; i++) { sim.update(0.1f); if (i % 10 == 0) w.look(sim); }
    CHECK_EQ(w.outside, 0);
    CHECK_EQ(w.lost, 0);
}

TEST(lines_new_lanes_in_the_middle_of_the_rush) {
    // the player adds lanes, machines and desks every hour while hundreds stand in line
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    std::string save = "build/lines_add.apt";
    copyFile("tests/data/user_lines.apt.ops", save + ".ops");
    Sim sim;
    sim.attach(&ap, save);
    sim.speedIdx = 4;
    Watch w;
    const Vec2 at[6] = {{-13, 150}, {-40, 170}, {-18, 150}, {-30, 158}, {-8, 150}, {-25, 170}};
    const ItemType ty[6] = {ItemType::Security, ItemType::Kiosk, ItemType::Security, ItemType::CheckIn, ItemType::Security, ItemType::Kiosk};
    for (int i = 0; i < 6 * 600; i++) {
        sim.update(0.1f);
        if (i % 600 == 450) {
            std::string why;
            int k = i / 600;
            CHECK_MSG(placeItem(ap, ap.terminals[0], 0, ty[k], at[k], 0, &why) >= 0, why);
            sim.attach(&ap, save);
        }
        if (i % 10 == 0) w.look(sim);
    }
    CHECK_EQ(w.outside, 0);
    CHECK_EQ(w.lost, 0);
    CHECK_MSG(w.longest <= 10.6, TextFormat("%s waited %.0f min for passengers", w.who.c_str(), w.longest));
}

TEST(lines_people_outside_a_new_wall_go_back_to_their_gate) {
    // the terminal is made smaller while people stand there: those outside are put back, not lost
    Airport ap;
    CHECK(ap.load("tests/data/user_lines.apt"));
    std::string save = "build/lines_small.apt";
    copyFile("tests/data/user_lines.apt.ops", save + ".ops");
    Sim sim;
    sim.attach(&ap, save);
    sim.speedIdx = 4;
    for (int i = 0; i < 900; i++) sim.update(0.1f);
    for (auto& p : ap.terminals[0].pts) if (p.y > 170) p.y = 163;   // the hall ends 12 m earlier
    ap.resolve();
    sim.attach(&ap, save);
    Watch w;
    int put = 0;
    for (int i = 0; i < 900; i++) { sim.update(0.1f); if (i % 10 == 9) w.look(sim); put = std::max(put, sim.respawned); }
    CHECK_EQ(w.outside, 0);
    CHECK_EQ(w.lost, 0);
    printf("\n        %d passengers were put back at their gate or at the entrance", put);
}

TEST(lines_a_drawn_line_keeps_its_desks) {
    // a queue line drawn for a security lane; then a check-in machine is put nearer to its head
    kit::Simple k = kit::simpleTerminal();
    PolyArea& t = kit::term(k.ap, k.term);
    const TermItem* sec = kit::findItem(k.ap, k.security);
    CHECK(sec != nullptr);
    if (!sec) return;
    Vec2 back = Vec2{cosf(sec->rot), sinf(sec->rot)} * -1.0f;
    Vec2 head = sec->pos + back * 6.0f;
    int wid = kit::wall(k.ap, k.term, 0, {head, head + back * 8.0f}, WK_QUEUE);
    auto kindOf = [&]() { for (auto& q : navFor(t).queues) if (q.wall == wid) return q.kind; return -1; };
    CHECK_EQ(kindOf(), (int)SV_SECURITY);
    CHECK(placeItem(k.ap, t, 0, ItemType::Kiosk, head + perp(back) * 3.0f, sec->rot + kPi) >= 0);
    CHECK_EQ(kindOf(), (int)SV_SECURITY);   // it turned into the machine's line before
    int lanes = 0;
    for (auto& sv : navFor(t).services) if (sv.kind == SV_SECURITY && navFor(t).queues[sv.queue].wall == wid) lanes++;
    CHECK(lanes >= 1);
    // and it is saved
    CHECK(k.ap.save("build/lines_kind.apt"));
    Airport back2;
    CHECK(back2.load("build/lines_kind.apt"));
    for (auto& q : navFor(back2.terminals[0]).queues) if (q.wall == wid) CHECK_EQ(q.kind, (int)SV_SECURITY);
}

TEST(flights_wait_ten_minutes_for_who_has_checked_in_and_not_at_all_for_who_has_not) {
    // nobody works in security: those who checked in stand there for ever, the check-in lines move on
    Airport ap = Airport::demo();
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);
    sim.autoHire = false;
    sim.speedIdx = 4;
    sim.hired[SR_SECURITY] = 0;
    double lastUnchecked = -1e9, lastLeft = -1e9;
    int left = 0;
    for (int i = 0; i < 4 * 600; i++) {
        sim.hired[SR_SECURITY] = 0;
        sim.update(0.1f);
        if (i % 2) continue;
        PaxAudit a = sim.paxAudit();
        CHECK_EQ(a.lost, 0);
        for (auto& f : sim.flights) {
            if (f.ph != Phase::Parked || !f.paxInit || !f.brdOpen || f.gateItem < 0) continue;
            if (f.ciCut) lastUnchecked = std::max(lastUnchecked, f.sdt - sim.now);
            if (f.cutDone) { lastLeft = std::max(lastLeft, (sim.now - f.sdt) / 60); left += f.paxMissed > 0; }
            // past the limit nobody is on the way any more
            if (sim.now > f.sdt + 11 * 60) CHECK_MSG(sim.flightPax(f).find(" 0 ON THE WAY") != std::string::npos, f.call + ": " + sim.flightPax(f));
            if (sim.now > f.sdt - 230) CHECK(f.ciCut || f.doorsClosed);   // who had not checked in four minutes before departure stays here
        }
    }
    CHECK(left > 0);
    CHECK(lastUnchecked <= 241);
    CHECK_MSG(sim.handled > 3, "the flights leave without them");
    // the penalty: more for somebody who had checked in
    Flight f;
    f.paxMissed = 5;
    f.paxNoShow = 2;
    CHECK(Sim::missedPenalty(f) > 5 * 40 && sim.today().v[L_PEN_MISSED] > 0);
    sim.setOpt(OT_LATEWAIT, 30);
    CHECK_EQ(sim.opt[OT_LATEWAIT], 10);   // ten minutes is the most
}
