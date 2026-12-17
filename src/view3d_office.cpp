// view3d_office.cpp - the three offices that run the airport, as full-screen DOS panels over the
// live 3D view:
//   COO  operations: contracts, the day's schedule (with changes to single flights), how the lines,
//        stands and vehicles are doing, the operating times, the rule book.
//   CFO  finance: the profit and loss table by day, and what every airline brought in.
//   HR   staff: who is hired, who is needed, who is at work.
#include "view3d.h"
#include "view3d_ui.h"
#include "mobile.h"
#include "sim.h"
#include "termnav.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace hud;

namespace {

const Color cRowHov = {0, 40, 150, 255};
const Color cRowSel = {0, 90, 150, 255};
const Color cOrange = {255, 170, 60, 255};

void rule(float x0, float x1, float y) { DrawLineEx({x0, y}, {x1, y}, 1, cDosCyan); }

// A small [-] or [+] button; true on a click.
bool step(float x, float y, const char* s, Vector2 mp) { return button({x, y - 1.0f * U, 16.0f * U, 11.0f * U}, s, false, mp); }

const char* vehPlural(int kind) {
    switch (kind) {
        case V_STAIRS: return "STAIR TRUCKS";
        case V_BUS: return "APRON BUSES";
        case V_FUEL: return "FUEL TRUCKS";
        case V_BAGS: return "BAGGAGE TRAINS";
        default: return "PUSHBACK TUGS";
    }
}

// Who works at a kind of desk (-1 = a machine).
int roleOfKind(int kind) {
    switch (kind) {
        case SV_CHECKIN: case SV_BAGDROP: case SV_TICKET: return SR_CHECKIN;
        case SV_GATEDESK: return SR_GATE;
        case SV_SECURITY: return SR_SECURITY;
        case SV_PASSPORT: case SV_CUSTOMS: return SR_POLICE;
        default: return -1;
    }
}

}  // namespace

void View3D::officePage(float W, float H, Vector2 mp, bool click) {
    static const char* const titles[] = {"", "COO - CHIEF OPERATING OFFICER", "CFO - CHIEF FINANCIAL OFFICER", "HR - HUMAN RESOURCES"};
    static const char* const cooTabs[] = {"1  CONTRACTS", "2  SCHEDULE", "3  PERFORMANCE", "4  TIMES", "5  RULES", "6  FLEET", "7  AIRCRAFT", "8  RUNWAYS"};
    static const char* const cfoTabs[] = {"1  PROFIT AND LOSS", "2  AIRLINES AND FEES", "3  FUEL", "4  CASH FLOW", "5  FEES AND BANK"};
    page = std::max(1, std::min(page, 3));
    Rectangle r = {20.0f * U + mobileLeft(), 22.0f * U, W - 40.0f * U - mobileLeft(), H - 44.0f * U};   // right of the touch buttons
    window(r, titles[page]);
    uiScrollArea(r);   // touch: one finger up / down scrolls the lists
    float x = r.x + 12.0f * U, y = r.y + 16.0f * U;
    int n = page == 1 ? 8 : page == 2 ? 5 : 0;
    const char* const* tabs = page == 1 ? cooTabs : cfoTabs;
    tab[page] = std::max(0, std::min(tab[page], std::max(0, n - 1)));
    bool phone = mobileOn();   // a phone: the tabs and the offices are big buttons in the bar above the page
    for (int i = 0; i < n && !phone; i++) {
        Rectangle b = {x + i * 124.0f * U, y, 120.0f * U, 14.0f * U};
        if (button(b, tabs[i], tab[page] == i, mp) || IsKeyPressed(KEY_ONE + i)) tab[page] = i;
    }
    if (page == 3) txt("WHO IS HIRED, WHO IS NEEDED, WHO IS AT WORK", x, y + 2.0f * U, cDosCyan);
    // the three offices and the way out, at the right
    if (phone) {
        y += (page == 3 ? 22.0f : 6.0f) * U;
        Rectangle body = {x, y, r.width - 24.0f * U, r.y + r.height - 12.0f * U - y};
        if (page == 1) cooPage(body, mp, click);
        else if (page == 2) cfoPage(body, mp, click);
        else hrPage(body, mp, click);
        return;
    }
    Rectangle b = {r.x + r.width - 92.0f * U, y, 80.0f * U, 14.0f * U};
    if (button(b, "ESC  CLOSE", false, mp)) { page = 0; return; }
    b.width = 96.0f * U;
    b.x -= b.width + 10.0f * U;
    if (button(b, "H  HR: STAFF", page == 3, mp)) page = 3;
    b.width = 112.0f * U;
    b.x -= b.width + 4.0f * U;
    if (button(b, "B  CFO: FINANCE", page == 2, mp)) page = 2;
    b.width = 134.0f * U;
    b.x -= b.width + 4.0f * U;
    if (button(b, "O  COO: OPERATIONS", page == 1, mp)) page = 1;
    y += 22.0f * U;
    Rectangle body = {x, y, r.width - 24.0f * U, r.y + r.height - 12.0f * U - y};
    if (page == 1) cooPage(body, mp, click);
    else if (page == 2) cfoPage(body, mp, click);
    else hrPage(body, mp, click);
}

// ---------------------------------------------------------------- COO

void View3D::cooPage(Rectangle body, Vector2 mp, bool click) {
    float x = body.x, y = body.y, right = body.x + body.width, bottom = body.y + body.height;
    float lh = 12.0f * U;
    float wheel = GetMouseWheelMove() + mobileScroll();   // touch: two fingers up / down
    int t = tab[1];
    if (t == 5) { fleetTab(body, mp); return; }
    if (t == 6) { aircraftTab(body, mp); return; }
    if (t == 7) { runwaysTab(body, mp); return; }

    if (t == 0) {
        // ---- contracts: every airliner type of the year, offered by the airline it suits
        // the size and the airline's business narrow the list first; the counts are of what is left
        auto sizeOk = [&](const AircraftInfo* ac) {
            char c = ac ? ac->code : 'C';
            switch (offerCode) {
                case 1: return c <= 'B';
                case 2: return c == 'C';
                case 3: return c == 'D' || c == 'E';
                case 4: return c >= 'F';
                default: return true;
            }
        };
        int nAll = 0, nCan = 0, nSigned = 0, nNo = 0;
        std::vector<int> show;
        for (int i = 0; i < (int)sim->offers.size(); i++) {
            const Offer& o = sim->offers[i];
            if (offerKind >= 0 && Sim::airline(o.airline).kind != offerKind) continue;
            if (!sizeOk(aircraftById(o.type))) continue;
            bool ok = sim->offerProblem(i).empty();
            nAll++;
            if (o.active) nSigned++;
            else if (ok) nCan++;
            else nNo++;
            bool in = offerFilter == 0 || (offerFilter == 1 && !o.active && ok) || (offerFilter == 2 && o.active) || (offerFilter == 3 && !o.active && !ok);
            if (in) show.push_back(i);
        }
        if (offerSort == 1) {
            std::vector<float> inc(sim->offers.size(), 0.0f);
            for (int i : show) inc[i] = sim->offerIncome(i) * sim->offers[i].perDay;
            std::stable_sort(show.begin(), show.end(), [&](int a, int b) { return inc[a] > inc[b]; });
        } else if (offerSort == 2) {
            std::stable_sort(show.begin(), show.end(), [&](int a, int b) {
                const AircraftInfo* p = aircraftById(sim->offers[a].type);
                const AircraftInfo* q = aircraftById(sim->offers[b].type);
                return (p ? p->seats : 0) > (q ? q->seats : 0);
            });
        }
        txt("AIRLINES OFFER ROTATIONS: ONE AIRCRAFT TYPE AND CABIN, A ROUTE, SO MANY FLIGHTS A DAY. CLICK A LINE TO SIGN OR CANCEL IT. - / + MOVES ALL ITS SLOTS BY 15 MIN.",
            x, y, WHITE);
        y += lh * 1.4f;
        // size, business, order
        {
            float bx = x;
            auto pick = [&](const char* lab, bool on) {
                float w = txtW(lab) + 14.0f * U;
                bool b = button({bx, y - 1.0f * U, w, 13.0f * U}, lab, on, mp);
                bx += w + 3.0f * U;
                return b;
            };
            txt("SIZE", bx, y + 1.0f * U, cDosCyan);
            bx += 36.0f * U;
            static const char* const sz[5] = {"ALL", "A-B", "C", "D-E", "F"};
            for (int k = 0; k < 5; k++) if (pick(sz[k], offerCode == k)) { offerCode = k; scroll[5] = 0; }
            bx += 14.0f * U;
            txt("AIRLINES", bx, y + 1.0f * U, cDosCyan);
            bx += 66.0f * U;
            if (pick("ALL", offerKind < 0)) { offerKind = -1; scroll[5] = 0; }
            for (int k = 0; k < CR_KINDS; k++) if (pick(carrierName(k), offerKind == k)) { offerKind = k; scroll[5] = 0; }
            bx += 14.0f * U;
            txt("ORDER", bx, y + 1.0f * U, cDosCyan);
            bx += 46.0f * U;
            static const char* const so[3] = {"AIRLINE", "INCOME A DAY", "SEATS"};
            for (int k = 0; k < 3; k++) if (pick(so[k], offerSort == k)) { offerSort = k; scroll[5] = 0; }
        }
        y += lh * 1.5f;
        // filters, and the year that decides which types are flying
        {
            const char* fl[4] = {"ALL", "CAN BE SIGNED", "SIGNED", "CANNOT COME HERE"};
            int fn[4] = {nAll, nCan, nSigned, nNo};
            float bx = x;
            for (int k = 0; k < 4; k++) {
                const char* lab = TextFormat("%s  %d", fl[k], fn[k]);
                float w = txtW(lab) + 18.0f * U;
                if (button({bx, y - 1.0f * U, w, 13.0f * U}, lab, offerFilter == k, mp)) { offerFilter = k; scroll[5] = 0; }
                bx += w + 4.0f * U;
            }
            bx += 20.0f * U;
            txt("YEAR", bx, y + 1.0f * U, cDosCyan);
            if (step(bx + 34.0f * U, y + 1.0f * U, "-", mp)) sim->setYear(sim->year - 1);
            txt(TextFormat("%d", sim->year), bx + 56.0f * U, y + 1.0f * U, cDosYel);
            if (step(bx + 88.0f * U, y + 1.0f * U, "+", mp)) sim->setYear(sim->year + 1);
            txt("(THE TYPES IN SERVICE THAT YEAR - SEE 7 AIRCRAFT)", bx + 112.0f * U, y + 1.0f * U, cDosGray);
        }
        y += lh * 1.5f;
        const float cx[] = {0, 28, 112, 300, 332, 436, 472, 640, 680, 724, 792, 880, 952};
        const char* hd[] = {"", "AIRLINE", "AIRCRAFT", "CODE", "CABIN", "PAX", "ROUTE", "A DAY", "STAY", "WANTS", "SLOTS", "MOVED", "STATE  /  PER VISIT"};
        for (int i = 0; i < 13; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
        y += lh;
        rule(x, right, y - 2.0f * U);
        float listBottom = bottom - lh * 5.5f;
        int rows = std::max(1, (int)((listBottom - y) / lh));
        float page5 = IsKeyPressed(KEY_PAGE_DOWN) ? (float)rows : IsKeyPressed(KEY_PAGE_UP) ? -(float)rows : 0.0f;
        scroll[5] = std::max(0.0f, std::min(scroll[5] - wheel * 4 + page5, std::max(0.0f, (float)show.size() - rows)));
        int hovered = -1;
        for (size_t k = (size_t)scroll[5]; k < show.size() && y + lh <= listBottom; k++) {
            int i = show[k];
            const Offer& o = sim->offers[i];
            const AircraftInfo* ac = aircraftById(o.type);
            int conf = 0, down = 0;
            std::string prob = sim->offerProblem(i, &conf, &down);
            Rectangle row = {x - 4.0f * U, y - 1.0f * U, body.width + 4.0f * U, lh};
            uiNote(TextFormat("OFFER %d", i), {row.x + 4.0f * U, row.y, 360.0f * U, row.height});   // the part left of the - / + buttons
            float sx = x + cx[11] * U;
            Rectangle rShift = {sx - 2.0f * U, y - 1.0f * U, 72.0f * U, lh};
            bool hov = hit(row, mp), can = o.active || prob.empty();
            if (hov) { DrawRectangleRec(row, cRowHov); hovered = i; }
            if (hov && click && can && !hit(rShift, mp)) sim->setOffer(i, !o.active);
            Color c = o.active ? cOk : prob.empty() ? WHITE : cDosGray;
            txt(o.active ? "[X]" : "[ ]", x + cx[0] * U, y, c);
            txt(Sim::airline(o.airline).name, x + cx[1] * U, y, c);
            txt(fit(ac ? aircraftFullName(ac) : o.type, (cx[3] - cx[2] - 6) * U), x + cx[2] * U, y, c);
            txt(ac ? TextFormat("%c", ac->code) : "?", x + cx[3] * U, y, c);
            txt(fit(cabinName(o.cabin), (cx[5] - cx[4] - 6) * U), x + cx[4] * U, y, c);
            txt(TextFormat("%d", sim->offerPax(i)), x + cx[5] * U, y, c);
            txt(fit(TextFormat("%s %s %d KM", o.intl ? "INTL" : "DOM ", o.dest, o.distKm), (cx[7] - cx[6] - 6) * U), x + cx[6] * U, y, o.intl ? cDosCyan : c);
            txt(TextFormat("%d", o.perDay), x + cx[7] * U, y, c);
            txt(TextFormat("%d MIN", o.stayMin), x + cx[8] * U, y, c);
            txt(standClassName(o.want), x + cx[9] * U, y, o.want == SC_JETWAY ? cDosCyan : o.want == SC_REMOTE ? cDosGray : c);
            int a0 = ((o.firstMin + o.shift) % 1440 + 1440) % 1440, a1 = ((o.lastMin + o.shift) % 1440 + 1440) % 1440;
            txt(TextFormat("%02d:%02d-%02d:%02d", a0 / 60, a0 % 60, a1 / 60, a1 % 60), x + cx[10] * U, y, c);
            if (step(sx, y, "-", mp)) sim->shiftOffer(i, -15);
            txt(o.shift ? TextFormat("%+d", o.shift) : "0", sx + 22.0f * U, y, o.shift ? cDosYel : cDosGray);
            if (step(sx + 50.0f * U, y, "+", mp)) sim->shiftOffer(i, 15);
            std::string state;
            Color sc = c;
            if (!prob.empty()) { state = (o.active ? "SIGNED, BUT: " : "") + prob; sc = o.active ? cWarn : cDosGray; }
            else if (conf > 0) { state = TextFormat("%s - %d OF %d FIND NO STAND", o.active ? "SIGNED" : "AVAILABLE", conf, o.perDay); sc = cDosYel; }
            else if (down > 0) { state = TextFormat("%s - %d OF %d ON A WORSE STAND", o.active ? "SIGNED" : "AVAILABLE", down, o.perDay); sc = cOrange; }
            else state = std::string(o.active ? "SIGNED" : "AVAILABLE") + "   " + money(sim->offerIncome(i)) + " A VISIT";
            txt(fit(state, right - (x + cx[12] * U)), x + cx[12] * U, y, sc);
            y += lh;
        }
        if (show.empty()) { txt("NOTHING IN THIS LIST", x, y, cDosGray); y += lh; }
        if (show.size() > (size_t)rows)
            txt(TextFormat("WHEEL / PGUP PGDN = SCROLL   LINES %d-%d OF %d", (int)scroll[5] + 1, std::min((int)show.size(), (int)scroll[5] + rows), (int)show.size()), right - 330.0f * U,
                listBottom + 1.0f * U, cDosGray);
        // the foot: what the mouse points at in full, and the totals
        y = listBottom + lh * 0.9f;
        rule(x, right, y - 2.0f * U);
        int signedPerDay = 0;
        float income = 0;
        for (size_t i = 0; i < sim->offers.size(); i++)
            if (sim->offers[i].active) { signedPerDay += sim->offers[i].perDay; income += sim->offers[i].perDay * sim->offerIncome((int)i); }
        if (hovered >= 0) {
            const Offer& o = sim->offers[hovered];
            const AircraftInfo* ac = aircraftById(o.type);
            CabinSeats cs = cabinSeats(ac, o.cabin);
            std::string prob = sim->offerProblem(hovered);
            txt(fit(TextFormat("%s (%s, PAYS UP TO %d %% OF THE LIST FEES) %s: %s, %d SEATS (%d FIRST, %d BUSINESS, %d ECONOMY), ABOUT %d PASSENGERS EACH WAY. TO %s, %d KM: RUNWAY %d M, STAND %d x %d M, TAXI PATHS %d M WIDE.",
                               Sim::airline(o.airline).name, carrierName(Sim::airline(o.airline).kind), (int)std::lround(o.maxTariff * 100),
                               ac ? aircraftFullName(ac) : o.type, cabinName(o.cabin), cs.total(), cs.f, cs.c, cs.y, sim->offerPax(hovered), o.dest,
                               o.distKm, ac ? (int)runwayNeed(ac, (float)o.distKm) : 0, ac ? (int)ceilf(standWidthNeed(ac)) : 0, ac ? (int)ceilf(standLengthNeed(ac)) : 0,
                               ac ? (int)taxiWidthNeed(ac->code) : 0),
                    body.width),
                x, y, WHITE);
            y += lh;
            txt(fit(prob.empty() ? std::string("THIS AIRPORT HAS WHAT IT NEEDS.") : "CANNOT COME: " + prob, body.width), x, y, prob.empty() ? cOk : cWarn);
        } else {
            txt("POINT AT A LINE TO SEE WHAT THE AIRCRAFT NEEDS: RUNWAY LENGTH (LONGER FOR A LONGER ROUTE), STAND SIZE, TAXI PATH WIDTH, FUEL FOR ROUTES OVER 1500 KM.", x, y, cDosGray);
            y += lh;
        }
        y += lh * 1.2f;
        txt(TextFormat("SIGNED: %d CONTRACTS, %d FLIGHTS A DAY     EXPECTED INCOME FROM THEM %s A DAY     %s", nSigned, signedPerDay, money(income),
                       sim->opened ? "THE AIRPORT IS OPEN" : "THE AIRPORT IS CLOSED: OPEN IT IN THE 3D VIEW (TOP RIGHT) - UNTIL THEN NO AIRCRAFT COME"),
            x, y, sim->opened ? cDosYel : cWarn);
        y += lh;
        if (!sim->moneyNote.empty()) txt(fit(sim->moneyNote, body.width), x, y, cWarn);
        else txt(sim->graphReport().c_str(), x, y, cDosGray);
    } else if (t == 1) {
        // ---- the day's schedule, with the changes the COO may make to one flight
        std::vector<const Flight*> list;
        for (auto& f : sim->flights) list.push_back(&f);
        std::sort(list.begin(), list.end(), [](const Flight* a, const Flight* b) { return a->sta < b->sta; });
        txt(TextFormat("THE PLANNER GIVES EVERY FLIGHT A STAND FOR ITS SLOT. %d FLIGHTS PLANNED. WHEEL = SCROLL. CLICK A FLIGHT TO CHANGE ITS STAND OR ITS TIMES BELOW.", (int)list.size()),
            x, y, WHITE);
        y += lh * 1.5f;
        const float cx[] = {0, 60, 150, 196, 240, 310, 354, 398, 490};
        const char* hd[] = {"FLIGHT", "AIRLINE", "TYPE", "STAND", "CLASS", "ARR", "DEP", "PHASE", "STATUS  /  WAITING FOR  /  NOTE"};
        for (int i = 0; i < 9; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
        y += lh;
        rule(x, right, y - 2.0f * U);
        float stripH = 44.0f * U, listBottom = bottom - stripH;
        int rows = (int)((listBottom - y) / lh);
        scroll[2] = std::max(0.0f, std::min(scroll[2] - wheel * 4, std::max(0.0f, (float)list.size() - rows)));
        if (scroll[4] == 0) {   // first look: start at the flights that are active now
            scroll[4] = 1;
            for (size_t i = 0; i < list.size(); i++) if (list[i]->ph != Phase::Done && list[i]->ph != Phase::Cancelled) { scroll[2] = (float)i; break; }
        }
        for (size_t i = (size_t)scroll[2]; i < list.size() && y + lh <= listBottom; i++) {
            const Flight& f = *list[i];
            Color c = phaseColor(f);
            const Stand* st = ap->findStand(f.stand);
            Rectangle row = {x - 4.0f * U, y - 1.0f * U, body.width + 4.0f * U, lh};
            bool me = f.id == ofSel;
            if (me) DrawRectangleRec(row, cRowSel);
            else if (hit(row, mp)) DrawRectangleRec(row, cRowHov);
            if (hit(row, mp) && click) { ofSel = f.id; ofMsg.clear(); }
            const Offer* o = f.offer >= 0 ? &sim->offers[f.offer] : nullptr;
            bool worse = st && o && st->cls() > o->want;
            txt(f.call.c_str(), x + cx[0] * U, y, c);
            txt(f.airline >= 0 ? Sim::airline(f.airline).name : "PRIVATE", x + cx[1] * U, y, c);
            txt(f.ac->id, x + cx[2] * U, y, c);
            txt(st ? st->name.c_str() : "-", x + cx[3] * U, y, st ? c : cDosYel);
            txt(st && f.airline >= 0 ? standClassName(st->cls()) : "-", x + cx[4] * U, y, worse ? cOrange : c);
            txt(Sim::hhmm(f.sta).c_str(), x + cx[5] * U, y, f.sta != f.sta0 && f.sta0 > 0 ? cDosYel : c);
            txt(Sim::hhmm(f.sdt).c_str(), x + cx[6] * U, y, f.sdt != f.sdt0 && f.sdt0 > 0 ? cDosYel : c);
            txt(phaseName(f.ph), x + cx[7] * U, y, c);
            std::string s = f.status;
            if (!f.wait.empty()) s += "   WAITS FOR: " + f.wait;
            if (!f.note.empty()) s += "   [" + f.note + "]";
            txt(fit(s, right - (x + cx[8] * U)), x + cx[8] * U, y, f.wait.empty() ? c : cDosYel);
            y += lh;
        }
        // the strip: the selected flight and what can be changed
        float sy = bottom - stripH + 4.0f * U;
        rule(x, right, sy - 3.0f * U);
        const Flight* f = sim->flightById(ofSel);
        if (!f) {
            txt("NO FLIGHT SELECTED. CLICK ONE ABOVE: THE COO MAY GIVE IT ANOTHER STAND, OR MOVE ITS ARRIVAL OR ITS DEPARTURE TIME (FOR EXAMPLE TO MAKE ROOM ON A STAND).", x, sy, cDosGray);
        } else {
            const Stand* st = ap->findStand(f->stand);
            const Offer* o = f->offer >= 0 ? &sim->offers[f->offer] : nullptr;
            std::string s = f->call + "  " + f->ac->id + "   STAND " + (st ? st->name + " (" + standClassName(st->cls()) + ")" : std::string("-"));
            if (o) s += std::string("   ASKED FOR ") + standClassName(o->want);
            s += "   ARR " + Sim::hhmm(f->sta) + "   DEP " + Sim::hhmm(f->sdt);
            if (f->sta0 > 0 && (f->sta != f->sta0 || f->sdt != f->sdt0)) s += "   (THE AIRLINE ASKED FOR " + Sim::hhmm(f->sta0) + " - " + Sim::hhmm(f->sdt0) + ")";
            txt(fit(s, body.width), x, sy, WHITE);
            float bx = x, by = sy + lh + 1.0f * U;
            auto act = [&](const char* label, float w, int what, int delta) {
                if (button({bx, by, w, 13.0f * U}, label, false, mp)) ofMsg = sim->moveFlight(ofSel, what, delta);
                bx += w + 4.0f * U;
            };
            act("< STAND", 70.0f * U, 2, -1);
            act("STAND >", 70.0f * U, 2, 1);
            bx += 10.0f * U;
            act("ARRIVE 5 MIN EARLIER", 150.0f * U, 0, -5);
            act("ARRIVE 5 MIN LATER", 140.0f * U, 0, 5);
            bx += 10.0f * U;
            act("LEAVE 5 MIN EARLIER", 144.0f * U, 1, -5);
            act("LEAVE 5 MIN LATER", 134.0f * U, 1, 5);
            bx += 10.0f * U;
            if (button({bx, by, 110.0f * U, 13.0f * U}, "SHOW IN 3D", false, mp)) { sel = ofSel; selPax = -1; follow = sim->visible(*f); page = 0; return; }
            txt(fit(ofMsg.empty() ? std::string("A STAND CAN BE CHANGED UNTIL THE AIRCRAFT IS ON FINAL, ARRIVAL UNTIL IT CALLS IN, DEPARTURE UNTIL THE DOORS CLOSE.") : ofMsg, body.width),
                x, by + 16.0f * U, ofMsg.empty() ? cDosGray : cDosYel);
        }
    } else if (t == 2) {
        // ---- performance: where things wait, and what to do about it
        DayBook d = sim->sumDays(1);
        txt("WHERE PEOPLE AND AIRCRAFT WAIT - AND WHAT TO DO ABOUT IT.", x, y, WHITE);
        y += lh * 1.5f;
        txt("PASSENGER LINES (THIS HOUR AND THE HOUR BEFORE)", x, y, cDosYel);
        y += lh;
        {
            const float cx[] = {0, 124, 208, 262, 330, 440, 510, 600, 716};
            const char* hd[] = {"SERVICE", "POSITIONS", "OPEN", "IN LINE", "LONGEST LINE", "SERVED", "AVG WAIT", "LONGEST WAIT", "WHAT TO DO"};
            for (int i = 0; i < 9; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
            y += lh;
            rule(x, right, y - 2.0f * U);
            std::vector<QueueReport> q;
            sim->queueReports(q);
            if (q.empty()) { txt("NO DESKS OR CHECKPOINTS IN THE TERMINAL YET", x, y, cDosGray); y += lh; }
            for (auto& r : q) {
                int role = roleOfKind(r.kind);
                bool lanes = r.kind == SV_SECURITY, machine = role < 0;
                bool shortStaff = role >= 0 && sim->hired[role] < sim->staffNeed(role) && r.open < r.positions;
                std::string adv = "OK";
                Color c = WHITE, ac = cOk;
                if (r.inLine > 0 && shortStaff) { adv = std::string("POSITIONS CLOSED FOR LACK OF PEOPLE: HIRE ") + Sim::staffDef(role).name + " (H)"; ac = cWarn; }
                else if (r.avgWait > 480 || r.maxWait > 900) {
                    adv = std::string("TOO SLOW: BUILD MORE ") + (lanes ? "LANES" : machine ? "MACHINES" : r.kind == SV_PASSPORT ? "BOOTHS" : "DESKS") + " IN THE TERMINAL EDITOR";
                    if (r.kind == SV_CHECKIN) adv += ", OR OPEN CHECK-IN EARLIER (4 TIMES)";
                    ac = cWarn;
                } else if (r.avgWait > 240 || r.maxWait > 480) { adv = "GETTING LONG AT PEAK TIMES"; ac = cDosYel; }
                else if (r.served == 0 && r.inLine == 0) { adv = "NOT USED IN THE LAST TWO HOURS"; ac = cDosGray; }
                if (ac.r == cWarn.r && ac.g == cWarn.g) c = cDosYel;
                txt(svcName(r.kind), x + cx[0] * U, y, c);
                txt(TextFormat("%d", r.positions), x + cx[1] * U, y, c);
                txt(TextFormat("%d", r.open), x + cx[2] * U, y, c);
                txt(TextFormat("%d", r.inLine), x + cx[3] * U, y, c);
                txt(TextFormat("%d", r.longest), x + cx[4] * U, y, c);
                txt(TextFormat("%d", r.served), x + cx[5] * U, y, c);
                txt(TextFormat("%.1f MIN", r.avgWait / 60), x + cx[6] * U, y, c);
                txt(TextFormat("%.1f MIN", r.maxWait / 60), x + cx[7] * U, y, c);
                txt(fit(adv, right - (x + cx[8] * U)), x + cx[8] * U, y, ac);
                y += lh;
            }
        }
        y += lh * 0.7f;
        txt("STANDS (TODAY)", x, y, cDosYel);
        y += lh;
        {
            int n[3] = {0, 0, 0}, used[3] = {0, 0, 0};
            for (auto& s : ap->stands) {
                if (s.use == 1) continue;
                int c = std::max(0, std::min(2, s.cls()));
                n[c]++;
                for (auto& f : sim->flights) if (f.stand == s.id && (f.ph == Phase::Parked || f.ph == Phase::PushWait)) { used[c]++; break; }
            }
            const AircraftInfo* ref = aircraftById("A320");
            const float sx[] = {0, 124, 208, 330, 510};
            const char* sh[] = {"CLASS", "STANDS", "OCCUPIED NOW", "STAND FEE PER SEAT", "HOW PASSENGERS GET THERE"};
            const char* how[] = {"THROUGH THE BRIDGE, FROM A JETWAY GATE ON FLOOR 1 OR 2", "ON FOOT, FROM A GROUND GATE (THE STAND IS AT THE TERMINAL)", "BY APRON BUS, FROM A GROUND GATE"};
            for (int i = 0; i < 5; i++) txt(sh[i], x + sx[i] * U, y, cDosCyan);
            y += lh;
            rule(x, right, y - 2.0f * U);
            for (int c = 0; c < 3; c++) {
                Color cc = n[c] ? WHITE : cDosGray;
                txt(standClassName(c), x + sx[0] * U, y, cc);
                txt(TextFormat("%d", n[c]), x + sx[1] * U, y, cc);
                txt(TextFormat("%d", used[c]), x + sx[2] * U, y, cc);
                txt(TextFormat("%.2f", ref ? sim->standFee(ref, c) / (float)ref->seats : 0.0f), x + sx[3] * U, y, cc);
                txt(how[c], x + sx[4] * U, y, cDosGray);
                y += lh;
            }
            y += 3.0f * U;
            txt(TextFormat("DEPARTURES %d     MORE THAN 15 MIN LATE: %d     AVERAGE DELAY %.1f MIN", d.flights, d.late, d.flights ? d.delayMin / d.flights : 0.0), x, y,
                d.late * 5 > d.flights && d.flights > 4 ? cDosYel : WHITE);
            y += lh;
            txt(TextFormat("ARRIVALS THAT FOUND THEIR STAND OCCUPIED:   %d WAITED ON THE GROUND (%.0f MIN IN ALL)     %d WERE GIVEN ANOTHER STAND     %d WAITED MORE THAN 10 MIN IN THE AIR (%.0f MIN IN ALL)",
                           d.groundWaits, d.groundWaitMin, d.standChanges, d.skyHolds, d.skyHoldMin),
                x, y, d.skyHolds > 3 ? cDosYel : WHITE);
            y += lh;
            txt(TextFormat("VISITS ON A WORSE STAND THAN CONTRACTED: %d   (COMPENSATION PAID: %s)     DIVERTED: %s", d.downgrades, money(d.v[L_PEN_STAND]),
                           money(d.v[L_PEN_DIVERT] / 1500.0)),
                x, y, d.downgrades > 0 ? cOrange : WHITE);
            y += lh;
            std::string adv = "STANDS ARE COPING.";
            Color ac = cOk;
            if (d.skyHolds > 3 || d.v[L_PEN_DIVERT] > 0) { adv = "AIRCRAFT WAIT IN THE AIR: BUILD STANDS (REMOTE ONES ARE CHEAP), MOVE SLOTS APART (1 CONTRACTS, 2 SCHEDULE) OR ALLOW A LONGER GROUND WAIT (4 TIMES)."; ac = cWarn; }
            else if (d.downgrades > 2) { adv = "MANY VISITS ON A WORSE STAND THAN CONTRACTED: BUILD MORE STANDS OF THE CLASS THE AIRLINES ASK FOR, OR CANCEL A CONTRACT."; ac = cOrange; }
            else if (d.standChanges + d.groundWaits > 6) { adv = "STANDS ARE OFTEN STILL OCCUPIED WHEN THE NEXT AIRCRAFT COMES: LEAVE MORE TIME BETWEEN TWO FLIGHTS (4 TIMES) OR FIND WHAT MAKES DEPARTURES LATE."; ac = cDosYel; }
            txt(fit(adv, body.width), x, y, ac);
            y += lh;
        }
        y += lh * 0.7f;
        txt("GROUND EQUIPMENT AND TEAMS (TODAY)", x, y, cDosYel);
        y += lh;
        {
            const float cx[] = {0, 170, 230, 310, 510};
            const char* hd[] = {"WHAT", "HAVE", "OUT NOW", "AIRCRAFT WAITED FOR ONE", "WHAT TO DO"};
            for (int i = 0; i < 5; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
            y += lh;
            rule(x, right, y - 2.0f * U);
            int drivers = sim->hired[SR_DRIVER], out = sim->staffBusy(SR_DRIVER);
            for (int k = 0; k < V_KINDS && y + lh <= bottom; k++) {
                int have = 0, busy = 0;
                for (auto& v : sim->vehicles) if (v.kind == k) { have++; if (v.flight >= 0 || v.state != 0) busy++; }
                double w = d.vehWait[k];
                std::string adv = "OK";
                Color ac = cOk;
                if (have == 0) { adv = "NONE: DRAW A VEHICLE PARK ON THE DESIGN MAP"; ac = cDosGray; }
                else if (w > 20 && busy < have && out >= drivers) { adv = "VEHICLES STAND IDLE FOR LACK OF DRIVERS: HIRE DRIVERS (H)"; ac = cWarn; }
                else if (w > 20) { adv = std::string("TOO FEW: DRAW ANOTHER ") + (k == V_FUEL ? "FUEL TRUCK PARK" : k == V_BUS ? "BUS PARK" : "GSE PARK") + " ON THE DESIGN MAP"; ac = cWarn; }
                else if (w > 5) { adv = "SHORT AT PEAK TIMES"; ac = cDosYel; }
                txt(vehPlural(k), x + cx[0] * U, y, WHITE);
                txt(TextFormat("%d", have), x + cx[1] * U, y, WHITE);
                txt(TextFormat("%d", busy), x + cx[2] * U, y, WHITE);
                txt(TextFormat("%.0f MIN", w), x + cx[3] * U, y, w > 20 ? cDosYel : WHITE);
                txt(fit(adv, right - (x + cx[4] * U)), x + cx[4] * U, y, ac);
                y += lh;
            }
            for (int k = 0; k < 2 && y + lh <= bottom; k++) {
                int role = k == 0 ? SR_RAMP : SR_CLEANER;
                double w = d.teamWait[k];
                txt(k == 0 ? "RAMP TEAMS (2 AGENTS)" : "CLEANING TEAMS (2)", x + cx[0] * U, y, WHITE);
                txt(TextFormat("%d", sim->hired[role] / 2), x + cx[1] * U, y, WHITE);
                txt(TextFormat("%d", sim->staffBusy(role) / 2), x + cx[2] * U, y, WHITE);
                txt(TextFormat("%.0f MIN", w), x + cx[3] * U, y, w > 20 ? cDosYel : WHITE);
                txt(w > 20 ? TextFormat("TOO FEW: HIRE %s (H)", Sim::staffDef(role).name) : w > 5 ? "SHORT AT PEAK TIMES" : "OK", x + cx[4] * U, y, w > 20 ? cWarn : w > 5 ? cDosYel : cOk);
                y += lh;
            }
        }
        if (y + lh * 1.6f <= bottom) txt("CLICK AN AIRCRAFT OR A PASSENGER IN THE 3D VIEW TO SEE WHAT EXACTLY IT IS WAITING FOR.", x, y + lh * 0.6f, cDosGray);
    } else if (t == 3) {
        // ---- the operating times
        txt("THE TIMES THE AIRPORT WORKS BY. CHANGE THEM WITH - AND + (THEY APPLY FROM NOW ON AND ARE SAVED WITH THE AIRPORT).", x, y, WHITE);
        y += lh * 2;
        for (int i = 0; i < OT_COUNT; i++) {
            const OpTimeDef& d = Sim::optDef(i);
            bool changed = sim->opt[i] != d.def;
            txt(d.name, x, y, cDosYel);
            float bx = x + 250.0f * U;
            if (step(bx, y, "-", mp)) sim->setOpt(i, sim->opt[i] - d.step);
            txt(TextFormat("%d MIN", sim->opt[i]), bx + 24.0f * U, y, changed ? cOk : WHITE);
            if (step(bx + 76.0f * U, y, "+", mp)) sim->setOpt(i, sim->opt[i] + d.step);
            txt(TextFormat("NORMAL %d   (FROM %d TO %d)", d.def, d.mn, d.mx), bx + 104.0f * U, y, cDosGray);
            if (changed && button({bx + 300.0f * U, y - 1.0f * U, 60.0f * U, 11.0f * U}, "RESET", false, mp)) sim->setOpt(i, d.def);
            y += lh;
            txt(fit(d.help, body.width - 12.0f * U), x + 12.0f * U, y, WHITE);
            y += lh * 1.7f;
        }
        y += lh * 0.5f;
        rule(x, right, y - 2.0f * U);
        txt("SINGLE FLIGHTS: 2 SCHEDULE - CLICK A FLIGHT TO GIVE IT ANOTHER STAND OR TO MOVE ITS ARRIVAL OR DEPARTURE.", x, y, cDosGray);
        y += lh;
        txt("WHOLE CONTRACTS: 1 CONTRACTS - THE - AND + IN THE COLUMN 'MOVED' SHIFT ALL SLOTS OF A CONTRACT BY 15 MINUTES.", x, y, cDosGray);
    } else {
        // ---- the rule book
        int n = 0;
        const char* const* lines = simRules(n);
        // two columns when the window is wide enough for them
        int rows = std::max(1, (int)((bottom - y) / lh));
        int cols = body.width > 1356.0f * U ? 2 : 1;
        float colW = body.width / cols;
        scroll[3] = std::max(0.0f, std::min(scroll[3] - wheel * 3, std::max(0.0f, (float)n - rows * cols)));
        if (n > rows * cols) txt(TextFormat("WHEEL = SCROLL   (LINE %d OF %d)", (int)scroll[3] + 1, n), right - 300.0f * U, bottom + 2.0f * U, cDosGray);
        for (int i = (int)scroll[3], k = 0; i < n && k < rows * cols; i++, k++) {
            bool head = lines[i][0] == '#';
            if (head && k % rows == rows - 1 && k / rows < cols - 1) k++;   // a heading does not stay behind at the foot of a column
            float lx = x + (k / rows) * colW, ly = y + (k % rows) * lh;
            txt(fit(head ? lines[i] + 2 : lines[i], colW - 16.0f * U), lx + (head ? 0.0f : 12.0f * U), ly, head ? cDosYel : WHITE);
        }
    }
}

// ---------------------------------------------------------------- CFO

void View3D::cfoPage(Rectangle body, Vector2 mp, bool click) {
    (void)mp;
    (void)click;
    float x = body.x, y = body.y, right = body.x + body.width, bottom = body.y + body.height;
    float lh = 12.0f * U;
    if (tab[2] == 2) { fuelTab(body, mp); return; }
    if (tab[2] == 3) { cashTab(body, mp); return; }
    if (tab[2] == 4) { bankTab(body, mp); return; }
    if (tab[2] == 0) {
        // ---- profit and loss
        DayBook cols[4];
        size_t nb = sim->books.size();
        cols[0] = sim->sumDays(1);
        if (nb >= 2) cols[1] = sim->books[nb - 2];
        cols[2] = sim->sumDays(7);
        cols[3] = sim->sumDays(0);
        const float cr[] = {380, 480, 590, 700};   // right edges of the number columns
        const char* hd[] = {"TODAY", "YESTERDAY", "LAST 7 DAYS", "ALL TIME"};
        txt("EVERY AMOUNT THAT COMES IN OR GOES OUT IS BOOKED UNDER A HEADING. THE AIRLINE PAYS WHEN ITS AIRCRAFT IS PUSHED BACK; WAGES AND UPKEEP RUN ALL DAY.", x, y, WHITE);
        y += lh * 1.5f;
        for (int c = 0; c < 4; c++) txtR(hd[c], x + cr[c] * U, y, cDosCyan);
        y += lh;
        rule(x, x + 710.0f * U, y - 2.0f * U);
        auto row = [&](const char* name, const double v[4], Color c, bool sign) {
            txt(name, x + (sign ? 0.0f : 12.0f * U), y, c);
            for (int k = 0; k < 4; k++) {
                Color cc = c;
                if (sign) cc = v[k] < -0.5 ? cWarn : cOk;
                txtR(TextFormat("%s%s", sign && v[k] > 0.5 ? "+" : "", money(v[k])), x + cr[k] * U, y, cc);
            }
            y += lh;
        };
        txt("INCOME", x, y, cDosYel);
        y += lh;
        auto any = [&](int i) { for (int k = 0; k < 4; k++) if (fabs(cols[k].v[i]) > 0.5) return true; return false; };
        for (int i = 0; i < L_INCOME_END; i++) {
            if (!any(i)) continue;   // a heading nothing was booked under yet
            double v[4];
            for (int k = 0; k < 4; k++) v[k] = cols[k].v[i];
            row(Sim::ledgerName(i), v, WHITE, false);
        }
        {
            double v[4];
            for (int k = 0; k < 4; k++) v[k] = cols[k].income();
            rule(x + 300.0f * U, x + 710.0f * U, y - 1.0f * U);
            row("TOTAL INCOME", v, cOk, false);
        }
        y += lh * 0.5f;
        txt("COSTS", x, y, cDosYel);
        y += lh;
        for (int i = L_INCOME_END; i < L_COUNT; i++) {
            if (!any(i)) continue;
            double v[4];
            for (int k = 0; k < 4; k++) v[k] = cols[k].v[i];
            row(Sim::ledgerName(i), v, i >= L_PEN_STAND && i <= L_PEN_BREACH ? cOrange : WHITE, false);
        }
        {
            double v[4];
            for (int k = 0; k < 4; k++) v[k] = cols[k].cost();
            rule(x + 300.0f * U, x + 710.0f * U, y - 1.0f * U);
            row("TOTAL COSTS", v, cWarn, false);
            y += lh * 0.5f;
            for (int k = 0; k < 4; k++) v[k] = cols[k].income() - cols[k].cost();
            rule(x, x + 710.0f * U, y - 2.0f * U);
            row("RESULT", v, WHITE, true);
        }
        // at the right: cash and what a day costs and brings as things stand
        {
            float rx = x + 760.0f * U, ry = body.y + lh * 1.5f;
            Sim::Forecast fc = sim->forecastDay();
            double exp = fc.in();
            int perDay = 0;
            for (size_t i = 0; i < sim->offers.size(); i++)
                if (sim->offers[i].active) perDay += sim->offers[i].perDay;
            double wages = sim->wagesPerDay(), upkeep = sim->upkeepPerDay() + fc.interest;
            int people = 0;
            for (int r = 0; r < SR_COUNT; r++) people += sim->hired[r];
            txt("AS THINGS STAND", rx, ry, cDosYel);
            ry += lh;
            auto line = [&](const char* name, double v, Color c, bool sign) {
                txt(name, rx, ry, WHITE);
                txtR(TextFormat("%s%s", sign && v > 0.5 ? "+" : "", money(v)), rx + 400.0f * U, ry, c);
                ry += lh;
            };
            line(sim->sandbox ? "CASH (SANDBOX: IT NEVER RUNS OUT)" : "CASH", sim->money, sim->money < 0 ? cWarn : cOk, false);
            if (sim->loan > 0.5) line("OWED TO THE BANK", -sim->loan, cOrange, false);
            ry += lh * 0.5f;
            line(TextFormat("CONTRACTS (%d FLIGHTS A DAY), GA, SHOPS, RENT, PER DAY", perDay), exp, WHITE, false);
            line(TextFormat("WAGES: %d PEOPLE AND 3 MANAGERS, PER DAY", people), -wages, WHITE, false);
            line("UPKEEP AND INTEREST, PER DAY", -upkeep, WHITE, false);
            DrawLineEx({rx, ry - 1.0f * U}, {rx + 400.0f * U, ry - 1.0f * U}, 1, cDosCyan);
            line("EXPECTED RESULT PER DAY (BEFORE COMPENSATIONS)", exp - wages - upkeep, exp - wages - upkeep < 0 ? cWarn : cOk, true);
            ry += lh * 0.5f;
            txt("TOO LITTLE LEFT? SIGN MORE CONTRACTS (O), BUILD THE STANDS THEY", rx, ry, cDosGray);
            ry += lh;
            txt("NEED, OR HIRE FEWER PEOPLE THAN POSITIONS (H) AND WATCH THE LINES.", rx, ry, cDosGray);
        }
        // the last days
        y += lh * 0.8f;
        txt("DAY BY DAY", x, y, cDosYel);
        y += lh;
        const float cx[] = {0, 130, 260, 360, 460, 560};
        const char* dh[] = {"DAY", "DEPARTURES", "LATE (>15 MIN)", "INCOME", "COSTS", "RESULT"};
        txt(dh[0], x, y, cDosCyan);
        for (int i = 1; i < 6; i++) txtR(dh[i], x + cx[i] * U + 60.0f * U, y, cDosCyan);
        y += lh;
        rule(x, right, y - 2.0f * U);
        double mx = 1;
        for (auto& b : sim->books) mx = std::max(mx, std::max(b.income(), b.cost()));
        if (sim->books.empty()) txt("NOTHING BOOKED YET", x, y, cDosGray);
        for (int i = (int)nb - 1, k = 0; i >= 0 && y + lh <= bottom; i--, k++) {
            const DayBook& b = sim->books[i];
            double res = b.income() - b.cost();
            txt(k == 0 ? "TODAY (SO FAR)" : k == 1 ? "YESTERDAY" : TextFormat("%d DAYS AGO", k), x, y, WHITE);
            txtR(TextFormat("%d", b.flights), x + cx[1] * U + 60.0f * U, y, WHITE);
            txtR(TextFormat("%d", b.late), x + cx[2] * U + 60.0f * U, y, b.late ? cDosYel : WHITE);
            txtR(money(b.income()), x + cx[3] * U + 60.0f * U, y, WHITE);
            txtR(money(b.cost()), x + cx[4] * U + 60.0f * U, y, WHITE);
            txtR(TextFormat("%s%s", res > 0.5 ? "+" : "", money(res)), x + cx[5] * U + 60.0f * U, y, res < 0 ? cWarn : cOk);
            // income (green) against costs (red)
            float bx = x + 650.0f * U, bw = std::max(40.0f * U, right - bx - 4.0f * U);
            DrawRectangleRec({bx, y + 1.0f * U, bw * (float)(b.income() / mx), 4.0f * U}, cOk);
            DrawRectangleRec({bx, y + 5.0f * U, bw * (float)(b.cost() / mx), 4.0f * U}, cWarn);
            y += lh;
        }
    } else {
        // ---- what every airline brought in, and the fees
        txt("WHAT EVERY AIRLINE BROUGHT IN SINCE THE AIRPORT OPENED.", x, y, WHITE);
        y += lh * 1.5f;
        const float cx[] = {0, 190, 290, 400, 520, 640, 760, 860};
        const char* hd[] = {"AIRLINE", "VISITS", "LATE (>15 MIN)", "AVERAGE DELAY", "ON A WORSE STAND", "PAID", "COMPENSATION", "NET"};
        txt(hd[0], x, y, cDosCyan);
        for (int i = 1; i < 8; i++) txtR(hd[i], x + cx[i] * U, y, cDosCyan);
        y += lh;
        rule(x, right, y - 2.0f * U);
        AirlineBook sum;
        // the airlines that have a contract or have flown here, as many as there is room for (the
        // sum is of all of them)
        std::vector<int> list;
        std::vector<char> has(kAirlineCount, 0);
        for (auto& o : sim->offers) if (o.active) has[o.airline] = 1;
        for (int a = 0; a < kAirlineCount; a++) if (has[a] || sim->airlineBook[a].flights) list.push_back(a);
        float tableBottom = bottom - lh * 9.0f;
        int rowsFit = std::max(1, (int)((tableBottom - y) / lh));
        scroll[7] = std::max(0.0f, std::min(scroll[7] - (GetMouseWheelMove() + mobileScroll()) * 3, std::max(0.0f, (float)list.size() - rowsFit)));
        for (int a = 0; a < kAirlineCount; a++) {
            const AirlineBook& b = sim->airlineBook[a];
            sum.flights += b.flights; sum.late += b.late; sum.downgrades += b.downgrades;
            sum.income += b.income; sum.penalty += b.penalty; sum.delayMin += b.delayMin;
        }
        if (list.empty()) { txt("NO AIRLINE HAS A CONTRACT YET (COO, KEY O)", x, y, cDosGray); y += lh; }
        for (size_t k = (size_t)scroll[7]; k < list.size() && y + lh <= tableBottom; k++) {
            int a = list[k];
            const AirlineBook& b = sim->airlineBook[a];
            Color c = b.flights ? WHITE : cDosGray;
            txt(TextFormat("%s  (%s)%s", Sim::airline(a).name, carrierName(Sim::airline(a).kind), has[a] ? "" : "   NO CONTRACT"), x, y, c);
            txtR(TextFormat("%d", b.flights), x + cx[1] * U, y, c);
            txtR(TextFormat("%d", b.late), x + cx[2] * U, y, b.late ? cDosYel : c);
            txtR(b.flights ? TextFormat("%.1f MIN", b.delayMin / b.flights) : "-", x + cx[3] * U, y, c);
            txtR(TextFormat("%d", b.downgrades), x + cx[4] * U, y, b.downgrades ? cOrange : c);
            txtR(money(b.income), x + cx[5] * U, y, c);
            txtR(money(-b.penalty), x + cx[6] * U, y, b.penalty > 0 ? cOrange : c);
            txtR(money(b.income - b.penalty), x + cx[7] * U, y, b.flights ? cOk : c);
            y += lh;
        }
        if (list.size() > (size_t)rowsFit) { txt(TextFormat("WHEEL = SCROLL   %d AIRLINES", (int)list.size()), right - 220.0f * U, y, cDosGray); y += lh; }
        rule(x, right, y - 1.0f * U);
        txt("ALL AIRLINES", x, y, cDosYel);
        txtR(TextFormat("%d", sum.flights), x + cx[1] * U, y, cDosYel);
        txtR(TextFormat("%d", sum.late), x + cx[2] * U, y, cDosYel);
        txtR(sum.flights ? TextFormat("%.1f MIN", sum.delayMin / sum.flights) : "-", x + cx[3] * U, y, cDosYel);
        txtR(TextFormat("%d", sum.downgrades), x + cx[4] * U, y, cDosYel);
        txtR(money(sum.income), x + cx[5] * U, y, cDosYel);
        txtR(money(-sum.penalty), x + cx[6] * U, y, cDosYel);
        txtR(money(sum.income - sum.penalty), x + cx[7] * U, y, cDosYel);
        y += lh * 2;

        const AircraftInfo* ref = aircraftById("A320");
        float fee[3] = {4, 2, 0.6f}, down = 3;
        if (ref) {
            for (int c = 0; c < 3; c++) fee[c] = sim->standFee(ref, c) / (float)ref->seats;
            down = sim->downgradeFee(ref, 1) / (float)ref->seats;
        }
        auto kv = [&](const char* k, const char* v, Color c) {
            txt(k, x + 12.0f * U, y, c);
            txt(fit(v, body.width - 250.0f * U), x + 240.0f * U, y, c);
            y += lh;
        };
        txt("WHAT AN AIRLINE PAYS FOR EVERY VISIT", x, y, cDosYel);
        y += lh;
        kv("PASSENGER FEE", "12 FOR EVERY SEAT OF THE AIRCRAFT", WHITE);
        kv("PARKING", "3 FOR EVERY MINUTE OF THE PLANNED STAY", WHITE);
        kv("STAND FEE", TextFormat("PER SEAT:   JETWAY %.2f     CONTACT %.2f     REMOTE %.2f", fee[0], fee[1], fee[2]), WHITE);
        kv("", "AT THE RATE OF THE CLASS IT ASKED FOR - OR OF THE CHEAPER CLASS, IF IT WAS PUT ON A WORSE STAND.", cDosGray);
        kv("PRIVATE AIRCRAFT", "150 FOR THE VISIT AND 2 FOR EVERY MINUTE ON THE STAND", WHITE);
        y += lh * 0.5f;
        txt("WHAT THE AIRPORT PAYS WHEN THINGS GO WRONG", x, y, cDosYel);
        y += lh;
        kv("WORSE STAND THAN CONTRACTED", TextFormat("%.0f PER SEAT FOR EVERY CLASS DOWN (JETWAY > CONTACT > REMOTE)", down), WHITE);
        kv("PASSENGER LEFT BEHIND", "14 EACH (THE FLIGHT DID NOT WAIT ANY LONGER)", WHITE);
        kv("FLIGHT DIVERTED", "1,500 (IT WAITED TOO LONG IN THE AIR AND FLEW ELSEWHERE)", WHITE);
        kv("PASSENGER BOARDED UNSCREENED", "10 EACH (THERE IS A WAY ROUND THE SECURITY CHECK)", WHITE);
        y += lh * 0.5f;
        if (y + lh * 4 <= bottom) {
            txt("WHAT RUNS EVERY DAY", x, y, cDosYel);
            y += lh;
            kv("WAGES", "FOR EVERYBODY HIRED, AT WORK OR NOT (H = THE HR OFFICE), AND 1,500 FOR EACH OF THE THREE MANAGERS", WHITE);
            kv("UPKEEP", "PER STAND AND DAY: JETWAY 900, CONTACT 350, REMOTE 120, GENERAL AVIATION 80.   PER VEHICLE 120.   TERMINAL 0.12 PER M2 OF FLOOR.", WHITE);
            kv("RENT", "COMES IN FROM EVERY CLOSED ROOM WITH A DOOR THAT IS LET AS A SHOP, CAFE, RESTAURANT ...", WHITE);
        }
    }
}

// ---------------------------------------------------------------- HR

void View3D::hrPage(Rectangle body, Vector2 mp, bool click) {
    (void)click;
    float x = body.x, y = body.y, right = body.x + body.width;
    float lh = 12.0f * U;
    txt("EVERY DESK, LANE, BOOTH, VEHICLE AND AIRCRAFT NEEDS PEOPLE. A POSITION WITHOUT A PERSON STAYS CLOSED; EVERYBODY HIRED IS PAID ALL DAY, BUSY OR NOT.", x, y, WHITE);
    y += lh * 1.6f;
    Rectangle bA = {x, y - 1.0f * U, 400.0f * U, 14.0f * U};
    if (button(bA, sim->autoHire ? "AUTOMATIC HIRING: ON  (ONE PERSON FOR EVERY POSITION)" : "AUTOMATIC HIRING: OFF  (YOU DECIDE - CLICK TO SWITCH ON)", sim->autoHire, mp)) {
        sim->autoHire = !sim->autoHire;
        if (sim->autoHire) for (int r = 0; r < SR_COUNT; r++) sim->hired[r] = sim->staffNeed(r);
        sim->saveState();
    }
    {   // everybody the positions need, in one click
        int missing = 0;
        for (int r = 0; r < SR_COUNT; r++) missing += std::max(0, sim->staffNeed(r) - sim->hired[r]);
        Rectangle bM = {bA.x + bA.width + 10.0f * U, bA.y, 250.0f * U, bA.height};
        if (missing > 0) {
            if (button(bM, TextFormat("HIRE ALL %d MISSING PEOPLE", missing), false, mp)) {
                for (int r = 0; r < SR_COUNT; r++) if (sim->hired[r] < sim->staffNeed(r)) sim->hire(r, sim->staffNeed(r) - sim->hired[r]);
                sim->saveState();
            }
        } else txt("EVERY POSITION HAS ITS PERSON", bM.x + 4.0f * U, y + 1.0f * U, cOk);
        txt(sim->autoHire ? "SAFE BUT DEAR. HIRE / FIRE BELOW TO TAKE OVER: FEWER PEOPLE COST LESS, BUT THINGS START TO WAIT."
                          : "HIRE +1 / +5 TAKES PEOPLE ON, FIRE LETS ONE GO. NEW PEOPLE START AT ONCE.",
            bM.x + bM.width + 12.0f * U, y + 1.0f * U, cDosGray);
    }
    y += lh * 2;
    const float cx[] = {0, 150, 214, 390, 474, 570, 650, 750};
    const char* hd[] = {"WHO", "NEEDED", "HIRED", "AT WORK NOW", "MOST TODAY", "WAGE / DAY", "COST / DAY", "WHERE THEY WORK  /  WHAT HAPPENS"};
    for (int i = 0; i < 8; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
    y += lh;
    rule(x, right, y - 2.0f * U);
    int people = 0, shortBy = 0;
    bool five = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    for (int r = 0; r < SR_COUNT; r++) {
        const StaffDef& d = Sim::staffDef(r);
        int need = sim->staffNeed(r), have = sim->hired[r], busy = sim->staffBusy(r), peak = sim->staffPeak[r];
        people += have;
        Color c = have < need ? cDosYel : WHITE;
        txt(d.name, x + cx[0] * U, y, c);
        txt(TextFormat("%d", need), x + cx[1] * U, y, c);
        float hx = x + cx[2] * U;
        if (button({hx, y - 1.0f * U, 34.0f * U, 11.0f * U}, "FIRE", false, mp)) sim->hire(r, five ? -5 : -1);
        txt(TextFormat("%d", have), hx + 42.0f * U, y, have < need ? cDosYel : have > need ? cDosCyan : cOk);
        if (button({hx + 70.0f * U, y - 1.0f * U, 50.0f * U, 11.0f * U}, "HIRE +1", have < need, mp)) sim->hire(r, five ? 5 : 1);
        if (button({hx + 124.0f * U, y - 1.0f * U, 30.0f * U, 11.0f * U}, "+5", false, mp)) sim->hire(r, 5);
        txt(TextFormat("%d", busy), x + cx[3] * U, y, busy >= have && have > 0 ? cDosYel : WHITE);
        txt(TextFormat("%d", peak), x + cx[4] * U, y, peak >= have && have > 0 ? cDosYel : WHITE);
        txt(money(d.wage), x + cx[5] * U, y, WHITE);
        txt(money((double)d.wage * have), x + cx[6] * U, y, WHITE);
        std::string note = d.where;
        Color nc = cDosGray;
        if (have < need) {
            shortBy += need - have;
            const char* what = r == SR_CHECKIN ? "CHECK-IN AND TICKET DESKS STAY CLOSED" : r == SR_GATE ? "GATE DESKS STAY CLOSED, BOARDING IS SLOWER"
                             : r == SR_SECURITY ? "SECURITY LANES STAY CLOSED, THE LINE GROWS" : r == SR_POLICE ? "PASSPORT BOOTHS STAY CLOSED"
                             : r == SR_RAMP ? "AN ARRIVED AIRCRAFT WAITS UNTIL A TEAM IS FREE" : r == SR_DRIVER ? "VEHICLES STAY PARKED ALTHOUGH THEY ARE NEEDED"
                             : "CABINS WAIT FOR CLEANING, BOARDING STARTS LATER";
            note = TextFormat("%d FEWER THAN POSITIONS - WHEN ALL ARE NEEDED: %s", need - have, what);
            nc = peak >= have ? cWarn : cDosYel;
        } else if (have > need) { note = TextFormat("%d MORE THAN THERE ARE POSITIONS: THEY ARE PAID FOR NOTHING", have - need); nc = cDosCyan; }
        txt(fit(note, right - (x + cx[7] * U)), x + cx[7] * U, y, nc);
        y += lh * 1.25f;
    }
    rule(x, right, y - 1.0f * U);
    y += 2.0f * U;
    txt("MANAGEMENT: COO, CFO, HR MANAGER", x + cx[0] * U, y, WHITE);
    txt("3", x + cx[2] * U + 42.0f * U, y, WHITE);
    txt(money(1500), x + cx[5] * U, y, WHITE);
    txt(money(4500), x + cx[6] * U, y, WHITE);
    y += lh * 1.25f;
    txt(TextFormat("ALL TOGETHER: %d PEOPLE", people + 3), x + cx[0] * U, y, cDosYel);
    txt(TextFormat("WAGES %s A DAY", money(sim->wagesPerDay())), x + cx[5] * U, y, cDosYel);
    y += lh * 2;
    std::string warn = sim->staffWarning();
    if (!warn.empty()) { txt(fit("WARNING: " + warn, body.width), x, y, cDosYel); y += lh * 1.5f; }
    else if (shortBy == 0) { txt("EVERY POSITION HAS ITS PERSON.", x, y, cOk); y += lh * 1.5f; }
    txt("HOW TO READ THIS", x, y, cDosYel);
    y += lh;
    const char* help[][2] = {
        {"NEEDED", "ONE PERSON FOR EVERY POSITION THE DESIGN HAS: EVERY DESK AND LANE, TWO RAMP AGENTS FOR EVERY AIRLINE STAND, A DRIVER FOR EVERY VEHICLE."},
        {"AT WORK NOW", "HOW MANY OF THEM ARE BUSY THIS MINUTE.   MOST TODAY = THE MOST THAT WERE BUSY AT THE SAME TIME TODAY."},
        {"", "IF 'MOST TODAY' STAYS WELL BELOW 'HIRED', YOU CAN DO WITH FEWER PEOPLE. IF IT REACHES 'HIRED', SOMETHING IS WAITING FOR THEM."},
        {"WHO WAITS", "COO (O) > 3 PERFORMANCE SHOWS THE LINES, AND HOW LONG AIRCRAFT WAITED FOR TEAMS AND VEHICLES. OR CLICK AN AIRCRAFT IN THE 3D VIEW."},
        {"MORE DESKS", "NEW DESKS, LANES, STANDS AND VEHICLE PARKS ARE BUILT ON THE DESIGN MAP (TAB). THEIR POSITIONS THEN APPEAR HERE."},
    };
    for (auto& h : help) {
        txt(h[0], x + 12.0f * U, y, cDosCyan);
        txt(fit(h[1], body.width - 130.0f * U), x + 120.0f * U, y, WHITE);
        y += lh;
    }
}

// ---------------------------------------------------------------- COO: the vehicle fleet

void View3D::fleetTab(Rectangle body, Vector2 mp) {
    float x = body.x, y = body.y, right = body.x + body.width;
    float lh = 12.0f * U;
    txt("THE AIRPORT OWNS ITS GROUND VEHICLES. THEY WAIT IN THE BAYS OF THE VEHICLE PARKS AND DRIVE OUT WHEN AN AIRCRAFT NEEDS THEM - EACH WITH A DRIVER (HR).", x, y, WHITE);
    y += lh;
    txt("NO VEHICLE FREE, OR NOBODY TO DRIVE IT: THE AIRCRAFT WAITS AND IS LATE. AN APRON BUS CARRIES 40 PASSENGERS; A FUEL TRUCK HOLDS 40 T AND FILLS UP AT THE FUEL DEPOT.", x, y, WHITE);
    y += lh * 1.6f;
    int bays = sim->parkBays();
    if (bays == 0) {
        txt("NO VEHICLE PARK YET: EVERY STAND KEEPS ITS OWN EQUIPMENT. DRAW A VEHICLE PARK ON THE DESIGN MAP (KEY V) TO RUN A FLEET THAT YOU BUY AND SELL HERE.", x, y, cDosYel);
        return;
    }
    // automatic buying
    Rectangle ba = {x, y - 1.0f * U, 250.0f * U, 13.0f * U};
    if (button(ba, sim->autoFleet ? "AUTO: THE COO BUYS WHAT IS NEEDED - ON" : "AUTO: THE COO BUYS WHAT IS NEEDED - OFF", sim->autoFleet, mp)) sim->autoFleet = !sim->autoFleet;
    int parked = 0;
    for (int k = 0; k < V_KINDS; k++) parked += sim->fleetParked(k);
    txt(TextFormat("BAYS IN THE VEHICLE PARKS: %d, %d TAKEN     CASH %s", bays, parked, money(sim->money)), ba.x + ba.width + 16.0f * U, y + 1.0f * U, WHITE);
    y += lh * 1.7f;
    const float cx[] = {0, 150, 210, 300, 370, 450, 540, 630, 716, 810};
    const char* hd[] = {"VEHICLE", "OWNED", "IN A BAY", "OUT NOW", "NEEDED", "PRICE", "SELLS FOR", "", "", "WHAT TO DO"};
    for (int i = 0; i < 10; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
    y += lh;
    rule(x, right, y - 2.0f * U);
    for (int k = 0; k < V_KINDS; k++) {
        int own = sim->fleet[k], inBay = sim->fleetParked(k), need = sim->fleetNeed(k), out = 0;
        for (auto& v : sim->vehicles) if (v.kind == k && (v.flight >= 0 || v.state != 0)) out++;
        Color c = own < need ? cDosYel : WHITE;
        txt(vehPlural(k), x + cx[0] * U, y + 1.0f * U, c);
        txt(TextFormat("%d", own), x + cx[1] * U, y + 1.0f * U, c);
        txt(TextFormat("%d", inBay), x + cx[2] * U, y + 1.0f * U, inBay < own ? cWarn : c);
        txt(TextFormat("%d", out), x + cx[3] * U, y + 1.0f * U, c);
        txt(TextFormat("%d", need), x + cx[4] * U, y + 1.0f * U, c);
        txt(money(Sim::vehiclePrice(k)), x + cx[5] * U, y + 1.0f * U, WHITE);
        txt(money(Sim::vehiclePrice(k) * 0.5), x + cx[6] * U, y + 1.0f * U, cDosGray);
        if (button({x + cx[7] * U, y - 1.0f * U, 80.0f * U, 14.0f * U}, TextFormat("BUY %s", k == V_BUS ? "BUS" : k == V_FUEL ? "TRUCK" : k == V_BAGS ? "TRAIN" : k == V_TUG ? "TUG" : "STAIRS"), false, mp))
            fleetMsg = sim->buyVehicle(k);
        if (button({x + cx[8] * U, y - 1.0f * U, 86.0f * U, 14.0f * U}, TextFormat("SELL %s", k == V_BUS ? "BUS" : k == V_FUEL ? "TRUCK" : k == V_BAGS ? "TRAIN" : k == V_TUG ? "TUG" : "STAIRS"), false, mp))
            fleetMsg = sim->sellVehicle(k);
        std::string adv = "OK";
        Color ac = cOk;
        if (inBay < own) { adv = "NOT EVERY ONE FINDS A BAY: MAKE A VEHICLE PARK BIGGER"; ac = cWarn; }
        else if (own < need) { adv = TextFormat("BUY %d MORE", need - own); ac = cDosYel; }
        else if (own > need + 2) { adv = "MORE THAN THE STANDS NEED: SELL SOME"; ac = cDosGray; }
        txt(fit(adv, right - (x + cx[9] * U)), x + cx[9] * U, y + 1.0f * U, ac);
        y += lh * 1.5f;
    }
    y += lh * 0.5f;
    if (!fleetMsg.empty()) { txt(fit(fleetMsg, body.width), x, y, cDosYel); y += lh; }
    std::string w = sim->fleetWarning();
    txt(fit(w.empty() ? std::string("THE FLEET IS ENOUGH FOR THE STANDS.") : w, body.width), x, y, w.empty() ? cOk : cWarn);
    y += lh * 1.5f;
    txt(fit(TextFormat("DRIVERS (HR, KEY H): %d HIRED, %d OUT NOW. A VEHICLE WITHOUT A DRIVER STAYS IN ITS BAY.", sim->hired[SR_DRIVER], sim->staffBusy(SR_DRIVER)), body.width), x, y,
        WHITE);
    y += lh;
    txt("NEEDED = WHAT THE STANDS ASK FOR AT THE BUSIEST TIME: STAIR TRUCKS FOR STANDS WITHOUT A BRIDGE, TWO BUSES FOR EVERY REMOTE STAND, A TUG AND A BAGGAGE TRAIN FOR EVERY TWO STANDS ...",
        x, y, cDosGray);
}

// ---------------------------------------------------------------- COO: the runways (the tower)

void View3D::runwaysTab(Rectangle body, Vector2 mp) {
    float x = body.x, y = body.y, right = body.x + body.width;
    float lh = 12.0f * U;
    txt("THE TOWER CLEARS EVERY LANDING, TAKE-OFF AND RUNWAY CROSSING. EVERY RUNWAY IS USED INTO THE WIND, PARALLEL ONES THE SAME WAY.", x, y, WHITE);
    y += lh;
    txt("SAY WHAT EACH RUNWAY IS FOR. AUTO: THE TOWER TAKES THE BEST RUNWAY FOR THE WIND; OF TWO PARALLEL ONES THE ONE NEAREST THE STANDS TAKES THE", x, y, WHITE);
    y += lh;
    txt("DEPARTURES AND THE OTHER THE ARRIVALS - THEY CROSS THE DEPARTURE RUNWAY BETWEEN TWO TAKE-OFFS. EACH FLIGHT GETS THE RUNWAY WITH THE SHORTEST WAY.", x, y, WHITE);
    y += lh * 1.5f;
    std::vector<std::string> tp = towerProblems(*ap);
    std::string tw = TextFormat("WIND %03d / %d KT     ", (int)sim->windDir, (int)(sim->windSpd * 1.944f));
    if (ap->towers.empty()) tw += "NO ATC TOWER ON THE MAP: DRAW ONE (DESIGN MAP, ATC TOWER) WHERE IT SEES EVERY RUNWAY END";
    else if (!tp.empty()) tw += tp[0];
    else tw += "THE TOWER SEES EVERY RUNWAY END";
    txt(fit(tw, body.width), x, y, ap->towers.empty() || !tp.empty() ? cDosYel : cOk);
    y += lh * 1.7f;
    int n = (int)ap->runways.size();
    if (n == 0) { txt("NO RUNWAY YET.", x, y, cDosYel); return; }
    const float cx[] = {0, 82, 170, 350, 640, 840};
    const char* hd[] = {"RUNWAY", "LENGTH", "IN USE AS", "WHAT IT IS FOR (CLICK)", "NOW", "WAITING"};
    for (int i = 0; i < 6; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
    y += lh;
    rule(x, right, y - 2.0f * U);
    for (int ri = 0; ri < n; ri++) {
        const Runway& r = ap->runways[ri];
        int use = ri < (int)sim->rwyUse.size() ? sim->rwyUse[ri] : 0, dir = ri < (int)sim->rwyDirs.size() ? sim->rwyDirs[ri] : 0;
        Color c = use ? WHITE : cDosGray;
        txt(r.name.c_str(), x + cx[0] * U, y + 1.0f * U, c);
        txt(TextFormat("%.0f x %.0f M", r.length(), r.width), x + cx[1] * U, y + 1.0f * U, c);
        std::string u = use == 3 ? "ARRIVALS + DEPARTURES" : use == 1 ? "ARRIVALS" : use == 2 ? "DEPARTURES" : "-";
        if (use) u = sim->rwyEndName(ri, dir) + "  " + u;
        txt(fit(u, (cx[3] - cx[2] - 6) * U), x + cx[2] * U, y + 1.0f * U, use ? cOk : cDosGray);
        int mode = sim->rwyModeOf(ri);
        float bx = x + cx[3] * U;
        for (int m = 0; m < Sim::RM_COUNT; m++) {
            const char* lab = m == Sim::RM_ARR ? "ARR" : m == Sim::RM_DEP ? "DEP" : Sim::rwyModeName(m);
            float w = txtW(lab) + 14.0f * U;
            if (button({bx, y - 1.0f * U, w, 14.0f * U}, lab, mode == m, mp)) sim->setRwyMode(ri, m);
            bx += w + 4.0f * U;
        }
        txt(fit(sim->rwyStatus(ri), (cx[5] - cx[4] - 6) * U), x + cx[4] * U, y + 1.0f * U, c);
        int qa = sim->rwyQueue(ri, true), qd = sim->rwyQueue(ri, false), qx = sim->rwyCrossings(ri);
        txt(fit(TextFormat("%d LANDING  %d TAXIING OUT  %d CROSSING", qa, qd, qx), right - (x + cx[5] * U)), x + cx[5] * U, y + 1.0f * U, c);
        y += lh * 1.6f;
    }
    y += lh * 0.4f;
    bool anyRel = false;
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            if (!sim->rwyRelation(i, j)) continue;
            if (!anyRel) { txt("HOW THE RUNWAYS DEPEND ON EACH OTHER", x, y, cDosCyan); y += lh; anyRel = true; }
            txt(fit(ap->runways[i].name + " AND " + ap->runways[j].name + ": " + sim->rwyRelationText(i, j), body.width), x, y, WHITE);
            y += lh;
        }
    y += lh * 0.6f;
    txt("RULES OF THE TOWER", x, y, cDosCyan);
    y += lh;
    static const char* const rules[] = {
        "ONE LANDING OR TAKE-OFF AT A TIME ON A RUNWAY, AND ON TWO RUNWAYS THAT CROSS. A LANDING AIRCRAFT GOES AROUND IF THE RUNWAY IS NOT FREE AT 55 M.",
        "A TAXI ROUTE ACROSS ANOTHER RUNWAY: THE AIRCRAFT HOLDS SHORT UNTIL NOTHING LANDS OR TAKES OFF THERE BEFORE IT IS ACROSS. NO TAKE-OFF OR LANDING",
        "  WHILE IT CROSSES. WAITING LONG TO CROSS: DEPARTURES LET IT GO FIRST AND THE NEXT ARRIVAL IS SPACED FOR IT.",
        "WAKE TURBULENCE (SAME RUNWAY OR A PARALLEL ONE CLOSER THAN 760 M): ARRIVALS 75 S APART, 120 S BEHIND A HEAVY, 150 S FOR A LIGHT BEHIND A HEAVY;",
        "  DEPARTURES 60 S APART, 120 S BEHIND A HEAVY. HEAVY = WIDE-BODY (CODE D-E), SUPER = A380, LIGHT = CODE A-B AND PRIVATE AIRCRAFT.",
        "PARALLEL RUNWAYS 760-1035 M APART: APPROACHES TO THE TWO STAGGERED BY 30 S. 1035 M OR MORE APART: INDEPENDENT.",
    };
    for (auto* l : rules) { txt(fit(l, body.width), x, y, cDosGray); y += lh; }
}

// ---------------------------------------------------------------- COO: every aircraft type and what it needs

void View3D::aircraftTab(Rectangle body, Vector2 mp) {
    float x = body.x, y = body.y, right = body.x + body.width, bottom = body.y + body.height;
    float lh = 12.0f * U;
    float wheel = GetMouseWheelMove() + mobileScroll();   // touch: two fingers up / down
    txt("EVERY AIRLINER TYPE, FROM THE AIRLINER CATALOGUE. A TYPE COMES ONLY WHEN THE AIRPORT HAS WHAT IT NEEDS: A STAND WIDE AND LONG ENOUGH, TAXI PATHS AND A RUNWAY WIDE ENOUGH",
        x, y, WHITE);
    y += lh;
    txt("FOR ITS CODE LETTER, A RUNWAY LONG ENOUGH FOR THE ROUTE (THE FIGURE BELOW IS FOR 1000 KM, OR ITS RANGE WHEN SHORTER) - AND A FUEL DEPOT FOR ROUTES OVER 1500 KM.", x, y, WHITE);
    y += lh * 1.5f;
    std::vector<const AircraftInfo*> list;
    int nIn = 0, nOk = 0;
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* a = aircraftType(i);
        if (a->kind == 'g') continue;
        bool in = aircraftInService(a, sim->year);
        bool ok = in && sim->typeProblem(a, (float)std::min(1000, a->range)).empty();
        nIn += in;
        nOk += ok;
        if (acFilter == 0 && !in) continue;
        if (acFilter == 1 && !ok) continue;
        if (acFilter == 2 && (!in || ok)) continue;
        list.push_back(a);
    }
    {
        const char* fl[4] = {"IN SERVICE", "CAN COME HERE", "CANNOT COME HERE", "ALL, ALSO HISTORIC"};
        int fn[4] = {nIn, nOk, nIn - nOk, aircraftTypeCount()};
        float bx = x;
        for (int k = 0; k < 4; k++) {
            const char* lab = TextFormat("%s  %d", fl[k], fn[k]);
            float w = txtW(lab) + 18.0f * U;
            if (button({bx, y - 1.0f * U, w, 13.0f * U}, lab, acFilter == k, mp)) { acFilter = k; scroll[6] = 0; }
            bx += w + 4.0f * U;
        }
        txt(TextFormat("YEAR %d (CHANGE IT IN 1 CONTRACTS)", sim->year), bx + 16.0f * U, y + 1.0f * U, cDosGray);
    }
    y += lh * 1.5f;
    const float cx[] = {0, 64, 290, 330, 376, 418, 470, 530, 610, 680, 740, 810};
    const char* hd[] = {"ID", "TYPE", "CODE", "SEATS", "SPAN", "LENGTH", "STAND", "RUNWAY", "RANGE", "BUILT", "OFFERS", "CAN IT COME HERE?"};
    for (int i = 0; i < 12; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
    y += lh;
    rule(x, right, y - 2.0f * U);
    int rows = std::max(1, (int)((bottom - y - lh * 1.5f) / lh));
    scroll[6] = std::max(0.0f, std::min(scroll[6] - wheel * 4, std::max(0.0f, (float)list.size() - rows)));
    for (size_t k = (size_t)scroll[6]; k < list.size() && y + lh <= bottom - lh * 1.5f; k++) {
        const AircraftInfo* a = list[k];
        bool in = aircraftInService(a, sim->year);
        float d = (float)std::min(1000, a->range);
        std::string prob = in ? sim->typeProblem(a, d) : std::string(TextFormat("NOT IN SERVICE IN %d", sim->year));
        int offers = 0, signedN = 0;
        for (auto& o : sim->offers) if (!strcmp(o.type, a->id)) { offers++; if (o.active) signedN++; }
        Color c = !in ? cDosGray : prob.empty() ? WHITE : Color{200, 200, 200, 255};
        Rectangle row = {x - 4.0f * U, y - 1.0f * U, body.width + 4.0f * U, lh};
        if (hit(row, mp)) DrawRectangleRec(row, cRowHov);
        txt(a->id, x + cx[0] * U, y, c);
        txt(fit(aircraftFullName(a), (cx[2] - cx[1] - 6) * U), x + cx[1] * U, y, c);
        txt(TextFormat("%c", a->code), x + cx[2] * U, y, c);
        txt(TextFormat("%d", a->seats), x + cx[3] * U, y, c);
        txt(TextFormat("%.1f", a->gspan), x + cx[4] * U, y, c);
        txt(TextFormat("%.1f", a->L), x + cx[5] * U, y, c);
        txt(TextFormat("%dx%d", (int)ceilf(standWidthNeed(a)), (int)ceilf(standLengthNeed(a))), x + cx[6] * U, y, c);
        txt(TextFormat("%d M", (int)runwayNeed(a, d)), x + cx[7] * U, y, c);
        txt(TextFormat("%d KM", a->range), x + cx[8] * U, y, c);
        txt(a->last ? TextFormat("%d-%d", a->intro, a->last) : TextFormat("%d-", a->intro), x + cx[9] * U, y, c);
        txt(offers ? TextFormat("%d%s", offers, signedN ? " SIGNED" : "") : "-", x + cx[10] * U, y, signedN ? cOk : c);
        txt(fit(prob.empty() ? std::string("YES") : prob, right - (x + cx[11] * U)), x + cx[11] * U, y, prob.empty() ? cOk : in ? cWarn : cDosGray);
        y += lh;
    }
    txt(TextFormat("STAND = WIDTH x LENGTH IN METRES IT NEEDS (WINGSPAN + ROOM AT THE WINGTIPS).  WHEEL = SCROLL   (%d TYPES IN THIS LIST)", (int)list.size()), x, bottom - lh, cDosGray);
}

// ---------------------------------------------------------------- CFO: fuel

void View3D::fuelTab(Rectangle body, Vector2 mp) {
    float x = body.x, y = body.y;
    float lh = 12.0f * U;
    txt("THE AIRPORT BUYS JET FUEL FROM OUTSIDE AND KEEPS IT IN ITS FUEL DEPOTS. FUEL TRUCKS FILL UP AT A DEPOT AND PUMP INTO THE AIRCRAFT; THE AIRLINES PAY FOR EVERY KILOGRAM.", x, y,
        WHITE);
    y += lh;
    txt("EVERY FLIGHT TAKES WHAT ITS ROUTE NEEDS. WITHOUT FUEL A SHORT FLIGHT LEAVES WITH WHAT IS IN ITS TANKS (LATE); A ROUTE OVER 1500 KM CANNOT COME AT ALL.", x, y, WHITE);
    y += lh * 1.8f;
    double cap = sim->fuelCapacity();
    if (cap <= 0) {
        txt("NO FUEL DEPOT YET: DRAW ONE ON THE DESIGN MAP (VEHICLE PARK TOOL, KIND D = FUEL DEPOT), WITH A SERVICE ROAD TO THE APRON.", x, y, cDosYel);
        return;
    }
    // the stock as a bar
    float bw = 420.0f * U;
    double share = sim->fuelStock / cap;
    DrawRectangleLinesEx({x, y, bw, 16.0f * U}, (float)U, cDosCyan);
    DrawRectangle((int)(x + 2 * U), (int)(y + 2 * U), (int)((bw - 4 * U) * share), (int)(12 * U), share < 0.25 ? cWarn : share < 0.5 ? cDosYel : cOk);
    txt(TextFormat("IN THE DEPOTS: %.0f T OF %.0f T (%d %%)", sim->fuelStock / 1000, cap / 1000, (int)(share * 100)), x + bw + 12.0f * U, y + 4.0f * U, WHITE);
    y += 26.0f * U;
    txt(TextFormat("TODAY'S PRICE: %.3f PER KG (%s PER TONNE)     THE AIRLINES PAY %.3f, PRIVATE AIRCRAFT %.3f (THE DAY'S PRICE AND A FEE: BUY STOCK ON CHEAP DAYS)", sim->fuelPrice(), money(sim->fuelPrice() * 1000), sim->fuelSellPrice(), sim->fuelSellPriceGA()), x, y,
        cDosYel);
    y += lh * 1.6f;
    double room = std::max(0.0, cap - sim->fuelStock);
    float bx = x;
    auto buy = [&](const char* label, double kg) {
        float w = txtW(label) + 20.0f * U;
        if (button({bx, y, w, 15.0f * U}, label, false, mp)) fuelMsg = sim->buyFuel(kg);
        bx += w + 6.0f * U;
    };
    buy("BUY 50 T", 50000);
    buy("BUY 200 T", 200000);
    buy(TextFormat("FILL UP (%.0f T)", room / 1000), room);
    bx += 14.0f * U;
    Rectangle ba = {bx, y, 280.0f * U, 15.0f * U};
    if (button(ba, sim->autoFuel ? "AUTO: ORDER BELOW 25 %, UP TO 70 % - ON" : "AUTO: ORDER BELOW 25 %, UP TO 70 % - OFF", sim->autoFuel, mp)) sim->autoFuel = !sim->autoFuel;
    y += 24.0f * U;
    if (!fuelMsg.empty()) { txt(fit(fuelMsg, body.width), x, y, cDosYel); y += lh; }
    std::string w = sim->fuelWarning();
    if (!w.empty()) { txt(fit(w, body.width), x, y, cWarn); y += lh; }
    y += lh * 0.6f;
    DayBook d = sim->sumDays(1), wk = sim->sumDays(7);
    txt(TextFormat("TODAY:  PUMPED INTO AIRCRAFT %.1f T   SOLD FOR %s   IT COST %s   MARGIN %s   BOUGHT FOR THE DEPOT %s", d.fuelKg / 1000, money(d.v[L_FUEL]),
                   money(d.v[L_FUELBUY]), money(d.v[L_FUEL] - d.v[L_FUELBUY]), money(d.v[L_FUELSTOCK] + d.v[L_FUELBUY])),
        x, y, WHITE);
    y += lh;
    txt(TextFormat("LAST 7 DAYS:  PUMPED %.1f T   SOLD FOR %s   IT COST %s   MARGIN %s   BOUGHT FOR THE DEPOT %s", wk.fuelKg / 1000, money(wk.v[L_FUEL]),
                   money(wk.v[L_FUELBUY]), money(wk.v[L_FUEL] - wk.v[L_FUELBUY]), money(wk.v[L_FUELSTOCK] + wk.v[L_FUELBUY])),
        x, y, WHITE);
    y += lh;
    txt(TextFormat("IN THE DEPOT: %.0f T, BOUGHT FOR %s (%.2f A KILOGRAM ON AVERAGE)", sim->fuelStock / 1000, money(sim->fuelStockCost),
                   sim->fuelStock > 1 ? sim->fuelStockCost / sim->fuelStock : 0.0),
        x, y, cDosGray);
    y += lh * 1.6f;
    int trucks = 0, empty = 0, filling = 0;
    for (auto& v : sim->vehicles)
        if (v.kind == V_FUEL) { trucks++; if (v.tank < 500) empty++; if (v.refuel) filling++; }
    txt(TextFormat("FUEL TRUCKS: %d (%d EMPTY, %d AT THE DEPOT NOW). EACH HOLDS 40 T; THE DEPOT FILLS ONE AT A TIME. MORE TRUCKS: COO, 6 FLEET.", trucks, empty, filling), x, y, WHITE);
    y += lh;
    txt("A DEPOT HOLDS 400 T PER TANK; A BIGGER DEPOT HAS MORE TANKS (UP TO SIX). UPKEEP 300 A DAY PER TANK.", x, y, cDosGray);
}

// ---------------------------------------------------------------- CFO 4: cash flow

void View3D::cashTab(Rectangle body, Vector2 mp) {
    (void)mp;
    float x = body.x, y = body.y, right = body.x + body.width, bottom = body.y + body.height;
    float lh = 12.0f * U;
    txt("WHERE THE CASH CAME FROM AND WENT: THE OPERATIONS, WHAT WAS BUILT OR BOUGHT, AND THE BANK. AT THE RIGHT: THE NEXT 30 DAYS AS THINGS STAND.", x, y, WHITE);
    y += lh * 1.5f;
    DayBook cols[3] = {sim->sumDays(1), sim->sumDays(7), sim->sumDays(0)};
    const char* hd[] = {"TODAY", "LAST 7 DAYS", "ALL TIME"};
    const float cr[] = {330, 440, 550};
    for (int c = 0; c < 3; c++) txtR(hd[c], x + cr[c] * U, y, cDosCyan);
    y += lh;
    rule(x, x + 560.0f * U, y - 2.0f * U);
    auto row = [&](const char* name, double v0, double v1, double v2, Color c, bool head) {
        txt(name, x + (head ? 0.0f : 12.0f * U), y, head ? cDosYel : WHITE);
        double v[3] = {v0, v1, v2};
        for (int k = 0; k < 3; k++) txtR(TextFormat("%s%s", v[k] > 0.5 ? "+" : "", money(v[k])), x + cr[k] * U, y, head ? (v[k] < -0.5 ? cWarn : cOk) : c);
        y += lh;
    };
    auto col = [&](auto f) { return std::array<double, 3>{f(cols[0]), f(cols[1]), f(cols[2])}; };
    auto opIn = col([](const DayBook& b) { return b.opIncome(); });
    auto opOut = col([](const DayBook& b) { return -(b.opCost() - b.v[L_INTEREST]); });
    auto inv = col([](const DayBook& b) { return -b.invest(); });
    auto fin = col([](const DayBook& b) { return b.borrowed - b.repaid - b.v[L_INTEREST]; });
    txt("OPERATIONS", x, y, cDosYel); y += lh;
    row("FEES, GA, SHOPS, RENT, FUEL SOLD", opIn[0], opIn[1], opIn[2], WHITE, false);
    row("WAGES, UPKEEP, FUEL COST, COMPENSATIONS", opOut[0], opOut[1], opOut[2], WHITE, false);
    row("CASH FROM THE OPERATIONS", opIn[0] + opOut[0], opIn[1] + opOut[1], opIn[2] + opOut[2], WHITE, true);
    y += lh * 0.5f;
    txt("INVESTMENTS", x, y, cDosYel); y += lh;
    auto b0 = col([](const DayBook& b) { return -b.v[L_BUILD]; });
    auto b1 = col([](const DayBook& b) { return b.v[L_SALVAGE]; });
    auto b2 = col([](const DayBook& b) { return b.v[L_VEHSOLD] - b.v[L_VEHBUY]; });
    auto b3 = col([](const DayBook& b) { return -b.v[L_FUELSTOCK]; });
    row("CONSTRUCTION", b0[0], b0[1], b0[2], WHITE, false);
    row("SALVAGE OF WHAT WAS PULLED DOWN", b1[0], b1[1], b1[2], WHITE, false);
    row("VEHICLES BOUGHT AND SOLD", b2[0], b2[1], b2[2], WHITE, false);
    row("FUEL INTO STOCK (BOUGHT LESS SOLD)", b3[0], b3[1], b3[2], WHITE, false);
    row("CASH INTO THE AIRPORT", inv[0], inv[1], inv[2], WHITE, true);
    y += lh * 0.5f;
    txt("THE BANK", x, y, cDosYel); y += lh;
    auto f0 = col([](const DayBook& b) { return b.borrowed; });
    auto f1 = col([](const DayBook& b) { return -b.repaid; });
    auto f2 = col([](const DayBook& b) { return -b.v[L_INTEREST]; });
    row("BORROWED", f0[0], f0[1], f0[2], WHITE, false);
    row("PAID BACK", f1[0], f1[1], f1[2], WHITE, false);
    row("INTEREST", f2[0], f2[1], f2[2], WHITE, false);
    row("FROM THE BANK", fin[0], fin[1], fin[2], WHITE, true);
    y += lh * 0.3f;
    rule(x, x + 560.0f * U, y - 2.0f * U);
    row("CHANGE OF THE CASH", opIn[0] + opOut[0] + inv[0] + fin[0], opIn[1] + opOut[1] + inv[1] + fin[1], opIn[2] + opOut[2] + inv[2] + fin[2], WHITE, true);

    // the forecast
    Sim::Forecast fc = sim->forecastDay();
    float rx = x + 620.0f * U, ry = body.y + lh * 1.5f, rw = std::min(430.0f * U, right - rx - 4.0f * U);
    txt("A DAY AS THINGS STAND", rx, ry, cDosYel);
    ry += lh;
    auto line = [&](const char* name, double v, Color c) {
        txt(name, rx, ry, WHITE);
        txtR(TextFormat("%s%s", v > 0.5 ? "+" : "", money(v)), rx + rw, ry, c);
        ry += lh;
    };
    line("AIRLINE FEES (SIGNED CONTRACTS)", fc.airlines, WHITE);
    line("GENERAL AVIATION", fc.ga, WHITE);
    line("SHOPS AND CAFES: RENT AND SHARE", fc.rent + fc.shops, WHITE);
    if (fc.fuel > 0.5) line("FUEL: WHAT IS LEFT AFTER BUYING IT", fc.fuel, WHITE);
    line("WAGES", -fc.wages, WHITE);
    line("UPKEEP", -fc.upkeep, WHITE);
    if (fc.interest > 0.5) line("INTEREST", -fc.interest, cOrange);
    double net = fc.in() - fc.out();
    DrawLineEx({rx, ry - 1.0f * U}, {rx + rw, ry - 1.0f * U}, 1, cDosCyan);
    line("A DAY", net, net < 0 ? cWarn : cOk);
    ry += lh * 0.5f;
    // the cash day by day for 30 days: a bar for every day
    txt("THE CASH IN THE NEXT 30 DAYS", rx, ry, cDosYel);
    ry += lh;
    float gh = std::min(110.0f * U, bottom - ry - lh * 4.0f);
    if (gh > 30.0f * U) {
        double lo = std::min(0.0, std::min(sim->money, sim->money + net * 30)), hi = std::max(sim->money, sim->money + net * 30);
        if (hi - lo < 1) hi = lo + 1;
        DrawRectangleLinesEx({rx, ry, rw, gh}, 1, cDosGray);
        float zeroY = ry + gh * (float)(hi / (hi - lo));
        DrawLineEx({rx, zeroY}, {rx + rw, zeroY}, 1, cDosCyan);
        float bw = rw / 31.0f;
        for (int d = 0; d <= 30; d++) {
            double c = sim->money + net * d;
            float yy = ry + gh * (float)((hi - c) / (hi - lo));
            DrawRectangleRec({rx + d * bw + 1, std::min(yy, zeroY), bw - 2, fabsf(zeroY - yy)}, c < 0 ? cWarn : cOk);
        }
        ry += gh + 3.0f * U;
    }
    line("IN 7 DAYS", sim->money + net * 7, sim->money + net * 7 < 0 ? cWarn : WHITE);
    line("IN 30 DAYS", sim->money + net * 30, sim->money + net * 30 < 0 ? cWarn : WHITE);
    if (sim->sandbox) txt("SANDBOX: THE CASH NEVER RUNS OUT.", rx, ry, cDosGray);
    else if (net < 0 && sim->money + sim->creditLeft() > 0)
        txt(TextFormat("AT THIS RATE THE CASH AND THE CREDIT LAST %d DAYS: SIGN CONTRACTS, RAISE FEES OR CUT COSTS.", (int)((sim->money + sim->creditLeft()) / -net)), rx, ry, cWarn);
    else if (net > 0 && sim->loan > 0) txt(TextFormat("THE LOAN COULD BE PAID BACK IN %d DAYS (CFO 5).", (int)ceil(sim->loan / net)), rx, ry, cDosGray);
    else if (sim->broke()) txt("THE BANK LENDS NO MORE: NOTHING IS BOUGHT OR BUILT UNTIL THE CASH IS BACK.", rx, ry, cWarn);
}

// ---------------------------------------------------------------- CFO 5: fees and the bank

void View3D::bankTab(Rectangle body, Vector2 mp) {
    float x = body.x, y = body.y, right = body.x + body.width;
    float lh = 12.0f * U;
    (void)right;
    txt("THE FEE LEVELS (AGAINST THE LIST PRICES) AND THE BANK. HIGHER FEES BRING MORE A VISIT - BUT SOME AIRLINES AND PRIVATE PILOTS GO ELSEWHERE.", x, y, WHITE);
    y += lh * 1.6f;
    // ---- the airlines
    txt("AIRLINE FEES", x, y, cDosYel);
    if (step(x + 140.0f * U, y, "-", mp)) sim->setTariff(sim->tariff - 0.05f);
    txt(TextFormat("%d %%", (int)lroundf(sim->tariff * 100)), x + 162.0f * U, y, sim->tariff > 1.001f ? cDosYel : sim->tariff < 0.999f ? cDosCyan : WHITE);
    if (step(x + 204.0f * U, y, "+", mp)) sim->setTariff(sim->tariff + 0.05f);
    int refuse = 0, leave = 0;
    for (auto& o : sim->offers) {
        if (o.maxTariff + 1e-4f >= sim->tariff) continue;
        if (o.active) leave++;
        else refuse++;
    }
    txt(TextFormat("%d OFFERS REFUSE AT THIS LEVEL%s", refuse, leave ? TextFormat(" - %d SIGNED CONTRACTS END TONIGHT", leave) : ""), x + 240.0f * U, y, leave ? cWarn : cDosGray);
    y += lh * 1.4f;
    if (!sim->moneyNote.empty()) { txt(fit(sim->moneyNote, body.width), x + 12.0f * U, y, cWarn); y += lh * 1.4f; }
    auto upper = [](const char* s) {
        std::string u = s;
        for (auto& ch : u) ch = (char)toupper((unsigned char)ch);
        return u;
    };
    const float c1 = 260, c2 = 400;
    struct Ex { const char* id; int cabin; int cls; double stay; };
    const Ex ex[] = {{"AT72", CAB_STANDARD, SC_REMOTE, 30}, {"A320", CAB_TWO_CLASS, SC_JETWAY, 45}, {"B77W", CAB_THREE_CLASS, SC_JETWAY, 120}};
    txt("ONE TURNAROUND (FULL CABIN)", x, y, cDosCyan);
    float ex0 = x + c1 * U;
    for (int i = 0; i < 3; i++) {
        const AircraftInfo* ac = aircraftById(ex[i].id);
        float cx = ex0 + (c2 - c1) * U * (i + 1) - 4.0f * U;
        txtR(fit(ac ? upper(ac->name) : std::string(ex[i].id), (c2 - c1 - 12) * U), cx, y, cDosCyan);
        txtR(TextFormat("%s STAND", standClassName(ex[i].cls)), cx, y + lh, cDosCyan);
    }
    y += lh * 2;
    const char* names[] = {"LANDING (BY WEIGHT)", "PASSENGERS", "STAND", "PARKING (BY THE HOUR)", "GROUND HANDLING", "TOTAL"};
    for (int r = 0; r < 6; r++) {
        txt(names[r], x + 12.0f * U, y, r == 5 ? cDosYel : WHITE);
        for (int i = 0; i < 3; i++) {
            const AircraftInfo* ac = aircraftById(ex[i].id);
            if (!ac) continue;
            int pax = cabinSeats(ac, ex[i].cabin).total();
            Sim::Fees f = sim->turnFees(ac, ex[i].cabin, pax, pax, ex[i].cls, ex[i].stay, 0);
            double v = r == 0 ? f.landing : r == 1 ? f.pax : r == 2 ? f.stand : r == 3 ? f.parking : r == 4 ? f.handling : f.total();
            txtR(money(v), ex0 + (c2 - c1) * U * (i + 1) - 4.0f * U, y, r == 5 ? cDosYel : WHITE);
        }
        y += lh;
    }
    txt("THE SHOPS GIVE THE AIRPORT A SHARE OF WHAT EVERY DEPARTING PASSENGER SPENDS: MORE SHOPS, MORE IS SPENT.", x, y, cDosGray);
    y += lh;
    txt(TextFormat("NOW %.2f A DEPARTING PASSENGER (%.0f M2 OF SHOPS, CAFES ...); AT MOST ABOUT 3.50 WITH MANY SHOPS", sim->concessionPerPax(), sim->shopArea()), x, y, cDosGray);
    y += lh * 1.8f;

    // ---- general aviation
    int gaStands = 0;
    for (auto& s : sim->ap->stands) if (s.use == 1) gaStands++;
    txt("GENERAL AVIATION", x, y, cDosYel);
    if (step(x + 140.0f * U, y, "-", mp)) sim->setGaTariff(sim->gaTariff - 0.1f);
    txt(TextFormat("%d %%", (int)lroundf(sim->gaTariff * 100)), x + 162.0f * U, y, sim->gaTariff > 1.001f ? cDosYel : WHITE);
    if (step(x + 204.0f * U, y, "+", mp)) sim->setGaTariff(sim->gaTariff + 0.1f);
    txt(gaStands ? TextFormat("%d GA STANDS: ABOUT %.0f VISITS A DAY AT THIS LEVEL", gaStands, sim->gaDemand()) : "NO GA STAND: SELECT A STAND ON THE DESIGN MAP, PRESS GENERAL AVIATION (OR TYPE GA)",
        x + 240.0f * U, y, gaStands ? WHITE : cWarn);
    y += lh * 1.4f;
    struct GaEx { const char* id; double stay; };
    const GaEx gx[] = {{"BE20", 90}, {"C25B", 240}, {"E135", 480}, {"B737", 720}};
    for (auto& g : gx) {
        const AircraftInfo* ac = aircraftById(g.id);
        if (!ac) continue;
        Sim::Fees f = sim->gaFees(ac, g.stay, 0);
        txt(TextFormat("%s, %.0f H: LANDING %s  PARKING %s  HANDLING %s  =  %s   (NEEDS A CODE %c STAND)", upper(ac->name).c_str(), g.stay / 60, money(f.landing), money(f.parking), money(f.handling),
                       money(f.total()), ac->code),
            x + 12.0f * U, y, WHITE);
        y += lh;
    }
    DayBook wk = sim->sumDays(7);
    txt(TextFormat("LAST 7 DAYS: %.0f PRIVATE VISITS, %s", wk.gaPax, money(wk.v[L_GA])), x + 12.0f * U, y, cDosGray);
    y += lh * 1.8f;

    // ---- the bank
    txt("THE BANK", x, y, cDosYel);
    y += lh * 1.2f;
    if (sim->sandbox) { txt("SANDBOX: THE CASH NEVER RUNS OUT, NOTHING NEEDS TO BE BORROWED.", x + 12.0f * U, y, cDosGray); return; }
    txt(TextFormat("OWED: %s AT %.0f %% A YEAR (%s A DAY).   CASH BELOW ZERO IS AN OVERDRAFT AT %.0f %%.", money(sim->loan), Sim::loanRate() * 100,
                   money(sim->loan * Sim::loanRate() / 365), Sim::overdraftRate() * 100),
        x + 12.0f * U, y, WHITE);
    y += lh;
    txt(TextFormat("THE BANK LENDS UP TO %s (HALF OF WHAT IS BUILT AND A MONTH OF FEES): %s MORE.", money(sim->creditLimit()), money(sim->creditLeft())), x + 12.0f * U, y,
        sim->creditLeft() > 0 ? WHITE : cWarn);
    y += lh * 1.5f;
    float bx = x + 12.0f * U;
    auto btn = [&](const char* label) {
        float w = txtW(label) + 20.0f * U;
        bool r = button({bx, y, w, 15.0f * U}, label, false, mp);
        bx += w + 8.0f * U;
        return r;
    };
    if (btn("BORROW 1 M")) bankMsg = sim->borrow(1e6);
    if (btn("BORROW 10 M")) bankMsg = sim->borrow(1e7);
    if (btn("PAY BACK 1 M")) bankMsg = sim->repay(1e6);
    if (btn("PAY BACK ALL")) bankMsg = sim->repay(sim->loan);
    y += lh * 2.0f;
    if (!bankMsg.empty()) txt(bankMsg.c_str(), x + 12.0f * U, y, cDosYel);
}
