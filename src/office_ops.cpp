// office_ops.cpp - the frame of the offices, and the pages about who flies here: contracts, airlines
// and hubs, private aircraft (office.h).
#include "office.h"
#include "aircraft3d.h"
#include "economy.h"
#include "gfx.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace gfx;

namespace {

struct TabDef { int id; Ico icon; const char* name; const char* note; };
const TabDef kOps[] = {
    {OP_CONTRACTS, Ico::Paper, "Contracts", "1  CONTRACTS"}, {OP_AIRLINES, Ico::Heart, "Airlines", "2  AIRLINES"}, {OP_PRIVATE, Ico::Star, "Private jets", "3  PRIVATE"},
    {OP_PASSENGERS, Ico::Smile, "Passengers", "P  PASSENGERS"},
    {OP_SCHEDULE, Ico::Calendar, "Schedule", "4  SCHEDULE"}, {OP_FLEET, Ico::Bus, "Vehicles", "5  FLEET"}, {OP_RUNWAYS, Ico::Runway, "Runways", "6  RUNWAYS"},
    {OP_RESULTS, Ico::Chart, "Performance", "7  PERFORMANCE"}, {OP_AIRCRAFT, Ico::Plane, "Aircraft", "8  AIRCRAFT"}, {OP_TIMES, Ico::Clock, "Times", "9  TIMES"},
    {OP_RULES, Ico::Book, "Rules", "0  RULES"},
};
const TabDef kFin[] = {
    {FI_PROFIT, Ico::Chart, "Income", "1  PROFIT AND LOSS"}, {FI_AIRLINES, Ico::Plane, "Airlines", "2  AIRLINES AND FEES"}, {FI_FUEL, Ico::Drop, "Fuel", "3  FUEL"},
    {FI_CASH, Ico::Cash, "Cash flow", "4  CASH FLOW"}, {FI_BANK, Ico::Bank, "Fees, bank", "5  FEES AND BANK"},
};

Color relColour(float v) { return v < kRelRefuse ? kRed : v < 40 ? kOrange : v < 60 ? kYellow : v < kHubRelation ? Color{150, 214, 92, 255} : kGreen; }

Ico standIcon(int cls) { return cls == SC_JETWAY ? Ico::Jetway : cls == SC_REMOTE ? Ico::Bus : Ico::Walk; }
const char* standWord(int cls) { return cls == SC_JETWAY ? "Jetway" : cls == SC_REMOTE ? "Remote" : "Contact"; }

std::string hm(double t) { return Sim::hhmm(t); }

}  // namespace

const std::vector<int>& Office::order(int page) {
    static std::vector<int> o[4];
    if (o[1].empty()) {
        for (auto& t : kOps) o[1].push_back(t.id);
        for (auto& t : kFin) o[2].push_back(t.id);
        o[3] = {0};
    }
    return o[std::max(0, std::min(page, 3))];
}
const char* Office::tabName(int page, int tab) {
    for (auto& t : kOps) if (page == 1 && t.id == tab) return t.name;
    for (auto& t : kFin) if (page == 2 && t.id == tab) return t.name;
    return "";
}

int Office::tabIcon(int page, int tab) {
    for (auto& t : kOps) if (page == 1 && t.id == tab) return (int)t.icon;
    for (auto& t : kFin) if (page == 2 && t.id == tab) return (int)t.icon;
    return 0;
}

void Office::did(const std::string& s) { msg = s; msgAt = GetTime(); }

// ---------------------------------------------------------------- the frame: the tabs at the left

void Office::draw(Sim& s, const Airport& a, Rectangle area, Vector2 mouse, bool rail) {
    sim = &s;
    ap = &a;
    page = std::max(1, std::min(page, 3));
    begin(mouse);
    DrawRectangleRec(area, kPage);
    Rectangle body = {area.x + 14 * U, area.y + 12 * U, area.width - 28 * U, area.height - 24 * U};
    const TabDef* tabs = page == 1 ? kOps : kFin;
    const int n = page == 1 ? (int)(sizeof kOps / sizeof kOps[0]) : page == 2 ? (int)(sizeof kFin / sizeof kFin[0]) : 0;
    if (rail && n) {
        const float w = 132 * U, h = 36 * U;
        float y = body.y;
        for (int i = 0; i < n; i++) {
            Rectangle r = {area.x + 10 * U, y, w, h};
            bool on = tab[page] == tabs[i].id, hov = hot(r);
            if (on || hov) box(r, 8, on ? Color{38, 66, 112, 255} : kCard);
            if (on) box({r.x, r.y + 8 * U, 3 * U, h - 16 * U}, 1.5f, kBlue);
            icon(tabs[i].icon, r.x + 12 * U, r.y + 9 * U, 18, on ? kBlue : hov ? kText : kDim);
            text(tabs[i].name, r.x + 38 * U, r.y + 11.5f * U, 13, on ? kText : hov ? kText : kDim);
            uiNote(tabs[i].note, r);
            const char key = tabs[i].note[0];
            if (tapped(r) || IsKeyPressed(key == '0' ? KEY_ZERO : key == 'P' ? KEY_P : KEY_ONE + (key - '1'))) tab[page] = tabs[i].id;
            if (page == 1) {   // what waits for an answer
                int k = 0;
                if (tabs[i].id == OP_PRIVATE) k = (int)sim->gaRequests.size();
                if (tabs[i].id == OP_CONTRACTS) k = sim->asking();
                if (tabs[i].id == OP_AIRLINES) for (int q : sim->hub) if (q == HUB_OFFERED) k++;
                if (k) { DrawCircleV({r.x + w - 13 * U, r.y + h / 2}, 8.5f * U, kRed); textC(std::to_string(k), {r.x + w - 22 * U, r.y, 18 * U, h}, 11, WHITE); }
            }
            y += h + 3 * U;
        }
        body.x += w + 10 * U;
        body.width -= w + 10 * U;
    }
    switch (page == 1 ? tab[1] : page == 2 ? 100 + tab[2] : 200) {
        case OP_CONTRACTS: contracts(body); break;
        case OP_AIRLINES: airlines(body); break;
        case OP_PRIVATE: privates(body); break;
        case OP_SCHEDULE: schedule(body); break;
        case OP_FLEET: fleet(body); break;
        case OP_RUNWAYS: runways(body); break;
        case OP_RESULTS: results(body); break;
        case OP_TIMES: times(body); break;
        case OP_AIRCRAFT: aircraft(body); break;
        case OP_RULES: rules(body); break;
        case OP_PASSENGERS: passengers(body); break;
        case 100 + FI_PROFIT: profit(body); break;
        case 100 + FI_AIRLINES: accounts(body); break;
        case 100 + FI_FUEL: fuel(body); break;
        case 100 + FI_CASH: cashflow(body); break;
        case 100 + FI_BANK: bank(body); break;
        default: staff(body); break;
    }
    // what the last click did, for a while at the foot of the page
    double age = GetTime() - msgAt;
    if (!msg.empty() && age < 7) {
        std::string m = cut(say(msg), area.width * 0.7f, 13);
        float w = textW(m, 13) + 46 * U;
        Rectangle r = {area.x + (area.width - w) / 2, area.y + area.height - 46 * U, w, 32 * U};
        unsigned char al = (unsigned char)(age > 6 ? 255 * (7 - age) : 255);
        box({r.x + 2 * U, r.y + 3 * U, r.width, r.height}, 9, {0, 0, 0, (unsigned char)(al / 3)});
        box(r, 9, {244, 247, 252, al});
        icon(Ico::Info, r.x + 11 * U, r.y + 7 * U, 18, {50, 110, 210, al});
        text(m, r.x + 35 * U, r.y + 9.5f * U, 13, {26, 36, 58, al});
    }
    end();
}

// ---------------------------------------------------------------- contracts

void Office::makeList() {
    // worked out again when a filter or the contracts change, and now and then
    unsigned key = (unsigned)(show + 4 * kind + 20 * size + 120 * order_ + 600 * (airline + 1)) * 2654435761u + sim->marketNo * 40503u;
    for (size_t i = 0; i < sim->offers.size(); i++) if (sim->offers[i].active) key = key * 31 + (unsigned)i + (unsigned)sim->offers[i].shift + 1009u * (unsigned)(sim->offers[i].perDay + 20 * sim->offers[i].ask);
    if (key == listKey && GetTime() - listAt < 12) return;
    listKey = key;
    listAt = GetTime();
    list.clear();
    best = sim->bestOffer();
    rush = sim->busiestHour(-1, &rushAt);
    rushRoom = sim->hourlyCapacity();
    std::vector<double> v(sim->offers.size(), 0);
    for (int i = 0; i < (int)sim->offers.size(); i++) {
        const Offer& o = sim->offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        if (!ac || (airline >= 0 && o.airline != airline) || (!o.open && !o.active)) continue;
        if (kind == 1 && (o.night || o.hubOnly)) continue;
        if (kind == 2 && !o.night) continue;
        if (kind == 3 && !o.hubOnly) continue;
        char c = ac->code;
        if ((size == 1 && c > 'B') || (size == 2 && c != 'C') || (size == 3 && c != 'D' && c != 'E') || (size == 4 && c != 'F')) continue;
        if (show == 1 && !o.active) continue;
        if (show == 0 && (o.active || !sim->offerProblem(i).empty())) continue;
        list.push_back(i);
        int conf = 0;
        if (!o.active) sim->offerProblem(i, &conf);
        double inc = sim->offerIncome(i) * (o.perDay - conf) * (conf ? 0.6 : 1);   // (those that find a stand for every flight first)
        v[i] = order_ == 3 ? o.changed * 100 + std::min(99.0, inc * 1e-4) : order_ == 0 ? inc : order_ == 1 ? sim->relations[o.airline].v * 1e7 + inc : ac->seats * 1e7 + inc;
        if (show == 2 && !sim->offerProblem(i).empty()) v[i] -= 1e12;   // what cannot come, at the end
        if (o.active && o.ask) v[i] += 1e13;                            // who waits for an answer, first
    }
    std::stable_sort(list.begin(), list.end(), [&](int x, int y) { return v[x] > v[y]; });
}

void Office::offerCard(int i, Rectangle r) {
    const Offer& o = sim->offers[i];
    const AircraftInfo* ac = aircraftById(o.type);
    int conf = 0, down = 0;
    std::string prob = sim->offerProblem(i, &conf, &down);
    bool over = hot(r);
    box(r, 10, over ? kCardHi : kCard);
    if (o.active) frame(r, 10, 2, kGreen);
    const float ph = r.height - 106 * U;
    Rectangle pic = {r.x + 7 * U, r.y + 7 * U, r.width - 14 * U, ph};
    planePicture(ac, Sim::airline(o.airline).livery, pic);
    if (!prob.empty() && !o.active) DrawRectangleRec(pic, {10, 15, 28, 130});
    // what it brings a day
    double perDay = sim->offerIncome(i) * o.perDay;
    std::string money = cash(perDay, true) + " / day";
    float mw = textW(money, 13) + 14 * U;
    box({pic.x + 5 * U, pic.y + 5 * U, mw, 20 * U}, 6, {10, 18, 30, 215});
    text(money, pic.x + 12 * U, pic.y + 8.5f * U, 13, kGreen);
    // a moon for a night stop, a crown for a hub route, a globe when it goes abroad
    float bx = pic.x + pic.width - 5 * U;
    auto badge = [&](Ico ic, Color c, const char* t) {
        bx -= 22 * U;
        Rectangle q = {bx, pic.y + 5 * U, 20 * U, 20 * U};
        box(q, 6, {10, 18, 30, 215});
        iconIn(ic, q, 13, c);
        tip(q, t);
    };
    if (o.intl) badge(Ico::Globe, kTeal, "International: needs a gate in an international zone");
    if (o.night) badge(Ico::Moon, kYellow, "Night stop: the aircraft sleeps here and pays for the parking");
    if (!o.active && prob.empty()) {
        int h = sim->busiestHour(i);
        if (h > rushRoom && h > rush) badge(Ico::Hourglass, kOrange, TextFormat("Rush hour: with it %d landings and take-offs fall into one hour, and the runways take about %d. Flights will wait", h, rushRoom));
    }
    if (o.hubOnly) badge(Ico::Crown, kPurple, "A hub route: only while this airport is the airline's hub");
    logo(o.airline, pic.x + 6 * U, pic.y + pic.height - 34 * U, 28);
    if (o.trend && sim->now - o.changed < 8 * 3600) {   // what is new about it
        const char* s = o.trend == 2 ? "New" : o.trend > 0 ? "More flights" : "Fewer flights";
        Color c = o.trend == 2 ? kGreen : o.trend > 0 ? kTeal : kOrange;
        float w2 = textW(s, 11.5f) + 27 * U;
        Rectangle q = {pic.x + pic.width - w2 - 5 * U, pic.y + pic.height - 25 * U, w2, 20 * U};
        box(q, 6, {10, 18, 30, 225});
        icon(o.trend == 2 ? Ico::Star : o.trend > 0 ? Ico::Up : Ico::Down, q.x + 6 * U, q.y + 4 * U, 12, c);
        text(s, q.x + 21 * U, q.y + 4 * U, 11.5f, c);
        tip(q, TextFormat("%s at %s", o.trend == 2 ? "The airline put this on the table" : o.active ? "The contract was changed" : "The airline changed its offer", hm(o.changed).c_str()));
    }

    float x = r.x + 11 * U, y = pic.y + ph + 7 * U, w = r.width - 22 * U;
    std::string rel = TextFormat("%d %%", (int)sim->relations[o.airline].v);
    float rw = textW(rel, 12) + 18 * U;
    std::string who = title(Sim::airline(o.airline).name);
    text(who, x, y, 13, kText);
    text(cut(aircraftNiceName(ac), w - rw - 12 * U - textW(who, 13), 12), x + textW(who, 13) + 8 * U, y + 1 * U, 12, kDim);
    icon(Ico::Heart, r.x + r.width - 11 * U - rw, y + 0.5f * U, 13, relColour(sim->relations[o.airline].v));
    text(rel, r.x + r.width - 11 * U - rw + 17 * U, y + 1 * U, 12, kDim);
    y += 18 * U;
    icon(Ico::Pin, x, y, 12, kBlue);
    text(cut(title(o.dest) + TextFormat("  %d km", o.distKm), w - 16 * U, 12), x + 16 * U, y, 12, kDim);
    y += 18 * U;
    // four figures: flights a day, passengers, the time on the stand, the stand it asks for
    struct Fig { Ico i; std::string s; std::string t; };
    int a0 = ((o.firstMin + o.shift) % 1440 + 1440) % 1440, a1 = ((o.lastMin + o.shift) % 1440 + 1440) % 1440;
    std::string slots = o.perDay > 1 ? TextFormat("%d flights a day, arriving from %02d:%02d to %02d:%02d", o.perDay, a0 / 60, a0 % 60, a1 / 60, a1 % 60)
                                     : TextFormat("One flight a day, arriving at %02d:%02d", a0 / 60, a0 % 60);
    const Fig fig[4] = {
        {Ico::Arrive, o.perDay > 1 ? TextFormat("%dx", o.perDay) : TextFormat("%02d:%02d", a0 / 60, a0 % 60), slots},
        {Ico::Person, TextFormat("%d", sim->offerPax(i)), TextFormat("About %d passengers each way (%s)", sim->offerPax(i), say(cabinName(o.cabin)).c_str())},
        {o.night ? Ico::Moon : Ico::Clock, o.stayMin >= 120 ? TextFormat("%d h", (int)lroundf(o.stayMin / 60.0f)) : TextFormat("%d min", o.stayMin), "The time it stays on the stand"},
        {standIcon(o.want), standWord(o.want), say(std::string("IT ASKS FOR A ") + standClassName(o.want) + " STAND AND PAYS FOR THAT. A WORSE ONE COSTS A COMPENSATION")},
    };
    for (int k = 0; k < 4; k++) {
        float fx = x + w * (float)(k == 0 ? 0 : k == 1 ? 0.22f : k == 2 ? 0.42f : 0.68f);
        chip(fx, y, fig[k].i, fig[k].s, k == 3 && down > 0 ? kOrange : kBlue, 12);
        tip({fx, y - 3 * U, w * 0.22f, 19 * U}, fig[k].t);
    }
    y += 21 * U;
    Rectangle rb = {x, r.y + r.height - 33 * U, w, 26 * U};
    const std::string note = TextFormat("OFFER %d", i);
    if (o.active && o.ask) {   // it would like to fly more often
        Rectangle yes = {rb.x, rb.y, rb.width - 35 * U, rb.height}, no = {rb.x + rb.width - 30 * U, rb.y, 30 * U, rb.height};
        if (button(yes, TextFormat("Asks for %dx (now %dx)", o.ask, o.perDay), Ico::Up, Good, "MORE FLIGHTS " + std::to_string(i))) { did(sim->answerAsk(i, true)); listAt = -1; }
        tip(yes, TextFormat("The airline is content and would like %d flights a day instead of %d: about %s more a day. It waits for an answer until %s", o.ask, o.perDay, cash(sim->offerIncome(i) * (o.ask - o.perDay)).c_str(), hm(o.askUntil).c_str()));
        if (button(no, "", Ico::Cross, Plain, "NO MORE FLIGHTS " + std::to_string(i))) { did(sim->answerAsk(i, false)); listAt = -1; }
        tip(no, "It stays as it is");
        frame(r, 10, 2, kYellow);
    } else if (o.active) {
        Rectangle re = {rb.x + rb.width - 30 * U, rb.y, 30 * U, rb.height}, rm = {rb.x, rb.y, rb.width - 98 * U, rb.height};
        Rectangle s0 = {rm.x + rm.width + 5 * U, rb.y, 26 * U, rb.height}, s1 = {s0.x + 29 * U, rb.y, 26 * U, rb.height};
        if (button(s0, "", Ico::Left, Plain, "EARLIER " + std::to_string(i))) { sim->shiftOffer(i, -15); listAt = -1; }
        if (button(s1, "", Ico::Right, Plain, "LATER " + std::to_string(i))) { sim->shiftOffer(i, 15); listAt = -1; }
        std::string st = o.shift ? TextFormat("All its slots are moved by %+d minutes", o.shift) : "Moves all its slots by 15 minutes";
        tip(s0, st + " (earlier)");
        tip(s1, st + " (later)");
        box(rm, 7, {28, 70, 56, 255});
        std::string s = conf > 0 ? TextFormat("%d of %d: no stand", conf, o.perDay) : !prob.empty() ? "Cannot come" : down > 0 ? TextFormat("%d on a worse stand", down) : "Signed";
        Color sc = conf > 0 || !prob.empty() ? kRed : down > 0 ? kOrange : kGreen;
        float tw = textW(s, 12.5f) + 18 * U;
        icon(conf > 0 || !prob.empty() ? Ico::Warn : Ico::Check, rm.x + (rm.width - tw) / 2, rm.y + 6 * U, 14, sc);
        text(s, rm.x + (rm.width - tw) / 2 + 18 * U, rm.y + 7 * U, 12.5f, sc);
        if (!prob.empty()) tip(rm, say(prob));
        gfx::note(note, rm);
        if (button(re, "", Ico::Trash, Plain, "END " + std::to_string(i))) { sim->setOffer(i, false); listAt = -1; did(std::string("THE CONTRACT WITH ") + Sim::airline(o.airline).name + " ENDS"); }
        tip(re, o.visits > 0 ? "End the contract (the airline will not like it)" : "End the contract");
    } else if (prob.empty()) {
        std::string s = conf > 0 ? TextFormat("Sign (%d of %d without a stand)", conf, o.perDay) : down > 0 ? TextFormat("Sign (%d on a worse stand)", down) : "Sign";
        if (button(rb, s, Ico::Check, conf > 0 || down > 0 ? Primary : Good, note)) {
            sim->setOffer(i, true);
            listAt = -1;
            did(std::string("SIGNED: ") + Sim::airline(o.airline).name + " TO " + o.dest + TextFormat(", %d FLIGHTS A DAY", o.perDay));
        }
    } else {
        icon(Ico::Lock, x, rb.y + 5 * U, 15, kOrange);
        text(cut(say(prob), w - 20 * U, 11.5f), x + 20 * U, rb.y + 7 * U, 11.5f, kDim);
        tip(rb, say(prob));
    }
    if (over && !o.active && prob.empty())
        tip({pic.x, pic.y + 26 * U, pic.width, pic.height - 60 * U}, say(TextFormat("%s NEEDS A RUNWAY OF %d M, A STAND OF %d x %d M AND TAXI PATHS OF %d M", ac->id, (int)runwayNeed(ac, (float)o.distKm),
                                                                                    (int)ceilf(standWidthNeed(ac)), (int)ceilf(standLengthNeed(ac)), (int)taxiWidthNeed(ac->code))));
}

void Office::contracts(Rectangle b) {
    makeList();
    // ---- how it stands, and the quick way
    int act = 0, perDay = 0, stands = 0;
    double income = 0;
    for (size_t i = 0; i < sim->offers.size(); i++)
        if (sim->offers[i].active) { act++; perDay += sim->offers[i].perDay; income += sim->offers[i].perDay * sim->offerIncome((int)i); }
    for (auto& s : ap->stands) if (s.use == 0) stands++;
    int used = sim->plannedStands();
    const float th = 50 * U, g = 9 * U;
    const float tw = (b.width - 2 * std::min(200 * U, b.width * 0.15f) - 6 * g) / 5;
    tile({b.x, b.y, tw, th}, Ico::Paper, kBlue, std::to_string(act), "Contracts");
    tile({b.x + (tw + g), b.y, tw, th}, Ico::Plane, kTeal, std::to_string(perDay), "Flights a day");
    tile({b.x + 2 * (tw + g), b.y, tw, th}, Ico::Coins, kYellow, cash(income), "Income a day");
    tile({b.x + 3 * (tw + g), b.y, tw, th}, Ico::Gate, used < stands ? kOrange : kGreen, TextFormat("%d / %d", used, stands), "Stands with flights");
    tip({b.x + 3 * (tw + g), b.y, tw, th}, used < stands ? "Some stands have no flights in the day's plan: there is room for more contracts (or they have no taxi path)" : "Every stand has flights");
    {
        Rectangle r = {b.x + 4 * (tw + g), b.y, tw, th};
        tile(r, Ico::Runway, rush > rushRoom ? kRed : rush > rushRoom * 0.85f ? kOrange : kGreen, TextFormat("%d / %d", rush, rushRoom), "Busiest hour");
        tip(r, TextFormat("From %02d:%02d on %d landings and take-offs are planned within an hour. The runways take about %d%s", rushAt / 60, rushAt % 60, rush, rushRoom,
                          rush > rushRoom ? ": aircraft wait in the air, and some fly to another airport. Move contracts to a quieter hour, or build another runway" : "."));
    }
    float qx = b.x + 5 * (tw + g), qw = (b.x + b.width - qx - g) / 2;
    Rectangle q1 = {qx, b.y, qw, th}, q2 = {qx + qw + g, b.y, qw, th};
    if (best.offer >= 0) {
        const Offer& o = sim->offers[best.offer];
        if (button(q1, "Sign the best", Ico::Wand, Good, "SIGN THE BEST OFFER", 14)) { did(sim->signBest(1)); listAt = -1; }
        tip(q1, "One click: " + title(Sim::airline(o.airline).name) + " to " + title(o.dest) + ", " + cash(sim->offerIncome(best.offer) * o.perDay) + " a day - the one that pays best of those that find room on the stands and the runway" + (best.shift ? TextFormat(", with its slots moved by %+d minutes", best.shift) : ""));
        if (button(q2, "Fill free stands", Ico::Star, Primary, "FILL THE STANDS", 14)) { did(sim->signBest(8)); listAt = -1; }
        tip(q2, "Signs up to eight of the best offers, one after the other, as long as they find stands");
    } else {
        box({qx, b.y, 2 * qw + g, th}, 9, kCard);
        icon(Ico::Check, qx + 14 * U, b.y + 15 * U, 20, kGreen);
        bool runway = rush >= rushRoom;
        text(runway ? "The runway is full." : "The stands are full.", qx + 44 * U, b.y + 10 * U, 13, kText);
        text(runway ? "One more runway would take more flights." : "Build more of them for more flights.", qx + 44 * U, b.y + 27 * U, 12, kDim);
    }
    // ---- what to show
    float y = b.y + th + 11 * U, x = b.x, h = 26 * U;
    auto seg = [&](const char* s, Ico ic, bool on, const std::string& t = "") {
        float w = (ic == Ico::None ? 0 : 19 * U) + (s[0] ? textW(s, 12.5f) + 18 * U : 9 * U);
        Rectangle r = {x, y, w, h};
        bool p = button(r, s, ic, on ? On : Plain, "", 12.5f);
        tip(r, t);
        x += w + 4 * U;
        return p;
    };
    if (seg("Can sign", Ico::Check, show == 0)) { show = 0; scroll[0] = 0; }
    if (seg("Signed", Ico::Paper, show == 1)) { show = 1; scroll[0] = 0; }
    if (seg("All", Ico::List, show == 2, "Also what cannot come here, with the reason")) { show = 2; scroll[0] = 0; }
    x += 12 * U;
    if (seg("", Ico::Plane, kind == 0, "Every kind of contract")) { kind = 0; scroll[0] = 0; }
    if (seg("", Ico::Sun, kind == 1, "Flights by day")) { kind = 1; scroll[0] = 0; }
    if (seg("", Ico::Moon, kind == 2, "Night stops: the aircraft stays overnight and pays for it")) { kind = 2; scroll[0] = 0; }
    if (seg("", Ico::Crown, kind == 3, "Hub routes: offered by an airline that has its hub here")) { kind = 3; scroll[0] = 0; }
    x += 12 * U;
    static const char* const sz[5] = {"Any size", "Small", "Medium", "Large", "Giant"};
    static const char* const st[5] = {"", "Code A and B: propellers and small jets", "Code C: A320, 737 ...", "Code D and E: A330, 787, 777 ...", "Code F: A380, 747-8"};
    for (int k = 0; k < 5; k++) if (seg(sz[k], Ico::None, size == k, st[k])) { size = k; scroll[0] = 0; }
    x += 12 * U;
    if (x + 4 * 32 * U + 130 * U > b.x + b.width) { x = b.x; y += h + 5 * U; }   // a narrow window: a second row
    if (seg("", Ico::Coins, order_ == 0, "What pays best comes first")) { order_ = 0; scroll[0] = 0; }
    if (seg("", Ico::Heart, order_ == 1, "The airlines that like this airport best come first")) { order_ = 1; scroll[0] = 0; }
    if (seg("", Ico::Seat, order_ == 2, "The biggest aircraft come first")) { order_ = 2; scroll[0] = 0; }
    if (seg("", Ico::Clock, order_ == 3, "The latest changes come first: new routes, more or fewer flights")) { order_ = 3; scroll[0] = 0; }
    if (airline >= 0) {
        x += 12 * U;
        logo(airline, x, y, 26);
        x += 30 * U;
        if (seg(title(Sim::airline(airline).name).c_str(), Ico::Cross, true, "Show every airline again")) { airline = -1; scroll[0] = 0; }
    }
    {   // the year: which types are flying
        Rectangle r = {b.x + b.width - 122 * U, y, 122 * U, h};
        if (int d = stepper(r, std::to_string(sim->year))) { sim->setYear(sim->year + d); listAt = -1; }
        tip({r.x + h, r.y, r.width - 2 * h, h}, "The year: it decides which aircraft types are in service");
    }
    // ---- what the airlines have changed lately
    if (!sim->market.empty() || sim->asking()) { newsStrip({b.x, y + h + 8 * U, b.width, 26 * U}); y += 33 * U; }
    // ---- the cards
    Rectangle area = {b.x, y + h + 10 * U, b.width, b.y + b.height - y - h - 10 * U};
    int cols = std::max(2, (int)((area.width + g) / (262 * U + g)));
    float cw = (area.width - 8 * U - (cols - 1) * g) / cols, ch = std::min(232 * U, 106 * U + cw * 0.46f);
    int rows = ((int)list.size() + cols - 1) / cols;
    float off = scrollbar(area, rows * (ch + g), scroll[0]);
    if (list.empty()) {
        textC(show == 1 ? "No contract signed yet." : "No offer like that fits this airport.", {area.x, area.y + 40 * U, area.width, 30 * U}, 16, kDim);
        if (show == 0) textC("Look at \"All\": every card says what is missing.", {area.x, area.y + 66 * U, area.width, 24 * U}, 13, kFaint);
    }
    clip(area);
    for (int k = (int)(off / (ch + g)) * cols; k < (int)list.size(); k++) {
        Rectangle r = {area.x + (k % cols) * (cw + g), area.y + (k / cols) * (ch + g) - off, cw, ch};
        if (r.y > area.y + area.height) break;
        offerCard(list[k], r);
    }
    unclip();
}

void Office::newsStrip(Rectangle r) {
    box(r, 8, kPanel);
    float x = r.x + 6 * U;
    const float right = r.x + r.width - 6 * U;
    if (int n = sim->asking()) {   // first of all who waits for an answer
        std::string s = n == 1 ? "1 airline asks for more flights" : TextFormat("%d airlines ask for more flights", n);
        Rectangle q = {x, r.y + 2 * U, textW(s, 12.5f) + 40 * U, r.height - 4 * U};
        if (button(q, s, Ico::Up, Good, "WHO ASKS", 12.5f)) { show = 1; kind = size = order_ = 0; airline = -1; scroll[0] = 0; }
        x += q.width + 10 * U;
    }
    for (int i = (int)sim->market.size() - 1; i >= 0; i--) {
        const MarketEvent& e = sim->market[i];
        if (e.kind == MK_ASK) continue;
        int min = (int)((sim->now - e.t) / 60);
        std::string s = say(e.text), ago = min < 60 ? TextFormat("%d min", std::max(1, min)) : TextFormat("%d h", min / 60);
        float tw = std::min(textW(s, 12), 330 * U), w = 42 * U + tw + textW(ago, 11) + 14 * U;
        if (x + w > right) break;
        Rectangle q = {x, r.y, w, r.height};
        bool hov = hot(q);
        logo(e.airline, x + 2 * U, r.y + 4 * U, 18);
        Color c = e.kind == MK_NEW ? kGreen : e.kind == MK_MORE ? kTeal : e.kind == MK_GONE ? kFaint : kOrange;
        icon(e.kind == MK_NEW ? Ico::Star : e.kind == MK_MORE ? Ico::Up : e.kind == MK_GONE ? Ico::Minus : Ico::Down, x + 24 * U, r.y + 7 * U, 12, c);
        text(cut(s, tw, 12), x + 40 * U, r.y + 7 * U, 12, hov ? kText : kDim);
        text(ago, x + 46 * U + tw, r.y + 8 * U, 11, kFaint);
        tip(q, s + ". Click: what this airline offers");
        if (tapped(q)) { airline = e.airline; show = e.kind == MK_CUT ? 1 : 2; kind = size = 0; order_ = 3; scroll[0] = 0; }
        x += w + 8 * U;
    }
}

// ---------------------------------------------------------------- airlines, relations, hubs

void Office::airlines(Rectangle b) {
    std::vector<int> act(kAirlineCount, 0), can(kAirlineCount, 0);
    for (size_t i = 0; i < sim->offers.size(); i++) {
        const Offer& o = sim->offers[i];
        if (o.active) act[o.airline]++;
        else if (sim->offerProblem((int)i).empty()) can[o.airline]++;
    }
    int count[CR_KINDS + 2] = {kAirlineCount};
    std::vector<int> ord;
    for (int a = 0; a < kAirlineCount; a++) {
        int k = Sim::airline(a).kind;
        bool mine = act[a] || sim->hub[a];
        count[1] += mine;
        count[2 + k]++;
        if (who == 0 || (who == 1 && mine) || who == k + 2) ord.push_back(a);
    }
    auto rank = [&](int a) { return (sim->hub[a] == HUB_OFFERED ? 4000.0f : sim->hub[a] == HUB_SIGNED ? 2000.0f : act[a] ? 1000.0f : 0.0f) + sim->relations[a].v; };
    std::stable_sort(ord.begin(), ord.end(), [&](int p, int q) { return rank(p) > rank(q); });
    if (picked < 0) picked = ord.empty() ? 0 : ord[0];
    const float dw = 330 * U, g = 9 * U;
    Rectangle left = {b.x, b.y, b.width - dw - 12 * U, b.height}, right = {b.x + b.width - dw, b.y, dw, b.height};

    {   // which of them
        static const char* const nm[CR_KINDS + 2] = {"All", "Fly here", "Full service", "Low-cost", "Regional", "Long-haul", "Leisure"};
        static const Ico ic[CR_KINDS + 2] = {Ico::Plane, Ico::Paper, Ico::Crown, Ico::Coins, Ico::Pin, Ico::Globe, Ico::Sun};
        float x = left.x;
        for (int k = 0; k < CR_KINDS + 2; k++) {
            std::string s = std::string(nm[k]) + TextFormat("  %d", count[k]);
            Rectangle r = {x, left.y, textW(s, 12.5f) + 37 * U, 26 * U};
            if (button(r, s, ic[k], who == k ? On : Plain, TextFormat("AIRLINES %d", k), 12.5f)) { who = k; scroll[1] = 0; }
            x += r.width + 5 * U;
        }
        left.y += 35 * U;
        left.height -= 35 * U;
    }
    const int shown = (int)ord.size();
    if (!shown) textC("No airline flies here yet: sign a contract.", {left.x, left.y + 40 * U, left.width, 30 * U}, 15, kDim);
    int cols = std::max(2, (int)((left.width + g) / (230 * U + g)));
    float cw = (left.width - 8 * U - (cols - 1) * g) / cols, ch = 84 * U;
    float off = scrollbar(left, (shown + cols - 1) / cols * (ch + g), scroll[1]);
    clip(left);
    for (int k = 0; k < shown; k++) {
        int a = ord[k];
        Rectangle r = {left.x + (k % cols) * (cw + g), left.y + (k / cols) * (ch + g) - off, cw, ch};
        if (r.y + ch < left.y || r.y > left.y + left.height) continue;
        bool on = a == picked;
        const Relation& rl = sim->relations[a];
        box(r, 10, on ? Color{38, 66, 112, 255} : hot(r) ? kCardHi : kCard);
        if (on) frame(r, 10, 1.5f, kBlue);
        logo(a, r.x + 9 * U, r.y + 9 * U, 38);
        text(cut(title(Sim::airline(a).name), cw - 82 * U, 13.5f), r.x + 56 * U, r.y + 11 * U, 13.5f, kText);
        text(say(carrierName(Sim::airline(a).kind)), r.x + 56 * U, r.y + 29 * U, 11.5f, kDim);
        if (sim->hub[a]) icon(Ico::Crown, r.x + cw - 27 * U, r.y + 9 * U, 18, sim->hub[a] == HUB_SIGNED ? kYellow : kPurple);
        icon(Ico::Heart, r.x + 10 * U, r.y + 57 * U, 14, relColour(rl.v));
        meter({r.x + 30 * U, r.y + 60 * U, cw * 0.36f, 8 * U}, rl.v / 100, relColour(rl.v));
        text(TextFormat("%d %%", (int)rl.v), r.x + 36 * U + cw * 0.36f, r.y + 57 * U, 12, kText);
        if (act[a]) { chip(r.x + cw - 78 * U, r.y + 57 * U, Ico::Paper, std::to_string(act[a]), kGreen); }
        if (can[a]) chip(r.x + cw - 40 * U, r.y + 57 * U, Ico::Plus, std::to_string(can[a]), kBlue);
        tip({r.x + cw - 82 * U, r.y + 52 * U, 78 * U, 24 * U}, TextFormat("%d contracts signed, %d more could be signed", act[a], can[a]));
        gfx::note(Sim::airline(a).name, r);
        if (tapped(r)) picked = a;
    }
    unclip();

    // ---- the one that is picked
    int a = picked;
    const Relation& rl = sim->relations[a];
    const AirlineBook& bk = sim->airlineBook[a];
    box(right, 11, kPanel);
    float x = right.x + 16 * U, y = right.y + 15 * U, w = dw - 32 * U;
    logo(a, x, y, 54);
    text(cut(title(Sim::airline(a).name), w - 66 * U, 18), x + 66 * U, y + 6 * U, 18, kText);
    text(say(carrierName(Sim::airline(a).kind)) + " airline", x + 66 * U, y + 31 * U, 12.5f, kDim);
    y += 70 * U;
    ring({x + 40 * U, y + 40 * U}, 40 * U, 9 * U, rl.v / 100, relColour(rl.v));
    textC(TextFormat("%d", (int)rl.v), {x, y + 10 * U, 80 * U, 38 * U}, 24, kText);
    iconIn(Ico::Heart, {x, y + 47 * U, 80 * U, 16 * U}, 13, relColour(rl.v));
    float sx = x + 98 * U;
    text(say(relationName(rl.v)), sx, y + 3 * U, 17, relColour(rl.v));
    chip(sx, y + 30 * U, Ico::Plane, TextFormat("%d visits", bk.flights), kTeal, 12.5f);
    chip(sx, y + 49 * U, Ico::Clock, bk.flights ? TextFormat("%d %% on time", (int)lround(100.0 * (bk.flights - bk.late) / bk.flights)) : "no visit yet", bk.late * 7 > bk.flights ? kOrange : kGreen, 12.5f);
    chip(sx, y + 68 * U, Ico::Coins, cash(bk.income - bk.penalty) + " earned", kYellow, 12.5f);
    y += 96 * U;
    if (button({x, y, w, 28 * U}, act[a] + can[a] > 0 ? TextFormat("See its offers (%d)", act[a] + can[a]) : "See its offers", Ico::Paper, Plain)) {
        airline = a;
        show = can[a] ? 0 : 2;
        kind = size = 0;
        scroll[0] = 0;
        tab[1] = OP_CONTRACTS;
    }
    y += 40 * U;
    // the hub
    Rectangle hb = {x - 5 * U, y, w + 10 * U, 0};
    if (sim->hub[a] == HUB_SIGNED) {
        hb.height = 94 * U;
        box(hb, 9, {66, 54, 22, 255});
        icon(Ico::Crown, x + 5 * U, y + 10 * U, 26, kYellow);
        text("This airport is its hub", x + 40 * U, y + 10 * U, 14, kText);
        text(cash(sim->hubPay(a), true) + " a day for its base", x + 40 * U, y + 29 * U, 12.5f, kGreen);
        if (button({x + 4 * U, y + 56 * U, w * 0.6f, 26 * U}, "Hub routes", Ico::Plane, Primary)) { airline = a; show = 2; kind = 3; size = 0; scroll[0] = 0; tab[1] = OP_CONTRACTS; }
        if (button({x + w * 0.6f + 10 * U, y + 56 * U, w * 0.4f - 12 * U, 26 * U}, "Give up", Ico::Cross, Plain)) did(sim->answerHub(a, false));
        tip({x + w * 0.6f + 10 * U, y + 56 * U, w * 0.4f - 12 * U, 26 * U}, "Its hub routes end and the relation suffers badly");
    } else if (sim->hub[a] == HUB_OFFERED) {
        hb.height = 118 * U;
        box(hb, 9, {58, 42, 96, 255});
        icon(Ico::Crown, x + 5 * U, y + 10 * U, 26, kYellow);
        text("It wants its hub here!", x + 40 * U, y + 10 * U, 14, kText);
        text(cash(sim->hubPay(a), true) + " a day, its own busy routes", x + 40 * U, y + 29 * U, 12, kGreen);
        text("and aircraft that stay the night.", x + 40 * U, y + 45 * U, 12, kDim);
        if (button({x + 4 * U, y + 78 * U, w * 0.6f, 28 * U}, "Be its hub", Ico::Check, Good, "ACCEPT HUB")) did(sim->answerHub(a, true));
        if (button({x + w * 0.6f + 10 * U, y + 78 * U, w * 0.4f - 12 * U, 28 * U}, "Decline", Ico::None, Plain)) did(sim->answerHub(a, false));
    } else {
        hb.height = 74 * U;
        box(hb, 9, kCard);
        icon(Ico::Crown, x + 5 * U, y + 10 * U, 22, kFaint);
        text("Its hub? It asks when it has", x + 36 * U, y + 9 * U, 12.5f, kDim);
        std::vector<std::string> l = wrap(say(sim->hubNeeds(a)), w - 42 * U, 12.5f, 2);
        for (size_t i = 0; i < l.size(); i++) text(l[i], x + 36 * U, y + (27 + 17 * i) * U, 12.5f, kText);
    }
    y += hb.height + 14 * U;
    text("What it remembers", x, y, 12.5f, kDim);
    y += 21 * U;
    if (rl.log.empty()) text("Nothing yet. Every flight counts.", x, y, 12.5f, kFaint);
    for (int i = (int)rl.log.size() - 1; i >= 0 && y < right.y + right.height - 30 * U; i--) {
        const RelEvent& e = rl.log[i];
        icon(e.d >= 0 ? Ico::Up : Ico::Down, x, y, 12, e.d >= 0 ? kGreen : kRed);
        std::vector<std::string> l = wrap(say(e.why), w - 62 * U, 12, 2);
        for (size_t k = 0; k < l.size(); k++) text(l[k], x + 18 * U, y + 15 * U * k, 12, kText);
        textR(TextFormat("%+.1f", e.d), x + w, y, 12, e.d >= 0 ? kGreen : kRed);
        y += (15 * l.size() + 7) * U;
    }
}

// ---------------------------------------------------------------- private aircraft

void Office::privates(Rectangle b) {
    int linked = 0, own = sim->gaStands(&linked), shared = sim->gaSharedStands();
    DayBook wk = sim->sumDays(7);
    const float th = 50 * U, g = 9 * U, tw = std::min(190 * U, (b.width - 3 * g) / 4);
    tile({b.x, b.y, tw, th}, Ico::Gate, linked < own ? kOrange : kTeal, TextFormat("%d + %d", linked, shared), "Own stands + shared");
    tip({b.x, b.y, tw, th}, TextFormat("%d stands are kept for private aircraft (%d of them have a taxi path); %d remote and contact stands of the airlines may be used while they are free", own, linked, shared));
    tile({b.x + (tw + g), b.y, tw, th}, Ico::Arrive, kBlue, TextFormat("%.0f", sim->gaDemand()), "Visits a day to expect");
    tile({b.x + 2 * (tw + g), b.y, tw, th}, Ico::Star, kPurple, TextFormat("%.0f", wk.gaPax), "Visits in 7 days");
    tile({b.x + 3 * (tw + g), b.y, tw, th}, Ico::Coins, kYellow, cash(wk.v[L_GA]), "Income in 7 days");
    float y = b.y + th + 12 * U;
    std::string prob = sim->gaProblem();
    if (!prob.empty()) {
        Rectangle r = {b.x, y, b.width, 48 * U};
        box(r, 9, {88, 56, 26, 255});
        icon(Ico::Warn, r.x + 13 * U, r.y + 12 * U, 24, kOrange);
        bool link = own > linked;
        std::vector<std::string> l = wrap(say(prob), r.width - 60 * U - (link ? 190 * U : 0), 12.5f, 2);
        for (size_t i = 0; i < l.size(); i++) text(l[i], r.x + 48 * U, r.y + (l.size() > 1 ? 8 + 17 * i : 17) * U, 12.5f, kText);
        if (link && button({r.x + r.width - 178 * U, r.y + 10 * U, 168 * U, 28 * U}, "Draw the taxi paths", Ico::Link, Good, "LINK STANDS")) linkStands = true;
        y += r.height + 12 * U;
    }
    if (toggle({b.x, y, 330 * U, 24 * U}, "They may use free stands of the airlines", sim->gaShare)) sim->gaShare = !sim->gaShare;
    tip({b.x, y, 330 * U, 24 * U}, "Remote and contact stands, for as long as no flight is planned there");
    if (toggle({b.x + 340 * U, y, 270 * U, 24 * U}, "Accept requests by themselves", sim->gaAuto)) sim->gaAuto = !sim->gaAuto;
    Rectangle rf = {b.x + b.width - 210 * U, y - 1 * U, 130 * U, 26 * U};
    textR("Their fees", rf.x - 10 * U, y + 6 * U, 13, kDim);
    if (int d = stepper(rf, TextFormat("%d %%", (int)lroundf(sim->gaTariff * 100)))) sim->setGaTariff(sim->gaTariff + 0.1f * d);
    tip(rf, "Higher fees bring more a visit, and fewer visits");
    y += 38 * U;

    // ---- who asks for a longer stay
    text("They ask for a parking place", b.x, y, 15, kText);
    y += 24 * U;
    const float cw = std::min(290 * U, (b.width - 3 * g) / 4), ch = 240 * U;
    if (sim->gaRequests.empty()) {
        box({b.x, y, b.width, 46 * U}, 9, kPanel);
        icon(Ico::Hourglass, b.x + 14 * U, y + 13 * U, 20, kFaint);
        text(!sim->opened ? "The airport is closed." : "Nobody at the moment. Now and then somebody wants to stay for the day, the night or a few days.", b.x + 46 * U, y + 16 * U, 13, kDim);
        y += 60 * U;
    } else {
        std::vector<GaRequest> rq = sim->gaRequests;   // (answering changes the list)
        for (size_t i = 0; i < rq.size() && i < 4; i++) {
            const GaRequest& q = rq[i];
            Rectangle r = {b.x + i * (cw + g), y, cw, ch};
            box(r, 10, kCard);
            frame(r, 10, 1.5f, kPurple);
            Rectangle pic = {r.x + 7 * U, r.y + 7 * U, r.width - 14 * U, 130 * U};
            planePicture(q.ac, q.livery, pic);
            std::string fee = cash(sim->gaRequestFee(q), true);
            box({pic.x + 5 * U, pic.y + 5 * U, textW(fee, 14) + 14 * U, 21 * U}, 6, {10, 18, 30, 215});
            text(fee, pic.x + 12 * U, pic.y + 8.5f * U, 14, kGreen);
            float tx = r.x + 11 * U, ty = r.y + 143 * U;
            text(cut(say(q.owner), r.width - 22 * U, 13.5f), tx, ty, 13.5f, kText);
            double stay = q.sdt - q.sta;
            int nights = (int)floor(q.sdt / 86400) - (int)floor(q.sta / 86400);
            chip(tx, ty + 19 * U, nights ? Ico::Moon : Ico::Sun, nights ? TextFormat("%d night%s", nights, nights > 1 ? "s" : "") : TextFormat("%d hours", (int)lround(stay / 3600)), nights ? kYellow : kOrange, 12.5f);
            textR(hm(q.sta) + " - " + hm(q.sdt), r.x + r.width - 11 * U, ty + 19 * U, 12.5f, kDim);
            chip(tx, ty + 37 * U, Ico::Hourglass, TextFormat("answers until %s", hm(q.until).c_str()), kDim, 11.5f);
            if (button({tx, r.y + ch - 33 * U, (cw - 28 * U) * 0.6f, 26 * U}, "Welcome", Ico::Check, Good, "ACCEPT GA")) did(sim->answerGa(q.id, true));
            if (button({tx + (cw - 28 * U) * 0.6f + 6 * U, r.y + ch - 33 * U, (cw - 28 * U) * 0.4f, 26 * U}, "No", Ico::Cross, Plain)) did(sim->answerGa(q.id, false));
        }
        y += ch + 14 * U;
    }

    // ---- who is here, and who is coming
    text("Here now, and expected", b.x, y, 15, kText);
    y += 24 * U;
    std::vector<const Flight*> l;
    for (auto& f : sim->flights) if (f.airline < 0 && f.ph != Phase::Done && f.ph != Phase::Cancelled) l.push_back(&f);
    std::stable_sort(l.begin(), l.end(), [](const Flight* p, const Flight* q) { return (p->ph == Phase::Scheduled) < (q->ph == Phase::Scheduled); });
    Rectangle area = {b.x, y, b.width, b.y + b.height - y};
    const float rw = std::min(340 * U, (b.width - 8 * U - 2 * g) / 3), rh = 72 * U;
    int cols = std::max(1, (int)((b.width + g) / (rw + g)));
    float off = scrollbar(area, ((int)l.size() + cols - 1) / cols * (rh + g), scroll[2]);
    if (l.empty()) text("No private aircraft at the moment.", b.x, y + 6 * U, 13, kFaint);
    clip(area);
    for (size_t i = 0; i < l.size(); i++) {
        const Flight& f = *l[i];
        Rectangle r = {area.x + (float)(i % cols) * (rw + g), area.y + (float)(i / cols) * (rh + g) - off, rw, rh};
        if (r.y + rh < area.y || r.y > area.y + area.height) continue;
        box(r, 9, hot(r) ? kCardHi : kCard);
        planePicture(f.ac, f.livery, {r.x + 6 * U, r.y + 6 * U, 96 * U, rh - 12 * U}, 6);
        float tx = r.x + 112 * U, w = rw - 120 * U;
        const Stand* s = ap->findStand(f.stand);
        text(f.call, tx, r.y + 9 * U, 13.5f, kText);
        if (s) textR(s->name, r.x + rw - 10 * U, r.y + 10 * U, 12.5f, kTeal);
        text(cut(f.owner.empty() ? (aircraftNiceName(f.ac)) : say(f.owner), w, 12), tx, r.y + 28 * U, 12, kDim);
        text(cut(f.ph == Phase::Scheduled ? "Comes at " + hm(f.sta) + ", leaves " + hm(f.sdt) : say(f.status), w, 12), tx, r.y + 46 * U, 12, f.ph == Phase::Scheduled ? kFaint : kBlue);
        if (tapped(r) && f.ph != Phase::Scheduled) showFlight = f.id;
    }
    unclip();
}
