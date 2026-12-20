// office_run.cpp - the Operations pages about running the airport: the schedule, the vehicles, the
// runways, how things are going, the operating times, the aircraft types and the rules (office.h).
#include "office.h"
#include "aircraft3d.h"
#include "gfx.h"
#include "mobile.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace gfx;

namespace {

const char* vehName(int k) {
    static const char* const n[] = {"Stair trucks", "Apron buses", "Fuel trucks", "Baggage trains", "Pushback tugs"};
    return n[std::max(0, std::min(k, V_KINDS - 1))];
}
Ico vehIcon(int k) { return k == V_STAIRS ? Ico::Stairs : k == V_BUS ? Ico::Bus : k == V_FUEL ? Ico::Drop : k == V_BAGS ? Ico::Bag : Ico::Tug; }

Ico svcIcon(int kind) {
    switch (kind) {
        case SV_SECURITY: return Ico::Shield;
        case SV_PASSPORT: case SV_EGATE: case SV_CUSTOMS: return Ico::Passport;
        case SV_GATEDESK: return Ico::Gate;
        case SV_BAGDROP: return Ico::Bag;
        case SV_KIOSK: return Ico::Cube;
        default: return Ico::Headset;
    }
}
int roleOf(int kind) {   // who works there (-1 = a machine)
    switch (kind) {
        case SV_CHECKIN: case SV_BAGDROP: case SV_TICKET: return SR_CHECKIN;
        case SV_GATEDESK: return SR_GATE;
        case SV_SECURITY: return SR_SECURITY;
        case SV_PASSPORT: case SV_CUSTOMS: return SR_POLICE;
        default: return -1;
    }
}

Color shade(Color c, float k) { return {(unsigned char)(c.r * k), (unsigned char)(c.g * k), (unsigned char)(c.b * k), 255}; }

}  // namespace

// ---------------------------------------------------------------- the schedule: a row for every stand

void Office::schedule(Rectangle b) {
    const float headH = 30 * U, g = 9 * U, footH = 92 * U, nameW = 74 * U, rowH = 27 * U;
    const double hours = 14;
    double t0 = hour0 < 0 ? floor(sim->now / 3600 - 1.5) * 3600 : hour0 * 3600.0;
    // ---- which hours
    float x = b.x;
    if (button({x, b.y, 30 * U, 26 * U}, "", Ico::Left, Plain, "EARLIER")) hour0 = (float)std::max(0.0, t0 / 3600 - 4);
    x += 34 * U;
    if (button({x, b.y, 64 * U, 26 * U}, "Now", Ico::None, hour0 < 0 ? On : Plain)) hour0 = -1;
    x += 68 * U;
    if (button({x, b.y, 30 * U, 26 * U}, "", Ico::Right, Plain, "LATER")) hour0 = (float)(t0 / 3600 + 4);
    x += 44 * U;
    text("Every bar is an aircraft on a stand. Click one to change its stand or its times.", x, b.y + 7 * U, 12.5f, kDim);
    {   // what the colours of the marks mean
        float rx = b.x + b.width;
        for (auto& k : {std::pair<Color, const char*>{kRed, "late"}, {kOrange, "worse stand"}, {kYellow, "night stop"}}) {
            float w = textW(k.second, 12) + 18 * U;
            rx -= w + 10 * U;
            DrawCircleV({rx + 5 * U, b.y + 13 * U}, 4 * U, k.first);
            text(k.second, rx + 14 * U, b.y + 7 * U, 12, kDim);
        }
    }
    Rectangle chart = {b.x, b.y + headH + 4 * U, b.width, b.height - headH - footH - 4 * U - g};
    box(chart, 9, kPanel);
    const float cx = chart.x + nameW, cwid = chart.width - nameW - 12 * U, top = chart.y + 22 * U;
    auto px = [&](double t) { return cx + (float)((t - t0) / (hours * 3600)) * cwid; };
    for (int h = 0; h <= (int)hours; h++) {
        float lx = px(t0 + h * 3600);
        int hr = ((int)(t0 / 3600) + h) % 24;
        DrawRectangleRec({lx, top, 1, chart.height - 26 * U}, hr == 0 ? kDim : Color{42, 58, 90, 255});
        text(TextFormat("%02d:00", hr), lx + 3 * U, chart.y + 6 * U, 11, kFaint);
    }
    // ---- the stands, and above them who has none
    std::vector<int> rows;
    for (auto& f : sim->flights) if (f.airline >= 0 && f.stand < 0 && f.ph < Phase::Approach) { rows.push_back(-1); break; }
    for (size_t i = 0; i < ap->stands.size(); i++) rows.push_back((int)i);
    Rectangle area = {chart.x, top, chart.width, chart.height - 26 * U};
    float off = scrollbar(area, rows.size() * rowH, scroll[3]);
    clip(area);
    for (size_t k = 0; k < rows.size(); k++) {
        float y = top + k * rowH - off;
        if (y + rowH < top || y > area.y + area.height) continue;
        const Stand* s = rows[k] >= 0 ? &ap->stands[rows[k]] : nullptr;
        if (k % 2) DrawRectangleRec({chart.x + 4 * U, y, chart.width - 12 * U, rowH}, {25, 36, 60, 255});
        if (s) {
            icon(s->use == 1 ? Ico::Star : s->cls() == SC_JETWAY ? Ico::Jetway : s->cls() == SC_REMOTE ? Ico::Bus : Ico::Walk, chart.x + 10 * U, y + 6 * U, 14, s->use == 1 ? kPurple : kBlue);
            text(cut(s->name, 44 * U, 12.5f), chart.x + 30 * U, y + 7 * U, 12.5f, kText);
        } else { icon(Ico::Warn, chart.x + 10 * U, y + 6 * U, 14, kRed); text("None", chart.x + 30 * U, y + 7 * U, 12.5f, kRed); }
        for (auto& f : sim->flights) {
            if (f.ph == Phase::Cancelled || (s ? f.stand != s->id : f.stand >= 0)) continue;
            bool gone = f.ph >= Phase::Pushback;
            double in = f.tPark > 0 ? f.tPark : f.sta, out = f.ph >= Phase::Parked && !gone ? std::max(f.sdt, sim->now) : f.sdt;
            if (gone) out = std::max(in + 600, std::min(sim->now, f.sdt + 900));
            float x0 = std::max(cx, px(in)), x1 = std::min(cx + cwid, px(out));
            if (x1 <= cx || x0 >= cx + cwid) continue;
            Rectangle r = {x0, y + 2.5f * U, std::max(5 * U, x1 - x0 - 1), rowH - 5 * U};
            const Offer* o = f.offer >= 0 ? &sim->offers[f.offer] : nullptr;
            bool late = !gone && sim->now > f.sdt + 300;
            box(r, 4, shade(airlineColour(f.airline), gone ? 0.35f : f.ph == Phase::Scheduled ? 0.62f : 0.95f));
            if (f.id == flight) frame(r, 4, 2, WHITE);
            else if (late) frame(r, 4, 1.5f, kRed);
            if (r.width > 22 * U) logo(f.airline, r.x + 3 * U, r.y + 3 * U, 16);
            if (r.width > 60 * U) text(cut(f.call, r.width - 24 * U, 11), r.x + 22 * U, r.y + 5.5f * U, 11, gone ? kFaint : WHITE);
            Color mark = late ? kRed : o && s && s->cls() > o->want ? kOrange : o && o->night ? kYellow : BLANK;
            if (mark.a && r.width > 12 * U) DrawCircleV({r.x + r.width - 6 * U, r.y + 6 * U}, 3.2f * U, mark);
            tip(r, f.call + "  " + title(f.airline >= 0 ? Sim::airline(f.airline).name : "PRIVATE") + ", " + f.ac->id + ": " + Sim::hhmm(f.sta) + " to " + Sim::hhmm(f.sdt) + ". " + say(f.status) +
                       (f.wait.empty() ? std::string() : ". Waits for: " + say(f.wait)));
            if (tapped(r)) flight = f.id;
        }
    }
    unclip();
    float nx = px(sim->now);
    if (nx > cx && nx < cx + cwid) {
        DrawRectangleRec({nx - U, chart.y + 4 * U, 2 * U, chart.height - 8 * U}, kRed);
        box({nx - 19 * U, chart.y + 3 * U, 38 * U, 16 * U}, 4, kRed);
        textC(Sim::hhmm(sim->now), {nx - 19 * U, chart.y + 3 * U, 38 * U, 16 * U}, 11, WHITE);
    }
    // ---- the flight that is picked
    Rectangle foot = {b.x, b.y + b.height - footH, b.width, footH};
    box(foot, 9, kPanel);
    const Flight* f = sim->flightById(flight);
    if (!f) {
        icon(Ico::Info, foot.x + 18 * U, foot.y + 34 * U, 24, kFaint);
        text("Pick a flight: give it another stand, let it come earlier or later, or leave later.", foot.x + 54 * U, foot.y + 39 * U, 13.5f, kDim);
        return;
    }
    planePicture(f->ac, f->livery, {foot.x + 7 * U, foot.y + 7 * U, 138 * U, footH - 14 * U}, 7);
    float fx = foot.x + 157 * U, fy = foot.y + 11 * U;
    logo(f->airline, fx, fy, 24);
    const Stand* st = ap->findStand(f->stand);
    const Offer* o = f->offer >= 0 ? &sim->offers[f->offer] : nullptr;
    text(f->call + "   " + title(f->airline >= 0 ? Sim::airline(f->airline).name : "PRIVATE") + "   " + aircraftNiceName(f->ac), fx + 32 * U, fy + 4 * U, 14.5f, kText);
    text(cut(say(f->status) + (f->wait.empty() ? std::string() : "  -  waits for: " + say(f->wait)), foot.width - 560 * U, 12.5f), fx, fy + 31 * U, 12.5f, f->wait.empty() ? kBlue : kYellow);
    text(cut(say(f->note), foot.width - 560 * U, 12), fx, fy + 50 * U, 12, kDim);
    float bx = foot.x + foot.width - 386 * U;
    auto pair = [&](Ico ic, const std::string& v, const std::string& what, int code, int step) {
        Rectangle r = {bx, foot.y + 10 * U, 120 * U, 28 * U};
        if (int d = stepper(r, v)) did(sim->moveFlight(flight, code, d * step));
        chip(bx + 8 * U, foot.y + 44 * U, ic, what, kDim, 11.5f);
        bx += 126 * U;
    };
    std::string sta = Sim::hhmm(f->sta), sdt = Sim::hhmm(f->sdt);   // (a change may move the flights in memory)
    pair(o && st && st->cls() > o->want ? Ico::Warn : Ico::Gate, st ? st->name : "-", "Stand", 2, 1);
    pair(Ico::Arrive, sta, "Arrival", 0, 5);
    pair(Ico::Depart, sdt, "Departure", 1, 5);
    if (button({foot.x + foot.width - 386 * U, foot.y + 62 * U, 372 * U, 23 * U}, "Show it in the airport", Ico::Cube, Plain)) showFlight = flight;
}

// ---------------------------------------------------------------- the vehicles

void Office::fleet(Rectangle b) {
    const float g = 11 * U;
    int bays = sim->parkBays(), parked = 0;
    for (int k = 0; k < V_KINDS; k++) parked += sim->fleetParked(k);
    tile({b.x, b.y, 190 * U, 50 * U}, Ico::Home, parked >= bays && bays ? kOrange : kTeal, TextFormat("%d / %d", parked, bays), "Parking bays taken");
    tile({b.x + 199 * U, b.y, 190 * U, 50 * U}, Ico::Wheel, sim->staffBusy(SR_DRIVER) >= sim->hired[SR_DRIVER] ? kOrange : kBlue,
         TextFormat("%d / %d", sim->staffBusy(SR_DRIVER), sim->hired[SR_DRIVER]), "Drivers at work");
    if (toggle({b.x + 412 * U, b.y + 12 * U, 330 * U, 26 * U}, "Buy what the stands need by itself", sim->autoFleet)) sim->autoFleet = !sim->autoFleet;
    float y = b.y + 64 * U;
    if (!bays) {
        Rectangle r = {b.x, y, b.width, 60 * U};
        box(r, 9, kPanel);
        icon(Ico::Info, r.x + 16 * U, r.y + 18 * U, 24, kBlue);
        text("There is no vehicle park yet: every stand keeps its own equipment. Draw a vehicle park on the design map to run a fleet of your own.", r.x + 54 * U, r.y + 23 * U, 13, kDim);
        return;
    }
    DayBook d = sim->sumDays(1);
    // the whole page scrolls where it is too long for the window
    Rectangle area = {b.x, y, b.width, b.y + b.height - y};
    const float cw = (b.width - 4 * g) / 5, ph = cw * 0.56f;
    y -= scrollbar(area, ph + 202 * U + 166 * U + 26 * U, scroll[15]);
    clip(area);
    for (int k = 0; k < V_KINDS; k++) {
        Rectangle r = {b.x + k * (cw + g), y, cw, ph + 190 * U};
        int own = sim->fleet[k], in = sim->fleetParked(k), need = sim->fleetNeed(k), out = 0;
        for (auto& v : sim->vehicles) if (v.kind == k && (v.flight >= 0 || v.state != 0)) out++;
        box(r, 11, kCard);
        vehiclePicture(k, {r.x + 7 * U, r.y + 7 * U, cw - 14 * U, ph});
        float x = r.x + 13 * U, w = cw - 26 * U, yy = r.y + ph + 17 * U;
        text(vehName(k), x, yy, 14.5f, kText);
        textR(std::to_string(own), x + w, yy - 3 * U, 21, own < need ? kOrange : kGreen);
        yy += 26 * U;
        // owned against needed, and how many of them are out
        meter({x, yy, w, 9 * U}, need ? (float)own / std::max(own, need) : 1, own < need ? kOrange : kGreen);
        meter({x, yy + 13 * U, w, 5 * U}, own ? (float)out / own : 0, kBlue);
        yy += 26 * U;
        text(TextFormat("%d needed", need), x, yy, 12, kDim);
        textR(TextFormat("%d out now", out), x + w, yy, 12, kBlue);
        yy += 19 * U;
        double wt = d.vehWait[k];
        std::string adv = in < own ? "Not every one has a bay" : own < need ? TextFormat("Buy %d more", need - own) : wt > 20 ? TextFormat("Aircraft waited %.0f min", wt) : own > need + 2 ? "More than needed" : "Enough";
        chip(x, yy, in < own || own < need || wt > 20 ? Ico::Warn : Ico::Check, adv, in < own ? kRed : own < need || wt > 20 ? kOrange : kGreen, 12);
        yy += 26 * U;
        if (button({x, yy, w, 29 * U}, "Buy  " + cash(Sim::vehiclePrice(k)), Ico::Plus, own < need ? Good : Plain, TextFormat("BUY %d", k))) did(sim->buyVehicle(k));
        if (button({x, yy + 34 * U, w, 26 * U}, "Sell  " + cash(Sim::vehiclePrice(k) * 0.5, true), Ico::Minus, own > 0 ? Ghost : Off, TextFormat("SELL %d", k), 12)) did(sim->sellVehicle(k));
    }
    y += ph + 202 * U;
    std::string w = sim->fleetWarning();
    service({b.x, y, b.width, 154 * U});
    y += 166 * U;
    int miss = 0;
    for (int k = 0; k < V_KINDS; k++) miss += std::max(0, sim->fleetNeed(k) - sim->fleet[k]);
    if (w.empty() && miss) w = TextFormat("%d VEHICLES ARE STILL MISSING%s", miss, sim->autoFleet ? ": THEY ARE BOUGHT ONE BY ONE, AS THE CASH ALLOWS" : ": BUY THEM, OR LET IT HAPPEN BY ITSELF");
    chip(b.x, y, w.empty() ? Ico::Check : Ico::Warn, w.empty() ? "The fleet is enough for the stands." : say(w), w.empty() ? kGreen : kOrange, 13);
    unclip();
}

// How an aircraft on a stand without a bridge is served: stairs at one door or at two, three, four, and how
// many buses drive for it.
void Office::service(Rectangle b) {
    const float g = 11 * U, cw = (b.width - 2 * g) / 3;
    static const char* const who[3] = {"Single-aisle aircraft", "Wide-bodies", "Giants"};
    static const char* const type[3] = {"A320", "B77W", "A388"};
    for (int k = 0; k < 3; k++) {
        Rectangle r = {b.x + k * (cw + g), b.y, cw, b.height};
        box(r, 11, kCard);
        const AircraftInfo* ac = aircraftById(type[k]);
        const float pw = std::min(176 * U, cw * 0.38f);
        planePicture(ac, 5 + 7 * k, {r.x + 7 * U, r.y + 7 * U, pw, r.height - 14 * U});
        float x = r.x + pw + 18 * U, w = r.x + r.width - x - 12 * U, y = r.y + 12 * U;
        text(who[k], x, y, 14.5f, kText);
        text("on a stand without a bridge", x, y + 19 * U, 11.5f, kDim);
        y += 42 * U;
        int st = sim->svcStairs[k], bu = sim->svcBuses[k], most = Sim::maxStairs(k);
        auto line = [&](Ico ic, int n, int max, const char* what, const std::string& note) {
            Rectangle s = {x + w - 96 * U, y, 96 * U, 26 * U};
            const float step = std::min(22 * U, (w - 104 * U) / max);
            if (step >= 16 * U) for (int i = 0; i < max; i++) icon(ic, x + i * step, y + 4 * U, 17, i < n ? kBlue : Color{56, 72, 106, 255});
            else {   // no room for a row of them: one, and dots
                icon(ic, x, y + 4 * U, 17, kBlue);
                for (int i = 0; i < max && x + 30 * U + i * 7 * U < s.x; i++) DrawCircleV({x + 24 * U + i * 7 * U, y + 13 * U}, 2.2f * U, i < n ? kBlue : Color{56, 72, 106, 255});
            }
            int d = stepper(s, std::to_string(n));
            uiNote((note + " +").c_str(), {s.x + s.width - 26 * U, s.y, 26 * U, 26 * U});
            tip({x, y, w - 100 * U, 26 * U}, what);
            y += 32 * U;
            return d;
        };
        if (int d = line(Ico::Stairs, st, most, "Stair trucks at one aircraft: one at each door it has for them", TextFormat("STAIRS %d", k))) did(sim->setService(k, st + d, bu));
        if (int d = line(Ico::Bus, bu, Sim::kMaxBuses, "Apron buses that drive for one aircraft at the same time (40 passengers each)", TextFormat("BUSES %d", k))) did(sim->setService(k, st, bu + d));
        // what it means: how long a full aircraft takes to empty
        int pax = ac ? (int)(ac->seats * 0.86f) : 0, doors = std::min(st, bu);
        chip(x, y + 3 * U, Ico::Clock, TextFormat(w < 190 * U ? "%d off in %d min" : "%d passengers off in %d min", pax, (int)lroundf(pax * (bu > doors ? 3.6f : 5.4f) / doors / 60)), doors >= std::min(most, 2) ? kGreen : kYellow, 12);
    }
}

// ---------------------------------------------------------------- the runways

void Office::runways(Rectangle b) {
    // the wind rose
    const float R = 74 * U;
    Vector2 c = {b.x + R + 14 * U, b.y + R + 14 * U};
    box({b.x, b.y, 2 * R + 28 * U, 2 * R + 62 * U}, 11, kPanel);
    DrawCircleV(c, R, {14, 22, 38, 255});
    for (int i = 0; i < 36; i++) {
        float a = i * 10 * DEG2RAD, l = i % 9 == 0 ? 10 * U : 5 * U;
        DrawLineEx({c.x + (R - 2 * U) * sinf(a), c.y - (R - 2 * U) * cosf(a)}, {c.x + (R - l) * sinf(a), c.y - (R - l) * cosf(a)}, U, kLine);
    }
    for (int i = 0; i < 4; i++) {
        static const char* const n[] = {"N", "E", "S", "W"};
        float a = i * 90 * DEG2RAD;
        textC(n[i], {c.x + (R - 19 * U) * sinf(a) - 10 * U, c.y - (R - 19 * U) * cosf(a) - 8 * U, 20 * U, 16 * U}, 12, kDim);
    }
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {   // the runways as they lie
        Vec2 d = ap->runways[ri].dir();
        bool on = ri < sim->rwyUse.size() && sim->rwyUse[ri];
        DrawLineEx({c.x - d.x * R * 0.5f, c.y + d.y * R * 0.5f}, {c.x + d.x * R * 0.5f, c.y - d.y * R * 0.5f}, 5 * U, on ? kDim : Color{60, 72, 98, 255});
    }
    float wa = (sim->windDir + 180) * DEG2RAD;
    Vector2 wd = {sinf(wa), -cosf(wa)}, wn = {-wd.y, wd.x};
    DrawLineEx({c.x - wd.x * R * 0.62f, c.y - wd.y * R * 0.62f}, {c.x + wd.x * R * 0.2f, c.y + wd.y * R * 0.2f}, 4 * U, kTeal);
    Vector2 tp = {c.x + wd.x * R * 0.42f, c.y + wd.y * R * 0.42f}, q1 = {c.x + wd.x * R * 0.16f + wn.x * 9 * U, c.y + wd.y * R * 0.16f + wn.y * 9 * U}, q2 = {c.x + wd.x * R * 0.16f - wn.x * 9 * U, c.y + wd.y * R * 0.16f - wn.y * 9 * U};
    DrawTriangle(tp, q1, q2, kTeal);
    DrawTriangle(tp, q2, q1, kTeal);
    textC(TextFormat("%03d deg  %d kt", (int)sim->windDir, (int)(sim->windSpd * 1.944f + 0.5f)), {b.x, b.y + 2 * R + 24 * U, 2 * R + 28 * U, 20 * U}, 14, kTeal);
    std::vector<std::string> tower = towerProblems(*ap);
    bool see = !ap->towers.empty() && tower.empty();
    textC(see ? "The tower sees every end" : ap->towers.empty() ? "No tower yet" : "The tower does not see it all", {b.x, b.y + 2 * R + 42 * U, 2 * R + 28 * U, 16 * U}, 11.5f, see ? kGreen : kOrange);
    if (!see && !tower.empty()) tip({b.x, b.y + 2 * R + 40 * U, 2 * R + 28 * U, 20 * U}, say(tower[0]));

    const float x0 = b.x + 2 * R + 42 * U, w = b.x + b.width - x0, h = 88 * U, g = 10 * U;
    Rectangle area = {x0, b.y, w, b.height};
    size_t n = ap->runways.size();
    std::vector<std::string> rel;
    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (sim->rwyRelation((int)i, (int)j)) rel.push_back(ap->runways[i].name + " and " + ap->runways[j].name + ": " + say(sim->rwyRelationText((int)i, (int)j)));
    float off = scrollbar(area, n * (h + g) + rel.size() * 22 * U + 130 * U, scroll[4]);
    clip(area);
    float y = area.y - off;
    if (!n) text("No runway yet: draw one on the design map.", x0, y + 8 * U, 14, kDim);
    for (size_t ri = 0; ri < n; ri++) {
        const Runway& r = ap->runways[ri];
        int use = ri < sim->rwyUse.size() ? sim->rwyUse[ri] : 0, dir = ri < sim->rwyDirs.size() ? sim->rwyDirs[ri] : 0;
        Rectangle k = {x0, y, w - 8 * U, h};
        box(k, 10, kCard);
        // the runway from above, with the end that is in use
        Rectangle strip = {k.x + 14 * U, k.y + 16 * U, 190 * U, 30 * U};
        box(strip, 3, {58, 62, 72, 255});
        for (int i = 0; i < 7; i++) DrawRectangleRec({strip.x + (34 + i * 19) * U, strip.y + 14 * U, 11 * U, 2 * U}, WHITE);
        for (int e = 0; e < 2; e++)
            for (int i = 0; i < 4; i++) DrawRectangleRec({e ? strip.x + strip.width - 13 * U : strip.x + 4 * U, strip.y + (5 + i * 6) * U, 9 * U, 2.6f * U}, WHITE);
        if (use) {
            bool right = dir == 0;
            float ax = strip.x + strip.width / 2, ay = strip.y + strip.height / 2, s = right ? 1.0f : -1.0f;
            Color ac = use == 1 ? kTeal : use == 2 ? kGreen : kYellow;
            DrawLineEx({ax - s * 40 * U, ay}, {ax + s * 30 * U, ay}, 4 * U, ac);
            Vector2 t = {ax + s * 46 * U, ay}, u1 = {ax + s * 28 * U, ay - 9 * U}, u2 = {ax + s * 28 * U, ay + 9 * U};
            DrawTriangle(t, u1, u2, ac);
            DrawTriangle(t, u2, u1, ac);
        }
        text(r.name + TextFormat("   %.0f x %.0f m", r.length(), r.width), k.x + 14 * U, k.y + 58 * U, 12.5f, kDim);
        float mx = k.x + 222 * U;
        int mode = sim->rwyModeOf((int)ri);
        struct M { const char* s; Ico i; const char* t; };
        static const M ms[] = {{"Auto", Ico::Wand, "The tower decides by the wind and the traffic"}, {"Both", Ico::Plane, "Landings and take-offs"}, {"Landings", Ico::Arrive, "Only landings"},
                               {"Take-offs", Ico::Depart, "Only take-offs"}, {"Closed", Ico::Cross, "Nobody uses it"}};
        for (int m = 0; m < Sim::RM_COUNT; m++) {
            float bw = textW(ms[m].s, 12.5f) + 36 * U;
            Rectangle q = {mx, k.y + 15 * U, bw, 28 * U};
            if (button(q, ms[m].s, ms[m].i, mode == m ? On : Plain, "", 12.5f)) sim->setRwyMode((int)ri, m);
            tip(q, ms[m].t);
            mx += bw + 4 * U;
        }
        text(use ? "Now: " + sim->rwyEndName((int)ri, dir) + (use == 3 ? " for landings and take-offs" : use == 1 ? " for landings" : " for take-offs") + " - " + say(sim->rwyStatus((int)ri)) : std::string("Not in use now"),
             k.x + 222 * U, k.y + 58 * U, 12.5f, use ? kText : kFaint);
        float qx = k.x + k.width - 150 * U;
        chip(qx, k.y + 20 * U, Ico::Arrive, std::to_string(sim->rwyQueue((int)ri, true)), kTeal, 14);
        chip(qx + 48 * U, k.y + 20 * U, Ico::Depart, std::to_string(sim->rwyQueue((int)ri, false)), kGreen, 14);
        chip(qx + 96 * U, k.y + 20 * U, Ico::Hourglass, std::to_string(sim->rwyCrossings((int)ri)), kOrange, 14);
        tip({qx, k.y + 14 * U, 140 * U, 28 * U}, "Landing, taxiing out, crossing it");
        y += h + g;
    }
    for (auto& s : rel) { chip(x0 + 4 * U, y + 3 * U, Ico::Link, s, kBlue, 12.5f); y += 22 * U; }
    y += 10 * U;
    struct R4 { Ico i; const char* s; };
    static const R4 rules[] = {{Ico::Plane, "One landing or take-off at a time, also on runways that cross."}, {Ico::Wind, "Behind a heavy aircraft two minutes are left: its wake is dangerous."},
                               {Ico::Runway, "Parallel runways are independent from 1,035 m apart; closer than 760 m they count as one."}, {Ico::Hourglass, "Who has to cross a runway waits until nothing lands or takes off there."}};
    for (auto& r : rules) { chip(x0 + 4 * U, y, r.i, r.s, kFaint, 12.5f); y += 21 * U; }
    unclip();
}

// ---------------------------------------------------------------- how it goes

void Office::results(Rectangle b) {
    DayBook d = sim->sumDays(1);
    const float g = 10 * U, th = 92 * U;
    // ---- round meters for the day
    int n[3] = {0, 0, 0}, used[3] = {0, 0, 0};
    for (auto& s : ap->stands) {
        if (s.use == 1) continue;
        int c = std::max(0, std::min(2, s.cls()));
        n[c]++;
        if (sim->flightOnStand(s.id)) used[c]++;
    }
    const float tw = (b.width - 4 * g) / 5;
    auto dial = [&](int i, float v, Color c, const std::string& mid, const std::string& head, const std::string& sub, const std::string& t) {
        Rectangle r = {b.x + i * (tw + g), b.y, tw, th};
        box(r, 10, kCard);
        Vector2 m = {r.x + 47 * U, r.y + th / 2};
        ring(m, 35 * U, 8 * U, v, c);
        textC(mid, {m.x - 30 * U, m.y - 9 * U, 60 * U, 18 * U}, 14, kText);
        text(cut(head, tw - 98 * U, 13.5f), r.x + 92 * U, r.y + 27 * U, 13.5f, kText);
        text(cut(sub, tw - 98 * U, 12), r.x + 92 * U, r.y + 47 * U, 12, kDim);
        tip(r, t);
    };
    float ok = d.flights ? (float)(d.flights - d.late) / d.flights : 1;
    dial(0, ok, ok > 0.85f ? kGreen : ok > 0.7f ? kYellow : kRed, TextFormat("%d%%", (int)lroundf(ok * 100)), "On time", TextFormat("%d flights today", d.flights),
         TextFormat("%d of today's %d departures left more than 15 minutes late, %.1f minutes on average", d.late, d.flights, d.flights ? d.delayMin / d.flights : 0.0));
    static const char* const cn[3] = {"Jetway stands", "Contact stands", "Remote stands"};
    for (int c = 0; c < 3; c++)
        dial(1 + c, n[c] ? (float)used[c] / n[c] : 0, c == 0 ? kBlue : c == 1 ? kTeal : kPurple, TextFormat("%d/%d", used[c], n[c]), cn[c], "occupied now",
             c == 0 ? "Boarding over a bridge" : c == 1 ? "At the terminal: passengers walk" : "Out on the apron: passengers go by bus");
    bool wait = d.skyHolds > 3 || d.v[L_PEN_DIVERT] > 0;
    dial(4, std::min(1.0f, (d.skyHolds + d.groundWaits) / 20.0f), wait ? kRed : d.groundWaits > 6 ? kYellow : kGreen, std::to_string(d.skyHolds + d.groundWaits), "Waited to park",
         TextFormat("%d in the air", d.skyHolds), TextFormat("%d arrivals waited on the ground for their stand (%.0f minutes), %d more than ten minutes in the air, %d got another stand", d.groundWaits, d.groundWaitMin, d.skyHolds, d.standChanges));
    float y = b.y + th + 14 * U;
    const float half = (b.width - 14 * U) * 0.56f;

    // ---- the lines
    text("Lines in the terminal", b.x, y, 15, kText);
    textR("this hour and the hour before", b.x + half, y + 2 * U, 12, kFaint);
    y += 25 * U;
    std::vector<QueueReport> q;
    sim->queueReports(q);
    const float rh = 46 * U;
    Rectangle la = {b.x, y, half, b.y + b.height - y};
    float off = scrollbar(la, q.size() * (rh + 5 * U), scroll[5]);
    if (q.empty()) text("No desks or checkpoints in the terminal yet.", b.x, y + 6 * U, 13, kFaint);
    clip(la);
    for (size_t i = 0; i < q.size(); i++) {
        const QueueReport& r = q[i];
        int role = roleOf(r.kind);
        bool shortStaff = role >= 0 && sim->hired[role] < sim->staffNeed(role) && r.open < r.positions;
        std::string adv = "Fine";
        Color c = kGreen;
        if (r.inLine > 0 && shortStaff) { adv = "Hire " + say(Sim::staffDef(role).name); c = kRed; }
        else if (r.avgWait > 480 || r.maxWait > 900) { adv = r.kind == SV_SECURITY ? "Build more lanes" : r.kind == SV_PASSPORT ? "Build more booths" : role < 0 ? "Build more machines" : "Build more desks"; c = kRed; }
        else if (r.avgWait > 240 || r.maxWait > 480) { adv = "Long at peak times"; c = kYellow; }
        else if (!r.served && !r.inLine) { adv = "Not used"; c = kFaint; }
        Rectangle k = {la.x, la.y + i * (rh + 5 * U) - off, half - 9 * U, rh};
        box(k, 8, kCard);
        icon(svcIcon(r.kind), k.x + 12 * U, k.y + 12 * U, 22, kBlue);
        text(cut(say(svcName(r.kind)), 130 * U, 13), k.x + 45 * U, k.y + 8 * U, 13, kText);
        text(TextFormat("%d of %d open", r.open, r.positions), k.x + 45 * U, k.y + 26 * U, 11.5f, kDim);
        float mx = k.x + 182 * U, mw = k.width - 182 * U - 178 * U;
        meter({mx, k.y + 12 * U, mw, 9 * U}, r.avgWait / 900, c);
        text(TextFormat("%.0f min on average, %.0f at most", r.avgWait / 60, r.maxWait / 60), mx, k.y + 27 * U, 11.5f, kDim);
        chip(k.x + k.width - 166 * U, k.y + 9 * U, Ico::People, TextFormat("%d waiting", r.inLine), r.inLine > 25 ? kOrange : kTeal, 12);
        text(cut(adv, 160 * U, 12), k.x + k.width - 166 * U, k.y + 27 * U, 12, c);
    }
    unclip();

    // ---- what aircraft waited for
    float x = b.x + half + 14 * U, w = b.width - half - 14 * U, yy = b.y + th + 14 * U;
    text("What aircraft waited for today", x, yy, 15, kText);
    yy += 25 * U;
    auto bar = [&](Ico ic, const std::string& name, double mins, int have, int busy, const std::string& fix) {
        Rectangle k = {x, yy, w, 38 * U};
        box(k, 8, kCard);
        Color c = mins > 20 ? kRed : mins > 5 ? kYellow : kGreen;
        icon(ic, k.x + 11 * U, k.y + 10 * U, 18, kBlue);
        text(name, k.x + 38 * U, k.y + 6 * U, 12.5f, kText);
        text(TextFormat("%d of %d out", busy, have), k.x + 38 * U, k.y + 22 * U, 11, kDim);
        float mx = k.x + 158 * U, mw = w - 158 * U - 70 * U;
        meter({mx, k.y + 10 * U, mw, 8 * U}, (float)(mins / 60), c);
        text(cut(mins > 20 ? fix : mins > 5 ? "Short at peak times" : "Enough", mw, 11), mx, k.y + 22 * U, 11, mins > 5 ? c : kFaint);
        textR(TextFormat("%.0f min", mins), k.x + w - 10 * U, k.y + 12 * U, 13, c);
        yy += 43 * U;
    };
    int drivers = sim->hired[SR_DRIVER], out = sim->staffBusy(SR_DRIVER);
    for (int k = 0; k < V_KINDS; k++) {
        int have = 0, busy = 0;
        for (auto& v : sim->vehicles) if (v.kind == k) { have++; if (v.flight >= 0 || v.state != 0) busy++; }
        bar(vehIcon(k), vehName(k), d.vehWait[k], have, busy, busy < have && out >= drivers ? "Hire drivers" : "Buy more (Vehicles)");
    }
    bar(Ico::Helmet, "Ramp teams", d.teamWait[0], sim->hired[SR_RAMP] / 2, sim->staffBusy(SR_RAMP) / 2, "Hire ramp agents");
    bar(Ico::Broom, "Cleaning teams", d.teamWait[1], sim->hired[SR_CLEANER] / 2, sim->staffBusy(SR_CLEANER) / 2, "Hire cleaners");
    yy += 6 * U;
    std::string adv = "The stands are coping.";
    Color ac = kGreen;
    Ico ai = Ico::Check;
    if (wait) { adv = "Aircraft wait in the air: build stands (remote ones are cheap), or move contracts apart."; ac = kRed; ai = Ico::Warn; }
    else if (d.downgrades > 2) { adv = TextFormat("%d visits on a worse stand than contracted cost %s: build stands of the kind the airlines ask for.", d.downgrades, cash(d.v[L_PEN_STAND]).c_str()); ac = kOrange; ai = Ico::Warn; }
    else if (d.standChanges + d.groundWaits > 6) { adv = "Stands are often still occupied when the next aircraft comes: leave more time between two flights (Times)."; ac = kYellow; ai = Ico::Info; }
    icon(ai, x, yy, 16, ac);
    for (auto& l : wrap(adv, w - 30 * U, 13, 3)) { text(l, x + 24 * U, yy + 1 * U, 13, kText); yy += 19 * U; }
}

// ---------------------------------------------------------------- the operating times

void Office::times(Rectangle b) {
    static const Ico ic[OT_COUNT] = {Ico::Hourglass, Ico::Arrive, Ico::Depart, Ico::Headset, Ico::Lock, Ico::Walk, Ico::Globe};
    const float g = 10 * U, cw = (b.width - g) / 2, h = 112 * U;
    for (int i = 0; i < OT_COUNT; i++) {
        const OpTimeDef& d = Sim::optDef(i);
        Rectangle r = {b.x + (i % 2) * (cw + g), b.y + (i / 2) * (h + g), cw, h};
        box(r, 10, kCard);
        Rectangle q = {r.x + 13 * U, r.y + 14 * U, 40 * U, 40 * U};
        box(q, 9, {30, 54, 92, 255});
        iconIn(ic[i], q, 24, kBlue);
        text(say(d.name), r.x + 66 * U, r.y + 14 * U, 14.5f, kText);
        meter({r.x + 66 * U, r.y + 40 * U, cw - 66 * U - 190 * U, 7 * U}, (float)(sim->opt[i] - d.mn) / std::max(1, d.mx - d.mn), sim->opt[i] == d.def ? kBlue : kYellow);
        Rectangle st = {r.x + cw - 172 * U, r.y + 14 * U, 158 * U, 32 * U};
        if (int k = stepper(st, TextFormat("%d min", sim->opt[i]))) sim->setOpt(i, sim->opt[i] + k * d.step);
        if (sim->opt[i] != d.def && button({st.x + 24 * U, st.y + 36 * U, 110 * U, 18 * U}, TextFormat("normal: %d", d.def), Ico::None, Ghost, "", 11)) sim->setOpt(i, d.def);
        std::vector<std::string> l = wrap(say(d.help), cw - 80 * U, 12, 3);
        for (size_t k = 0; k < l.size(); k++) text(l[k], r.x + 66 * U, r.y + (61 + 15 * k) * U, 12, kDim);
    }
}

// ---------------------------------------------------------------- the aircraft types

void Office::aircraft(Rectangle b) {
    std::vector<const AircraftInfo*> list[4];
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* a = aircraftType(i);
        if (a->kind == 'g') continue;
        bool in = aircraftInService(a, sim->year), ok = in && sim->typeProblem(a, (float)std::min(1000, a->range)).empty();
        if (in) list[0].push_back(a);
        if (ok) list[1].push_back(a);
        if (in && !ok) list[2].push_back(a);
        list[3].push_back(a);
    }
    static const char* const nm[4] = {"In service", "Can come here", "Cannot come here", "All, also historic"};
    float x = b.x;
    for (int k : {1, 2, 0, 3}) {
        std::string s = TextFormat("%s  %d", nm[k], (int)list[k].size());
        float w = textW(s, 12.5f) + 24 * U;
        if (button({x, b.y, w, 26 * U}, s, Ico::None, acShow == k ? On : Plain, "", 12.5f)) { acShow = k; scroll[6] = 0; }
        x += w + 5 * U;
    }
    const float g = 9 * U;
    Rectangle area = {b.x, b.y + 38 * U, b.width, b.height - 38 * U};
    int cols = std::max(2, (int)((area.width + g) / (236 * U + g)));
    float cw = (area.width - 8 * U - (cols - 1) * g) / cols, ph = cw * 0.46f, ch = ph + 98 * U;
    auto& l = list[acShow];
    float off = scrollbar(area, ((int)l.size() + cols - 1) / cols * (ch + g), scroll[6]);
    clip(area);
    for (size_t k = 0; k < l.size(); k++) {
        const AircraftInfo* a = l[k];
        Rectangle r = {area.x + (float)(k % cols) * (cw + g), area.y + (float)(k / cols) * (ch + g) - off, cw, ch};
        if (r.y + ch < area.y || r.y > area.y + area.height) continue;
        bool in = aircraftInService(a, sim->year);
        float d = (float)std::min(1000, a->range);
        std::string prob = in ? sim->typeProblem(a, d) : std::string(TextFormat("NOT IN SERVICE IN %d", sim->year));
        int offers = 0, sign = 0, who = -1;
        for (auto& o : sim->offers) if (!strcmp(o.type, a->id)) { offers++; if (o.active) sign++; if (who < 0 || o.active) who = o.airline; }
        box(r, 10, hot(r) ? kCardHi : kCard);
        planePicture(a, who >= 0 ? Sim::airline(who).livery : (int)k, {r.x + 7 * U, r.y + 7 * U, cw - 14 * U, ph});
        float tx = r.x + 12 * U, w = cw - 24 * U, y = r.y + ph + 14 * U;
        text(cut(aircraftNiceName(a), w - 22 * U, 13.5f), tx, y, 13.5f, kText);
        textR(std::string(1, a->code), tx + w, y, 13.5f, kDim);
        chip(tx, y + 20 * U, Ico::Person, std::to_string(a->seats), kBlue, 12);
        chip(tx + w * 0.25f, y + 20 * U, Ico::Runway, TextFormat("%d m", (int)runwayNeed(a, d)), kBlue, 12);
        chip(tx + w * 0.60f, y + 20 * U, Ico::Globe, TextFormat("%d km", a->range), kBlue, 12);
        tip({tx, y + 16 * U, w, 20 * U}, TextFormat("At most %d seats. Wingspan %.1f m, length %.1f m: needs a stand of %d x %d m. For 1,000 km a runway of %d m", a->seats, a->gspan, a->L, (int)ceilf(standWidthNeed(a)),
                                                   (int)ceilf(standLengthNeed(a)), (int)runwayNeed(a, d)));
        chip(tx, y + 40 * U, Ico::Paper, sign ? TextFormat("%d offers, %d signed", offers, sign) : TextFormat("%d offers", offers), sign ? kGreen : kDim, 12);
        chip(tx, y + 60 * U, prob.empty() ? Ico::Check : Ico::Lock, cut(prob.empty() ? "Can come here" : say(prob), w - 18 * U, 12), prob.empty() ? kGreen : kOrange, 12);
        if (!prob.empty()) tip({tx, y + 56 * U, w, 20 * U}, say(prob));
    }
    unclip();
}

// ---------------------------------------------------------------- the rules

void Office::rules(Rectangle b) {
    int n = 0;
    const char* const* lines = simRules(n);
    const float px = 12.5f, lh = 17 * U;
    int cols = b.width > 1000 * U ? 2 : 1;
    const float cw = (b.width - (cols - 1) * 14 * U - 8 * U) / cols;
    // every heading with its lines is a card; a card goes into the shorter column
    struct Card { std::string head; std::vector<std::string> l; float h; };
    static std::vector<Card> cards;
    static float forW = -1;
    if (forW != cw) {
        forW = cw;
        cards.clear();
        for (int i = 0; i < n; i++) {
            if (lines[i][0] == '#') { cards.push_back({say(lines[i] + 2), {}, 0}); continue; }
            if (cards.empty()) cards.push_back({"", {}, 0});
            std::string one = lines[i];   // the lines that go on (they start with a space) belong to it
            // (but a point of a list - "  A  IT HAS ...", "  REMOTE   OUT ON ..." - is a line of its own)
            auto point = [](const char* c) { while (*c == ' ') c++; const char* d = strstr(c, "  "); return d && d - c < 14; };
            while (i + 1 < n && lines[i + 1][0] == ' ' && !point(lines[i + 1])) { const char* c = lines[++i]; while (*c == ' ') c++; one += std::string(" ") + c; }
            for (auto& s : wrap(say(one), cw - 40 * U, px)) cards.back().l.push_back(s);
            cards.back().l.push_back("\n");
        }
        for (auto& c : cards) { c.h = 46 * U; for (auto& s : c.l) c.h += s == "\n" ? 5 * U : lh; }
    }
    float tall[2] = {0, 0};
    for (auto& c : cards) { int k = cols == 2 && tall[1] < tall[0]; tall[k] += c.h + 10 * U; }
    float off = scrollbar(b, std::max(tall[0], tall[1]), scroll[7]);
    clip(b);
    float y[2] = {b.y - off, b.y - off};
    for (auto& c : cards) {
        int k = cols == 2 && y[1] < y[0];
        Rectangle r = {b.x + k * (cw + 14 * U), y[k], cw, c.h};
        if (r.y + r.height > b.y && r.y < b.y + b.height) {
            box(r, 10, kCard);
            icon(Ico::Book, r.x + 14 * U, r.y + 12 * U, 17, kBlue);
            text(c.head, r.x + 40 * U, r.y + 13 * U, 14.5f, kText);
            float yy = r.y + 38 * U;
            for (auto& s : c.l) {
                if (s == "\n") { yy += 5 * U; continue; }
                text(s, r.x + 20 * U, yy, px, kDim);
                yy += lh;
            }
        }
        y[k] += c.h + 10 * U;
    }
    unclip();
}
