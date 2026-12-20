// office_pax.cpp - the Operations page about the passengers: how they and the airlines like the airport and
// why, how they get here, where they spend their time, and the baggage halls (office.h, sim_mood.cpp).
#include "office.h"
#include "gfx.h"
#include "landside.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace gfx;

namespace {

Ico reasonIcon(int r) {
    static const Ico i[MR_COUNT] = {Ico::Hourglass, Ico::Seat, Ico::Clock, Ico::Cross, Ico::Bag, Ico::Bag, Ico::Cup, Ico::Wc, Ico::Bus};
    return i[std::max(0, std::min(r, MR_COUNT - 1))];
}
const char* reasonWord(int r) {
    static const char* const n[MR_COUNT] = {"Lines", "Seats at the gate", "Punctual", "Caught the flight", "Wait for the bags", "Bags that came along", "Shops and cafes", "WC", "Getting here"};
    return n[std::max(0, std::min(r, MR_COUNT - 1))];
}
Ico accessIcon(int k) {
    static const Ico i[kAccessModes] = {Ico::Person, Ico::Car, Ico::Garage, Ico::Bus, Ico::Metro, Ico::Train, Ico::Taxi};
    return i[std::max(0, std::min(k, kAccessModes - 1))];
}
Ico placeIcon(int k) {
    static const Ico i[PL_COUNT] = {Ico::Wc, Ico::Cup, Ico::Food, Ico::Shop, Ico::Star, Ico::Crown, Ico::Cube, Ico::Drop, Ico::Cash, Ico::Car};
    return i[std::max(0, std::min(k, PL_COUNT - 1))];
}

}  // namespace

Color moodColour(float v) { return v < 45 ? kRed : v < 58 ? kOrange : v < 70 ? kYellow : v < 82 ? Color{150, 214, 92, 255} : kGreen; }
Ico moodIcon(float v) { return v < 50 ? Ico::Frown : v < 68 ? Ico::Meh : Ico::Smile; }

void Office::passengers(Rectangle b) {
    const float g = 10 * U, gap = 12 * U;
    const DayBook d = sim->sumDays(2);          // today and yesterday
    const MoodBook& m = d.mood;
    // ---- the four big cards
    const float th = 104 * U, tw = (b.width - 3 * g) / 4;
    auto big = [&](int i, Ico ic, Color c, const std::string& value, const std::string& head, const std::string& sub, Color subC, const std::string& t) {
        Rectangle r = {b.x + i * (tw + g), b.y, tw, th};
        box(r, 10, kCard);
        icon(ic, r.x + 14 * U, r.y + 20 * U, 62, c);
        const float x = r.x + 90 * U, w = tw - 98 * U;
        text(cut(head, w, 13), x, r.y + 15 * U, 13, kDim);
        text(cut(value, w, 26), x, r.y + 34 * U, 26, kText);
        text(cut(sub, w, 12.5f), x, r.y + 71 * U, 12.5f, subC);
        tip(r, t);
    };
    const float pm = sim->paxMood, am = sim->airlineMood();
    const int more = (int)lround((sim->demand() - 1) * 100);
    big(0, moodIcon(pm), moodColour(pm), TextFormat("%.0f %%", pm), "Passengers", more > 0 ? TextFormat("%d %% more seats sold", more) : more < 0 ? TextFormat("%d %% fewer seats sold", -more) : "As many seats sold as usual",
        more > 0 ? kGreen : more < 0 ? kOrange : kDim, "How the last thousand passengers liked the airport. Happy ones come back: more seats are sold, and the airlines offer more flights");
    big(1, moodIcon(am), moodColour(am), TextFormat("%.0f %%", am), "Airlines", am >= 60 ? "They want to fly more here" : am >= 45 ? "They are content" : "They fly less here", am >= 60 ? kGreen : am >= 45 ? kDim : kOrange,
        "The airlines with a contract, by their flights. On time, nobody and no bag left behind, the stand they asked for: they like it more. See the page Airlines");
    int shopped = 0;
    for (int k = 0; k < PL_COUNT; k++) if (k != PL_WC && k != PL_WATER && k != PL_MONEY) shopped += m.visits[k];
    PaxCount pc = sim->paxCount();
    big(2, Ico::Cup, pc.visiting ? kTeal : kFaint, cash(d.v[L_CONCESSION]), "Earned from shops and cafes", TextFormat("%d people in them now", pc.visiting), kDim,
        TextFormat("Today and yesterday: %d visits, %s spent, a quarter of it is yours. The rent comes on top", shopped, cash(m.spent).c_str()));
    const double bw = m.bagWaits ? m.bagWait / m.bagWaits : 0;
    big(3, Ico::Bag, m.bagsMissed ? kRed : kBlue, TextFormat("%.1f min", bw), "Wait for the bags", m.bagsMissed ? TextFormat("%d bags left behind", m.bagsMissed) : "No bag left behind", m.bagsMissed ? kRed : kGreen,
        TextFormat("Today and yesterday: %d bags loaded, %d picked up from the belts, %d that missed their flight (45 each)", m.bagsOut, m.bagsIn, m.bagsMissed));

    // ---- what to do first
    float y = b.y + th + gap;
    std::string adv = sim->bagWarning();
    int why = adv.empty() ? -1 : MR_BAGLOST;
    if (adv.empty()) adv = sim->moodAdvice(&why);
    {
        Rectangle r = {b.x, y, b.width, 34 * U};
        box(r, 8, adv.empty() ? Color{24, 60, 48, 255} : Color{70, 52, 22, 255});
        icon(adv.empty() ? Ico::Check : reasonIcon(why), r.x + 11 * U, r.y + 8 * U, 18, adv.empty() ? kGreen : kYellow);
        text(cut(adv.empty() ? (m.n < 40 ? "Not many passengers yet: ask again when the first flights have left" : "Nothing spoils the mood much") : say(adv), b.width - 48 * U, 13), r.x + 38 * U, r.y + 10 * U, 13, kText);
        if (!adv.empty()) tip(r, say(adv));
        y += 34 * U + gap;
    }

    // ---- what moves the mood: a bar to the right for what they like, to the left for what they do not
    const float half = (b.width - 14 * U) * 0.46f, left = b.x;
    text("What passengers like, and what not", left, y, 15, kText);
    float yy = y + 25 * U;
    const float rows = (b.y + b.height - yy) / MR_COUNT, rh = std::min(52 * U, rows - 4 * U);
    for (int i = 0; i < MR_COUNT; i++) {
        Rectangle k = {left, yy, half, rh};
        box(k, 8, kCard);
        const float v = m.n ? (float)(m.by[i] / m.n) : 0.0f;
        const Color c = v > 0.4f ? kGreen : v < -1.2f ? kRed : v < -0.3f ? kOrange : kFaint;
        icon(reasonIcon(i), k.x + 11 * U, k.y + (rh - 18 * U) / 2, 18, c);
        text(cut(reasonWord(i), 128 * U, 13), k.x + 38 * U, k.y + rh / 2 - 7 * U, 13, kText);
        const float x0 = k.x + 170 * U, w = k.width - 170 * U - 92 * U, mid = x0 + w * 0.6f, h = 9 * U, cy = k.y + (rh - h) / 2;
        box({x0, cy, w, h}, 4, {40, 50, 72, 255});
        const float len = std::min(1.0f, fabsf(v) / 8.0f) * (v < 0 ? mid - x0 : x0 + w - mid);
        if (len > 1) box({v < 0 ? mid - len : mid, cy, len, h}, 4, c);
        DrawRectangleRec({mid - 1 * U, cy - 4 * U, 2 * U, h + 8 * U}, kDim);
        textR(TextFormat("%+.1f", v), k.x + k.width - 46 * U, k.y + rh / 2 - 7 * U, 13, c);
        if (m.hit[i]) { icon(Ico::Frown, k.x + k.width - 40 * U, k.y + rh / 2 - 6 * U, 12, kOrange); textR(m.hit[i] > 9999 ? TextFormat("%dk", m.hit[i] / 1000) : std::to_string(m.hit[i]), k.x + k.width - 6 * U, k.y + rh / 2 - 5 * U, 10, kDim); }
        tip(k, say(std::string(moodReason(i, v >= 0))) + TextFormat(": %+.1f points on average, %d of %d passengers complained (today and yesterday)", v, m.hit[i], m.n));
        yy += rh + 4 * U;
    }

    // ---- how they come and go
    const float x = left + half + 14 * U, w = b.x + b.width - x;
    text("How they come and go", x, y, 15, kText);
    yy = y + 25 * U;
    int all = 1, best = 1;
    for (int k = 0; k < kAccessModes; k++) { all += m.mode[k]; best = std::max(best, m.mode[k]); }
    {
        const float cw = (w - 6 * 6 * U) / kAccessModes, ch = 96 * U;
        static const char* const nm[kAccessModes] = {"Kerb", "Car park", "Garage", "Bus", "Metro", "Train", "Taxi"};
        int there[kAccessModes] = {}, bad[kAccessModes] = {};
        for (auto& p : landPlan(*ap).places) { there[p.kind]++; if (!p.problem.empty()) bad[p.kind]++; }
        for (int k = 0; k < kAccessModes; k++) {
            Rectangle r = {x + k * (cw + 6 * U), yy, cw, ch};
            const bool built = k == 0 || there[k] > bad[k];
            box(r, 8, built ? kCard : Color{20, 26, 40, 255});
            const float full = ch - 58 * U, bh = full * m.mode[k] / best;
            if (bh > 1) box({r.x + cw * 0.3f, r.y + 8 * U + full - bh, cw * 0.4f, bh}, 3, k == 0 ? kOrange : kTeal);
            icon(accessIcon(k), r.x + (cw - 20 * U) / 2, r.y + ch - 46 * U, 20, built ? k == FK_TAXI ? kYellow : kBlue : kFaint);
            textC(m.mode[k] ? TextFormat("%d %%", (int)lround(100.0 * m.mode[k] / all)) : built ? "0 %" : "-", {r.x, r.y + ch - 22 * U, cw, 16 * U}, 12, built ? kText : kFaint);
            tip(r, std::string(nm[k]) + (k == 0 ? ": set down at the door by car. They like that least" : bad[k] ? ": nobody can use it. Look at it on the design map" : there[k] ? TextFormat(": %d people, today and yesterday", m.mode[k]) : ": not built. Draw one near an entrance on the design map (the pictures under Free zone)"));
        }
        yy += ch + 8 * U;
        // each car park: how full it is
        int shown = 0;
        for (auto& p : landPlan(*ap).places) {
            if (!landCars(p.kind) || !p.lay->ok || shown >= 2) continue;
            LandUse u = sim->landUse(p.id);
            Rectangle r = {x + shown * (w / 2 + 3 * U), yy, w / 2 - 3 * U, 30 * U};
            box(r, 8, kCard);
            const float f = p.lay->cars ? (float)(u.cars / p.lay->cars) : 0.0f;
            icon(accessIcon(p.kind), r.x + 9 * U, r.y + 7 * U, 16, kBlue);
            text(cut(p.name, 46 * U, 12), r.x + 31 * U, r.y + 9 * U, 12, kText);
            meter({r.x + 82 * U, r.y + 11 * U, r.width - 176 * U, 8 * U}, f, f > 0.93f ? kRed : f > 0.8f ? kYellow : kGreen);
            textR(TextFormat("%d / %d", (int)u.cars, p.lay->cars), r.x + r.width - 8 * U, r.y + 9 * U, 11.5f, f > 0.93f ? kRed : kDim);
            tip(r, TextFormat("%s: %d of %d places taken, %s earned today%s", p.name.c_str(), (int)u.cars, p.lay->cars, cash(u.income).c_str(), f > 0.93f ? ". It is full: build more, or add a level to the garage" : ""));
            shown++;
        }
        if (shown) yy += 38 * U;
    }

    // ---- where they spend their time
    yy += 4 * U;
    text("Where they spend their time", x, yy, 15, kText);
    yy += 25 * U;
    {
        const int per = 5;
        const float cw = (w - (per - 1) * 6 * U) / per, ch = 44 * U;
        for (int k = 0; k < PL_COUNT; k++) {
            Rectangle r = {x + (k % per) * (cw + 6 * U), yy + (k / per) * (ch + 6 * U), cw, ch};
            box(r, 8, m.visits[k] ? kCard : Color{20, 26, 40, 255});
            icon(placeIcon(k), r.x + 10 * U, r.y + 13 * U, 18, m.visits[k] ? kTeal : kFaint);
            text(m.visits[k] ? (m.visits[k] > 9999 ? TextFormat("%.1f k", m.visits[k] / 1000.0) : std::to_string(m.visits[k])) : "-", r.x + 38 * U, r.y + 15 * U, 14, m.visits[k] ? kText : kFaint);
            tip(r, say(placeDef(k).name) + (m.visits[k] ? TextFormat(": %d visits today and yesterday", m.visits[k]) : k >= PL_VENDING ? ": nobody. Put one on the floor (Objects)" : ": nobody. Wall in a room with a door, give it this use"));
        }
        yy += 2 * (ch + 6 * U) + 6 * U;
    }

    // ---- the baggage halls
    text("Baggage halls", x, yy, 15, kText);
    yy += 25 * U;
    for (size_t t = 0; t < ap->terminals.size() && yy + 34 * U < b.y + b.height + 2 * U; t++) {
        const int cap = sim->sortPerHour((int)t), wait = sim->bagsWaiting((int)t);
        const float mins = cap ? wait * 60.0f / cap : 0.0f;
        int machines = 0;
        for (auto& f : ap->terminals[t].floors) for (auto& it : f.items) machines += it.type == ItemType::BagSort;
        Rectangle r = {x, yy, w, 32 * U};
        box(r, 8, kCard);
        const Color c = mins > 14 ? kRed : mins > 6 ? kYellow : kGreen;
        icon(Ico::Bag, r.x + 10 * U, r.y + 8 * U, 16, kBlue);
        text(cut(ap->terminals[t].name, 70 * U, 12.5f), r.x + 34 * U, r.y + 9 * U, 12.5f, kText);
        chip(r.x + 110 * U, r.y + 10 * U, Ico::Gear, TextFormat("%d an hour", cap), machines ? kTeal : kDim, 12);
        meter({r.x + 220 * U, r.y + 12 * U, std::max(20 * U, w - 220 * U - 130 * U), 8 * U}, mins / 25, c);
        textR(wait ? TextFormat("%d wait, %.0f min", wait, mins) : "none waiting", r.x + w - 9 * U, r.y + 10 * U, 12, c);
        tip(r, TextFormat("%s sorts %d bags an hour (%s). %d bags wait, the last one for %.0f minutes. A sorting machine (Objects, Baggage) adds 900 an hour", ap->terminals[t].name.c_str(), cap, machines ? TextFormat("%d machines", machines) : "all by hand", wait, mins));
        yy += 37 * U;
    }
}
