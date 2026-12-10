// view3d_office.cpp - the three offices that run the airport, as full-screen DOS panels over the
// live 3D view:
//   COO  operations: contracts, the day's schedule (with changes to single flights), how the lines,
//        stands and vehicles are doing, the operating times, the rule book.
//   CFO  finance: the profit and loss table by day, and what every airline brought in.
//   HR   staff: who is hired, who is needed, who is at work.
#include "view3d.h"
#include "view3d_ui.h"
#include "sim.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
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
    static const char* const cooTabs[] = {"1  CONTRACTS", "2  SCHEDULE", "3  PERFORMANCE", "4  TIMES", "5  RULES"};
    static const char* const cfoTabs[] = {"1  PROFIT AND LOSS", "2  AIRLINES AND FEES"};
    page = std::max(1, std::min(page, 3));
    Rectangle r = {20.0f * U, 22.0f * U, W - 40.0f * U, H - 44.0f * U};
    window(r, titles[page]);
    float x = r.x + 12.0f * U, y = r.y + 16.0f * U;
    int n = page == 1 ? 5 : page == 2 ? 2 : 0;
    const char* const* tabs = page == 1 ? cooTabs : cfoTabs;
    tab[page] = std::max(0, std::min(tab[page], std::max(0, n - 1)));
    for (int i = 0; i < n; i++) {
        Rectangle b = {x + i * 142.0f * U, y, 138.0f * U, 14.0f * U};
        if (button(b, tabs[i], tab[page] == i, mp) || IsKeyPressed(KEY_ONE + i)) tab[page] = i;
    }
    if (page == 3) txt("WHO IS HIRED, WHO IS NEEDED, WHO IS AT WORK", x, y + 2.0f * U, cDosCyan);
    // the three offices and the way out, at the right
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
    float wheel = GetMouseWheelMove();
    int t = tab[1];

    if (t == 0) {
        // ---- contracts
        txt("AIRLINES OFFER ROTATIONS: SO MANY FLIGHTS A DAY WITH ONE AIRCRAFT TYPE, EACH STAYING A FIXED TIME ON A STAND. CLICK A LINE TO SIGN OR CANCEL.  - / + MOVES ALL ITS SLOTS BY 15 MIN.",
            x, y, WHITE);
        y += lh * 1.5f;
        const float cx[] = {0, 34, 132, 178, 210, 250, 300, 348, 412, 500, 580, 644};
        const char* hd[] = {"", "AIRLINE", "TYPE", "CODE", "SEATS", "PER DAY", "STAY", "WANTS", "SLOTS", "MOVED", "PER VISIT", "STATE"};
        for (int i = 0; i < 12; i++) txt(hd[i], x + cx[i] * U, y, cDosCyan);
        y += lh;
        rule(x, right, y - 2.0f * U);
        int signedPerDay = 0;
        float income = 0;
        for (size_t i = 0; i < sim->offers.size(); i++) {
            const Offer& o = sim->offers[i];
            const AircraftInfo* ac = aircraftById(o.type);
            int conf = 0, down = 0;
            std::string prob = sim->offerProblem((int)i, &conf, &down);
            Rectangle row = {x - 4.0f * U, y - 1.0f * U, body.width + 4.0f * U, lh};
            uiNote(TextFormat("OFFER %d", (int)i), {row.x + 4.0f * U, row.y, 360.0f * U, row.height});   // the part left of the - / + buttons
            float sx = x + cx[9] * U;
            Rectangle rShift = {sx - 2.0f * U, y - 1.0f * U, 72.0f * U, lh};
            bool hov = hit(row, mp), can = o.active || prob.empty();
            if (hov) DrawRectangleRec(row, cRowHov);
            if (hov && click && can && !hit(rShift, mp)) sim->setOffer((int)i, !o.active);
            Color c = o.active ? cOk : prob.empty() ? WHITE : cDosGray;
            txt(o.active ? "[X]" : "[ ]", x + cx[0] * U, y, c);
            txt(Sim::airline(o.airline).name, x + cx[1] * U, y, c);
            txt(o.type, x + cx[2] * U, y, c);
            txt(ac ? TextFormat("%c", ac->code) : "?", x + cx[3] * U, y, c);
            txt(ac ? TextFormat("%d", ac->seats) : "?", x + cx[4] * U, y, c);
            txt(TextFormat("%d", o.perDay), x + cx[5] * U, y, c);
            txt(TextFormat("%d MIN", o.stayMin), x + cx[6] * U, y, c);
            txt(standClassName(o.want), x + cx[7] * U, y, o.want == SC_JETWAY ? cDosCyan : o.want == SC_REMOTE ? cDosGray : c);
            int a0 = ((o.firstMin + o.shift) % 1440 + 1440) % 1440, a1 = ((o.lastMin + o.shift) % 1440 + 1440) % 1440;
            txt(TextFormat("%02d:%02d-%02d:%02d", a0 / 60, a0 % 60, a1 / 60, a1 % 60), x + cx[8] * U, y, c);
            if (step(sx, y, "-", mp)) sim->shiftOffer((int)i, -15);
            txt(o.shift ? TextFormat("%+d", o.shift) : "0", sx + 22.0f * U, y, o.shift ? cDosYel : cDosGray);
            if (step(sx + 50.0f * U, y, "+", mp)) sim->shiftOffer((int)i, 15);
            txt(money(sim->offerIncome((int)i)), x + cx[10] * U, y, c);
            std::string state;
            Color sc = c;
            if (!prob.empty()) { state = (o.active ? "SIGNED, BUT: " : "") + prob; sc = o.active ? cWarn : cDosGray; }
            else if (conf > 0) { state = TextFormat("%s - %d OF ITS %d SLOTS FIND NO FREE STAND (THEY WOULD WAIT)", o.active ? "SIGNED" : "AVAILABLE", conf, o.perDay); sc = cDosYel; }
            else if (down > 0) { state = TextFormat("%s - %d OF ITS %d SLOTS GET A WORSE STAND THAN %s (COMPENSATION)", o.active ? "SIGNED" : "AVAILABLE", down, o.perDay, standClassName(o.want)); sc = cOrange; }
            else state = o.active ? "SIGNED" : "AVAILABLE - CLICK TO SIGN";
            txt(fit(state, right - (x + cx[11] * U)), x + cx[11] * U, y, sc);
            if (o.active) { signedPerDay += o.perDay; income += o.perDay * sim->offerIncome((int)i); }
            y += lh;
        }
        y += lh * 0.5f;
        rule(x, right, y - 2.0f * U);
        txt(TextFormat("SIGNED: %d FLIGHTS A DAY     EXPECTED INCOME FROM THEM %s A DAY", signedPerDay, money(income)), x, y, cDosYel);
        y += lh;
        int nGa = 0, nCls[3] = {0, 0, 0};
        std::string codes;
        int byCode[6] = {0, 0, 0, 0, 0, 0};
        for (auto& s : ap->stands) {
            if (s.use == 1) { nGa++; continue; }
            nCls[std::max(0, std::min(2, s.cls()))]++;
            if (s.code >= 'A' && s.code <= 'F') byCode[s.code - 'A']++;
        }
        for (int k = 0; k < 6; k++) if (byCode[k]) codes += TextFormat("  %d x CODE %c", byCode[k], 'A' + k);
        txt(TextFormat("AIRLINE STANDS: %d JETWAY   %d CONTACT (AT THE TERMINAL, ON FOOT)   %d REMOTE (BY APRON BUS)  %s      GENERAL-AVIATION STANDS: %d", nCls[0], nCls[1], nCls[2],
                       codes.c_str(), nGa),
            x, y, WHITE);
        y += lh;
        int nv[V_KINDS] = {0, 0, 0, 0, 0};
        for (auto& v : sim->vehicles) nv[v.kind]++;
        txt(TextFormat("VEHICLES: %d PUSHBACK TUGS   %d BAGGAGE TRAINS   %d STAIR TRUCKS   %d FUEL TRUCKS   %d APRON BUSES   (FROM THE VEHICLE PARKS)", nv[V_TUG],
                       nv[V_BAGS], nv[V_STAIRS], nv[V_FUEL], nv[V_BUS]),
            x, y, WHITE);
        y += lh;
        txt(sim->graphReport().c_str(), x, y, WHITE);
        y += lh * 1.5f;
        txt("WANTS = THE STAND THE AIRLINE ASKS AND PAYS FOR. JETWAY: A BRIDGE (DEAREST). CONTACT: AT THE TERMINAL, PASSENGERS WALK. REMOTE: OUT ON THE APRON, BY BUS (CHEAPEST).", x, y, cDosGray);
        y += lh;
        txt("A BETTER STAND THAN ASKED FOR IS FINE (IT PAYS ITS OWN RATE). A WORSE ONE IS POSSIBLE TOO, BUT THE AIRPORT PAYS A COMPENSATION FOR EVERY SUCH VISIT.", x, y, cDosGray);
        y += lh;
        txt("GENERAL AVIATION: SET A STAND'S USE TO G ON THE DESIGN MAP. PRIVATE AIRCRAFT THEN COME ON THEIR OWN. BIGGER AIRCRAFT NEED BIGGER STANDS AND LONGER RUNWAYS.", x, y, cDosGray);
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
        if (n > rows * cols) txt(TextFormat("WHEEL = SCROLL   (LINE %d OF %d)", (int)scroll[3] + 1, n), right - 440.0f * U, body.y - 20.0f * U, cDosGray);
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
        for (int i = 0; i < L_INCOME_END; i++) {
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
            double v[4];
            for (int k = 0; k < 4; k++) v[k] = cols[k].v[i];
            row(Sim::ledgerName(i), v, i >= L_PEN_STAND ? cOrange : WHITE, false);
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
            double exp = sim->rentPerDay();
            int perDay = 0;
            for (size_t i = 0; i < sim->offers.size(); i++)
                if (sim->offers[i].active) { exp += sim->offers[i].perDay * sim->offerIncome((int)i); perDay += sim->offers[i].perDay; }
            double wages = sim->wagesPerDay(), upkeep = sim->upkeepPerDay();
            int people = 0;
            for (int r = 0; r < SR_COUNT; r++) people += sim->hired[r];
            txt("AS THINGS STAND", rx, ry, cDosYel);
            ry += lh;
            auto line = [&](const char* name, double v, Color c, bool sign) {
                txt(name, rx, ry, WHITE);
                txtR(TextFormat("%s%s", sign && v > 0.5 ? "+" : "", money(v)), rx + 400.0f * U, ry, c);
                ry += lh;
            };
            line("CASH", sim->money, sim->money < 0 ? cWarn : cOk, false);
            ry += lh * 0.5f;
            line(TextFormat("CONTRACTS (%d FLIGHTS A DAY) AND RENT, PER DAY", perDay), exp, WHITE, false);
            line(TextFormat("WAGES: %d PEOPLE AND 3 MANAGERS, PER DAY", people), -wages, WHITE, false);
            line("UPKEEP OF STANDS, VEHICLES, TERMINAL, PER DAY", -upkeep, WHITE, false);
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
        for (int a = 0; a < 8; a++) {
            const AirlineBook& b = sim->airlineBook[a];
            bool has = false;
            for (auto& o : sim->offers) if (o.airline == a && o.active) has = true;
            Color c = b.flights ? WHITE : cDosGray;
            txt(TextFormat("%s%s", Sim::airline(a).name, has ? "" : "   (NO CONTRACT)"), x, y, c);
            txtR(TextFormat("%d", b.flights), x + cx[1] * U, y, c);
            txtR(TextFormat("%d", b.late), x + cx[2] * U, y, b.late ? cDosYel : c);
            txtR(b.flights ? TextFormat("%.1f MIN", b.delayMin / b.flights) : "-", x + cx[3] * U, y, c);
            txtR(TextFormat("%d", b.downgrades), x + cx[4] * U, y, b.downgrades ? cOrange : c);
            txtR(money(b.income), x + cx[5] * U, y, c);
            txtR(money(-b.penalty), x + cx[6] * U, y, b.penalty > 0 ? cOrange : c);
            txtR(money(b.income - b.penalty), x + cx[7] * U, y, b.flights ? cOk : c);
            sum.flights += b.flights; sum.late += b.late; sum.downgrades += b.downgrades;
            sum.income += b.income; sum.penalty += b.penalty; sum.delayMin += b.delayMin;
            y += lh;
        }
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
    txt(sim->autoHire ? "SAFE BUT DEAR. HIRE AND FIRE WITH - AND + TO TAKE OVER: FEWER PEOPLE COST LESS, BUT THINGS START TO WAIT."
                      : "- AND + HIRE AND FIRE ONE PERSON (WITH SHIFT: FIVE).",
        bA.x + bA.width + 12.0f * U, y + 1.0f * U, cDosGray);
    y += lh * 2;
    const float cx[] = {0, 150, 214, 330, 414, 510, 590, 690};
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
        if (step(hx, y, "-", mp)) sim->hire(r, five ? -5 : -1);
        txt(TextFormat("%d", have), hx + 24.0f * U, y, have < need ? cDosYel : have > need ? cDosCyan : cOk);
        if (step(hx + 56.0f * U, y, "+", mp)) sim->hire(r, five ? 5 : 1);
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
    txt("3", x + cx[2] * U + 24.0f * U, y, WHITE);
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
