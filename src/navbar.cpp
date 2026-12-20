// navbar.cpp - see navbar.h.
#include "navbar.h"
#include "gfx.h"
#include "mobile.h"
#include <cmath>
#include <string>

using namespace gfx;

float navH() { return mobileOn() ? 0.0f : 42.0f * U; }

Nav navBar(Sim* sim, const Airport* ap, Nav here, bool unsaved, bool active) {
    if (mobileOn()) return Nav::None;
    const float W = (float)GetScreenWidth(), h = navH(), b = 30 * U, y = (h - b) / 2;
    const bool slim = W < 1420 * U, tiny = W < 1180 * U;
    begin(GetMousePosition(), active);
    DrawRectangleRec({0, 0, W, h}, {16, 24, 42, 255});
    DrawRectangleRec({0, h - 1, W, 1}, kLine);
    Nav go = Nav::None;
    float x = 8 * U;
    Rectangle rm = {x, y, b, b};
    if (button(rm, "", Ico::Menu, Ghost, "MAIN MENU BAR")) go = Nav::Menu;
    tip(rm, "Main menu");
    x += b + 8 * U;
    struct Tab { Nav to; Ico i; const char* name; const char* note; const char* tip; };
    static const Tab tabs[] = {
        {Nav::Design, Ico::Pencil, "Design", "DESIGN MAP", "The design map: runways, aprons, stands, terminals (Tab)"},
        {Nav::View3D, Ico::Cube, "Airport", "3D AIRPORT", "The airport in 3D, running (Tab)"},
        {Nav::Operations, Ico::Tower, "Operations", "O  OPERATIONS", "Contracts, airlines, schedule, private aircraft, vehicles, runways (O)"},
        {Nav::Finance, Ico::Coins, "Finance", "B  FINANCE", "Income and costs, fees, fuel, the bank (B)"},
        {Nav::Staff, Ico::People, "Staff", "H  STAFF", "Who works at the airport (H)"},
    };
    for (auto& t : tabs) {
        float w = tiny ? 38 * U : textW(t.name, 13) + 46 * U;
        Rectangle r = {x, y, w, b};
        bool on = t.to == here, hov = hot(r);
        if (on || hov) box(r, 7, on ? kBlue : kCardHi);
        Color ink = on ? Color{8, 18, 36, 255} : hov ? kText : kDim;
        if (tiny) iconIn(t.i, r, 18, ink);
        else { icon(t.i, r.x + 11 * U, r.y + 6.5f * U, 17, ink); text(t.name, r.x + 35 * U, r.y + (b - 13 * U) / 2, 13, ink); }
        uiNote(t.note, r);
        if (t.to == Nav::View3D && here != Nav::View3D && here != Nav::Design) uiNote("ESC  CLOSE", r);   // (closes the office)
        tip(r, t.tip);
        // a mark where something waits for an answer
        if (sim && t.to == Nav::Operations && !on) {
            int n = (int)sim->gaRequests.size();
            for (int s : sim->hub) if (s == HUB_OFFERED) n++;
            if (n) {
                Vector2 c = {r.x + r.width - 5 * U, r.y + 6 * U};
                DrawCircleV(c, 7.5f * U, kRed);
                textC(std::to_string(n), {c.x - 8 * U, c.y - 8 * U, 16 * U, 16 * U}, 10, WHITE);
            }
        }
        if (tapped(r) && !on) go = t.to;
        x += w + 4 * U;
    }

    // from the right: save and load, the cash, the clock
    float rx = W - 8 * U;
    auto right = [&](float w) { rx -= w; Rectangle r = {rx, y, w, b}; rx -= 5 * U; return r; };
    Rectangle rl = right(b);
    if (button(rl, "", Ico::Folder, Plain, "LOAD GAME")) go = Nav::Load;
    tip(rl, "Load a saved game");
    Rectangle rs = right(b);
    if (button(rs, "", Ico::Save, Plain, "SAVE GAME")) go = Nav::Save;
    tip(rs, unsaved ? "Save the game (not saved yet) - Ctrl+S" : "Save the game - Ctrl+S");
    if (unsaved) DrawCircleV({rs.x + rs.width - 4 * U, rs.y + 5 * U}, 4 * U, kOrange);
    if (!sim) { end(); return go; }
    rx -= 6 * U;
    {
        std::string m = sim->sandbox ? "Sandbox" : cash(sim->money);
        Rectangle r = right(textW(m, 15) + 36 * U);
        icon(Ico::Coins, r.x + 6 * U, r.y + 6 * U, 18, kYellow);
        text(m, r.x + 29 * U, r.y + 7.5f * U, 15, sim->money < 0 && !sim->sandbox ? kRed : kText);
        Sim::Forecast fc = sim->forecastDay();
        double net = fc.in() - fc.out();
        tip(r, "Cash. As things stand " + cash(net, true) + " a day" + (sim->loan > 0.5 ? ", and " + cash(sim->loan) + " is owed to the bank" : ""));
    }
    if (ap && here != Nav::Design) {
        // the clock: pause, slower, faster
        Rectangle r = right(slim ? 206 * U : 236 * U);
        box(r, 7, kCard);
        float q = 24 * U, qy = r.y + 3 * U;
        if (button({r.x + 3 * U, qy, q, q}, "", sim->paused ? Ico::Play : Ico::Pause, sim->paused ? Primary : Ghost, sim->paused ? "SPACE  RESUME" : "SPACE  PAUSE")) sim->paused = !sim->paused;
        tip({r.x + 3 * U, qy, q, q}, sim->paused ? "Go on (Space)" : "Pause (Space)");
        std::string clock = sim->clockText();
        size_t sp = clock.find("  ");
        std::string day = clock.substr(0, sp), hm = clock.substr(sp + 2, 5);
        text(slim ? "D" + day.substr(4) : title(day), r.x + 33 * U, r.y + 9 * U, 11.5f, kDim);
        text(hm, r.x + (slim ? 60 : 78) * U, r.y + 6.5f * U, 16, sim->paused ? kOrange : kText);
        float fx = r.x + r.width - 2 * q - 44 * U;
        if (button({fx, qy, q, q}, "", Ico::Minus, Ghost, "-  SLOWER")) sim->slower();
        tip({fx, qy, q, q}, "Slower (-)");
        // from x120 on it runs as fast as the computer can: orange = slower than chosen
        const bool slow = !sim->paused && sim->speed() > 60 && sim->realSpeed > 1 && sim->realSpeed < sim->speed() * 0.85f;
        Rectangle rv = {fx + q, qy, 38 * U, q};
        textC("x" + std::to_string((int)sim->speed()), rv, 13, slow ? kOrange : kYellow);
        tip(rv, slow ? TextFormat("It runs at x%d now: this airport is too busy for more on this computer", (int)sim->realSpeed) : "Simulated seconds a second");
        if (button({fx + q + 38 * U, qy, q, q}, "", Ico::Plus, Ghost, "+  FASTER")) sim->faster();
        tip({fx + q + 38 * U, qy, q, q}, "Faster (+), up to x600");
        // open or closed
        Rectangle ro = right(slim ? 78 * U : 116 * U);
        if (sim->opened) {
            if (button(ro, slim ? "Open" : "Airport open", Ico::Check, Plain, "CLOSE THE AIRPORT")) sim->setOpen(false);
            tip(ro, "Aircraft come and go. Click to close the airport: nobody new comes, who is here is still served");
        } else {
            std::string why = sim->openProblem();
            if (button(ro, slim ? "Open" : "Open airport", Ico::Play, why.empty() ? Good : Off, "OPEN THE AIRPORT") && why.empty()) sim->setOpen(true);
            if (why.empty() && fmod(GetTime(), 1.2) < 0.6) frame({ro.x - 2 * U, ro.y - 2 * U, ro.width + 4 * U, ro.height + 4 * U}, 9, 1.5f, kGreen);
            tip(ro, why.empty() ? "The airport is closed. Open it: the first aircraft arrive 45 minutes later" : "Cannot open yet: " + say(why));
        }
        if (!slim && rx - x > 230 * U) {   // wind and runway
            std::string rw = sim->runwayName();
            float w = textW(rw, 12) + 22 * U;
            if (rx - x > w + 96 * U) {
                rx -= w;
                icon(Ico::Runway, rx, y + 8 * U, 14, kDim);
                text(rw, rx + 18 * U, y + 9 * U, 12, kDim);
                tip({rx, y, w, b}, "The runways in use");
                rx -= 78 * U;
                // the arrow flies with the wind, seen from above with north up
                Vector2 c = {rx + 9 * U, y + b / 2};
                float a = (sim->windDir + 90) * DEG2RAD, l = 8 * U;
                Vector2 d = {cosf(a), sinf(a)}, n = {-d.y, d.x};
                DrawLineEx({c.x - d.x * l, c.y - d.y * l}, {c.x + d.x * l * 0.4f, c.y + d.y * l * 0.4f}, 2 * U, kTeal);
                DrawTriangle({c.x + d.x * l, c.y + d.y * l}, {c.x - n.x * 4 * U, c.y - n.y * 4 * U}, {c.x + n.x * 4 * U, c.y + n.y * 4 * U}, kTeal);
                DrawTriangle({c.x + d.x * l, c.y + d.y * l}, {c.x + n.x * 4 * U, c.y + n.y * 4 * U}, {c.x - n.x * 4 * U, c.y - n.y * 4 * U}, kTeal);
                text(TextFormat("%d kt", (int)(sim->windSpd * 1.944f + 0.5f)), rx + 23 * U, y + 9 * U, 12, kDim);
                tip({rx, y, 70 * U, b}, TextFormat("Wind from %03d degrees, %d knots", (int)sim->windDir, (int)(sim->windSpd * 1.944f + 0.5f)));
            }
        }
    }
    end();
    return go;
}
