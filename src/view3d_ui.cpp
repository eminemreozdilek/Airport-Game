// view3d_ui.cpp - the interactive 3D view: camera, clock controls, the flight board with every
// aircraft's status, and what you get when you click something: an aircraft shows the services it
// needs and is waiting for, a passenger shows what he or she is doing. The offices (COO, CFO, HR)
// are in view3d_office.cpp. All in the DOS-CAD chrome of the design map.
#include "view3d.h"
#include "view3d_ui.h"
#include "gfx.h"
#include "mobile.h"
#include "render3d.h"
#include "sim.h"
#include "termnav.h"
#include "touchui.h"
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace hud {

const Color cPanel = {0, 0, 110, 235};

bool hit(Rectangle r, Vector2 p) { return CheckCollisionPointRec(p, r); }

bool button(Rectangle r, const char* label, bool on, Vector2 mp) {
    uiNote(label, r);
    bool hov = hit(r, mp);
    DrawRectangleRec(r, on || hov ? cDosCyan : cDosBlue);
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    txt(label, r.x + (r.width - txtW(label)) * 0.5f, r.y + 2.0f * U, on || hov ? BLACK : cDosYel);
    return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// A DOS window: blue panel, double cyan frame, title bar.
void window(Rectangle r, const char* title) {
    DrawRectangleRec(r, cPanel);
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    DrawRectangleLinesEx({r.x + 3.0f * U, r.y + 3.0f * U, r.width - 6.0f * U, r.height - 6.0f * U}, (float)U, cDosCyan);
    float tw = (float)txtW(title);
    DrawRectangleRec({r.x + (r.width - tw) * 0.5f - 6.0f * U, r.y, tw + 12.0f * U, 11.0f * U}, cDosCyan);
    txt(title, r.x + (r.width - tw) * 0.5f, r.y + 1.0f * U, BLACK);
}

// Text cut to a pixel width.
const char* fit(const std::string& s, float maxW) {
    static char buf[4][256];
    static int k = 0;
    char* b = buf[k = (k + 1) % 4];
    snprintf(b, 256, "%s", s.c_str());
    int n = (int)strlen(b);
    while (n > 3 && txtW(b) > maxW) {
        b[--n] = 0;
        if (n > 2) b[n - 1] = b[n - 2] = '.';
    }
    return b;
}

void bar(float x, float y, float w, float h, float v, Color c) {
    DrawRectangleRec({x, y, w, h}, Color{0, 0, 60, 255});
    DrawRectangleRec({x, y, w * std::max(0.0f, std::min(1.0f, v)), h}, c);
    DrawRectangleLinesEx({x, y, w, h}, 1, cDosGray);
}

const char* money(double v) {
    static char buf[8][40];
    static int k = 0;
    char* b = buf[k = (k + 1) % 8];
    char t[32];
    snprintf(t, sizeof t, "%lld", (long long)llround(fabs(v)));
    int len = (int)strlen(t), o = 0;
    if (v <= -0.5) b[o++] = '-';
    for (int i = 0; i < len; i++) {
        b[o++] = t[i];
        if ((len - i - 1) % 3 == 0 && i < len - 1) b[o++] = ',';
    }
    b[o] = 0;
    return b;
}

void txtR(const char* s, float xRight, float y, Color c) { txt(s, xRight - (float)txtW(s), y, c); }

Color phaseColor(const Flight& f) {
    switch (f.ph) {
        case Phase::Scheduled: return cDosGray;
        case Phase::Holding: return Color{255, 170, 60, 255};
        case Phase::Approach: case Phase::Rollout: case Phase::TaxiIn: return cDosCyan;
        case Phase::GoAround: return cWarn;
        case Phase::Parked: return WHITE;
        case Phase::Done: case Phase::Cancelled: return cDosGray;
        default: return cOk;
    }
}

}  // namespace hud

using namespace hud;
using gfx::Ico;

namespace {

float yawFor(Vec2 offsetDir) { return atan2f(offsetDir.x, -offsetDir.y); }

// Distance on the screen from a point to a line piece.
float segDist(Vector2 p, Vector2 a, Vector2 b) {
    float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    float t = l2 > 1e-6f ? std::max(0.0f, std::min(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2)) : 0.0f;
    float ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
    return sqrtf(ex * ex + ey * ey);
}

}  // namespace

// ---------------------------------------------------------------- set-up

void View3D::open(const Airport* airport, Sim* operations, const std::string& savePath) {
    ap = airport;
    sim = operations;
    if (sim) sim->attach(ap, savePath);
    Vec2 mn{-500, -500}, mx{500, 500};
    ap->bounds(mn, mx);
    target = (mn + mx) * 0.5f;
    float ext = std::max(mx.x - mn.x, mx.y - mn.y);
    distance = std::max(400.0f, ext * 0.75f);
    yaw = 0.5f;
    pitch = 0.55f;
    // start looking at the apron, where things happen
    if (sim && !ap->stands.empty()) {
        Vec2 c{0, 0};
        for (auto& s : ap->stands) c += s.pos;
        target = c / (float)ap->stands.size();
        distance = std::min(distance, 520.0f);
    }
    follow = false;
    page = 0;
    fromMap = false;
    toasts.clear();
    newsSeen = sim ? sim->newsNo : 0;
    selPax = -1;
    pressed = false;
}

void View3D::debugView(Vec2 tgt, float yawRad, float pitchRad, float dist, int cutFloorIdx) {
    target = tgt;
    yaw = yawRad;
    pitch = pitchRad;
    distance = dist;
    cut = cutFloorIdx >= 0;
    if (cut) cutFloor = cutFloorIdx;
}

void View3D::debugSim(const std::string& what) {
    if (!sim) return;
    if (what == "simclosed") { debugView({-60, 380}, 0.35f, 0.42f, 420); return; }   // as a new airport starts: closed
    if (what.rfind("simpage_", 0) == 0) {   // simpage_<office>_<tab>: a page of a loaded game as it is (office 0 = the airport)
        int p = 0, t = 0;
        sscanf(what.c_str(), "simpage_%d_%d", &p, &t);
        page = std::max(0, std::min(p, 3));
        office.tab[page] = t;
        sim->paused = true;
        return;
    }
    if (!sim->opened) sim->setOpen(true, true);   // the pictures show a busy airport: every stand taken at once
    auto warp = [&](double maxSec, const std::function<const Flight*()>& stop) -> const Flight* {
        sim->speedIdx = 2;
        double end = sim->now + maxSec;
        const Flight* f = nullptr;
        while (sim->now < end && !(f = stop())) sim->update(0.1f);
        sim->speedIdx = 0;
        return f;
    };
    auto find = [&](const std::function<bool(const Flight&)>& pred) {
        return [this, pred]() -> const Flight* {
            for (auto& f : sim->flights) if (pred(f)) return &f;
            return nullptr;
        };
    };
    auto lookAt = [&](const Flight* f, float side, float pitchRad, float dist) {
        if (!f) return;
        sel = f->id;
        follow = true;
        target = f->pose.pos;
        yaw = yawFor(Vec2{cosf(f->pose.rot + side), sinf(f->pose.rot + side)});
        pitch = pitchRad;
        distance = dist;
    };
    auto standOf = [&](const Flight& f) { return ap->findStand(f.stand); };
    const double H2 = 3 * 3600.0;
    if (what == "simapron") { warp(1500, []() { return nullptr; }); debugView({-60, 380}, 0.35f, 0.42f, 300); }
    else if (what == "simwide") { warp(1800, []() { return nullptr; }); debugView({0, 250}, 0.2f, 0.6f, 900); }
    else if (what == "simfinal") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Approach && f.pose.alt < 30 && f.pose.alt > 12; })), 0.75f, 0.06f, 70);
    else if (what == "simjet") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Approach && f.ac->vapp > 65 && f.pose.alt < 22 && f.pose.alt > 10; })), 2.5f, 0.02f, 52);
    else if (what == "simrev") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Rollout && f.ac->vapp > 65 && f.pose.reversers > 0.95f && f.pose.spoilers > 0.95f; })), 2.45f, 0.16f, 48);
    else if (what == "simland") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Rollout && f.pose.reversers > 0.9f; })), 2.3f, 0.12f, 62);
    else if (what == "simtaxi") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::TaxiIn && f.pose.spoilers < 0.05f && f.s > 900; })), 0.8f, 0.25f, 110);
    else if (what == "simpush") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Pushback && f.s > 30; })), 0.9f, 0.3f, 80);
    else if (what == "simtakeoff") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::Climb && f.pose.alt > 6 && f.pose.alt < 30; })), 2.2f, 0.05f, 75);
    else if (what == "simqueue") lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::HoldShort && !f.wait.empty(); })), 2.4f, 0.3f, 160);
    else if (what == "simstairs") {
        const Flight* f = warp(H2, find([&](const Flight& f) {
            const Stand* s = standOf(f);
            return f.ph == Phase::Parked && s && s->boarding == Boarding::StairCar && f.debTotal > 0 && f.deb > f.ac->seats * 0.5f && f.deb < f.ac->seats * 0.8f;
        }));
        lookAt(f, 1.15f, 0.22f, 46);
    } else if (what == "simboard") {
        const Flight* f = warp(H2, find([&](const Flight& f) {
            const Stand* s = standOf(f);
            return f.ph == Phase::Parked && s && s->boarding == Boarding::StairCar && f.brdOpen && f.brd > 12 && f.brd < f.ac->seats - 12;
        }));
        lookAt(f, 1.0f, 0.3f, 60);
    } else if (what == "simturn") {
        const Flight* f = warp(H2, find([&](const Flight& f) {
            return f.ph == Phase::Parked && f.vBags >= 0 && sim->vehicles[f.vBags].state == 2 && f.vFuel >= 0 && sim->vehicles[f.vFuel].state == 2 && f.debTotal > 0;
        }));
        lookAt(f, -2.35f, 0.3f, 66);
    } else if (what == "simbus") {
        const Flight* f = warp(H2, find([&](const Flight& f) {
            const Stand* s = standOf(f);
            return f.ph == Phase::Parked && s && s->boarding == Boarding::Bus && f.vBus >= 0 && sim->vehicles[f.vBus].state == 2 && f.brd > 10;
        }));
        lookAt(f, 1.3f, 0.3f, 70);
    } else if (what == "simcut" || what == "simbag") {
        // the biggest group of people standing still indoors (near a baggage belt for simbag)
        bool belt = what == "simbag";
        Vec2 at{0, 0};
        int fl = 0, best = 0;
        auto crowd = [&]() {
            std::vector<SimPerson> pp;
            sim->people(pp);
            best = 0;
            for (auto& a : pp) {
                if (a.walking || a.floor < 0) continue;
                if (belt) {
                    bool near = false;
                    for (auto& t : ap->terminals)
                        if (a.floor < (int)t.floors.size())
                            for (auto& it : t.floors[a.floor].items)
                                if (it.type == ItemType::Baggage && dist(it.pos, a.pos) < 14) near = true;
                    if (!near) continue;
                }
                int n = 0;
                Vec2 c{0, 0};
                for (auto& b : pp)
                    if (!b.walking && b.floor == a.floor && dist(b.pos, a.pos) < 9) { n++; c += b.pos; }
                if (n > best) { best = n; at = c / (float)n; fl = a.floor; }
            }
            return best;
        };
        double end = sim->now + H2;
        sim->speedIdx = 2;
        while (sim->now < end && crowd() < (belt ? 25 : 60))
            for (int k = 0; k < 30; k++) sim->update(0.1f);   // 15 simulated seconds between looks
        sim->speedIdx = 0;
        TraceLog(LOG_INFO, "%s: %d people standing at %.0f,%.0f floor %d", what.c_str(), best, at.x, at.y, fl);
        debugView(at, belt ? 0.9f : 0.5f, 0.55f, 34, fl);
    } else if (what == "simesc" || what == "simesc0") {
        // the top (simesc) or the foot (simesc0) of the first stairs / escalator that joins two floors
        Vec2 at{0, 0};
        int fl = 0;
        Airport& apw = const_cast<Airport&>(*ap);   // a picture only: an escalator is put in when the airport has none
        bool any = false;
        for (auto& t : apw.terminals)
            for (auto& f : t.floors)
                for (auto& it : f.items) any |= it.type == ItemType::Escalator;
        if (!any && !apw.terminals.empty() && apw.terminals[0].floors.size() >= 2) {
            PolyArea& t = apw.terminals[0];
            Vec2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
            for (auto& p : t.pts) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
            std::vector<Vec2> spots;   // tried from the middle out
            for (float y = lo.y + 8; y < hi.y - 8; y += 3)
                for (float x = lo.x + 8; x < hi.x - 8; x += 3) spots.push_back({x, y});
            Vec2 mid = (lo + hi) * 0.5f;
            std::sort(spots.begin(), spots.end(), [&](Vec2 a, Vec2 b) { return dist(a, mid) < dist(b, mid); });
            for (auto& sp : spots)
                if (placeItem(apw, t, 0, ItemType::Escalator, sp, 0, nullptr, nullptr) >= 0) break;
        }
        for (auto& t : ap->terminals)
            for (int fi = 1; fi < (int)t.floors.size() && at.x == 0; fi++)
                for (auto& it : t.floors[fi].items)
                    if (it.type == ItemType::Escalator && floorLinkPartner(t, fi, it, fi - 1) >= 0) { at = it.pos; fl = what == "simesc" ? fi : fi - 1; break; }
        warp(600, []() { return nullptr; });
        debugView(at, 0.7f, 0.95f, 30, fl);
    } else if (what.rfind("simv_", 0) == 0) {
        // simv_<minutes>_<x>_<y>_<floor>_<distance>_<yaw x100>_<pitch x100>: run on, then look at a place indoors
        int mins = 30, x = 0, y = 500, fl = 0, dd = 40, yw = 50, pt = 55;
        sscanf(what.c_str(), "simv_%d_%d_%d_%d_%d_%d_%d", &mins, &x, &y, &fl, &dd, &yw, &pt);
        sim->speedIdx = 3;
        double end = sim->now + mins * 60.0;
        while (sim->now < end) sim->update(0.1f);
        sim->speedIdx = 0;
        debugView({(float)x, (float)y}, yw * 0.01f, pt * 0.01f, (float)dd, fl);
    } else if (what == "simflights") { lookAt(warp(H2, find([](const Flight& f) { return f.ph == Phase::TaxiOut && f.s > 150; })), 1.0f, 0.35f, 170); }
    else if (what == "simops1" || what == "simops2" || what == "simops3") {
        warp(1500, []() { return nullptr; });
        page = 1;
        office.tab[1] = what.back() == '3' ? OP_RULES : what.back() - '1';
    } else if (what.rfind("simcoo", 0) == 0 || what.rfind("simcfo", 0) == 0 || what.rfind("simhr", 0) == 0) {
        // the offices after a few busy hours: simcoo1..5, simcfo1..2, simhr, simhrshort (too few people hired)
        bool few = what == "simhrshort";
        if (few) { sim->hire(SR_SECURITY, -4); sim->hire(SR_RAMP, -14); sim->hire(SR_DRIVER, -40); sim->hire(SR_CLEANER, -8); }
        sim->speedIdx = 3;
        double end = sim->now + 4.5 * 3600;
        while (sim->now < end) sim->update(0.1f);
        sim->speedIdx = 0;
        page = what[3] == 'c' && what[4] == 'o' ? 1 : what[3] == 'c' ? 2 : 3;
        if (page < 3 && what.size() > 6) office.tab[page] = what[6] == '0' ? 9 : what[6] - '1';   // (simcoo0 = private aircraft)
        if (page == 1 && office.tab[1] == OP_SCHEDULE) {   // a flight that can still be changed
            for (auto& f : sim->flights) if (f.ph == Phase::Scheduled && f.offer >= 0) { office.flight = f.id; break; }
        }
    } else if (what == "simsvc" || what == "simsvcshort") {
        // a parked aircraft with its list of services (simsvcshort: too few people and vehicles, so it waits)
        if (what == "simsvcshort") { sim->hire(SR_RAMP, -20); sim->hire(SR_DRIVER, -42); sim->hire(SR_CLEANER, -8); }
        warp(1800, []() { return nullptr; });
        const Flight* f = warp(H2, find([&](const Flight& f) {
            if (f.ph != Phase::Parked || f.airline < 0 || f.debTotal == 0) return false;
            std::vector<SvcLine> sl;
            sim->flightServices(f, sl);
            int waiting = 0, doing = 0;
            for (auto& l : sl) { if (l.state == 3) waiting++; if (l.state == 1) doing++; }
            return what == "simsvc" ? doing >= 3 : waiting >= 2;
        }));
        lookAt(f, -2.2f, 0.34f, 90);
    } else if (what == "simpax" || what == "simpaxline") {
        // a passenger picked indoors (simpaxline: one who stands in a long line)
        sim->speedIdx = 3;
        double end = sim->now + 3600;
        while (sim->now < end) sim->update(0.1f);
        sim->speedIdx = 0;
        std::vector<SimPerson> pp;
        sim->people(pp);
        const SimPerson* pick = nullptr;
        size_t most = 0;
        for (auto& a : pp) {
            if (a.pax < 0 || a.floor < 0) continue;
            std::vector<std::string> ln;
            if (!sim->paxInfo(a.pax, a.seed, ln) || ln.size() < 2) continue;
            bool line = ln[1].find("IN LINE") != std::string::npos;
            if (what == "simpaxline" ? !line : a.walking == false) continue;
            size_t score = what == "simpaxline" ? ln[1].size() + (ln[1].find("SECURITY") != std::string::npos ? 100 : 0) : 1;
            if (score > most) { most = score; pick = &a; }
        }
        if (pick) {
            selPax = pick->pax;
            selPaxSeed = pick->seed;
            sel = -1;
            follow = true;
            debugView(pick->pos, 0.6f, 0.7f, 30, pick->floor);
        }
    } else if (what == "simdepot") { warp(1500, []() { return nullptr; }); debugView({530, 244}, 0.6f, 0.45f, 110); }
    else if (what == "simdepotnear") { warp(1500, []() { return nullptr; }); debugView({545, 232}, 2.4f, 0.25f, 40);
    } else if (what == "simremote") { warp(2400, []() { return nullptr; }); debugView({830, 300}, 0.5f, 0.5f, 260); }
    sim->paused = true;
}

// ---------------------------------------------------------------- one frame

// ---------------------------------------------------------------- tutorial (the end of TUTORIAL 2)

int View3D::standsInUse() const {
    if (!sim) return 0;
    return std::max(sim->plannedStands(), flightStands());
}

int View3D::flightStands() const {
    std::vector<int> used;
    for (auto& f : sim->flights)
        if (f.airline >= 0 && f.stand >= 0 && f.ph != Phase::Cancelled && std::find(used.begin(), used.end(), f.stand) == used.end()) used.push_back(f.stand);
    return (int)used.size();
}

std::vector<TutStep> View3D::tutSteps() {
    int stands = 0;
    for (auto& s : ap->stands) if (s.use == 0) stands++;
    int used = standsInUse();
    std::vector<TutStep> st;
    auto add = [&](const char* title, std::vector<std::string> text, std::function<bool()> done) -> TutStep& {
        TutStep s;
        s.title = title;
        s.text = std::move(text);
        s.done = std::move(done);
        st.push_back(std::move(s));
        return st.back();
    };
    add("OPEN THE AIRPORT",
        {"The airport is still closed: no aircraft", "come. The panel at the left says what is", "ready. Press its green button: the first",
         "aircraft arrive 45 minutes later, in the", "order of their schedule."},
        [this]() { return sim && sim->opened; })
        .demo = {{TA_UI, 0, "OPEN THE AIRPORT"}};
    add("OPERATIONS: THE COO",
        {"Aircraft land, turn round on your stands", "and take off again. Flights come with", "contracts. Click OPERATIONS in the bar at", "the top (or press O)."},
        [this]() { return page == 1; })
        .demo = {{TA_UI, 0, "O  OPERATIONS"}};
    add("SIGN CONTRACTS UNTIL EVERY STAND IS USED",
        {"Each card is an airline offering flights:", "its aircraft, the route, what it pays.", "Press SIGN until every stand has flights",
         "(or let FILL FREE STANDS do it):", TextFormat("NOW %d OF %d STANDS IN USE", used, stands)},
        [used, stands]() { return used >= stands && stands > 0; })
        .demo = {{TA_UI, 0, "1  CONTRACTS"}, {TA_SIGN, 0, ""}};
    add("BACK TO THE AIRPORT",
        {"Every stand has flights: a full airport.", "Back to it: click AIRPORT in the bar at", "the top (or press Esc)."},
        [this]() { return page == 0; })
        .demo = {{TA_UI, 0, "ESC  CLOSE"}};
    add("TIME RUNS FASTER",
        {"The clock is at the top right: + makes it", "run faster, - slower, Space pauses. Click", "+ three times: x15."},
        [this]() { return sim && sim->speedIdx >= 3; })
        .demo = {{TA_UI, 0, "+  FASTER"}, {TA_WAIT, 10, ""}, {TA_UI, 0, "+  FASTER"}, {TA_WAIT, 10, ""}, {TA_UI, 0, "+  FASTER"}};
    add("LOOK INSIDE",
        {"C cuts the terminal open, PgUp / PgDn", "change the floor. Click a passenger or", "an aircraft to see what it is doing and",
         "waiting for. Press C now."},
        [this]() { return cut; })
        .demo = {{TA_FASTFWD, 8 * 60 + 20, "FAST FORWARD TO 08:20"}, {TA_WAIT, 30, ""}, {TA_UI, 0, "C  CUTAWAY: OFF"}};
    add("YOUR AIRPORT",
        {"Two runways, a three-floor terminal,", "eight stands in use. B = the CFO (money),", "H = HR (staff), Tab = back to the design",
         "map. When something goes wrong, a card at", "the left says what, and what to do."},
        []() { return false; })
        .demo = {{TA_WAIT, 200, ""}, {TA_UI, 0, "C  CUTAWAY: ON"}, {TA_WAIT, 330, ""}};
    return st;
}

Rectangle View3D::tutRect(float W, float H) const { return {W - 352.0f * U, H - 10.0f * U - 152.0f * U, 342.0f * U, 152.0f * U}; }

void View3D::tutFrame(float W, float H) {
    if (tut < 0) return;
    std::vector<TutStep> st = tutSteps();
    if (tut >= (int)st.size()) { tut = -1; return; }
    if (tutShown != tut) tutShown = tut;
    else if (st[tut].done()) { tut++; if (tut >= (int)st.size()) { tut = -1; return; } }
    const TutStep& s = st[tut];
    Rectangle r = tutRect(W, H);
    gfx::box({r.x + 3 * U, r.y + 4 * U, r.width, r.height}, 12, {0, 0, 0, 110});
    gfx::box(r, 12, {30, 62, 118, 250});
    float x = r.x + 15 * U, y = r.y + 12 * U;
    gfx::icon(Ico::Trophy, x, y, 18, gfx::kYellow);
    gfx::text(gfx::say(s.title), x + 26 * U, y + 2 * U, 14.5f, gfx::kText);
    gfx::textR(TextFormat("%d / %d", tut + 1, (int)st.size()), r.x + r.width - 14 * U, y + 3 * U, 12, gfx::kDim);
    y += 27 * U;
    std::string now, all;   // the lines were broken for the old lettering: one text, broken anew
    for (auto& l : s.text) { if (l.rfind("NOW ", 0) == 0) now = l; else all += (all.empty() ? "" : " ") + l; }
    for (auto& l : gfx::wrap(all, r.width - 30 * U, 12.5f, 4)) { gfx::text(l, x, y, 12.5f, {222, 232, 250, 255}); y += 16 * U; }
    if (!now.empty()) gfx::text(gfx::say(now), x, y + 1 * U, 13, gfx::kGreen);
    bool last = tut + 1 >= (int)st.size();
    Rectangle b = {x, r.y + r.height - 35 * U, 96 * U, 25 * U};
    if (gfx::button(b, last ? "Finish" : "Skip step", last ? Ico::Check : Ico::Right, last ? gfx::Good : gfx::Plain, last ? "FINISH" : "SKIP STEP", 12)) { tut++; if (tut >= (int)st.size()) tut = -1; }
    if (!last && gfx::button({b.x + b.width + 6 * U, b.y, 70 * U, b.height}, "Close", Ico::None, gfx::Ghost, "", 12)) tut = -1;
}

Nav View3D::frame() {
    float saveU = U;
    // phones: the 3D view's panels (flight board, details) no wider than the screen allows
    if (mobileOn()) U = std::min(U, (float)GetScreenWidth() / 900.0f);
    Nav go = frameMain();
    U = saveU;
    return go;
}

void View3D::toggleCut(const PolyArea* firstTerm) {
    cut = !cut;
    if (cut && firstTerm && distance > 300) {  // fly in so the interior is actually visible
        target = polyCentroid(firstTerm->pts);
        distance = 160;
        pitch = std::max(pitch, 0.8f);
        follow = false;
    }
}

Nav View3D::frameMain() {
    float dt = GetFrameTime();
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    Vector2 mp = GetMousePosition();
    Vector2 md = GetMouseDelta();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool phone = mobileOn();
    // phones: a bar of big buttons and a line of figures at the top, instead of the rows of small ones
    topY = phone ? tui::unit() + 2 * tui::pad() + tui::smallPx() * 1.7f : navH();
    Nav go = Nav::None;
    bool closing = false;   // an office was closed this frame
    if (phone && click && mp.y < topY) click = false;   // (the bar's)

    if (sim) {
        if (IsKeyPressed(KEY_SPACE)) sim->paused = !sim->paused;
        if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD) || IsKeyPressed(KEY_PERIOD)) sim->faster();
        if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT) || IsKeyPressed(KEY_COMMA)) sim->slower();
        auto office1 = [&](int p) { closing = page == p; page = closing ? 0 : p; };
        if (IsKeyPressed(KEY_O)) office1(1);
        if (IsKeyPressed(KEY_B)) office1(2);
        if (IsKeyPressed(KEY_H)) office1(3);
        if (IsKeyPressed(KEY_F) && !page) board = !board;
        sim->update(dt);
    }

    // the panels own the mouse where they are
    Rectangle rBoard = boardRect(W, H), rDetail = detailRect(H);
    Rectangle rTools = {0, topY, (cut ? 470.0f : 130.0f) * U, 46.0f * U}, rNotes = {10.0f * U + mobileLeft(), topY, 430.0f * U, notesH};
    const Flight* sf = sim ? sim->flightById(sel) : nullptr;
    // a closed airport: what is ready for the opening, in a panel at the left
    std::vector<std::string> openList;
    std::vector<int> openState;
    if (sim && !sim->opened) openList = sim->openChecklist(&openState);
    Rectangle rOpen = {10.0f * U + mobileLeft(), topY + (phone ? 44.0f : 84.0f) * U, 480.0f * U, (102.0f + 21.0f * openList.size()) * U};
    if (page == 0) uiCanvas({0, topY, W, H - topY});   // touch: the 3D world, below the button row
    bool overUi = page != 0 || mp.y < topY || (sim && board && hit(rBoard, mp)) || ((sf || selPax >= 0) && hit(rDetail, mp)) ||
                  (tut >= 0 && hit(tutRect(W, H), mp)) || (!openList.empty() && hit(rOpen, mp)) || (!phone && hit(rTools, mp)) || (sim && hit(rNotes, mp));
    // a click on the 3D world that is not a drag picks what is under the mouse
    bool pickNow = false;
    if (click) { pressed = !overUi; pressAt = mp; }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        pickNow = pressed && sim && fabsf(mp.x - pressAt.x) + fabsf(mp.y - pressAt.y) < 5.0f * U;
        pressed = false;
    }

    if (!overUi) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            yaw -= md.x * 0.005f;
            pitch += md.y * 0.005f;
        }
        distance *= powf(0.88f, GetMouseWheelMove());
    }
    pitch = std::max(0.04f, std::min(1.50f, pitch));
    distance = std::max(12.0f, std::min(30000.0f, distance));

    Vec2 fwd = {-sinf(yaw), cosf(yaw)};   // design-map direction the camera looks along
    Vec2 right = {cosf(yaw), sinf(yaw)};
    float sp = distance * 0.9f * dt;
    if (!page) {
        bool moved = false;
        if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) { target += fwd * sp; moved = true; }
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) { target -= fwd * sp; moved = true; }
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) { target += right * sp; moved = true; }
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) { target -= right * sp; moved = true; }
        if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) && !overUi) {
            float k = distance * 0.0016f;
            target -= right * (md.x * k);
            target += fwd * (md.y * k);
            moved = true;
        }
        if (moved) follow = false;
        if (IsKeyDown(KEY_Q)) yaw += dt;
        if (IsKeyDown(KEY_E)) yaw -= dt;
        if (IsKeyPressed(KEY_G) && (sf || selPax >= 0)) follow = !follow;
    }
    float camAlt = 0;
    int paxFloor = -1;
    if (sim && selPax >= 0) {
        // the selected passenger: where he or she is now
        std::vector<std::string> ln;
        Vec2 pp;
        float ph = 0;
        if (!sim->paxInfo(selPax, selPaxSeed, ln, &pp, &paxFloor, &ph)) { selPax = -1; follow = false; }
        else if (follow) { target = pp; camAlt = ph; }
    } else if (follow && sf && sim->visible(*sf)) {
        target = sf->pose.pos;
        camAlt = sf->pose.alt;
    } else if (follow && (!sf || sf->ph == Phase::Done || sf->ph == Phase::Cancelled)) follow = false;

    // cutaway section: C toggles, PgUp / PgDn pick the floor, L toggles the name labels
    int maxFloor = 0;
    const PolyArea* firstTerm = nullptr;
    for (auto& t : ap->terminals) {
        if (t.floors.empty()) continue;
        if (!firstTerm) firstTerm = &t;
        maxFloor = std::max(maxFloor, (int)t.floors.size() - 1);
    }
    if (!page) {
        if (IsKeyPressed(KEY_C)) toggleCut(firstTerm);
        if (cut && IsKeyPressed(KEY_PAGE_UP)) cutFloor++;
        if (cut && IsKeyPressed(KEY_PAGE_DOWN)) cutFloor--;
        if (cut && IsKeyPressed(KEY_L)) labels = !labels;
    }
    if (cut && follow && selPax >= 0 && paxFloor >= 0) cutFloor = paxFloor;   // stay with the passenger on the stairs
    cutFloor = std::max(0, std::min(cutFloor, maxFloor));

    // the world is drawn under the offices only when they do not hide it
    Camera3D cam = orbitCamera(target, yaw, pitch, distance);
    cam.target.y += camAlt;
    cam.position.y += camAlt;
    if (page) ClearBackground(gfx::kPage);
    else renderAirport3D(*ap, cam, target, distance, cut ? cutFloor : -1, nullptr, sim);
    if (pickNow && !page) pick(cam, mp);

    Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
    // name tags over the objects of the cut floor, so every object can be told apart
    if (cut && labels && !page) {
        for (auto& t : ap->terminals) {
            if (t.floors.empty()) continue;
            int fi = std::min(cutFloor, (int)t.floors.size() - 1);
            float base = 0;
            for (int i = 0; i < fi; i++) base += t.floors[i].height;
            TermNav& nav = navFor(t, true);
            auto tag = [&](Vec2 p, float h, float maxDist, const std::string& s, Color c) {
                Vector3 wp = {p.x, base + h, -p.y};
                Vector3 dv = {wp.x - cam.position.x, wp.y - cam.position.y, wp.z - cam.position.z};
                float dist2 = sqrtf(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z);
                if (dv.x * cf.x + dv.y * cf.y + dv.z * cf.z <= 0 || dist2 > maxDist) return;
                Vector2 sp2 = GetWorldToScreen(wp, cam);
                if (sp2.x < 0 || sp2.x > W || sp2.y < topY + 32.0f * U || sp2.y > H - 20.0f * U) return;
                float tw = (float)txtW(s.c_str());
                DrawRectangleRec({sp2.x - tw * 0.5f - 3.0f * U, sp2.y - 6.0f * U, tw + 6.0f * U, 12.0f * U}, Fade(BLACK, 0.6f));
                txt(s.c_str(), sp2.x - tw * 0.5f, sp2.y - 5.0f * U, c);
            };
            for (auto& it : t.floors[fi].items) {
                bool minor = itemCat(it.type) == IC_SEATING;
                std::string nm = itemName(it.type);
                Color c = cDosYel;
                if (sim) {   // live: what the desk or gate is doing right now
                    const NavService* sv = nullptr;
                    for (auto& e : nav.services) if (e.item == it.id && e.floor == fi) { sv = &e; break; }
                    // desks that share one line share one tag
                    if (sv && sv->queue >= 0 && sv->queue < (int)nav.queues.size() && !nav.queues[sv->queue].services.empty() &&
                        nav.services[nav.queues[sv->queue].services[0]].item != it.id) continue;
                    std::string lab = sim->deskLabel(t.id, it.id);
                    int line = sim->lineAt(t.id, it.id);
                    if (it.type == ItemType::Gate || it.type == ItemType::BusGate) nm = "GATE " + it.name;
                    if (it.type == ItemType::CheckIn && sv && sv->queue >= 0) nm = TextFormat("CHECK-IN x%d", (int)nav.queues[sv->queue].services.size());
                    if (!lab.empty()) { nm += ": " + lab; c = lab == "CLOSED" ? cDosGray : WHITE; }
                    if (line > 0) nm += TextFormat("   %d IN LINE", line);
                }
                tag(it.pos, 2.9f, minor ? 70.0f : 260.0f, nm, c);
            }
            for (auto& r : nav.rooms) {   // rooms: their use, and whether a tenant pays for it
                if (r.floor != fi || !r.closed || !r.problem.empty()) continue;
                float rent = roomRent(r.type) * r.area;
                tag(r.centre, 3.4f, 320.0f, rent > 0 ? std::string(TextFormat("%s  RENT %d/DAY", roomName(r.type), (int)rent)) : std::string(roomName(r.type)),
                    Color{255, 190, 230, 255});
            }
        }
    }

    // ---- what lies over the world
    if (page) notesH = 0;
    if (!page) {
        gfx::begin(mp);
        if (!phone) toolRow(W, firstTerm);
        if (sim) {
            notesH = noticeColumn(H) - topY;
            flightPanels(W, H, mp, click, cam);
            if (!openList.empty()) { rOpen.y = std::max(rOpen.y, topY + notesH + 4 * U); closedPanel(rOpen, openList, openState); }
            newsToasts(W, H);
        }
        if (ap->empty()) gfx::textC("Nothing is built yet: draw a runway on the design map.", {0, H / 2 - 20 * U, W, 40 * U}, 18, WHITE);
        if (*r3dProblem()) gfx::text(r3dProblem(), 12 * U, H - 24 * U, 12, gfx::kRed);
        if (sim) tutFrame(W, H);
        gfx::end();
    } else if (sim) {
        if (phone) phoneOffice(W, H, mp);
        else officePage(W, H, mp);
        if (!page) closing = true;
        if (page && tut >= 0) { gfx::begin(mp); tutFrame(W, H); gfx::end(); }
    }
    if (phone) go = phoneBar(W, H);
    else {
        Nav here = page == 1 ? Nav::Operations : page == 2 ? Nav::Finance : page == 3 ? Nav::Staff : Nav::View3D;
        Nav n = navBar(sim, ap, here, unsaved);
        if (n == Nav::View3D) { page = 0; fromMap = false; }
        else if (n == Nav::Operations) page = 1;
        else if (n == Nav::Finance) page = 2;
        else if (n == Nav::Staff) page = 3;
        else go = n;
    }
    if (page && IsKeyPressed(KEY_ESCAPE)) { page = 0; closing = true; }
    else if (!page && !closing && IsKeyPressed(KEY_ESCAPE)) go = Nav::Design;
    if (IsKeyPressed(KEY_TAB)) go = Nav::Design;
    if ((IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) && IsKeyPressed(KEY_S)) go = Nav::Save;
    if (closing && !page && fromMap) go = Nav::Design;   // it was opened on the design map
    if (office.linkStands) go = Nav::Design;             // (the design map draws the paths)
    return go;
}

// A click on the 3D world: the passenger under the mouse, otherwise the aircraft.
void View3D::pick(Camera3D cam, Vector2 mp) {
    Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
    auto front = [&](Vector3 p) { return (p.x - cam.position.x) * cf.x + (p.y - cam.position.y) * cf.y + (p.z - cam.position.z) * cf.z > 0; };
    // people: only those the view shows (outdoors, or on the floor that is cut open)
    std::vector<SimPerson> pp;
    sim->people(pp);
    float best = 1e9f;
    const SimPerson* who = nullptr;
    for (auto& a : pp) {
        if (a.pax < 0) continue;
        if (a.floor >= 0 && a.floor != (cut ? cutFloor : -1)) continue;
        Vector3 feet = {a.pos.x, a.h, -a.pos.y}, head = {a.pos.x, a.h + (a.seated ? 1.25f : 1.75f), -a.pos.y};
        if (!front(feet)) continue;
        Vector2 s0 = GetWorldToScreen(feet, cam), s1 = GetWorldToScreen(head, cam);
        float len = fabsf(s1.y - s0.y) + fabsf(s1.x - s0.x);
        float d = segDist(mp, s0, s1);
        if (d > std::max(6.0f * U, 0.4f * len)) continue;
        if (d < best) { best = d; who = &a; }
    }
    if (who) {
        selPax = who->pax;
        selPaxSeed = who->seed;
        sel = -1;
        follow = false;
        return;
    }
    best = 1e9f;
    int id = -1;
    for (auto& f : sim->flights) {
        if (!sim->visible(f)) continue;
        Vec2 n = {cosf(f.pose.rot), sinf(f.pose.rot)};
        Vec2 a = f.pose.pos + n * (f.ac->L * 0.45f), b = f.pose.pos - n * (f.ac->L * 0.45f);
        float h = f.pose.alt + 3.0f;
        Vector3 wa = {a.x, h, -a.y}, wb = {b.x, h, -b.y};
        if (!front(wa) || !front(wb)) continue;
        Vector2 sa = GetWorldToScreen(wa, cam), sb = GetWorldToScreen(wb, cam);
        float len = sqrtf((sa.x - sb.x) * (sa.x - sb.x) + (sa.y - sb.y) * (sa.y - sb.y));
        float d = segDist(mp, sa, sb);
        if (d > std::max(9.0f * U, 0.5f * len * f.ac->span / std::max(1.0f, f.ac->L) * 0.6f)) continue;
        if (d < best) { best = d; id = f.id; }
    }
    if (id >= 0) { sel = id; selPax = -1; follow = false; }
}

