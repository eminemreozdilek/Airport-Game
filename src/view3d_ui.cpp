// view3d_ui.cpp - the interactive 3D view: camera, clock controls, the flight board with every
// aircraft's status, and what you get when you click something: an aircraft shows the services it
// needs and is waiting for, a passenger shows what he or she is doing. The offices (COO, CFO, HR)
// are in view3d_office.cpp. All in the DOS-CAD chrome of the design map.
#include "view3d.h"
#include "view3d_ui.h"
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

namespace {

float yawFor(Vec2 offsetDir) { return atan2f(offsetDir.x, -offsetDir.y); }

// Distance on the screen from a point to a line piece.
float segDist(Vector2 p, Vector2 a, Vector2 b) {
    float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    float t = l2 > 1e-6f ? std::max(0.0f, std::min(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2)) : 0.0f;
    float ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
    return sqrtf(ex * ex + ey * ey);
}

// Height of the flight board: as tall as its rows need, at most the screen.
float boardH(const Sim* sim, float H) {
    if (!sim) return 0;
    float h = 40.0f * U;
    int next = 0;
    for (auto& f : sim->flights) {
        if (f.ph == Phase::Done || f.ph == Phase::Cancelled) continue;
        if (f.ph == Phase::Scheduled) { if (next++ < 8) h += 12.0f * U; continue; }
        h += (f.wait.empty() ? 12.0f : 22.0f) * U;
    }
    return std::max(60.0f * U, std::min(h, H - 62.0f * U));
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
        tab[1] = what.back() == '3' ? 4 : what.back() - '1';
    } else if (what.rfind("simcoo", 0) == 0 || what.rfind("simcfo", 0) == 0 || what.rfind("simhr", 0) == 0) {
        // the offices after a few busy hours: simcoo1..5, simcfo1..2, simhr, simhrshort (too few people hired)
        bool few = what == "simhrshort";
        if (few) { sim->hire(SR_SECURITY, -4); sim->hire(SR_RAMP, -14); sim->hire(SR_DRIVER, -40); sim->hire(SR_CLEANER, -8); }
        sim->speedIdx = 3;
        double end = sim->now + 4.5 * 3600;
        while (sim->now < end) sim->update(0.1f);
        sim->speedIdx = 0;
        page = what[3] == 'c' && what[4] == 'o' ? 1 : what[3] == 'c' ? 2 : 3;
        if (page < 3 && what.size() > 6) tab[page] = what[6] - '1';
        if (page == 1 && tab[1] == 1) {   // schedule: a flight that can still be changed
            for (auto& f : sim->flights) if (f.ph == Phase::Scheduled && f.offer >= 0) { ofSel = f.id; break; }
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
        {"The airport is still closed: no aircraft", "come. The panel at the left says what is", "ready. Click OPEN THE AIRPORT: the first",
         "aircraft arrive 45 minutes later, in the", "order of their schedule."},
        [this]() { return sim && sim->opened; })
        .demo = {{TA_UI, 0, "OPEN THE AIRPORT"}};
    add("OPERATIONS: THE COO",
        {"Aircraft land, turn round on your stands", "and take off again. Flights come with", "contracts. Press O (or click O OPERATIONS,",
         "top right): the office of the COO, the", "chief operating officer."},
        [this]() { return page == 1; })
        .demo = {{TA_UI, 0, "O  OPERATIONS"}};
    add("SIGN CONTRACTS UNTIL EVERY STAND IS USED",
        {"Each line is an airline offering flights.", "Click an AVAILABLE line to sign it. The", "international ones (A20N, E190 ...) use the",
         "gates of F2. Sign until every stand has", "flights:", TextFormat("NOW %d OF %d STANDS IN USE", used, stands)},
        [used, stands]() { return used >= stands && stands > 0; })
        .demo = {{TA_UI, 0, "1  CONTRACTS"}, {TA_SIGN, 0, ""}};
    add("BACK TO THE AIRPORT",
        {"Every stand has flights: a full airport.", "Close the office: Esc (or ESC CLOSE)."},
        [this]() { return page == 0; })
        .demo = {{TA_UI, 0, "ESC  CLOSE"}};
    add("TIME RUNS FASTER",
        {"+ makes the clock run faster, - slower,", "Space pauses. Speed it up to x15: click", "+ FASTER three times."},
        [this]() { return sim && sim->speedIdx >= 3; })
        .demo = {{TA_UI, 0, "+  FASTER"}, {TA_WAIT, 10, ""}, {TA_UI, 0, "+  FASTER"}, {TA_WAIT, 10, ""}, {TA_UI, 0, "+  FASTER"}};
    add("LOOK INSIDE",
        {"C cuts the terminal open, PgUp / PgDn", "change the floor. Click a passenger or", "an aircraft to see what it is doing and",
         "waiting for. Press C now."},
        [this]() { return cut; })
        .demo = {{TA_FASTFWD, 8 * 60 + 20, "FAST FORWARD TO 08:20"}, {TA_WAIT, 30, ""}, {TA_UI, 0, "C  CUTAWAY: OFF"}};
    add("YOUR AIRPORT",
        {"Two runways, a three-floor terminal,", "eight stands in use. B = the CFO (money),", "H = HR (staff), Tab = back to the design",
         "map. When passengers cannot find a way,", "the DESIGN line at the top says why and", "what to build."},
        []() { return false; })
        .demo = {{TA_WAIT, 200, ""}, {TA_UI, 0, "C  CUTAWAY: ON"}, {TA_WAIT, 330, ""}};
    return st;
}

Rectangle View3D::tutRect(float W, float H) const { return {W - 314.0f * U, H - 20.0f * U - 132.0f * U, 310.0f * U, 132.0f * U}; }

void View3D::tutFrame(float W, float H, Vector2 mp) {
    if (tut < 0) return;
    std::vector<TutStep> st = tutSteps();
    if (tut >= (int)st.size()) { tut = -1; return; }
    if (tutShown != tut) tutShown = tut;
    else if (st[tut].done()) { tut++; if (tut >= (int)st.size()) { tut = -1; return; } }
    const TutStep& s = st[tut];
    Rectangle r = tutRect(W, H);
    DrawRectangleRec({r.x + 4.0f * U, r.y + 4.0f * U, r.width, r.height}, Fade(BLACK, 0.5f));
    DrawRectangleRec(r, cDosBlue);
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    float x = r.x + 10.0f * U, y = r.y + 8.0f * U, lh = 11.0f * U;
    txt(TextFormat("TUTORIAL 2 - IN OPERATION   %d / %d", tut + 1, (int)st.size()), x, y, cDosCyan);
    y += lh + 2.0f * U;
    txt(s.title, x, y, cDosYel);
    y += lh + 3.0f * U;
    for (auto& l : s.text) { txt(l.c_str(), x, y, l.rfind("NOW ", 0) == 0 ? cOk : WHITE); y += lh; }
    bool last = tut + 1 >= (int)st.size();
    Rectangle b1 = {x, r.y + r.height - 20.0f * U, 90.0f * U, 13.0f * U};
    if (button(b1, last ? "FINISH" : "SKIP STEP", false, mp)) { tut++; if (tut >= (int)st.size()) tut = -1; }
    Rectangle b2 = {b1.x + b1.width + 6.0f * U, b1.y, 60.0f * U, b1.height};
    if (!last && button(b2, "CLOSE", false, mp)) tut = -1;
}

bool View3D::frame() {
    float saveU = U;
    // phones: the 3D view's panels (flight board, details) no wider than the screen allows
    if (mobileOn()) U = std::min(U, (float)GetScreenWidth() / 900.0f);
    bool back = frameMain();
    U = saveU;
    return back;
}

bool View3D::frameMain() {
    float dt = GetFrameTime();
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    Vector2 mp = GetMousePosition();
    Vector2 md = GetMouseDelta();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool phone = mobileOn();
    // phones: a bar of big buttons and a line of figures at the top, instead of the rows of small ones
    topY = phone ? tui::unit() + 2 * tui::pad() + tui::smallPx() * 1.7f : 38.0f * U;
    if (phone && click && mp.y < topY) click = false;   // (the bar's)

    if (sim) {
        if (IsKeyPressed(KEY_SPACE)) sim->paused = !sim->paused;
        if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD) || IsKeyPressed(KEY_PERIOD)) sim->faster();
        if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT) || IsKeyPressed(KEY_COMMA)) sim->slower();
        if (IsKeyPressed(KEY_O)) page = page == 1 ? 0 : 1;
        if (IsKeyPressed(KEY_B)) page = page == 2 ? 0 : 2;
        if (IsKeyPressed(KEY_H)) page = page == 3 ? 0 : 3;
        if (IsKeyPressed(KEY_F) && !page) board = !board;
        sim->update(dt);
    }

    // the panels own the mouse where they are
    float bw = 480.0f * U;
    Rectangle rBoard = {W - bw - 4.0f * U, topY + ((mobileOn() && sim) ? 16.0f : 2.0f) * U, bw, boardH(sim, H)};
    Rectangle rDetail = detailRect(H);
    const Flight* sf = sim ? sim->flightById(sel) : nullptr;
    // a closed airport: what is ready for the opening, in a panel at the left
    std::vector<std::string> openList;
    std::vector<int> openState;
    if (sim && !sim->opened) openList = sim->openChecklist(&openState);
    Rectangle rOpen = {6.0f * U + mobileLeft(), 96.0f * U, 520.0f * U, (58.0f + 12.0f * openList.size()) * U};
    if (page == 0) uiCanvas({0, topY, W, H - topY});   // touch: the 3D world, below the button row
    bool overUi = page != 0 || mp.y < topY || (sim && board && hit(rBoard, mp)) || ((sf || selPax >= 0) && hit(rDetail, mp)) ||
                  (tut >= 0 && hit(tutRect(W, H), mp)) || (!openList.empty() && hit(rOpen, mp));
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
    Rectangle bCut = {6.0f * U, 22.0f * U, 150.0f * U, 14.0f * U};
    Rectangle bDn = {bCut.x + bCut.width + 4.0f * U, bCut.y, 60.0f * U, bCut.height};
    Rectangle bUp = {bDn.x + bDn.width + 4.0f * U, bCut.y, 60.0f * U, bCut.height};
    Rectangle bLab = {bUp.x + bUp.width + 4.0f * U, bCut.y, 96.0f * U, bCut.height};
    if (phone) bCut = bDn = bUp = bLab = {-1e5f, -1e5f, 0, 0};   // (the bar has them)
    if (!page) {
        if (IsKeyPressed(KEY_C) || (click && hit(bCut, mp))) {
            cut = !cut;
            if (cut && firstTerm && distance > 300) {  // fly in so the interior is actually visible
                target = polyCentroid(firstTerm->pts);
                distance = 160;
                pitch = std::max(pitch, 0.8f);
                follow = false;
            }
        }
        if (cut && (IsKeyPressed(KEY_PAGE_UP) || (click && hit(bUp, mp)))) cutFloor++;
        if (cut && (IsKeyPressed(KEY_PAGE_DOWN) || (click && hit(bDn, mp)))) cutFloor--;
        if (cut && (IsKeyPressed(KEY_L) || (click && hit(bLab, mp)))) labels = !labels;
    }
    if (cut && follow && selPax >= 0 && paxFloor >= 0) cutFloor = paxFloor;   // stay with the passenger on the stairs
    cutFloor = std::max(0, std::min(cutFloor, maxFloor));

    Camera3D cam = orbitCamera(target, yaw, pitch, distance);
    cam.target.y += camAlt;
    cam.position.y += camAlt;
    renderAirport3D(*ap, cam, target, distance, cut ? cutFloor : -1, nullptr, sim);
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

    // HUD in the same DOS-CAD chrome as the design map
    if (!phone) {
    DrawRectangleRec({0, 0, W, 16.0f * U}, cDosBlue);
    txt(TextFormat("3D VIEW   %s", ap->name.c_str()), 6.0f * U, 3.0f * U, WHITE);
    const char* back = "Tab / Esc = back to design map";
    txt(back, W - txtW(back) - 8.0f * U, 3.0f * U, cDosYel);
    if (sim) {
        float x = 250.0f * U;
        std::string clock = sim->clockText();
        txt(clock.c_str(), x, 3.0f * U, cDosCyan);
        x += 150.0f * U;
        const char* spd = sim->paused ? "PAUSED" : TextFormat("SPEED x%d", (int)sim->speed());
        txt(spd, x, 3.0f * U, sim->paused ? cWarn : cDosYel);
        x += 80.0f * U;
        std::string cash = sim->sandbox ? std::string("SANDBOX") : std::string(money(sim->money));
        txt(TextFormat("WIND %03d/%02d KT    %s IN USE    CASH %s    HANDLED %d   GO-AROUNDS %d   DIVERTED %d", (int)sim->windDir,
                       (int)(sim->windSpd * 1.944f), sim->runwayName().c_str(), cash.c_str(), sim->handled, sim->goArounds, sim->diverted),
            x, 3.0f * U, sim->money < 0 && !sim->sandbox ? cWarn : WHITE);
    }
    if (!page) {
        button(bCut, cut ? "C  CUTAWAY: ON" : "C  CUTAWAY: OFF", cut, mp);
        float nx = bCut.x + bCut.width + 4.0f * U;
        if (cut) {
            button(bDn, "FLOOR -", false, mp);
            button(bUp, "FLOOR +", false, mp);
            button(bLab, labels ? "L  NAMES: ON" : "L  NAMES: OFF", labels, mp);
            const char* fl = "NO TERMINAL WITH FLOORS YET";
            if (firstTerm) {
                int fi = std::min(cutFloor, (int)firstTerm->floors.size() - 1);
                fl = TextFormat("FLOOR F%d  %s  (PgUp/PgDn)", fi, firstTerm->floors[fi].label.c_str());
            }
            DrawRectangleRec({bLab.x + bLab.width + 4.0f * U, bCut.y, txtW(fl) + 12.0f * U, bCut.height}, Fade(BLACK, 0.55f));
            txt(fl, bLab.x + bLab.width + 10.0f * U, bCut.y + 2.0f * U, WHITE);
            nx = bLab.x + bLab.width + txtW(fl) + 22.0f * U;
        }
        if (sim) {
            // open or close the airport: closed, no aircraft come (the ones under way still land)
            Rectangle bo = {std::max(nx, W - 658.0f * U) - 134.0f * U, bCut.y, 130.0f * U, bCut.height};
            if (sim->opened) {
                if (button(bo, "CLOSE THE AIRPORT", false, mp)) sim->setOpen(false);
            } else {
                bool can = sim->openProblem().empty();
                DrawRectangleRec({bo.x - 2.0f * U, bo.y - 2.0f * U, bo.width + 4.0f * U, bo.height + 4.0f * U}, can ? cOk : cWarn);
                if (button(bo, "OPEN THE AIRPORT", true, mp) && can) sim->setOpen(true);
            }
            Rectangle b = {std::max(nx, W - 658.0f * U), bCut.y, 106.0f * U, bCut.height};
            if (button(b, "O  OPERATIONS", false, mp)) page = 1;   // the three offices: COO, CFO, HR
            b.x += b.width + 4.0f * U; b.width = 86.0f * U;
            if (button(b, "B  FINANCE", false, mp)) page = 2;
            b.x += b.width + 4.0f * U; b.width = 72.0f * U;
            if (button(b, "H  STAFF", false, mp)) page = 3;
            b.x += b.width + 4.0f * U; b.width = 96.0f * U;
            if (button(b, board ? "F  FLIGHTS: ON" : "F  FLIGHTS: OFF", board, mp)) board = !board;
            b.x += b.width + 4.0f * U; b.width = 110.0f * U;
            if (button(b, sim->paused ? "SPACE  RESUME" : "SPACE  PAUSE", sim->paused, mp)) sim->paused = !sim->paused;
            b.x += b.width + 4.0f * U; b.width = 76.0f * U;
            if (button(b, "-  SLOWER", false, mp)) sim->slower();
            b.x += b.width + 4.0f * U;
            if (button(b, "+  FASTER", false, mp)) sim->faster();
        }
    }

    }   // (!phone)
    if (sim && !page) flightPanels(W, H, mp, click, cam);
    if (sim && page) {
        if (phone) phoneOffice(W, H, mp, click);
        else officePage(W, H, mp, click);
    }
    if (sim) tutFrame(W, H, mp);

    const char* hint = sim ? "Drag = orbit   Wheel = zoom   WASD = move   C = cutaway   CLICK AN AIRCRAFT OR A PASSENGER = what it is doing and waiting for   O = operations (COO)   B = finance (CFO)   H = staff (HR)   F = flight board   Space = pause   + - = speed"
                           : "Drag = orbit    Wheel = zoom    WASD / middle-drag = move    Q E = rotate    C = cutaway (see inside the terminal)    L = object names";
    if (!phone) {
        DrawRectangleRec({0, H - 16.0f * U, W, 16.0f * U}, Fade(BLACK, 0.55f));
        txt(hint, 6.0f * U, H - 13.0f * U, WHITE);
    }
    float noteY = topY;
    if (sim && !page) {
        // the terminal at a glance: people, lines, what the tenants pay, and what goes wrong
        PaxCount pc = sim->paxCount();
        int rent = (int)sim->rentPerDay();
        const char* a = TextFormat("TERMINAL   %d PEOPLE   %d IN LINE   %d SEATED   %d STANDING   %d WALKING      RENT %d,%03d / DAY", pc.inside, pc.queuing,
                                   pc.seated, pc.standing, pc.walking, rent / 1000, rent % 1000);
        float aw = (float)txtW(a);
        bool bad = sim->secBreaches + sim->borderBreaches + sim->missedPax + sim->trapped > 0;
        const char* b = TextFormat("UNSCREENED %d   BORDER %d   LEFT BEHIND %d   TRAPPED %d", sim->secBreaches, sim->borderBreaches, sim->missedPax, sim->trapped);
        DrawRectangleRec({0, noteY, aw + txtW(b) + 36.0f * U, 14.0f * U}, Fade(BLACK, 0.7f));
        txt(a, 6.0f * U, noteY + 2.0f * U, WHITE);
        txt(b, aw + 24.0f * U, noteY + 2.0f * U, bad ? cWarn : cOk);
        noteY += 14.0f * U;
        std::string warn = sim->paxWarning();
        if (!warn.empty()) {
            float maxW = W - 500.0f * U;
            std::vector<std::string> wl;
            std::string all = "DESIGN: " + warn, line;
            size_t adv = all.find(" DO THIS:");
            for (size_t i = 0; i < all.size() && wl.size() < 3;) {
                if (adv != std::string::npos && i == adv + 1 && !line.empty()) { wl.push_back(line); line.clear(); }
                size_t j = all.find(' ', i);
                if (j == std::string::npos) j = all.size();
                std::string word = all.substr(i, j - i), trial = line.empty() ? word : line + " " + word;
                if (!line.empty() && txtW(trial.c_str()) > maxW) { wl.push_back(line); line = word; }
                else line = trial;
                i = j + 1;
            }
            if (!line.empty() && wl.size() < 3) wl.push_back(line);
            bool advice = false;
            for (auto& l : wl) {
                const char* w = fit(l, maxW);
                if (l.rfind("DO THIS", 0) == 0) advice = true;
                DrawRectangleRec({mobileLeft(), noteY, txtW(w) + 12.0f * U, 14.0f * U}, Fade(BLACK, 0.7f));
                txt(w, 6.0f * U + mobileLeft(), noteY + 2.0f * U, advice ? cDosYel : cWarn);
                noteY += 14.0f * U;
            }
        }
        std::string ground = sim->separationWarning();
        if (!ground.empty()) {
            const char* w = fit("GROUND: " + ground, W - 500.0f * U);
            DrawRectangleRec({mobileLeft(), noteY, txtW(w) + 12.0f * U, 14.0f * U}, Fade(BLACK, 0.7f));
            txt(w, 6.0f * U + mobileLeft(), noteY + 2.0f * U, Color{255, 170, 60, 255});
            noteY += 14.0f * U;
        }
        for (auto& [label, text] : {std::pair<const char*, std::string>{"STAFF (H): ", sim->staffWarning()},
                                    {"VEHICLES (O, 6 FLEET): ", sim->fleetWarning()}, {"FUEL (B, 3 FUEL): ", sim->fuelWarning()}}) {
            if (text.empty()) continue;
            const char* w = fit(label + text, W - 500.0f * U);
            DrawRectangleRec({mobileLeft(), noteY, txtW(w) + 12.0f * U, 14.0f * U}, Fade(BLACK, 0.7f));
            txt(w, 6.0f * U + mobileLeft(), noteY + 2.0f * U, cDosYel);
            noteY += 14.0f * U;
        }
        if (!openList.empty()) {
            // closed: the checklist, and the way to open
            rOpen.y = std::max(rOpen.y, noteY + 6.0f * U);
            DrawRectangleRec({rOpen.x + 4.0f * U, rOpen.y + 4.0f * U, rOpen.width, rOpen.height}, Fade(BLACK, 0.5f));
            DrawRectangleRec(rOpen, cDosBlue);
            DrawRectangleLinesEx(rOpen, (float)U, cDosCyan);
            float x = rOpen.x + 10.0f * U, y = rOpen.y + 7.0f * U;
            txt("THE AIRPORT IS CLOSED: NO AIRCRAFT COME UNTIL YOU OPEN IT", x, y, cDosYel);
            y += 13.0f * U;
            for (size_t i = 0; i < openList.size(); i++) {
                int s = openState[i];
                txt(s == 0 ? "[OK]" : s == 1 ? "[ ! ]" : "[NO]", x, y, s == 0 ? cOk : s == 1 ? cDosYel : cWarn);
                txt(fit(openList[i], rOpen.width - 62.0f * U), x + 40.0f * U, y, WHITE);
                y += 12.0f * U;
            }
            std::string why = sim->openProblem();
            Rectangle bo = {x, y + 4.0f * U, 160.0f * U, 16.0f * U};
            if (button(bo, "OPEN THE AIRPORT", why.empty(), mp) && why.empty()) sim->setOpen(true);
            txt(why.empty() ? "THE FIRST AIRCRAFT ARRIVE 45 MIN AFTER OPENING, IN SCHEDULE ORDER" : "FIRST DO WHAT [NO] SAYS",
                bo.x + bo.width + 10.0f * U, bo.y + 4.0f * U, why.empty() ? cOk : cWarn);
        }
    }
    const char* prob = r3dProblem();
    if (prob[0]) {
        DrawRectangleRec({mobileLeft(), noteY, txtW(prob) + 12.0f * U, 14.0f * U}, Fade(BLACK, 0.7f));
        txt(prob, 6.0f * U + mobileLeft(), noteY + 2.0f * U, cWarn);
    }
    if (ap->empty()) {
        const char* e = "Nothing designed yet - draw a runway on the design map first.";
        txt(e, W / 2 - txtW(e) / 2.0f, H / 2, WHITE);
    }
    bool toMap = false;
    if (phone) toMap = phoneBar(W, H);
    if (page && IsKeyPressed(KEY_ESCAPE)) { page = 0; return false; }
    return toMap || IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_ESCAPE);
}

// ---------------------------------------------------------------- flight board, tags, flight detail

void View3D::flightPanels(float W, float H, Vector2 mp, bool click, Camera3D cam) {
    // call-sign tags over the aircraft; a click selects and follows
    Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
    float bw = 480.0f * U;
    Rectangle rBoard = {W - bw - 4.0f * U, topY + ((mobileOn() && sim) ? 16.0f : 2.0f) * U, bw, boardH(sim, H)};
    for (auto& f : sim->flights) {
        if (!sim->visible(f)) continue;
        Vector3 wp = {f.pose.pos.x, f.pose.alt + f.ac->L * 0.22f + 6.0f, -f.pose.pos.y};
        Vector3 dv = {wp.x - cam.position.x, wp.y - cam.position.y, wp.z - cam.position.z};
        if (dv.x * cf.x + dv.y * cf.y + dv.z * cf.z <= 0) continue;
        Vector2 s2 = GetWorldToScreen(wp, cam);
        if (s2.x < 0 || s2.x > W || s2.y < topY + 2.0f * U || s2.y > H - 24.0f * U) continue;
        if (board && hit(rBoard, s2)) continue;
        const char* nm = f.call.c_str();
        float tw = (float)txtW(nm);
        Rectangle r = {s2.x - tw * 0.5f - 3.0f * U, s2.y - 6.0f * U, tw + 6.0f * U, 12.0f * U};
        bool me = f.id == sel;
        DrawRectangleRec(r, me ? cDosCyan : Fade(BLACK, 0.6f));
        txt(nm, r.x + 3.0f * U, r.y + 1.0f * U, me ? BLACK : f.wait.empty() ? phaseColor(f) : cDosYel);
        if (click && hit(r, mp)) { sel = f.id; selPax = -1; follow = true; }
    }

    // ---- the board
    if (board) {
        window(rBoard, "FLIGHTS");
        float x0 = rBoard.x + 8.0f * U, y = rBoard.y + 14.0f * U;
        const float cx[] = {0, 58, 100, 136, 174, 212};
        const char* hd[] = {"FLIGHT", "TYPE", "STD", "ARR", "DEP", "STATUS  /  WAITING FOR"};
        for (int i = 0; i < 6; i++) txt(hd[i], x0 + cx[i] * U, y, cDosCyan);
        y += 12.0f * U;
        DrawLineEx({rBoard.x + 6.0f * U, y - 1.0f * U}, {rBoard.x + rBoard.width - 6.0f * U, y - 1.0f * U}, 1, cDosCyan);
        std::vector<const Flight*> list;
        for (auto& f : sim->flights) if (f.ph != Phase::Done && f.ph != Phase::Cancelled && f.ph != Phase::Scheduled) list.push_back(&f);
        std::stable_sort(list.begin(), list.end(), [](const Flight* a, const Flight* b) { return a->sdt < b->sdt; });
        std::vector<const Flight*> next;
        for (auto& f : sim->flights) if (f.ph == Phase::Scheduled) next.push_back(&f);
        std::sort(next.begin(), next.end(), [](const Flight* a, const Flight* b) { return a->sta < b->sta; });
        for (size_t i = 0; i < next.size() && i < 8; i++) list.push_back(next[i]);
        uiScrollArea(rBoard);
        if (hit(rBoard, mp)) scroll[0] = std::max(0.0f, scroll[0] - (GetMouseWheelMove() + mobileScroll()) * 3);
        scroll[0] = std::min(scroll[0], std::max(0.0f, (float)list.size() - 6));
        float yEnd = rBoard.y + rBoard.height - 10.0f * U;
        if (list.empty()) txt(!sim->opened ? "NO FLIGHTS - THE AIRPORT IS CLOSED: OPEN IT (TOP RIGHT)" : "NO FLIGHTS - SIGN A CONTRACT IN OPERATIONS (O)", x0, y, cDosYel);
        for (size_t i = (size_t)scroll[0]; i < list.size(); i++) {
            const Flight& f = *list[i];
            float rh = f.wait.empty() ? 11.0f * U : 21.0f * U;
            if (y + rh > yEnd) break;
            Rectangle r = {rBoard.x + 5.0f * U, y - 1.0f * U, rBoard.width - 10.0f * U, rh};
            bool me = f.id == sel, hov = hit(r, mp);
            if (me) DrawRectangleRec(r, Color{0, 90, 150, 255});
            else if (hov) DrawRectangleRec(r, Color{0, 40, 150, 255});
            if (hov && click) {
                if (me && follow) follow = false;
                else { sel = f.id; selPax = -1; follow = sim->visible(f); }
            }
            Color c = phaseColor(f);
            const Stand* st = ap->findStand(f.stand);
            txt(f.call.c_str(), x0 + cx[0] * U, y, c);
            txt(f.ac->id, x0 + cx[1] * U, y, c);
            txt(st ? st->name.c_str() : "-", x0 + cx[2] * U, y, c);
            txt(Sim::hhmm(f.sta).c_str(), x0 + cx[3] * U, y, c);
            txt(Sim::hhmm(f.sdt).c_str(), x0 + cx[4] * U, y, sim->now > f.sdt + 300 && f.ph <= Phase::PushWait ? cWarn : c);
            txt(fit(f.status.empty() ? phaseName(f.ph) : f.status, rBoard.width - (cx[5] + 16) * U), x0 + cx[5] * U, y, c);
            if (!f.wait.empty()) {
                int ws = (int)(sim->now - f.waitSince);
                txt(fit(std::string(TextFormat("WAITS %d:%02d  ", ws / 60, ws % 60)) + f.wait, rBoard.width - 40.0f * U), x0 + 24.0f * U, y + 10.0f * U,
                    ws > 300 ? cWarn : cDosYel);
            }
            y += rh + 1.0f * U;
        }
    }

    // ---- what was clicked: a passenger, or a flight
    if (selPax >= 0) { paxPanel(W, H, mp, cam); return; }
    const Flight* sf = sim->flightById(sel);
    if (!sf) return;
    const Flight& f = *sf;
    Rectangle r = detailRect(H);
    window(r, TextFormat("FLIGHT %s", f.call.c_str()));
    float x = r.x + 10.0f * U, y = r.y + 14.0f * U, lh = 11.0f * U, mw = r.width - 20.0f * U;
    const Stand* st = ap->findStand(f.stand);
    const Color cOrange = {255, 170, 60, 255};
    txt(fit(TextFormat("%s   %s   %d SEATS (FULL)   STAND %s   ARR %s   DEP %s", f.airline >= 0 ? Sim::airline(f.airline).name : "PRIVATE",
                       f.ac->id, f.ac->seats, st ? st->name.c_str() : "NOT YET ASSIGNED", Sim::hhmm(f.sta).c_str(), Sim::hhmm(f.sdt).c_str()),
            mw - 160.0f * U),
        x, y, WHITE);
    y += lh;
    txt(fit(std::string(phaseName(f.ph)) + ":  " + f.status, mw), x, y, phaseColor(f));
    y += lh;
    if (f.wait.empty()) txt("WAITING FOR:  NOTHING", x, y, cOk);
    else {
        int ws = (int)(sim->now - f.waitSince);
        txt(fit(std::string("WAITING FOR:  ") + f.wait + TextFormat("   (%d:%02d)", ws / 60, ws % 60), mw), x, y, ws > 300 ? cWarn : cDosYel);
    }
    y += lh;
    {   // the stand: its class, what the airline asked for, and what this visit pays
        std::string s = "STAND:  -";
        Color c = cDosGray;
        if (st && f.offer >= 0) {
            const Offer& o = sim->offers[f.offer];
            int cls = st->cls();
            double pays = sim->offerIncome(f.offer) - sim->standFee(f.ac, o.want) + sim->standFee(f.ac, std::max(cls, o.want));
            s = "STAND:  " + st->name + " = " + standClassName(cls) + ", AIRLINE ASKED FOR " + standClassName(o.want) + "    THIS VISIT PAYS " + money(pays);
            c = WHITE;
            if (cls > o.want) { s += std::string("    COMPENSATION FOR THE WORSE STAND -") + money(sim->downgradeFee(f.ac, cls - o.want)); c = cOrange; }
        } else if (st) s = "STAND:  " + st->name + (f.airline < 0 ? "    PRIVATE AIRCRAFT: PAYS A PARKING FEE BY THE MINUTE" : "");
        if (f.gWaited > 30) s += TextFormat("    WAITED %d MIN ON THE GROUND FOR IT", (int)(f.gWaited / 60 + 0.5f));
        txt(fit(s, mw), x, y, c);
        y += lh;
    }
    bool parked = f.ph == Phase::Parked || f.ph == Phase::PushWait;
    if (!parked) {
        txt(fit("ROUTE:  " + (f.plan.empty() ? std::string("-") : f.plan), mw), x, y, cDosCyan);
        y += lh;
    }
    if (!f.note.empty()) txt(fit("NOTE:  " + f.note, mw), x, y, cOrange);
    y += lh;
    {
        std::string px = sim->flightPax(f);   // where this flight's passengers are right now
        txt(fit(px.empty() ? std::string("PASSENGERS:  -") : "PASSENGERS:  " + px, mw), x, y, px.empty() ? cDosGray : WHITE);
        y += lh;
    }
    if (parked) {
        // every service the aircraft needs, in the order things happen: done, going on, or what it waits for
        std::vector<SvcLine> sl;
        sim->flightServices(f, sl);
        y += 2.0f * U;
        DrawLineEx({x, y}, {x + mw, y}, 1, cDosCyan);
        y += 3.0f * U;
        txt("SERVICES      [X] DONE    [>] GOING ON    [ ] NOT DUE YET    [!] WAITING - THIS IS WHAT HOLDS THE AIRCRAFT UP", x, y, cDosCyan);
        y += lh;
        int rows = ((int)sl.size() + 1) / 2;
        float cw = mw / 2;
        for (size_t i = 0; i < sl.size(); i++) {
            const SvcLine& l = sl[i];
            float lx = x + cw * (float)(i / (size_t)std::max(1, rows)), ly = y + lh * (float)(i % (size_t)std::max(1, rows));
            Color c = l.state == 2 ? cOk : l.state == 1 ? cDosYel : l.state == 3 ? cWarn : cDosGray;
            txt(l.state == 2 ? "[X]" : l.state == 1 ? "[>]" : l.state == 3 ? "[!]" : "[ ]", lx, ly, c);
            txt(l.name, lx + 20.0f * U, ly, c);
            txt(fit(l.text, cw - 128.0f * U), lx + 122.0f * U, ly, l.state == 0 ? cDosGray : l.state == 2 ? cDosGray : c);
        }
    } else {
        txt(TextFormat("SPEED %d KT    HEIGHT %d M    FLAPS %d%%    %s%s%s", (int)(f.v * 1.944f), (int)f.pose.alt, (int)(f.pose.flaps * 100),
                       f.pose.gear ? "GEAR DOWN" : "GEAR UP", f.pose.spoilers > 0.5f ? "    SPOILERS" : "", f.pose.reversers > 0.5f ? "    REVERSE THRUST" : ""),
            x, y, cDosGray);
    }
    Rectangle bF = {r.x + r.width - 152.0f * U, r.y + 13.0f * U, 96.0f * U, 12.0f * U};
    if (button(bF, follow ? "G  FOLLOW: ON" : "G  FOLLOW: OFF", follow, mp)) follow = !follow;
    Rectangle bX = {bF.x + bF.width + 4.0f * U, bF.y, 40.0f * U, bF.height};
    if (button(bX, "CLOSE", false, mp)) { sel = -1; follow = false; }
}

// The panel at the bottom left: taller for a parked aircraft (its list of services).
Rectangle View3D::detailRect(float H) const {
    const Flight* f = sim ? sim->flightById(sel) : nullptr;
    float h = 112.0f * U;
    if (selPax < 0 && f && (f->ph == Phase::Parked || f->ph == Phase::PushWait)) h = 158.0f * U;
    if (selPax >= 0) h = 103.0f * U;
    return {4.0f * U + mobileLeft(), H - 20.0f * U - h, 720.0f * U, h};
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

// The selected passenger: a marker over the head and the story in a panel.
void View3D::paxPanel(float W, float H, Vector2 mp, Camera3D cam) {
    (void)W;
    std::vector<std::string> ln;
    Vec2 pos;
    int fl = 0, fid = -1;
    float ph = 0;
    if (!sim->paxInfo(selPax, selPaxSeed, ln, &pos, &fl, &ph, &fid)) { selPax = -1; return; }
    bool shown = cut && cutFloor == fl;
    // is this passenger outside (on the way from the kerb to the door)?
    bool indoors = false;
    for (auto& t : ap->terminals) if (pointInPoly(pos, t.pts)) indoors = true;
    if (!indoors) shown = true;
    if (shown) {
        Vector3 wp = {pos.x, ph + 2.3f, -pos.y};
        Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
        if ((wp.x - cam.position.x) * cf.x + (wp.y - cam.position.y) * cf.y + (wp.z - cam.position.z) * cf.z > 0) {
            Vector2 s2 = GetWorldToScreen(wp, cam);
            float k = 7.0f * U;
            DrawTriangle({s2.x - k, s2.y - 2 * k}, {s2.x, s2.y}, {s2.x + k, s2.y - 2 * k}, cDosYel);
            DrawTriangleLines({s2.x - k, s2.y - 2 * k}, {s2.x, s2.y}, {s2.x + k, s2.y - 2 * k}, BLACK);
        }
    }
    Rectangle r = detailRect(H);
    window(r, "PASSENGER");
    float x = r.x + 10.0f * U, y = r.y + 14.0f * U, lh = 11.0f * U, mw = r.width - 20.0f * U;
    for (size_t i = 0; i < ln.size() && i < 6; i++) {
        bool bad = ln[i].find("NO FREE SEAT") != std::string::npos || ln[i].find("CANNOT FIND") != std::string::npos || ln[i].find("MISSED") != std::string::npos ||
                   ln[i].find("LEFT WITHOUT") != std::string::npos;
        bool advice = ln[i].rfind("DO THIS", 0) == 0;
        Color c = i == 0 ? WHITE : advice ? cDosYel : i == 1 ? (bad ? cWarn : cDosYel) : bad ? cWarn : cDosGray;
        txt(fit(ln[i], i == 0 ? mw - 250.0f * U : mw), x, y, c);
        y += lh;
    }
    if (!shown) txt(fit(TextFormat("INSIDE THE TERMINAL ON FLOOR F%d - PRESS 'SHOW' TO CUT THE BUILDING OPEN THERE", fl), mw), x, y, cDosCyan);
    Rectangle bX = {r.x + r.width - 52.0f * U, r.y + 13.0f * U, 40.0f * U, 12.0f * U};
    if (button(bX, "CLOSE", false, mp)) { selPax = -1; follow = false; return; }
    Rectangle bF = {bX.x - 100.0f * U, bX.y, 96.0f * U, bX.height};
    if (button(bF, follow ? "G  FOLLOW: ON" : "G  FOLLOW: OFF", follow, mp)) follow = !follow;
    Rectangle bS = {bF.x - 48.0f * U, bX.y, 44.0f * U, bX.height};
    if (button(bS, "SHOW", false, mp)) {
        cut = indoors;
        cutFloor = fl;
        target = pos;
        distance = std::min(distance, 45.0f);
        pitch = std::max(pitch, 0.6f);
        follow = true;
    }
    Rectangle bFl = {bS.x - 56.0f * U, bX.y, 52.0f * U, bX.height};
    if (fid >= 0 && sim->flightById(fid) && button(bFl, "FLIGHT", false, mp)) { sel = fid; selPax = -1; follow = false; }
}
