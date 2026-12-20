// view3d_hud.cpp - what lies over the live 3D view: the tools, the notices with what to do, the flight
// board, the tags, the panel of the aircraft or the passenger that was clicked, the news.
#include "gfx.h"
#include "mobile.h"
#include "sim.h"
#include "ui.h"
#include "view3d.h"
#include "view3d_ui.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace hud;
using gfx::Ico;
using gfx::cash;

// ---------------------------------------------------------------- what lies over the 3D world

// The way to work inside: the cutaway, the floor, the names.
void View3D::toolRow(float W, const PolyArea* firstTerm) {
    float x = 10 * U, y = topY + 9 * U, h = 30 * U;
    Rectangle r = {x, y, 108 * U, h};
    if (gfx::button(r, "Cutaway", Ico::Scissors, cut ? gfx::On : gfx::Plain, cut ? "C  CUTAWAY: ON" : "C  CUTAWAY: OFF")) toggleCut(firstTerm);
    gfx::tip(r, "Cuts the terminals open so that you see the inside (C)");
    x += r.width + 6 * U;
    if (cut) {
        r = {x, y, h, h};
        if (gfx::button(r, "", Ico::Down, gfx::Plain, "FLOOR -")) cutFloor--;
        gfx::tip(r, "One floor down (PgDn)");
        std::string fl = "no terminal";
        if (firstTerm) {
            int fi = std::max(0, std::min(cutFloor, (int)firstTerm->floors.size() - 1));
            fl = TextFormat("F%d  %s", fi, gfx::say(firstTerm->floors[fi].label).c_str());
        }
        float w = gfx::textW(fl, 13) + 26 * U;
        gfx::box({x + h + 4 * U, y, w, h}, 7, {16, 24, 42, 230});
        gfx::textC(fl, {x + h + 4 * U, y, w, h}, 13, gfx::kText);
        r = {x + h + w + 8 * U, y, h, h};
        if (gfx::button(r, "", Ico::Up, gfx::Plain, "FLOOR +")) cutFloor++;
        gfx::tip(r, "One floor up (PgUp)");
        x = r.x + h + 6 * U;
        r = {x, y, h, h};
        if (gfx::button(r, "", Ico::Tag, labels ? gfx::On : gfx::Plain, labels ? "L  NAMES: ON" : "L  NAMES: OFF")) labels = !labels;
        gfx::tip(r, "Name tags on desks, gates and rooms (L)");
        x += h + 6 * U;
    }
    if (sim) {
        r = {W - 38 * U, y, 28 * U, 28 * U};
        if (!board) {
            if (gfx::button(r, "", Ico::List, gfx::Plain, "F  FLIGHTS: OFF")) board = true;
            gfx::tip(r, "The flight board (F)");
        }
    }
}

// People in the terminals, and everything that needs the player: one card each, with what to do.
float View3D::noticeColumn(float H) {
    float x = 10 * U + mobileLeft(), y = topY + (mobileOn() ? 6 : 46) * U;
    PaxCount pc = sim->paxCount();
    {   // how passengers and airlines like it here: a click opens the page that says why
        const float pm = sim->paxMood, am = sim->airlineMood();
        const std::string a = TextFormat("%.0f", pm), b = TextFormat("%.0f", am);
        const float wa = gfx::textW(a, 13) + 36 * U, wb = gfx::textW(b, 13) + 54 * U;
        Rectangle r = {x, y, wa + wb, 28 * U};
        gfx::box(r, 8, gfx::hot(r) ? Color{30, 44, 74, 235} : Color{16, 24, 42, 225});
        gfx::icon(moodIcon(pm), x + 9 * U, y + 6 * U, 16, moodColour(pm));
        gfx::text(a, x + 30 * U, y + 8 * U, 13, gfx::kText);
        gfx::icon(gfx::Ico::Plane, x + wa + 6 * U, y + 7 * U, 14, gfx::kDim);
        gfx::icon(moodIcon(am), x + wa + 24 * U, y + 6 * U, 16, moodColour(am));
        gfx::text(b, x + wa + 45 * U, y + 8 * U, 13, gfx::kText);
        gfx::tip({r.x, r.y, wa, r.height}, "How the passengers like the airport (0 to 100). Happy ones come back: more seats are sold. Click for the reasons");
        gfx::tip({r.x + wa, r.y, wb, r.height}, "How the airlines that fly here like it (0 to 100). Content ones offer more flights");
        if (gfx::tapped(r)) { page = 1; office.tab[1] = OP_PASSENGERS; }
        y += 34 * U;
    }
    {
        struct S { Ico i; int n; const char* t; Color c; };
        const S s[] = {{Ico::People, pc.inside, "People in the terminals", gfx::kText}, {Ico::Hourglass, pc.queuing, "Standing in a line", pc.queuing > pc.inside / 2 && pc.queuing > 100 ? gfx::kOrange : gfx::kText},
                       {Ico::Seat, pc.seated, "Sitting at their gate", gfx::kText}, {Ico::Walk, pc.walking, "On their way", gfx::kText},
                       {Ico::Cup, pc.visiting, "In shops, cafes and WCs", pc.visiting ? gfx::kTeal : gfx::kFaint}};
        float w = 12 * U;
        for (auto& q : s) w += gfx::textW(std::to_string(q.n), 13) + 32 * U;
        gfx::box({x, y, w, 28 * U}, 8, {16, 24, 42, 225});
        float sx = x + 10 * U;
        for (auto& q : s) {
            float sw = gfx::chip(sx, y + 8 * U, q.i, std::to_string(q.n), gfx::kBlue, 13);
            gfx::tip({sx, y, sw, 28 * U}, q.t);
            sx += gfx::textW(std::to_string(q.n), 13) + 32 * U;
        }
        struct B { Ico i; int n; const char* t; };
        const B b[] = {{Ico::Shield, sim->secBreaches, "Boarded without a security check: there is a way round it"}, {Ico::Passport, sim->borderBreaches, "Crossed the border without a passport control"},
                       {Ico::Cross, sim->missedPax, "Passengers their flight left behind"}, {Ico::Warn, sim->trapped, "Found no way to where they had to go"}};
        float bx = x + w + 6 * U;
        for (auto& q : b) {
            if (!q.n) continue;
            float bw = gfx::textW(std::to_string(q.n), 13) + 36 * U;
            gfx::box({bx, y, bw, 28 * U}, 8, {74, 28, 36, 230});
            gfx::chip(bx + 8 * U, y + 8 * U, q.i, std::to_string(q.n), gfx::kRed, 13);
            gfx::tip({bx, y, bw, 28 * U}, q.t);
            bx += bw + 5 * U;
        }
        y += 34 * U;
    }
    struct N { Ico i; Color c; std::string s; };
    std::vector<N> l;
    auto add = [&](Ico i, Color c, const std::string& s) { if (!s.empty()) l.push_back({i, c, s}); };
    if (!sim->separationWarning().empty()) add(sim->offroad ? Ico::Bus : Ico::Warn, gfx::kOrange, sim->separationWarning());
    add(Ico::People, gfx::kRed, sim->paxWarning());
    if (sim->opened) {
        add(Ico::Bag, gfx::kOrange, sim->bagWarning());
        add(Ico::Person, gfx::kYellow, sim->staffWarning());
        add(Ico::Bus, gfx::kYellow, sim->fleetWarning());
        add(Ico::Drop, gfx::kOrange, sim->fuelWarning());
        if (sim->gaStands() > 0) add(Ico::Star, gfx::kPurple, sim->gaProblem());
    }
    const float w = 430 * U;
    for (auto& n : l) {
        if (y > H - 250 * U) break;
        // what is wrong, and - in yellow - what to do
        size_t at = n.s.find("DO THIS:");
        std::vector<std::string> a = gfx::wrap(gfx::say(at == std::string::npos ? n.s : n.s.substr(0, at)), w - 52 * U, 12.5f, 2), b;
        if (at != std::string::npos) b = gfx::wrap(gfx::say(n.s.substr(at + 9)), w - 52 * U, 12.5f, 2);
        float h = (a.size() + b.size()) * 16 * U + 16 * U;
        Rectangle r = {x, y, w, h};
        gfx::box(r, 8, {16, 24, 42, 228});
        gfx::box({r.x, r.y + 6 * U, 3 * U, h - 12 * U}, 1.5f, n.c);
        gfx::icon(n.i, r.x + 13 * U, r.y + 9 * U, 20, n.c);
        float ty = r.y + 8 * U;
        for (auto& s : a) { gfx::text(s, r.x + 42 * U, ty, 12.5f, gfx::kText); ty += 16 * U; }
        for (auto& s : b) { gfx::text(s, r.x + 42 * U, ty, 12.5f, gfx::kYellow); ty += 16 * U; }
        gfx::tip(r, gfx::say(n.s));
        y += h + 6 * U;
    }
    return y;
}

// News of the last seconds, at the foot of the screen.
void View3D::newsToasts(float W, float H) {
    if (sim->newsNo != newsSeen) {
        unsigned k = std::min<unsigned>(sim->newsNo > newsSeen ? sim->newsNo - newsSeen : 1, (unsigned)sim->news.size());
        if (newsSeen > 0 || k < 3)
            for (size_t i = sim->news.size() - k; i < sim->news.size(); i++) toasts.push_back({sim->news[i], GetTime()});
        newsSeen = sim->newsNo;
    }
    toasts.erase(std::remove_if(toasts.begin(), toasts.end(), [](const Toast& t) { return GetTime() - t.at > 9; }), toasts.end());
    while (toasts.size() > 4) toasts.erase(toasts.begin());
    float y = H - 34 * U;
    for (int i = (int)toasts.size() - 1; i >= 0; i--) {
        const Toast& t = toasts[i];
        std::string s = gfx::cut(gfx::say(t.n.text), W * 0.5f, 13.5f);
        float w = gfx::textW(s, 13.5f) + 56 * U, h = 36 * U;
        Rectangle r = {(W - w) / 2, y - h, w, h};
        float age = (float)(GetTime() - t.at);
        unsigned char al = (unsigned char)(255 * std::min(1.0f, std::min(age * 4, 9 - age)));
        Color c = t.n.kind == NW_BAD ? Color{96, 34, 42, al} : t.n.kind == NW_HUB ? Color{70, 50, 112, al} : t.n.kind == NW_GA ? Color{34, 60, 104, al} : Color{24, 70, 52, al};
        gfx::box(r, 9, c);
        if (t.n.airline >= 0) gfx::logo(t.n.airline, r.x + 8 * U, r.y + 6 * U, 24);
        else gfx::icon(t.n.kind == NW_GA ? Ico::Star : t.n.kind == NW_BAD ? Ico::Warn : Ico::Info, r.x + 11 * U, r.y + 8 * U, 20, WHITE);
        gfx::text(s, r.x + 42 * U, r.y + 11 * U, 13.5f, {255, 255, 255, al});
        if ((t.n.kind == NW_HUB || t.n.kind == NW_GA) && gfx::tapped(r)) {
            page = 1;
            office.tab[1] = t.n.kind == NW_HUB ? OP_AIRLINES : OP_PRIVATE;
        }
        y -= h + 5 * U;
    }
}

// A closed airport: what is ready for the opening.
void View3D::closedPanel(Rectangle r, const std::vector<std::string>& list, const std::vector<int>& state) {
    gfx::box({r.x + 3 * U, r.y + 4 * U, r.width, r.height}, 11, {0, 0, 0, 110});
    gfx::box(r, 11, gfx::kPanel);
    float x = r.x + 16 * U, y = r.y + 14 * U;
    gfx::icon(Ico::Lock, x, y, 20, gfx::kOrange);
    gfx::text("The airport is closed", x + 30 * U, y + 2 * U, 16, gfx::kText);
    y += 32 * U;
    for (size_t i = 0; i < list.size(); i++) {
        int s = state[i];
        gfx::icon(s == 0 ? Ico::Check : s == 1 ? Ico::Info : Ico::Cross, x, y, 16, s == 0 ? gfx::kGreen : s == 1 ? gfx::kYellow : gfx::kRed);
        gfx::text(gfx::cut(gfx::say(list[i]), r.width - 62 * U, 12.5f), x + 26 * U, y + 2 * U, 12.5f, s == 2 ? gfx::kText : gfx::kDim);
        gfx::tip({x, y - 2 * U, r.width - 32 * U, 20 * U}, gfx::say(list[i]));
        y += 21 * U;
    }
    std::string why = sim->openProblem();
    Rectangle bo = {x, y + 8 * U, 180 * U, 32 * U};
    if (gfx::button(bo, "Open the airport", why.empty() ? Ico::Play : Ico::Lock, why.empty() ? gfx::Good : gfx::Off, "OPEN THE AIRPORT", 14) && why.empty()) sim->setOpen(true);
    gfx::text(why.empty() ? "The first aircraft arrive 45 minutes later" : "First what has a red cross", bo.x + bo.width + 12 * U, bo.y + 10 * U, 12.5f, why.empty() ? gfx::kGreen : gfx::kRed);
}

// ---------------------------------------------------------------- flight board, tags, flight detail

namespace {

Ico phaseIcon(const Flight& f) {
    switch (f.ph) {
        case Phase::Scheduled: return Ico::Clock;
        case Phase::Holding: return Ico::Hourglass;
        case Phase::Approach: case Phase::GoAround: case Phase::Rollout: return Ico::Arrive;
        case Phase::TaxiIn: case Phase::TaxiOut: case Phase::HoldShort: case Phase::LineUp: return Ico::Runway;
        case Phase::Pushback: case Phase::StartUp: case Phase::PushWait: return Ico::Tug;
        case Phase::Takeoff: case Phase::Climb: return Ico::Depart;
        case Phase::Parked: return f.rest ? Ico::Moon : f.brdOpen ? Ico::Walk : f.deb < f.paxIn ? Ico::Bag : Ico::Gate;
        default: return Ico::Plane;
    }
}
Color phaseTint(const Flight& f) {
    Color c = phaseColor(f);
    return c.r == 255 && c.g == 255 && c.b == 255 ? gfx::kText : c.g == 255 && c.r < 100 && c.b < 120 ? gfx::kGreen : c.b == 255 && c.g == 255 ? gfx::kTeal : c.r == cDosGray.r && c.g == cDosGray.g ? gfx::kFaint : gfx::kOrange;
}
// Deboarding, boarding: how far it is.
float doneShare(const Flight& f) {
    if (f.ph != Phase::Parked || f.rest) return -1;
    if (f.brdOpen) { int n = f.paxInit && f.gateItem >= 0 ? f.paxDep - f.paxMissed : f.paxOut; return n > 0 ? f.brd / n : 1; }
    if (f.deb < f.paxIn) return f.paxIn > 0 ? f.deb / f.paxIn : 1;
    return f.clean < 1 ? f.clean : -1;
}

}  // namespace

Rectangle View3D::boardRect(float W, float H) const {
    int rows = 0, next = 0;
    if (sim)
        for (auto& f : sim->flights) {
            if (f.ph == Phase::Done || f.ph == Phase::Cancelled) continue;
            if (f.ph == Phase::Scheduled && next++ >= 8) continue;
            rows++;
        }
    float w = 352 * U, y = topY + (mobileOn() ? 16 : 9) * U;
    return {W - w - 10 * U, y, w, std::max(84 * U, std::min(34 * U + rows * 37 * U + 6 * U, H - y - 40 * U - (tut >= 0 ? 160 * U : 0)))};
}

void View3D::flightPanels(float W, float H, Vector2 mp, bool click, Camera3D cam) {
    // call-sign tags over the aircraft; a click selects and follows
    Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
    Rectangle rb = boardRect(W, H);
    for (auto& f : sim->flights) {
        if (!sim->visible(f)) continue;
        Vector3 wp = {f.pose.pos.x, f.pose.alt + f.ac->L * 0.22f + 6.0f, -f.pose.pos.y};
        Vector3 dv = {wp.x - cam.position.x, wp.y - cam.position.y, wp.z - cam.position.z};
        if (dv.x * cf.x + dv.y * cf.y + dv.z * cf.z <= 0) continue;
        Vector2 s2 = GetWorldToScreen(wp, cam);
        if (s2.x < 0 || s2.x > W || s2.y < topY + 2.0f * U || s2.y > H - 10.0f * U) continue;
        if ((board && hit(rb, s2)) || hit({0, topY, 460 * U, notesH + 8 * U}, s2)) continue;   // (not over the panels)
        bool me = f.id == sel;
        float tw = gfx::textW(f.call, 11.5f);
        Rectangle r = {s2.x - tw / 2 - 12 * U, s2.y - 9 * U, tw + 25 * U, 18 * U};
        gfx::box(r, 6, me ? gfx::kBlue : Color{14, 21, 37, 205});
        gfx::logo(f.airline, r.x + 2 * U, r.y + 2 * U, 14);
        gfx::text(f.call, r.x + 20 * U, r.y + 4 * U, 11.5f, me ? Color{8, 18, 36, 255} : f.wait.empty() ? gfx::kText : gfx::kYellow);
        if (click && hit(r, mp)) { sel = f.id; selPax = -1; follow = true; }
    }

    // ---- the board
    if (board) {
        gfx::box(rb, 11, {16, 24, 42, 235});
        gfx::icon(Ico::Plane, rb.x + 12 * U, rb.y + 8 * U, 17, gfx::kBlue);
        gfx::text("Flights", rb.x + 36 * U, rb.y + 9 * U, 14, gfx::kText);
        Rectangle rx = {rb.x + rb.width - 30 * U, rb.y + 5 * U, 24 * U, 24 * U};
        if (gfx::button(rx, "", Ico::Cross, gfx::Ghost, "F  FLIGHTS: ON")) board = false;
        std::vector<const Flight*> list, next;
        for (auto& f : sim->flights) if (f.ph != Phase::Done && f.ph != Phase::Cancelled && f.ph != Phase::Scheduled) list.push_back(&f);
        std::stable_sort(list.begin(), list.end(), [](const Flight* a, const Flight* b) { return a->sdt < b->sdt; });
        for (auto& f : sim->flights) if (f.ph == Phase::Scheduled) next.push_back(&f);
        std::sort(next.begin(), next.end(), [](const Flight* a, const Flight* b) { return a->sta < b->sta; });
        for (size_t i = 0; i < next.size() && i < 8; i++) list.push_back(next[i]);
        gfx::textR(TextFormat("%d here, %d today", (int)(list.size() - std::min<size_t>(8, next.size())), (int)sim->flights.size()), rx.x - 6 * U, rb.y + 11 * U, 11.5f, gfx::kFaint);
        Rectangle in = {rb.x + 6 * U, rb.y + 33 * U, rb.width - 10 * U, rb.height - 39 * U};
        const float rh = 37 * U;
        float off = gfx::scrollbar(in, list.size() * rh, scroll[0]);
        if (list.empty()) gfx::textC(sim->opened ? "No flights: sign a contract (Operations)" : "The airport is closed", in, 13, gfx::kDim);
        gfx::clip(in);
        for (size_t i = 0; i < list.size(); i++) {
            const Flight& f = *list[i];
            Rectangle r = {in.x, in.y + i * rh - off, in.width - 8 * U, rh - 3 * U};
            if (r.y + rh < in.y || r.y > in.y + in.height) continue;
            bool me = f.id == sel, far_ = f.ph == Phase::Scheduled;
            if (me || gfx::hot(r)) gfx::box(r, 7, me ? Color{38, 70, 122, 255} : gfx::kCard);
            gfx::logo(f.airline, r.x + 5 * U, r.y + 5 * U, 24);
            gfx::text(f.call, r.x + 36 * U, r.y + 4 * U, 13, far_ ? gfx::kDim : gfx::kText);
            const Stand* st = ap->findStand(f.stand);
            gfx::text(gfx::cut(f.ac->id, 62 * U, 11), r.x + 94 * U, r.y + 5.5f * U, 11, gfx::kFaint);
            if (st) { float sw = gfx::textW(st->name, 11.5f) + 12 * U; gfx::box({r.x + 160 * U, r.y + 2 * U, sw, 16 * U}, 5, gfx::kCardHi); gfx::textC(st->name, {r.x + 160 * U, r.y + 2 * U, sw, 16 * U}, 11.5f, gfx::kTeal); }
            bool late = sim->now > f.sdt + 300 && f.ph <= Phase::PushWait;
            {   // another day than today is said (an aircraft may stay for days)
                double at = f.ph < Phase::Parked ? f.sta : f.sdt;
                int d = (int)floor(at / 86400) - (int)floor(sim->now / 86400);
                std::string when = (f.ph < Phase::Parked ? "arr " : "dep ") + Sim::hhmm(at) + (d == 1 ? " tomorrow" : d > 1 ? TextFormat(" in %d days", d) : d < 0 ? " yesterday" : "");
                gfx::textR(when, r.x + r.width - 8 * U, r.y + 4.5f * U, 12, late ? gfx::kRed : gfx::kDim);
            }
            int ws = (int)(sim->now - f.waitSince);
            bool waits = !f.wait.empty();
            Color c = waits ? (ws > 300 ? gfx::kRed : gfx::kYellow) : phaseTint(f);
            gfx::icon(waits ? Ico::Hourglass : phaseIcon(f), r.x + 36 * U, r.y + 19 * U, 13, c);
            float sh = waits ? -1 : doneShare(f), tx = r.x + 54 * U;
            if (sh >= 0) { gfx::meter({r.x + r.width - 70 * U, r.y + 23 * U, 62 * U, 6 * U}, sh, gfx::kGreen); }
            std::string s = waits ? (ws >= 3600 ? TextFormat("%d h %02d  ", ws / 3600, ws / 60 % 60) : TextFormat("%d:%02d  ", ws / 60, ws % 60)) + gfx::say(f.wait) : gfx::say(f.status.empty() ? phaseName(f.ph) : f.status);
            gfx::text(gfx::cut(s, r.x + r.width - (sh >= 0 ? 78 : 8) * U - tx, 11.5f), tx, r.y + 20 * U, 11.5f, c);
            gfx::tip(r, f.call + ": " + gfx::say(f.status) + (waits ? ". Waits for: " + gfx::say(f.wait) : std::string()));
            if (gfx::tapped(r)) {
                if (me && follow) follow = false;
                else { sel = f.id; selPax = -1; follow = sim->visible(f); }
            }
        }
        gfx::unclip();
    }

    // ---- what was clicked: a passenger, or a flight
    if (selPax >= 0) { paxPanel(cam); return; }
    const Flight* sf = sim->flightById(sel);
    if (!sf) return;
    const Flight& f = *sf;
    Rectangle r = detailRect(H);
    gfx::box({r.x + 3 * U, r.y + 4 * U, r.width, r.height}, 11, {0, 0, 0, 100});
    gfx::box(r, 11, {16, 24, 42, 242});
    const Stand* st = ap->findStand(f.stand);
    const bool parked = f.ph == Phase::Parked || f.ph == Phase::PushWait;
    Rectangle pic = {r.x + 9 * U, r.y + 9 * U, 168 * U, 95 * U};
    gfx::planePicture(f.ac, f.livery, pic);
    gfx::logo(f.airline, pic.x + 5 * U, pic.y + pic.height - 33 * U, 28);
    float x = pic.x + pic.width + 13 * U, w = r.x + r.width - 10 * U - x, y = r.y + 10 * U;
    gfx::text(f.call, x, y, 18, gfx::kText);
    gfx::text(gfx::cut((f.airline >= 0 ? gfx::title(Sim::airline(f.airline).name) : f.owner.empty() ? std::string("Private") : gfx::say(f.owner)) + "  -  " + aircraftNiceName(f.ac), w - 350 * U, 12.5f),
              x + gfx::textW(f.call, 18) + 12 * U, y + 5 * U, 12.5f, gfx::kDim);
    Rectangle bX = {r.x + r.width - 33 * U, r.y + 8 * U, 25 * U, 25 * U}, bF = {bX.x - 96 * U, bX.y, 90 * U, 25 * U};
    if (gfx::button(bX, "", Ico::Cross, gfx::Ghost, "CLOSE FLIGHT")) { sel = -1; follow = false; return; }
    if (gfx::button(bF, "Follow", Ico::Pin, follow ? gfx::On : gfx::Plain, follow ? "G  FOLLOW: ON" : "G  FOLLOW: OFF", 12)) follow = !follow;
    if (f.ph != Phase::Scheduled && f.ph < Phase::Climb) {   // stuck for no reason? Out of the game with it: the second click does it
        const bool sure = askAway == f.id && GetTime() - askAwayAt < 4;
        Rectangle bR = {bF.x - (sure ? 128 : 92) * U, bF.y, (sure ? 122 : 86) * U, 25 * U};
        if (gfx::button(bR, sure ? "Yes, fly away" : "Remove", sure ? Ico::Depart : Ico::Trash, sure ? gfx::Danger : gfx::Plain, "REMOVE AIRCRAFT", 12)) {
            if (sure) {
                sim->tell(NW_GOOD, sim->flyAway(f.id), f.airline);
                askAway = -1;
                sel = -1;
                follow = false;
                return;
            }
            askAway = f.id;
            askAwayAt = GetTime();
        }
        gfx::tip(bR, "It is stuck? Take it out of the game: it flies away, and the visit counts as a perfect one - on time, everybody aboard, paid in full");
    }
    y += 27 * U;
    int ws = (int)(sim->now - f.waitSince);
    bool waits = !f.wait.empty();
    Color c = waits ? (ws > 300 ? gfx::kRed : gfx::kYellow) : phaseTint(f);
    gfx::icon(waits ? Ico::Hourglass : phaseIcon(f), x, y, 17, c);
    gfx::text(gfx::cut(waits ? (ws >= 3600 ? std::string(TextFormat("Waits %d h %02d min for: ", ws / 3600, ws / 60 % 60)) : std::string(TextFormat("Waits %d min %02d s for: ", ws / 60, ws % 60))) + gfx::say(f.wait) : gfx::say(f.status), w - 24 * U, 13.5f), x + 24 * U, y + 2 * U, 13.5f, c);
    y += 25 * U;
    float cx = x;
    auto fact = [&](Ico i, const std::string& s, Color k, const std::string& t) {
        float fw = gfx::chip(cx, y, i, s, k, 12.5f);
        gfx::tip({cx, y - 3 * U, fw, 20 * U}, t);
        cx += fw + 18 * U;
    };
    fact(Ico::Gate, st ? st->name : "no stand yet", gfx::kTeal, st ? gfx::say(std::string("A ") + standClassName(st->cls()) + " STAND") : "It gets one when it calls in");
    fact(Ico::Arrive, Sim::hhmm(f.sta), gfx::kBlue, "Arrival");
    fact(Ico::Depart, Sim::hhmm(f.sdt), sim->now > f.sdt + 300 && f.ph <= Phase::PushWait ? gfx::kRed : gfx::kBlue, "Departure");
    if (f.offer >= 0) {
        const Offer& o = sim->offers[f.offer];
        int cls = st ? st->cls() : o.want;
        double pays = sim->offerIncome(f.offer) - sim->standFee(f.ac, o.want) + sim->standFee(f.ac, std::max(cls, o.want)) - (cls > o.want ? sim->downgradeFee(f.ac, cls - o.want) : 0.0f);
        fact(Ico::Coins, cash(pays, true), cls > o.want ? gfx::kOrange : gfx::kYellow, cls > o.want ? "What this visit brings. The stand is worse than contracted: that costs a compensation" : "What this visit brings");
        fact(Ico::Heart, TextFormat("%d %%", (int)sim->relations[f.airline].v), gfx::kRed, "How the airline gets on with your airport");
    } else fact(Ico::Coins, cash(sim->gaFees(f.ac, (f.sdt - f.sta) / 60, 0).total() + Sim::nightFee(f.ac, (f.sdt - f.sta) / 60) * sim->gaTariff, true), gfx::kYellow, "What this visit pays");
    y += 22 * U;
    std::string px = sim->flightPax(f), line = !f.note.empty() ? gfx::say(f.note) : !px.empty() ? gfx::say(px) : !parked && !f.plan.empty() ? "Route: " + gfx::say(f.plan) : "";
    gfx::text(gfx::cut(line, w, 12), x, y, 12, f.note.empty() ? gfx::kDim : gfx::kOrange);
    gfx::tip({x, y - 3 * U, w, 18 * U}, (f.note.empty() ? "" : gfx::say(f.note) + ". ") + gfx::say(px));
    if (!parked) {
        chipRow(x, y + 22 * U, f);
        return;
    }
    // ---- every service it needs, as a row of tiles: green = done, blue = going on, red = this is what holds it up
    std::vector<SvcLine> sl;
    sim->flightServices(f, sl);
    const int n = (int)sl.size(), per = (n + 1) / 2;
    const float g = 5 * U, tw = (r.width - 18 * U - (per - 1) * g) / std::max(1, per), th = 29 * U;
    auto svc = [](const std::string& s) {
        return s.find("RAMP") == 0 ? Ico::Helmet : s.find("JETWAY") == 0 ? Ico::Jetway : s.find("STAIR") == 0 ? Ico::Stairs : s.find("PASS") == 0 ? Ico::People : s.find("BAGG") == 0 ? Ico::Bag
             : s.find("FUEL") == 0 ? Ico::Drop : s.find("CABIN") == 0 ? Ico::Broom : s.find("BOARD") == 0 ? Ico::Walk : s.find("PUSH") == 0 ? Ico::Tug : s.find("DEPART") == 0 ? Ico::Depart : Ico::Moon;
    };
    for (int i = 0; i < n; i++) {
        const SvcLine& l = sl[i];
        Rectangle t = {r.x + 9 * U + (i % per) * (tw + g), r.y + 112 * U + (i / per) * (th + g), tw, th};
        Color k = l.state == 2 ? gfx::kGreen : l.state == 1 ? gfx::kBlue : l.state == 3 ? gfx::kRed : gfx::kFaint;
        gfx::box(t, 7, l.state == 3 ? Color{84, 30, 38, 255} : gfx::kCard);
        if (l.state == 1) gfx::box({t.x, t.y + t.height - 3 * U, std::max(4 * U, t.width * l.frac), 3 * U}, 1, k);
        gfx::icon(svc(l.name), t.x + 8 * U, t.y + 6 * U, 17, k);
        gfx::text(gfx::cut(gfx::say(l.name), tw - 50 * U, 11.5f), t.x + 31 * U, t.y + 9 * U, 11.5f, l.state == 0 ? gfx::kDim : gfx::kText);
        if (l.state == 2) gfx::icon(Ico::Check, t.x + tw - 19 * U, t.y + 8 * U, 13, k);
        if (l.state == 3) gfx::icon(Ico::Warn, t.x + tw - 20 * U, t.y + 7 * U, 14, k);
        gfx::tip(t, gfx::say(l.name) + ": " + gfx::say(l.text));
    }
}

// An aircraft that moves: how fast, how high, what is out.
void View3D::chipRow(float x, float y, const Flight& f) {
    struct C { Ico i; std::string s; bool on; };
    const C c[] = {{Ico::Fast, TextFormat("%d kt", (int)(f.v * 1.944f)), true}, {Ico::Up, TextFormat("%d m", (int)f.pose.alt), f.pose.alt > 1}, {Ico::Wheel, "gear", f.pose.gear},
                   {Ico::Plane, TextFormat("flaps %d %%", (int)(f.pose.flaps * 100)), f.pose.flaps > 0.02f}, {Ico::Down, "spoilers", f.pose.spoilers > 0.5f}, {Ico::Left, "reverse", f.pose.reversers > 0.5f}};
    for (auto& k : c) if (k.on) x += gfx::chip(x, y, k.i, k.s, gfx::kTeal, 12) + 16 * U;
}

// The panel at the bottom left: taller for a parked aircraft (its services).
Rectangle View3D::detailRect(float H) const {
    const Flight* f = sim ? sim->flightById(sel) : nullptr;
    float h = 130.0f * U;
    if (selPax < 0 && f && (f->ph == Phase::Parked || f->ph == Phase::PushWait)) h = 184.0f * U;
    if (selPax >= 0) h = 132.0f * U;
    return {10.0f * U + mobileLeft(), H - 10.0f * U - h, 720.0f * U, h};
}

// The selected passenger: a marker over the head and the story in a panel.
void View3D::paxPanel(Camera3D cam) {
    const float H = (float)GetScreenHeight();
    std::vector<std::string> ln;
    Vec2 pos;
    int fl = 0, fid = -1;
    float ph = 0;
    if (!sim->paxInfo(selPax, selPaxSeed, ln, &pos, &fl, &ph, &fid)) { selPax = -1; return; }
    bool shown = cut && cutFloor == fl;
    // is this passenger outside (on the way from the kerb to the door)?
    bool indoors = false;
    for (auto& t : ap->terminals) if (pointInPoly(pos, floorPts(t, fl))) indoors = true;
    if (!indoors) shown = true;
    if (shown) {
        Vector3 wp = {pos.x, ph + 2.3f, -pos.y};
        Vector3 cf = {cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z};
        if ((wp.x - cam.position.x) * cf.x + (wp.y - cam.position.y) * cf.y + (wp.z - cam.position.z) * cf.z > 0) {
            Vector2 s2 = GetWorldToScreen(wp, cam);
            gfx::icon(Ico::Down, s2.x - 12 * U, s2.y - 22 * U, 24, gfx::kYellow);
        }
    }
    const Flight* f = fid >= 0 ? sim->flightById(fid) : nullptr;
    Rectangle r = detailRect(H);
    gfx::box({r.x + 3 * U, r.y + 4 * U, r.width, r.height}, 11, {0, 0, 0, 100});
    gfx::box(r, 11, {16, 24, 42, 242});
    Rectangle pic = {r.x + 10 * U, r.y + 10 * U, 62 * U, r.height - 20 * U};
    gfx::box(pic, 9, gfx::kCard);
    gfx::iconIn(Ico::Person, {pic.x, pic.y, pic.width, pic.height - 26 * U}, 40, gfx::kBlue);
    if (f) gfx::logo(f->airline, pic.x + 19 * U, pic.y + pic.height - 30 * U, 24);
    float x = pic.x + pic.width + 13 * U, y = r.y + 11 * U, w = r.x + r.width - 12 * U - x;
    for (size_t i = 0; i < ln.size() && i < 6; i++) {
        bool bad = ln[i].find("NO FREE SEAT") != std::string::npos || ln[i].find("CANNOT FIND") != std::string::npos || ln[i].find("MISSED") != std::string::npos ||
                   ln[i].find("LEFT WITHOUT") != std::string::npos;
        bool advice = ln[i].rfind("DO THIS", 0) == 0;
        Color c = i == 0 ? gfx::kText : advice ? gfx::kYellow : bad ? gfx::kRed : i == 1 ? gfx::kTeal : gfx::kDim;
        std::string s = gfx::say(ln[i]);
        float lw = i == 0 ? w - 290 * U : w;
        gfx::text(gfx::cut(s, lw, i < 2 ? 13.5f : 12.5f), x, y, i < 2 ? 13.5f : 12.5f, c);
        gfx::tip({x, y - 2 * U, lw, 17 * U}, s);
        y += (i == 0 ? 22 : 18) * U;
    }
    if (!shown) gfx::text(TextFormat("Inside, on floor F%d: press Show to cut the building open there.", fl), x, r.y + r.height - 22 * U, 12, gfx::kTeal);
    Rectangle b = {r.x + r.width - 33 * U, r.y + 8 * U, 25 * U, 25 * U};
    if (gfx::button(b, "", Ico::Cross, gfx::Ghost, "CLOSE PASSENGER")) { selPax = -1; follow = false; return; }
    b.width = 82 * U;
    b.x -= b.width + 5 * U;
    if (gfx::button(b, "Follow", Ico::Pin, follow ? gfx::On : gfx::Plain, "", 12)) follow = !follow;
    b.width = 74 * U;
    b.x -= b.width + 5 * U;
    if (gfx::button(b, "Show", Ico::Scissors, gfx::Plain, "", 12)) {
        cut = indoors;
        cutFloor = fl;
        target = pos;
        distance = std::min(distance, 45.0f);
        pitch = std::max(pitch, 0.6f);
        follow = true;
    }
    b.width = 78 * U;
    b.x -= b.width + 5 * U;
    if (f && gfx::button(b, f->call, Ico::Plane, gfx::Plain, "", 12)) { sel = fid; selPax = -1; follow = false; }
}
