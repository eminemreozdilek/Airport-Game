// test_floorlinks.cpp - stairs, escalators and lifts: which ends join which floors, and what the
// editor does with them (other end added on placing, LINKFLOORS, no second stair on top of one).
#include "kit.h"
#include "test.h"

using namespace kit;

namespace {
// A bare terminal with n floors, nothing else.
struct Bare {
    Airport ap;
    int term;
    explicit Bare(int n) {
        term = area(ap, EntType::Terminal, box(0, 0, 100, 40));
        floors(ap, term, n);
    }
    PolyArea& t() { return kit::term(ap, term); }
    // an object put straight into the data (no editor rules), as an old save file would have it
    int raw(int floor, ItemType ty, Vec2 p, float rotDeg = 0) {
        TermItem it;
        it.id = ap.newId();
        it.type = ty;
        it.pos = p;
        it.rot = rad(rotDeg);
        it.name = std::string(itemCode(ty)) + std::to_string(it.id);
        t().floors[floor].items.push_back(it);
        return it.id;
    }
    const TermItem& get(int floor, int id) {
        for (auto& it : t().floors[floor].items) if (it.id == id) return it;
        static TermItem none;
        return none;
    }
    int count(int floor, ItemType ty) {
        int n = 0;
        for (auto& it : t().floors[floor].items) if (it.type == ty) n++;
        return n;
    }
};
}  // namespace

TEST(floorlink_partner_up_needs_the_same_spot) {
    Bare b(2);
    int lo = b.raw(0, ItemType::Escalator, {30, 20});
    int near = b.raw(1, ItemType::Stairs, {36, 20});   // 6 m away: within reach, any kind of floor link
    CHECK(floorLinkPartner(b.t(), 0, b.get(0, lo), 1) >= 0);
    CHECK_EQ(b.t().floors[1].items[floorLinkPartner(b.t(), 0, b.get(0, lo), 1)].id, near);
    b.t().floors[1].items[0].pos = {45, 20};             // 15 m away: no longer joined
    CHECK(floorLinkPartner(b.t(), 0, b.get(0, lo), 1) < 0);
    CHECK(floorLinkOrphan(b.t(), 0, b.get(0, lo)));
    CHECK(floorLinkOrphan(b.t(), 1, b.get(1, near)));
}

TEST(floorlink_partner_down_and_non_links_ignored) {
    Bare b(2);
    int lo = b.raw(0, ItemType::Elevator, {50, 20});
    int up = b.raw(1, ItemType::Elevator, {50, 20});
    b.raw(1, ItemType::Seats, {50, 21});                 // furniture never counts as an end
    CHECK(floorLinkPartner(b.t(), 1, b.get(1, up), 0) >= 0);
    CHECK_EQ(b.t().floors[0].items[floorLinkPartner(b.t(), 1, b.get(1, up), 0)].id, lo);
    CHECK(!floorLinkOrphan(b.t(), 0, b.get(0, lo)));
    CHECK(!floorLinkOrphan(b.t(), 1, b.get(1, up)));
}

TEST(floorlink_single_floor_is_never_an_orphan) {
    Bare b(1);
    int s = b.raw(0, ItemType::Stairs, {50, 20});
    CHECK(!floorLinkOrphan(b.t(), 0, b.get(0, s)));
    CHECK_EQ(floorLinkTarget(b.t(), 0), -1);
}

TEST(floorlink_stack_spans_three_floors) {
    Bare b(3);
    int a = b.raw(0, ItemType::Elevator, {50, 20});
    int m = b.raw(1, ItemType::Elevator, {50, 20});
    int c = b.raw(2, ItemType::Elevator, {50, 21});
    b.raw(1, ItemType::Escalator, {10, 20});             // another stair, elsewhere: not in the stack
    for (int start : {0, 1, 2}) {
        int id = start == 0 ? a : start == 1 ? m : c;
        auto st = floorLinkStack(b.t(), start, id);
        CHECK_EQ((int)st.size(), 3);
    }
}

TEST(floorlink_add_ends_up_down_and_lift_shaft) {
    Bare b(3);
    int e0 = b.raw(0, ItemType::Escalator, {30, 20});
    std::vector<int> fl;
    CHECK_EQ(addFloorLinkEnds(b.ap, b.t(), 0, e0, &fl), 1);
    CHECK(fl.size() == 1 && fl[0] == 1);
    CHECK(!floorLinkOrphan(b.t(), 0, b.get(0, e0)));
    CHECK_EQ(addFloorLinkEnds(b.ap, b.t(), 0, e0), 0);   // joined already: nothing more
    int top = b.raw(2, ItemType::Stairs, {80, 20});       // on the top floor the other end goes below
    fl.clear();
    CHECK_EQ(addFloorLinkEnds(b.ap, b.t(), 2, top, &fl), 1);
    CHECK(fl.size() == 1 && fl[0] == 1);
    int lift = b.raw(1, ItemType::Elevator, {60, 30});    // a lift shaft stops on every floor
    fl.clear();
    CHECK_EQ(addFloorLinkEnds(b.ap, b.t(), 1, lift, &fl), 2);
    CHECK_EQ((int)floorLinkStack(b.t(), 1, lift).size(), 3);
}

TEST(floorlink_add_missing_ends_for_all) {
    Bare b(2);
    for (int i = 0; i < 5; i++) b.raw(0, ItemType::Escalator, {10.0f + 15 * i, 20});
    b.raw(1, ItemType::Stairs, {10, 35});
    CHECK_EQ(addMissingFloorLinkEnds(b.ap, b.t()), 6);
    CHECK_EQ(addMissingFloorLinkEnds(b.ap, b.t()), 0);
    for (size_t f = 0; f < 2; f++)
        for (auto& it : b.t().floors[f].items) CHECK(!floorLinkOrphan(b.t(), (int)f, it));
    CHECK_EQ((int)nav(b.ap, b.term).orphans.size(), 0);
}

TEST(placing_a_stair_adds_its_other_end) {
    Bare b(2);
    std::vector<std::string> notes;
    int id = placeItem(b.ap, b.t(), 0, ItemType::Escalator, {30, 20}, 0, nullptr, &notes);
    CHECK(id >= 0);
    CHECK_EQ(b.count(1, ItemType::Escalator), 1);
    CHECK(!notes.empty() && has(notes[0], "other end was added on F1 DEPARTURES"));
    int links = 0;
    for (auto& L : nav(b.ap, b.term).links) if (L.kind == 0) links++;
    CHECK_EQ(links, 1);
}

TEST(placing_a_stair_on_top_of_one_is_refused) {
    Bare b(2);
    placeItem(b.ap, b.t(), 0, ItemType::Escalator, {30, 20}, 0);
    std::string why;
    int id = placeItem(b.ap, b.t(), 1, ItemType::Escalator, {30, 20}, 0, &why);   // the old habit: the same again upstairs
    CHECK(id < 0);
    CHECK_MSG(has(why, "already stands here"), why);
    CHECK_EQ(b.count(1, ItemType::Escalator), 1);
}

TEST(placing_a_stair_in_a_one_floor_terminal_explains) {
    Bare b(1);
    std::vector<std::string> notes;
    CHECK(placeItem(b.ap, b.t(), 0, ItemType::Stairs, {30, 20}, 0, nullptr, &notes) >= 0);
    CHECK(!notes.empty() && has(notes[0], "add a floor"));
}

TEST(placing_a_stair_before_the_upper_zones_says_what_to_draw) {
    Bare b(2);
    zone(b.ap, b.term, 0, TZoneType::Secured, box(0, 0, 100, 40));   // downstairs secured, upstairs nothing drawn yet
    std::vector<std::string> notes;
    placeItem(b.ap, b.t(), 0, ItemType::Escalator, {30, 20}, 0, nullptr, &notes);
    CHECK(!notes.empty() && !has(notes[0], "WARNING") && has(notes[0], "must be in the SECURED zone there too"));
}

TEST(placing_a_stair_across_zones_warns) {
    Bare b(2);
    zone(b.ap, b.term, 1, TZoneType::Secured, box(0, 0, 100, 40));   // upstairs all secured, downstairs free
    std::vector<std::string> notes;
    placeItem(b.ap, b.t(), 0, ItemType::Escalator, {30, 20}, 0, nullptr, &notes);
    CHECK(!notes.empty() && has(notes[0], "WARNING"));
}
