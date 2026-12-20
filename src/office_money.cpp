// office_money.cpp - the Finance pages (income and costs, the airlines' accounts, fuel, cash flow,
// fees and the bank) and the Staff page (office.h).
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

Ico ledgerIcon(int c) {
    switch (c) {
        case L_PAX: return Ico::People;
        case L_STAND: return Ico::Gate;
        case L_PARKING: return Ico::Clock;
        case L_GA: return Ico::Star;
        case L_RENT: case L_CONCESSION: return Ico::Shop;
        case L_FUEL: case L_FUELBUY: case L_FUELSTOCK: return Ico::Drop;
        case L_VEHSOLD: case L_VEHBUY: return Ico::Bus;
        case L_LANDING: return Ico::Arrive;
        case L_HANDLING: return Ico::Bag;
        case L_SALVAGE: case L_BUILD: return Ico::Crane;
        case L_NIGHT: return Ico::Moon;
        case L_HUB: return Ico::Crown;
        case L_TRANSPORT: return Ico::Car;
        case L_PEN_BAGS: return Ico::Bag;
        case L_WAGES: return Ico::Person;
        case L_UPKEEP: return Ico::Gear;
        case L_INTEREST: return Ico::Bank;
        default: return Ico::Warn;
    }
}
const char* ledgerWord(int c) {   // short names for the bars
    switch (c) {
        case L_PAX: return "Passengers";
        case L_STAND: return "Stands";
        case L_PARKING: return "Parking";
        case L_GA: return "Private aircraft";
        case L_RENT: return "Rent from shops";
        case L_FUEL: return "Fuel sold";
        case L_VEHSOLD: return "Vehicles sold";
        case L_LANDING: return "Landing fees";
        case L_HANDLING: return "Ground handling";
        case L_CONCESSION: return "Share of shop sales";
        case L_SALVAGE: return "Salvage";
        case L_NIGHT: return "Overnight parking";
        case L_HUB: return "Hub airlines";
        case L_TRANSPORT: return "Car parks, taxis, trains";
        case L_PEN_BAGS: return "Bags left behind";
        case L_WAGES: return "Wages";
        case L_UPKEEP: return "Upkeep and power";
        case L_FUELBUY: return "Fuel pumped: its cost";
        case L_VEHBUY: return "Vehicles bought";
        case L_PEN_STAND: return "Worse stands";
        case L_PEN_MISSED: return "Left behind";
        case L_PEN_DIVERT: return "Diverted flights";
        case L_PEN_BREACH: return "Security fines";
        case L_BUILD: return "Construction";
        case L_INTEREST: return "Interest";
        case L_FUELSTOCK: return "Fuel into the depot";
        default: return "?";
    }
}

Ico roleIcon(int r) {
    static const Ico i[SR_COUNT] = {Ico::Headset, Ico::Gate, Ico::Shield, Ico::Passport, Ico::Helmet, Ico::Wheel, Ico::Broom};
    return i[std::max(0, std::min(r, SR_COUNT - 1))];
}

}  // namespace

// ---------------------------------------------------------------- income and costs

void Office::profit(Rectangle b) {
    const float g = 9 * U, th = 50 * U, tw = (b.width - 4 * g) / 5;
    DayBook today = sim->sumDays(1);
    size_t nb = sim->books.size();
    double res = today.income() - today.cost(), was = nb >= 2 ? sim->books[nb - 2].income() - sim->books[nb - 2].cost() : 0;
    Sim::Forecast fc = sim->forecastDay();
    double net = fc.in() - fc.out();
    tile({b.x, b.y, tw, th}, Ico::Coins, sim->money < 0 ? kRed : kYellow, sim->sandbox ? "Sandbox" : cash(sim->money), "Cash");
    tile({b.x + (tw + g), b.y, tw, th}, res < 0 ? Ico::Down : Ico::Up, res < 0 ? kRed : kGreen, cash(res, true), "Today so far");
    tile({b.x + 2 * (tw + g), b.y, tw, th}, was < 0 ? Ico::Down : Ico::Up, was < 0 ? kRed : kGreen, nb >= 2 ? cash(was, true) : "-", "Yesterday");
    tile({b.x + 3 * (tw + g), b.y, tw, th}, Ico::Chart, net < 0 ? kRed : kTeal, cash(net, true), "A day to expect");
    tip({b.x + 3 * (tw + g), b.y, tw, th}, "From the signed contracts, private aircraft, shops and hubs, less wages, upkeep and interest. Compensations are not in it");
    tile({b.x + 4 * (tw + g), b.y, tw, th}, Ico::Bank, sim->loan > 0.5 ? kOrange : kBlue, sim->loan > 0.5 ? cash(sim->loan) : cash(sim->creditLeft()), sim->loan > 0.5 ? "Owed to the bank" : "The bank would lend");
    float y = b.y + th + 14 * U;

    // ---- the last two weeks: income up, costs down, the result as a line
    Rectangle ch = {b.x, y, b.width, std::min(210 * U, (b.height - th) * 0.36f)};
    box(ch, 10, kPanel);
    text("Day by day", ch.x + 14 * U, ch.y + 11 * U, 14, kText);
    text("running the airport, without what was built or bought", ch.x + 100 * U, ch.y + 13 * U, 12, kFaint);
    float lx = ch.x + ch.width - 14 * U;
    for (auto& k : {std::pair<Color, const char*>{kText, "result"}, {kRed, "costs"}, {kGreen, "income"}}) {
        float w = textW(k.second, 12) + 17 * U;
        lx -= w + 9 * U;
        box({lx, ch.y + 13 * U, 10 * U, 10 * U}, 3, k.first);
        text(k.second, lx + 15 * U, ch.y + 12 * U, 12, kDim);
    }
    {
        Rectangle p = {ch.x + 70 * U, ch.y + 34 * U, ch.width - 90 * U, ch.height - 58 * U};
        double hi = 1, lo = 1;
        // (what was built or bought is left out: one day of construction would flatten all the others)
        for (auto& d : sim->books) { hi = std::max(hi, d.opIncome()); lo = std::max(lo, d.opCost()); }
        float zero = p.y + p.height * (float)(hi / (hi + lo));
        DrawRectangleRec({p.x, zero, p.width, 1}, kLine);
        textR(cash(hi), p.x - 8 * U, p.y - 4 * U, 11, kFaint);
        textR("-" + cash(lo), p.x - 8 * U, p.y + p.height - 9 * U, 11, kFaint);
        int n = (int)nb, slots = std::max(7, n);
        float bw = p.width / slots;
        Vector2 last{};
        for (int i = 0; i < n; i++) {
            const DayBook& d = sim->books[i];
            float x = p.x + i * bw + bw * 0.22f, w = bw * 0.56f;
            float up = (float)(d.opIncome() / (hi + lo)) * p.height, dn = (float)(d.opCost() / (hi + lo)) * p.height;
            box({x, zero - up, w, up}, 3, i == n - 1 ? kGreen : Color{52, 146, 96, 255});
            box({x, zero + 1, w, dn}, 3, i == n - 1 ? kRed : Color{168, 66, 70, 255});
            double r = d.opIncome() - d.opCost();
            Vector2 q = {x + w / 2, zero - (float)(r / (hi + lo)) * p.height};
            if (i) DrawLineEx(last, q, 2 * U, kText);
            last = q;
            textC(i == n - 1 ? "Today" : i == n - 2 ? "Yesterday" : TextFormat("-%d", n - 1 - i), {p.x + i * bw, p.y + p.height + 5 * U, bw, 14 * U}, 11, kFaint);
            tip({p.x + i * bw, p.y, bw, p.height}, TextFormat("Income %s, costs %s, result %s. %d flights, %d late%s", cash(d.opIncome()).c_str(), cash(d.opCost()).c_str(), cash(r, true).c_str(), d.flights, d.late,
                                                                   fabs(d.invest()) > 0.5 ? (". Built and bought besides: " + cash(d.invest())).c_str() : ""));
        }
        for (int i = 0; i < n; i++) {
            double r = sim->books[i].opIncome() - sim->books[i].opCost();
            DrawCircleV({p.x + i * bw + bw * 0.5f, zero - (float)(r / (hi + lo)) * p.height}, 3.5f * U, kText);
        }
        if (!n) textC("Nothing booked yet.", p, 13, kFaint);
    }
    y += ch.height + 12 * U;

    // ---- where it comes from and goes to
    static const char* const sp[4] = {"Today", "Yesterday", "7 days", "All time"};
    float x = b.x;
    for (int k = 0; k < 4; k++) {
        float w = textW(sp[k], 12.5f) + 24 * U;
        if (button({x, y, w, 25 * U}, sp[k], Ico::None, span == k ? On : Plain, "", 12.5f)) span = k;
        x += w + 4 * U;
    }
    DayBook d = span == 0 ? today : span == 1 ? (nb >= 2 ? sim->books[nb - 2] : DayBook()) : sim->sumDays(span == 2 ? 7 : 0);
    textR("Result " + cash(d.income() - d.cost(), true), b.x + b.width, y + 5 * U, 15, d.income() < d.cost() ? kRed : kGreen);
    y += 35 * U;
    const float half = (b.width - 14 * U) / 2;
    double top = 1;
    for (int i = 0; i < L_COUNT; i++) top = std::max(top, d.v[i]);
    for (int side = 0; side < 2; side++) {
        Rectangle col = {b.x + side * (half + 14 * U), y, half, b.y + b.height - y};
        std::vector<int> l;
        for (int i = side ? L_INCOME_END : 0; i < (side ? L_COUNT : L_INCOME_END); i++) if (fabs(d.v[i]) > 0.5) l.push_back(i);
        std::sort(l.begin(), l.end(), [&](int p, int q) { return d.v[p] > d.v[q]; });
        text(side ? "Costs" : "Income", col.x, col.y, 15, kText);
        textR(cash(side ? d.cost() : d.income()), col.x + half - 9 * U, col.y, 15, side ? kRed : kGreen);
        Rectangle in = {col.x, col.y + 25 * U, half, col.height - 25 * U};
        const float rh = 29 * U;
        float off = scrollbar(in, l.size() * rh, scroll[8 + side]);
        if (l.empty()) text("Nothing yet.", in.x, in.y + 4 * U, 13, kFaint);
        clip(in);
        for (size_t i = 0; i < l.size(); i++) {
            int c = l[i];
            float yy = in.y + i * rh - off;
            Color k = side ? (c >= L_PEN_STAND && c <= L_PEN_BREACH ? kOrange : kRed) : kGreen;
            icon(ledgerIcon(c), in.x, yy + 4 * U, 18, kBlue);
            text(cut(ledgerWord(c), 148 * U, 12.5f), in.x + 27 * U, yy + 6 * U, 12.5f, kText);
            meter({in.x + 182 * U, yy + 8 * U, half - 182 * U - 92 * U, 9 * U}, (float)(d.v[c] / top), k);
            textR(cash(d.v[c]), in.x + half - 11 * U, yy + 6 * U, 13, kText);
            tip({in.x, yy, half - 10 * U, rh}, say(Sim::ledgerName(c)));
        }
        unclip();
    }
}

// ---------------------------------------------------------------- what every airline brought in

void Office::accounts(Rectangle b) {
    std::vector<int> l;
    std::vector<char> has(kAirlineCount, 0);
    for (auto& o : sim->offers) if (o.active) has[o.airline] = 1;
    AirlineBook sum;
    double top = 1;
    for (int a = 0; a < kAirlineCount; a++) {
        const AirlineBook& k = sim->airlineBook[a];
        if (has[a] || k.flights) l.push_back(a);
        sum.flights += k.flights; sum.late += k.late; sum.income += k.income; sum.penalty += k.penalty;
        top = std::max(top, k.income);
    }
    std::stable_sort(l.begin(), l.end(), [&](int p, int q) { return sim->airlineBook[p].income - sim->airlineBook[p].penalty > sim->airlineBook[q].income - sim->airlineBook[q].penalty; });
    const float g = 9 * U, th = 50 * U, tw = std::min(210 * U, (b.width - 3 * g) / 4);
    tile({b.x, b.y, tw, th}, Ico::Plane, kTeal, std::to_string(sum.flights), "Visits");
    tile({b.x + (tw + g), b.y, tw, th}, Ico::Clock, kGreen, sum.flights ? TextFormat("%d %%", (int)lround(100.0 * (sum.flights - sum.late) / sum.flights)) : "-", "On time");
    tile({b.x + 2 * (tw + g), b.y, tw, th}, Ico::Coins, kYellow, cash(sum.income), "Paid by the airlines");
    tile({b.x + 3 * (tw + g), b.y, tw, th}, Ico::Warn, sum.penalty > 0 ? kOrange : kGreen, cash(sum.penalty), "Compensations to them");
    float y = b.y + th + 16 * U;
    const float c1 = b.x + 250 * U, c2 = b.x + 330 * U, c3 = b.x + 470 * U, cr = b.x + b.width - 14 * U;
    text("Airline", b.x + 8 * U, y, 12, kFaint);
    text("Visits", c1, y, 12, kFaint);
    text("On time", c2, y, 12, kFaint);
    text("Paid, and what was paid back", c3, y, 12, kFaint);
    textR("Left over", cr, y, 12, kFaint);
    y += 20 * U;
    Rectangle in = {b.x, y, b.width, b.y + b.height - y};
    const float rh = 38 * U;
    float off = scrollbar(in, l.size() * rh, scroll[10]);
    if (l.empty()) text("No airline has a contract yet (Operations, Contracts).", b.x, y + 8 * U, 14, kDim);
    clip(in);
    for (size_t i = 0; i < l.size(); i++) {
        int a = l[i];
        const AirlineBook& k = sim->airlineBook[a];
        Rectangle r = {b.x, y + i * rh - off, b.width - 8 * U, rh - 4 * U};
        box(r, 8, hot(r) ? kCardHi : kCard);
        logo(a, r.x + 7 * U, r.y + 4 * U, 26);
        text(cut(title(Sim::airline(a).name), 190 * U, 13.5f), r.x + 42 * U, r.y + 10 * U, 13.5f, has[a] ? kText : kFaint);
        text(std::to_string(k.flights), c1, r.y + 10 * U, 13.5f, kText);
        float ok = k.flights ? (float)(k.flights - k.late) / k.flights : 0;
        meter({c2, r.y + 13 * U, 62 * U, 8 * U}, ok, ok > 0.85f ? kGreen : ok > 0.7f ? kYellow : kRed);
        text(k.flights ? TextFormat("%d %%", (int)lroundf(ok * 100)) : "-", c2 + 70 * U, r.y + 10 * U, 12.5f, kDim);
        float w = cr - 96 * U - c3;
        meter({c3, r.y + 11 * U, w, 12 * U}, (float)(k.income / top), kGreen);
        if (k.penalty > 0) box({c3, r.y + 11 * U, std::max(4 * U, w * (float)(k.penalty / top)), 12 * U}, 6, kOrange);
        textR(cash(k.income - k.penalty), cr, r.y + 10 * U, 13.5f, k.flights ? kGreen : kFaint);
        tip(r, TextFormat("%s: %d visits, %d late, %.1f minutes late on average, %d on a worse stand, %d passengers left behind. Paid %s, compensations %s", title(Sim::airline(a).name).c_str(), k.flights, k.late,
                          k.flights ? k.delayMin / k.flights : 0.0, k.downgrades, k.missed, cash(k.income).c_str(), cash(k.penalty).c_str()));
        if (tapped(r)) { page = 1; tab[1] = OP_AIRLINES; picked = a; }
    }
    unclip();
}

// ---------------------------------------------------------------- fuel

void Office::fuel(Rectangle b) {
    double cap = sim->fuelCapacity();
    if (cap <= 0) {
        Rectangle r = {b.x, b.y, b.width, 64 * U};
        box(r, 10, {88, 56, 26, 255});
        icon(Ico::Drop, r.x + 16 * U, r.y + 18 * U, 28, kOrange);
        text("No fuel depot yet: aircraft are not refuelled here, and routes over 1,500 km cannot come.", r.x + 60 * U, r.y + 15 * U, 13.5f, kText);
        text("Draw one on the design map (vehicle park tool, kind: fuel depot) with a service road to the apron.", r.x + 60 * U, r.y + 35 * U, 12.5f, kDim);
        return;
    }
    double share = sim->fuelStock / cap;
    Color fc = share < 0.15 ? kRed : share < 0.35 ? kOrange : kTeal;
    // the tank
    Rectangle t = {b.x, b.y, 250 * U, 310 * U};
    box(t, 12, kPanel);
    Rectangle tank = {t.x + 55 * U, t.y + 30 * U, 140 * U, 200 * U};
    box(tank, 16, {14, 21, 37, 255});
    Rectangle in = {tank.x + 6 * U, tank.y + 6 * U, tank.width - 12 * U, tank.height - 12 * U};
    float lev = in.height * (float)share;
    if (lev > 2) box({in.x, in.y + in.height - lev, in.width, lev}, std::min(12.0f, lev / U / 2), fc);
    frame(tank, 16, 3, kLine);
    textC(TextFormat("%d %%", (int)(share * 100)), tank, 28, WHITE);
    textC(TextFormat("%.0f t of %.0f t", sim->fuelStock / 1000, cap / 1000), {t.x, tank.y + tank.height + 14 * U, t.width, 20 * U}, 15, kText);
    textC("bought for " + cash(sim->fuelStockCost), {t.x, tank.y + tank.height + 36 * U, t.width, 16 * U}, 12, kDim);

    // the price of the days: buy when it is low
    const float x = b.x + 264 * U, w = b.width - 264 * U;
    Rectangle p = {x, b.y, w, 190 * U};
    box(p, 12, kPanel);
    int day = (int)(sim->now / 86400);
    double pr = sim->fuelPrice();
    text("The price of a kilogram", p.x + 16 * U, p.y + 13 * U, 14, kText);
    bool cheap = pr < 0.68;
    chip(p.x + w - 200 * U, p.y + 13 * U, cheap ? Ico::Down : Ico::Up, TextFormat("today %.3f - %s", pr, cheap ? "cheap" : pr > 0.74 ? "dear" : "normal"), cheap ? kGreen : pr > 0.74 ? kRed : kYellow, 13);
    Rectangle gr = {p.x + 52 * U, p.y + 46 * U, w - 76 * U, 110 * U};
    for (double v : {0.60, 0.70, 0.80}) {
        float y = gr.y + gr.height * (float)((0.82 - v) / 0.24);
        DrawRectangleRec({gr.x, y, gr.width, 1}, {44, 60, 92, 255});
        textR(TextFormat("%.2f", v), gr.x - 8 * U, y - 6 * U, 11, kFaint);
    }
    const int nd = 14;
    float bw = gr.width / nd;
    for (int i = 0; i < nd; i++) {   // the day goes by day; the last one is today
        int dd = day - (nd - 1) + i;
        double v = Sim::fuelPriceOn(dd);
        float h = gr.height * (float)((v - 0.58) / 0.24);
        box({gr.x + i * bw + bw * 0.2f, gr.y + gr.height - h, bw * 0.6f, h}, 4, i == nd - 1 ? (cheap ? kGreen : pr > 0.74 ? kRed : kYellow) : Color{70, 94, 140, 255});
        textC(i == nd - 1 ? "Today" : TextFormat("-%d", nd - 1 - i), {gr.x + i * bw, gr.y + gr.height + 5 * U, bw, 14 * U}, 11, kFaint);
    }
    // buying
    float y = b.y + 204 * U, bx = x;
    double room = std::max(0.0, cap - sim->fuelStock);
    auto buy = [&](const std::string& s, double kg, Kind k) {
        Rectangle r = {bx, y, 168 * U, 34 * U};
        if (button(r, s, Ico::Drop, room < 1000 ? Off : k, s)) did(sim->buyFuel(kg));
        tip(r, "Costs about " + cash(std::min(kg, room) * pr));
        bx += r.width + 8 * U;
    };
    buy("Buy 50 t", 50000, Plain);
    buy("Buy 200 t", 200000, Plain);
    buy(TextFormat("Fill up (%.0f t)", room / 1000), room, cheap ? Good : Primary);
    if (toggle({bx + 12 * U, y + 5 * U, 320 * U, 24 * U}, "Order below 25 %, up to 70 %", sim->autoFuel)) sim->autoFuel = !sim->autoFuel;
    y += 50 * U;
    std::string warn = sim->fuelWarning();
    if (!warn.empty()) { chip(x, y, Ico::Warn, say(warn), kRed, 13); y += 24 * U; }
    DayBook d = sim->sumDays(1), wk = sim->sumDays(7);
    const float g = 9 * U, tw = (w - 3 * g) / 4;
    tile({x, y, tw, 50 * U}, Ico::Plane, kTeal, TextFormat("%.0f t", d.fuelKg / 1000), "Pumped today");
    tile({x + (tw + g), y, tw, 50 * U}, Ico::Coins, kYellow, cash(d.v[L_FUEL] - d.v[L_FUELBUY]), "Margin today");
    tile({x + 2 * (tw + g), y, tw, 50 * U}, Ico::Calendar, kGreen, cash(wk.v[L_FUEL] - wk.v[L_FUELBUY]), "Margin in 7 days");
    int trucks = 0, empty = 0;
    for (auto& v : sim->vehicles) if (v.kind == V_FUEL) { trucks++; if (v.tank < 500) empty++; }
    tile({x + 3 * (tw + g), y, tw, 50 * U}, Ico::Tug, empty ? kOrange : kBlue, TextFormat("%d", trucks), empty ? TextFormat("Fuel trucks, %d empty", empty) : "Fuel trucks");
    y += 64 * U;
    for (auto& l : wrap(TextFormat("The airlines pay %.3f a kilogram, private aircraft %.3f: the price of the day and a fee. Fuel bought on a cheap day earns more.", sim->fuelSellPrice(), sim->fuelSellPriceGA()), w, 12.5f)) {
        text(l, x, y, 12.5f, kDim);
        y += 17 * U;
    }
}

// ---------------------------------------------------------------- cash flow, and the days to come

void Office::cashflow(Rectangle b) {
    static const char* const sp[3] = {"Today", "7 days", "All time"};
    static int which = 1;
    float x = b.x;
    for (int k = 0; k < 3; k++) {
        float w = textW(sp[k], 12.5f) + 24 * U;
        if (button({x, b.y, w, 26 * U}, sp[k], Ico::None, which == k ? On : Plain, "", 12.5f)) which = k;
        x += w + 4 * U;
    }
    DayBook d = sim->sumDays(which == 0 ? 1 : which == 1 ? 7 : 0);
    const float half = (b.width - 14 * U) * 0.5f;
    const float ch = std::min(b.height - 38 * U, 440 * U);
    Rectangle l = {b.x, b.y + 38 * U, half, ch}, r = {b.x + half + 14 * U, b.y + 38 * U, half, ch};
    box(l, 12, kPanel);
    struct Row { Ico i; const char* s; double v; };
    const std::vector<std::pair<const char*, std::vector<Row>>> parts = {
        {"Running the airport", {{Ico::Plane, "Fees, rent, fuel sold", d.opIncome()}, {Ico::People, "Wages, upkeep, fuel, compensations", -(d.opCost() - d.v[L_INTEREST])}}},
        {"Building it", {{Ico::Crane, "Construction", -d.v[L_BUILD]}, {Ico::Trash, "Salvage", d.v[L_SALVAGE]}, {Ico::Bus, "Vehicles", d.v[L_VEHSOLD] - d.v[L_VEHBUY]}, {Ico::Drop, "Fuel into the depot", -d.v[L_FUELSTOCK]}}},
        {"The bank", {{Ico::Down, "Borrowed", d.borrowed}, {Ico::Up, "Paid back", -d.repaid}, {Ico::Percent, "Interest", -d.v[L_INTEREST]}}},
    };
    double top = 1, all = 0;
    for (auto& p : parts) for (auto& q : p.second) { top = std::max(top, fabs(q.v)); all += q.v; }
    float y = l.y + 14 * U;
    const float mid = l.x + half * 0.66f, reach = half * 0.14f;
    for (auto& p : parts) {
        double sum = 0;
        for (auto& q : p.second) sum += q.v;
        text(p.first, l.x + 16 * U, y, 14.5f, kText);
        textR(cash(sum, true), l.x + half - 16 * U, y, 14.5f, sum < -0.5 ? kRed : sum > 0.5 ? kGreen : kFaint);
        y += 25 * U;
        for (auto& q : p.second) {
            icon(q.i, l.x + 18 * U, y, 16, kBlue);
            text(cut(q.s, half * 0.45f, 12.5f), l.x + 42 * U, y + 1 * U, 12.5f, kDim);
            float w = reach * (float)(fabs(q.v) / top);
            DrawRectangleRec({mid, y - 2 * U, 1, 20 * U}, kLine);
            if (fabs(q.v) > 0.5) box({q.v > 0 ? mid : mid - w, y + 3 * U, std::max(3 * U, w), 10 * U}, 3, q.v > 0 ? kGreen : kRed);
            textR(cash(q.v, true), l.x + half - 16 * U, y + 1 * U, 12.5f, fabs(q.v) < 0.5 ? kFaint : kText);
            y += 24 * U;
        }
        y += 10 * U;
    }
    DrawRectangleRec({l.x + 16 * U, y, half - 32 * U, 1}, kLine);
    text("The cash changed by", l.x + 16 * U, y + 11 * U, 15, kText);
    textR(cash(all, true), l.x + half - 16 * U, y + 9 * U, 18, all < 0 ? kRed : kGreen);

    // ---- as things stand
    Sim::Forecast fc = sim->forecastDay();
    double net = fc.in() - fc.out();
    box(r, 12, kPanel);
    y = r.y + 14 * U;
    text("The next 30 days, as things stand", r.x + 16 * U, y, 14.5f, kText);
    textR(cash(net, true) + " a day", r.x + half - 16 * U, y, 14.5f, net < 0 ? kRed : kGreen);
    Rectangle gr = {r.x + 72 * U, y + 32 * U, half - 92 * U, 150 * U};
    double c0 = sim->money, c1 = c0 + 30 * net, lo = std::min({0.0, c0, c1}), hi = std::max({1.0, c0, c1});
    float zero = gr.y + gr.height * (float)(hi / (hi - lo));
    for (int i = 0; i <= 30; i++) {
        double v = c0 + net * i;
        float yy = gr.y + gr.height * (float)((hi - v) / (hi - lo)), bw = gr.width / 31;
        box({gr.x + i * bw + 1, std::min(yy, zero), bw - 2, std::max(2.0f, fabsf(zero - yy))}, 2, v < 0 ? kRed : kGreen);
    }
    DrawRectangleRec({gr.x, zero, gr.width, 1}, kDim);
    textR(cash(hi), gr.x - 8 * U, gr.y - 4 * U, 11, kFaint);
    if (lo < 0) textR(cash(lo), gr.x - 8 * U, gr.y + gr.height - 8 * U, 11, kFaint);
    text("now", gr.x, gr.y + gr.height + 6 * U, 11, kFaint);
    textR("in 30 days: " + cash(c1), gr.x + gr.width, gr.y + gr.height + 6 * U, 12, c1 < 0 ? kRed : kText);
    y = gr.y + gr.height + 32 * U;
    const std::vector<Row> rows = {{Ico::Plane, "Airlines", fc.airlines}, {Ico::Crown, "Hub airlines", fc.hubs}, {Ico::Star, "Private aircraft", fc.ga}, {Ico::Shop, "Shops and cafes", fc.rent + fc.shops}, {Ico::Drop, "Fuel", fc.fuel},
                                   {Ico::People, "Wages", -fc.wages}, {Ico::Gear, "Upkeep", -fc.upkeep}, {Ico::Percent, "Interest", -fc.interest}};
    double big = 1;
    for (auto& q : rows) big = std::max(big, fabs(q.v));
    for (auto& q : rows) {
        if (fabs(q.v) < 0.5 || y > r.y + r.height - 40 * U) continue;
        icon(q.i, r.x + 18 * U, y, 16, kBlue);
        text(q.s, r.x + 42 * U, y + 1 * U, 12.5f, kDim);
        meter({r.x + 170 * U, y + 4 * U, half - 170 * U - 100 * U, 9 * U}, (float)(fabs(q.v) / big), q.v > 0 ? kGreen : kRed);
        textR(cash(q.v, true), r.x + half - 16 * U, y + 1 * U, 12.5f, kText);
        y += 24 * U;
    }
    std::string s;
    if (sim->sandbox) s = "Sandbox: the cash never runs out.";
    else if (sim->broke()) s = "The bank lends no more: nothing can be bought or built until the cash is back.";
    else if (net < 0) s = TextFormat("The cash and the credit last %d days at this rate.", (int)((sim->money + sim->creditLeft()) / -net));
    else if (net > 0 && sim->loan > 0) s = TextFormat("The loan could be paid back in %d days.", (int)ceil(sim->loan / net));
    if (!s.empty()) chip(r.x + 18 * U, r.y + r.height - 28 * U, Ico::Info, s, net < 0 ? kOrange : kBlue, 13);
}

// ---------------------------------------------------------------- the fee levels, and the bank

void Office::bank(Rectangle b) {
    const float g = 12 * U, half = (b.width - g) / 2;
    // ---- the airlines' fees
    Rectangle r = {b.x, b.y, half, 196 * U};
    box(r, 12, kPanel);
    icon(Ico::Plane, r.x + 16 * U, r.y + 14 * U, 22, kBlue);
    text("What the airlines pay", r.x + 48 * U, r.y + 17 * U, 15, kText);
    auto slider = [&](Rectangle q, float v, float lo, float hi, Color c) {   // returns the value the mouse drags it to
        Rectangle bar = {q.x, q.y + q.height / 2 - 4 * U, q.width, 8 * U};
        meter(bar, (v - lo) / (hi - lo), c);
        float one = q.x + q.width * (1 - lo) / (hi - lo);
        DrawRectangleRec({one, q.y + 2 * U, 2 * U, q.height - 4 * U}, kDim);
        float kx = q.x + q.width * (v - lo) / (hi - lo);
        DrawCircleV({kx, q.y + q.height / 2}, 10 * U, WHITE);
        DrawCircleV({kx, q.y + q.height / 2}, 6 * U, c);
        uiNote("FEE SLIDER", q);
        if (hot({q.x - 10 * U, q.y - 4 * U, q.width + 20 * U, q.height + 8 * U}) && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) return lo + (hi - lo) * std::max(0.0f, std::min(1.0f, (mouse().x - q.x) / q.width));
        return v;
    };
    float v = slider({r.x + 24 * U, r.y + 54 * U, half - 150 * U, 24 * U}, sim->tariff, 0.5f, 2.0f, sim->tariff > 1.25f ? kRed : sim->tariff > 1.05f ? kYellow : kGreen);
    if (fabsf(v - sim->tariff) > 0.024f) sim->setTariff(v);
    textR(TextFormat("%d %%", (int)lroundf(sim->tariff * 100)), r.x + half - 20 * U, r.y + 52 * U, 25, kText);
    int refuse = 0, leave = 0, fine = 0;
    for (auto& o : sim->offers) {
        bool no = sim->maxTariffOf(o) + 1e-4f < sim->tariff;
        if (no) { if (o.active) leave++; else refuse++; }
        else fine++;
    }
    meter({r.x + 24 * U, r.y + 98 * U, half - 48 * U, 10 * U}, (float)fine / std::max(1, fine + refuse + leave), kGreen);
    text(TextFormat("%d offers accept this level", fine), r.x + 24 * U, r.y + 114 * U, 12.5f, kGreen);
    textR(TextFormat("%d are too expensive for them", refuse + leave), r.x + half - 24 * U, r.y + 114 * U, 12.5f, refuse + leave ? kOrange : kFaint);
    if (leave) chip(r.x + 24 * U, r.y + 142 * U, Ico::Warn, TextFormat("%d signed contracts end at midnight at this level!", leave), kRed, 13);
    else chip(r.x + 24 * U, r.y + 142 * U, Ico::Heart, "A good relation makes an airline accept higher fees", kTeal, 12.5f);
    if (!sim->moneyNote.empty()) text(cut(say(sim->moneyNote), half - 48 * U, 11.5f), r.x + 24 * U, r.y + 168 * U, 11.5f, kOrange);

    // ---- private aircraft
    Rectangle p = {b.x + half + g, b.y, half, 196 * U};
    box(p, 12, kPanel);
    icon(Ico::Star, p.x + 16 * U, p.y + 14 * U, 22, kPurple);
    text("What private aircraft pay", p.x + 48 * U, p.y + 17 * U, 15, kText);
    v = slider({p.x + 24 * U, p.y + 54 * U, half - 150 * U, 24 * U}, sim->gaTariff, 0.5f, 3.0f, kPurple);
    if (fabsf(v - sim->gaTariff) > 0.024f) sim->setGaTariff(v);
    textR(TextFormat("%d %%", (int)lroundf(sim->gaTariff * 100)), p.x + half - 20 * U, p.y + 52 * U, 25, kText);
    chip(p.x + 24 * U, p.y + 96 * U, Ico::Arrive, TextFormat("%.0f visits a day to expect at this level", sim->gaDemand()), kTeal, 13);
    struct Ex { const char* id; double stay; };
    float ex = p.x + 24 * U;
    for (auto& e : {Ex{"BE20", 90}, Ex{"C25B", 480}, Ex{"B737", 720}}) {
        const AircraftInfo* ac = aircraftById(e.id);
        if (!ac) continue;
        float w = (half - 48 * U - 16 * U) / 3;
        planePicture(ac, 5, {ex, p.y + 122 * U, 78 * U, 46 * U}, 6);
        text(TextFormat("%.0f h", e.stay / 60), ex + 86 * U, p.y + 128 * U, 12, kDim);
        text(cash(sim->gaFees(ac, e.stay, 0).total() + Sim::nightFee(ac, e.stay) * sim->gaTariff), ex + 86 * U, p.y + 145 * U, 14, kGreen);
        ex += w + 8 * U;
    }

    // ---- three turnarounds, fee by fee
    Rectangle t = {b.x, b.y + 196 * U + g, half, std::min(b.height - 196 * U - g, (half - 60 * U) / 6 + 226 * U)};
    box(t, 12, kPanel);
    text("One visit with a full cabin", t.x + 18 * U, t.y + 14 * U, 15, kText);
    struct Tx { const char* id; int cabin, cls; double stay; int liv; };
    const Tx tx[] = {{"AT72", CAB_STANDARD, SC_REMOTE, 30, 3}, {"A320", CAB_TWO_CLASS, SC_JETWAY, 45, 0}, {"B77W", CAB_THREE_CLASS, SC_JETWAY, 120, 4}};
    struct Part { Color c; const char* s; };
    static const Part part[] = {{kTeal, "Landing"}, {kGreen, "Passengers"}, {kBlue, "Stand"}, {kPurple, "Parking"}, {kYellow, "Handling"}};
    const float cw = (half - 36 * U - 2 * 12 * U) / 3;
    double top = 1;
    Sim::Fees f[3];
    for (int i = 0; i < 3; i++) {
        const AircraftInfo* ac = aircraftById(tx[i].id);
        if (!ac) continue;
        int pax = cabinSeats(ac, tx[i].cabin).total();
        f[i] = sim->turnFees(ac, tx[i].cabin, pax, pax, tx[i].cls, tx[i].stay, 0);
        top = std::max(top, f[i].total());
    }
    for (int i = 0; i < 3; i++) {
        const AircraftInfo* ac = aircraftById(tx[i].id);
        float x = t.x + 18 * U + i * (cw + 12 * U), y = t.y + 42 * U, ph = cw * 0.5f;
        planePicture(ac, tx[i].liv, {x, y, cw, ph});
        y += ph + 9 * U;
        text(cut(aircraftNiceName(ac), cw - 70 * U, 12.5f), x, y, 12.5f, kDim);
        textR(cash(f[i].total()), x + cw, y - 1 * U, 14.5f, kGreen);
        y += 22 * U;
        const double pv[5] = {f[i].landing, f[i].pax, f[i].stand, f[i].parking, f[i].handling};
        for (int k = 0; k < 5 && y < t.y + t.height - 16 * U; k++) {
            meter({x, y + 14 * U, cw, 6 * U}, (float)(pv[k] / std::max(1.0, f[i].total())), part[k].c);
            text(part[k].s, x, y, 11.5f, kDim);
            textR(cash(pv[k]), x + cw, y, 11.5f, kText);
            y += 26 * U;
        }
    }

    // ---- the bank
    Rectangle k = {b.x + half + g, t.y, half, t.height};
    box(k, 12, kPanel);
    icon(Ico::Bank, k.x + 16 * U, k.y + 14 * U, 22, kYellow);
    text("The bank", k.x + 48 * U, k.y + 17 * U, 15, kText);
    if (sim->sandbox) { text("Sandbox: the cash never runs out, nothing needs to be borrowed.", k.x + 20 * U, k.y + 54 * U, 13, kDim); return; }
    double lim = sim->creditLimit(), left = sim->creditLeft();
    Vector2 m = {k.x + 92 * U, k.y + 126 * U};
    ring(m, 64 * U, 14 * U, (float)(1 - left / std::max(1.0, lim)), left < lim * 0.15 ? kRed : kOrange);
    textC(cash(sim->loan), {m.x - 50 * U, m.y - 15 * U, 100 * U, 18 * U}, 16, kText);
    textC("owed", {m.x - 50 * U, m.y + 5 * U, 100 * U, 14 * U}, 11.5f, kDim);
    float x = k.x + 180 * U, y = k.y + 72 * U;
    chip(x, y, Ico::Plus, "lends " + cash(left) + " more", kGreen, 13.5f);
    chip(x, y + 24 * U, Ico::Percent, TextFormat("%.0f %% a year, %s a day", Sim::loanRate() * 100, cash(sim->loan * Sim::loanRate() / 365).c_str()), kYellow, 13);
    chip(x, y + 48 * U, Ico::Warn, TextFormat("cash below zero costs %.0f %%", Sim::overdraftRate() * 100), kOrange, 13);
    chip(x, y + 72 * U, Ico::Crane, "up to half of what is built, and a month of fees", kDim, 12);
    y = k.y + 214 * U;
    const float bw = (half - 40 * U - 24 * U) / 4;
    x = k.x + 20 * U;
    if (button({x, y, bw, 34 * U}, "Borrow 1 M", Ico::None, left > 1000 ? Plain : Off, "BORROW 1 M")) did(sim->borrow(1e6));
    if (button({x + (bw + 8 * U), y, bw, 34 * U}, "Borrow 10 M", Ico::None, left > 1000 ? Primary : Off, "BORROW 10 M")) did(sim->borrow(1e7));
    if (button({x + 2 * (bw + 8 * U), y, bw, 34 * U}, "Pay back 1 M", Ico::None, sim->loan > 0.5 ? Plain : Off, "PAY BACK 1 M")) did(sim->repay(1e6));
    if (button({x + 3 * (bw + 8 * U), y, bw, 34 * U}, "Pay back all", Ico::None, sim->loan > 0.5 ? Good : Off, "PAY BACK ALL")) did(sim->repay(sim->loan));
}

// ---------------------------------------------------------------- the staff

void Office::staff(Rectangle b) {
    int people = 0, missing = 0;
    for (int r = 0; r < SR_COUNT; r++) { people += sim->hired[r]; missing += std::max(0, sim->staffNeed(r) - sim->hired[r]); }
    const float g = 9 * U, th = 50 * U, tw = 190 * U;
    tile({b.x, b.y, tw, th}, Ico::People, kBlue, std::to_string(people + 3), "People, with 3 managers");
    tile({b.x + tw + g, b.y, tw, th}, Ico::Coins, kYellow, cash(sim->wagesPerDay()), "Wages a day");
    tile({b.x + 2 * (tw + g), b.y, tw, th}, missing ? Ico::Warn : Ico::Check, missing ? kOrange : kGreen, std::to_string(missing), "Positions without a person");
    if (toggle({b.x + 3 * (tw + g) + 12 * U, b.y + 12 * U, 300 * U, 26 * U}, "Hire for every position by itself", sim->autoHire)) {
        sim->autoHire = !sim->autoHire;
        if (sim->autoHire) for (int r = 0; r < SR_COUNT; r++) sim->hired[r] = sim->staffNeed(r);
        sim->saveState();
    }
    if (missing && button({b.x + b.width - 190 * U, b.y + 9 * U, 190 * U, 32 * U}, TextFormat("Hire all %d missing", missing), Ico::Plus, Good, "HIRE ALL MISSING"))
        for (int r = 0; r < SR_COUNT; r++) if (sim->hired[r] < sim->staffNeed(r)) sim->hire(r, sim->staffNeed(r) - sim->hired[r]);
    float y = b.y + th + 14 * U;
    const int cols = 2;
    const float cw = (b.width - g) / cols, h = std::min(132 * U, (b.y + b.height - y - 3 * g) / 4);
    bool five = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    for (int r = 0; r < SR_COUNT; r++) {
        const StaffDef& d = Sim::staffDef(r);
        int need = sim->staffNeed(r), have = sim->hired[r], busy = sim->staffBusy(r), peak = sim->staffPeak[r];
        Rectangle k = {b.x + (r % cols) * (cw + g), y + (r / cols) * (h + g), cw, h};
        box(k, 11, kCard);
        Rectangle q = {k.x + 14 * U, k.y + 14 * U, 46 * U, 46 * U};
        Color c = have < need ? (peak >= have ? kRed : kOrange) : have > need ? kYellow : kGreen;
        box(q, 10, {30, 54, 92, 255});
        iconIn(roleIcon(r), q, 28, kBlue);
        float x = k.x + 76 * U;
        text(say(d.name), x, k.y + 14 * U, 15, kText);
        text(cut(say(d.where), cw - 76 * U - 196 * U, 12), x, k.y + 34 * U, 12, kDim);
        // one figure for everybody who is needed: blue = at work, light = free, dark = missing
        int shown = std::max(need, have);
        float room = cw - 76 * U - 30 * U, step = std::min(17 * U, room / std::max(1, shown));
        for (int i = 0; i < shown; i++) icon(Ico::Person, x + i * step, k.y + 58 * U, 17, i < busy ? kBlue : i < have ? Color{196, 208, 230, 255} : Color{62, 74, 100, 255});
        std::string note = have < need ? TextFormat("%d short: ", need - have) : have > need ? TextFormat("%d more than positions", have - need) : "every position has somebody";
        if (have < need) note += r == SR_CHECKIN ? "check-in desks stay closed" : r == SR_GATE ? "gate desks stay closed" : r == SR_SECURITY ? "security lanes stay closed" : r == SR_POLICE ? "passport booths stay closed"
                               : r == SR_RAMP ? "aircraft wait for a team" : r == SR_DRIVER ? "vehicles stay parked" : "cabins wait for cleaning";
        chip(x, k.y + h - 25 * U, have < need ? Ico::Warn : Ico::Check, cut(note, cw * 0.46f, 12), c, 12);
        textR(TextFormat("%d at work, %d at most today", busy, peak), k.x + cw - 14 * U, k.y + h - 25 * U, 12, kDim);
        Rectangle st = {k.x + cw - 190 * U, k.y + 13 * U, 124 * U, 30 * U};
        if (int s = stepper(st, TextFormat("%d / %d", have, need))) sim->hire(r, s * (five ? 5 : 1));
        tip(st, "Hired / needed. With Shift: five at a time");
        if (button({st.x + st.width + 6 * U, st.y, 46 * U, 30 * U}, "+5", Ico::None, have < need ? Good : Plain, TextFormat("HIRE 5 %d", r))) sim->hire(r, 5);
        textR(cash((double)d.wage * have) + " a day", k.x + cw - 14 * U, k.y + 47 * U - 1 * U + 2 * U, 11, kFaint);
    }
    // how to read the figures
    Rectangle k = {b.x + cw + g, y + 3 * (h + g), cw, h};
    box(k, 11, kPanel);
    float yy = k.y + 15 * U;
    for (auto& l : {std::pair<Color, const char*>{kBlue, "at work this minute"}, {Color{196, 208, 230, 255}, "hired and free: paid all the same"}, {Color{62, 74, 100, 255}, "needed when everything is busy, but nobody is hired"}}) {
        icon(Ico::Person, k.x + 16 * U, yy, 17, l.first);
        text(l.second, k.x + 42 * U, yy + 2 * U, 13, kDim);
        yy += 24 * U;
    }
    text("Is \"at most today\" far below what is hired? Then fewer will do.", k.x + 16 * U, yy + 4 * U, 12.5f, kFaint);
}
