#include "menu.h"
#include "economy.h"
#include "gfx.h"
#include "mobile.h"
#include "touchui.h"
#include "ui.h"
#include <cmath>
#include "view3d.h"
#include <algorithm>
#include <vector>

MenuAction MainMenu::frame(bool canResume, bool canLoad) {
    t += GetFrameTime();
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();

    // ---- 3D backdrop: slow orbit around the airport, one aircraft departing in a loop
    Vec2 mn{-1000, -1000}, mx{1000, 1000};
    scene.bounds(mn, mx);
    Vec2 centre = (mn + mx) * 0.5f;
    float ext = std::max(mx.x - mn.x, mx.y - mn.y);
    // keep the airport on the right-hand side, clear of the menu
    float yaw = 0.7f + t * 0.05f;
    Vec2 camRight = {cosf(yaw), sinf(yaw)};
    Vec2 look = centre - camRight * (ext * 0.14f);

    FlyingAircraft fly;
    if (!scene.runways.empty()) {
        const Runway& r = scene.runways[0];
        float L = r.length();
        float u = fmodf(t, 26.0f) / 26.0f;
        float s = 60.0f + L * 2.4f * u * u;          // accelerate down the runway
        float air = std::max(0.0f, s - L * 0.55f);   // distance flown after rotation
        float alt = air * 0.14f;
        float pitch = std::min(11.0f, std::max(0.0f, s - L * 0.48f) * 0.06f);
        fly.on = true;
        fly.pos = r.a + r.dir() * s;
        fly.alt = alt;
        fly.rot = atan2f(r.dir().y, r.dir().x);
        fly.pitch = pitch;
    }
    float camDist = ext * 0.52f + 250.0f;
    renderAirport3D(scene, orbitCamera(look, yaw, 0.36f, camDist), look, camDist, -1, &fly);

    if (mobileOn()) {   // phones and tablets: big buttons, two columns
        struct MItem { const char* label; const char* sub; MenuAction act; bool enabled; };
        MItem items[] = {
            canResume ? MItem{"RESUME DESIGN", "BACK TO YOUR AIRPORT", MenuAction::Resume, true}
                      : MItem{"CONTINUE", last.file.empty() ? "NO SAVED GAME YET" : last.title.c_str(), MenuAction::Continue, !last.file.empty()},
            {"TUTORIAL", "A SMALL AIRPORT, STEP BY STEP", MenuAction::Tutorial, true},
            {"TUTORIAL 2", "A FULL AIRPORT, THEN FLIGHTS", MenuAction::Tutorial2, true},
            {"NEW AIRPORT", "AN EMPTY DESIGN MAP", MenuAction::New, true},
            {"LOAD A GAME", "EVERY SAVED ONE", MenuAction::Load, canLoad},
            {"DEMO AIRPORT", "A READY-MADE LAYOUT", MenuAction::Demo, true},
            canResume ? MItem{"SAVE THE GAME", "UNDER A NAME", MenuAction::Save, true} : MItem{"EXIT", "CLOSE THE GAME", MenuAction::Quit, true},
        };
        float T = tui::unit(), g = tui::pad();
        float cw = std::min(W * 0.31f, T * 4.6f), ch = T * 1.0f;
        float x0 = g * 4, y0 = g * 3;
        DrawRectangleRec({0, 0, x0 + 2 * cw + g * 6, H}, Fade(BLACK, 0.55f));
        float tpx = std::min(T * 0.62f, mobileMM(7.0f));
        tui::text("AERODROME", x0, y0, tpx, cDosYel);
        tui::text("AIRPORT DESIGN & MANAGEMENT", x0, y0 + tpx * 1.15f, tui::smallPx(), cDosCyan);
        float y = y0 + tpx * 1.15f + tui::smallPx() * 1.8f;
        MenuAction act = MenuAction::None;
        if (pickBudget) {   // NEW AIRPORT: how much money it starts with
            static const char* const sub[BUDGET_COUNT] = {"25 M: SMALL START", "60 M", "150 M", "MONEY NEVER RUNS OUT"};
            for (int i = 0; i <= BUDGET_COUNT; i++) {
                Rectangle r = {x0 + (i % 2) * (cw + g * 2), y + (i / 2) * (ch + g * 2), cw, ch};
                if (i == BUDGET_COUNT) { if (tui::button(r, "BACK", tui::Normal, "TO THE MENU")) pickBudget = false; continue; }
                if (tui::button(r, budgetName(i), i == BUDGET_STANDARD ? tui::Accent : tui::Normal, sub[i])) { budget = i; pickBudget = false; act = MenuAction::New; }
            }
            return act;
        }
        int n = (int)(sizeof items / sizeof items[0]);
        for (int i = 0; i < n; i++) {
            Rectangle r = {x0 + (i % 2) * (cw + g * 2), y + (i / 2) * (ch + g * 2), cw, ch};
            const MItem& it = items[i];
            int style = !it.enabled ? tui::Dim : i == 0 || (i == 1 && !canResume) ? tui::Accent : tui::Normal;
            if (tui::button(r, it.label, style, it.sub)) act = it.act == MenuAction::New ? (pickBudget = true, MenuAction::None) : it.act;
        }
        // the size of the buttons, beside EXIT
        Rectangle sr = {x0 + cw + g * 2, y + 3 * (ch + g * 2), cw, ch};
        if (int d = tui::stepper(sr, TextFormat("BUTTONS %d %%", (int)roundf(mobileButtonScale() * 100)))) mobileSetButtonScale(mobileButtonScale() + d * 0.1f);
        return act;
    }

    // ---- the panel at the left
    gfx::begin(GetMousePosition());
    const float pw = 396.0f * U, px = 34.0f * U;
    struct Item { const char* label; const char* note; const char* hint; gfx::Ico icon; MenuAction act; bool enabled; };
    std::vector<Item> items;
    using gfx::Ico;
    if (pickBudget) {   // NEW AIRPORT: how much money it starts with
        static const Ico ic[BUDGET_COUNT] = {Ico::Coins, Ico::Cash, Ico::Bank, Ico::Star};
        for (int i = 0; i < BUDGET_COUNT; i++) items.push_back({budgetName(i), budgetName(i), budgetHint(i), ic[i], MenuAction::New, true});
        items.push_back({"Back", "BACK", "back to the menu", Ico::Left, MenuAction::Quit, true});
    } else items = {
        {"Resume", "RESUME DESIGN", "back to your airport", Ico::Play, MenuAction::Resume, canResume},
        {"Continue", "CONTINUE", "the newest saved game", Ico::Play, MenuAction::Continue, !canResume && !last.file.empty()},
        {"Save the game", "SAVE GAME", "under a name of its own", Ico::Save, MenuAction::Save, canResume},
        {"Load a game", "LOAD AIRPORT", "every saved airport, with a picture", Ico::Folder, MenuAction::Load, canLoad},
        {"New airport", "NEW AIRPORT", "an empty field and a budget", Ico::Plus, MenuAction::New, true},
        {"Tutorial", "TUTORIAL", "a small airport, step by step: start here", Ico::Book, MenuAction::Tutorial, true},
        {"Tutorial 2: a full airport", "TUTORIAL 2: FULL AIRPORT", "two runways, jetways, three floors, then flights", Ico::Trophy, MenuAction::Tutorial2, true},
        {"Demo airport", "DEMO AIRPORT", "a ready-made one to look around", Ico::Cube, MenuAction::Demo, true},
        {"Exit", "EXIT", "to the desktop", Ico::Cross, MenuAction::Quit, true},
    };
    items.erase(std::remove_if(items.begin(), items.end(), [](const Item& i) { return !i.enabled; }), items.end());
    const int n = (int)items.size();
    const bool card = !pickBudget && !canResume && !last.file.empty();   // the newest game with its picture
    const float bh = 44.0f * U, cardH = card ? 118.0f * U : 0.0f;
    const float ph = 108.0f * U + cardH + (card ? n - 1 : n) * (bh + 4 * U) + 14 * U;
    float py = std::max(20.0f * U, (H - ph) * 0.5f);
    gfx::box({px + 5 * U, py + 7 * U, pw, ph}, 16, {0, 0, 0, 100});
    gfx::box({px, py, pw, ph}, 16, {14, 21, 37, 236});
    gfx::icon(Ico::Tower, px + 22 * U, py + 22 * U, 46, gfx::kBlue);
    gfx::text("AERODROME", px + 82 * U, py + 24 * U, 30, gfx::kText);
    gfx::text("Design it. Run it. Fly from it.", px + 84 * U, py + 60 * U, 13, gfx::kDim);

    if (hot_ < 0 || hot_ >= n) hot_ = 0;
    if (IsKeyPressed(KEY_DOWN)) hot_ = (hot_ + 1) % n;
    if (IsKeyPressed(KEY_UP)) hot_ = (hot_ + n - 1) % n;
    MenuAction act = MenuAction::None;
    Vector2 md = GetMouseDelta();
    float y = py + 98 * U;
    for (int i = 0; i < n; i++) {
        const Item& it = items[i];
        bool big = it.act == MenuAction::Continue;
        Rectangle r = {px + 14 * U, y, pw - 28 * U, big ? cardH - 6 * U : bh};
        bool over = gfx::hot(r);
        uiNote(it.note, r);
        if (over && (md.x != 0 || md.y != 0)) hot_ = i;
        bool sel = hot_ == i;
        gfx::box(r, 10, sel ? Color{38, 70, 122, 255} : big ? gfx::kCard : Color{0, 0, 0, 0});
        if (big) {
            Rectangle pic = {r.x + 7 * U, r.y + 7 * U, 168 * U, r.height - 14 * U};
            gfx::filePicture(last.file + TextFormat("%.0f", last.savedAt), last.picW, last.picH, last.pic, pic);
            float x = pic.x + pic.width + 13 * U, w = r.x + r.width - 8 * U - x;
            gfx::text("Continue", x, r.y + 13 * U, 17, gfx::kText);
            gfx::text(gfx::cut(last.title, w, 12.5f), x, r.y + 38 * U, 12.5f, gfx::kDim);
            if (!last.clock.empty()) gfx::chip(x, r.y + 60 * U, Ico::Clock, gfx::title(last.clock.substr(0, last.clock.size() - 3)), gfx::kBlue, 12);
            gfx::chip(x, r.y + 80 * U, Ico::Coins, last.sandbox ? "Sandbox" : gfx::cash(last.money), last.money < 0 ? gfx::kRed : gfx::kYellow, 12);
        } else {
            gfx::icon(it.icon, r.x + 13 * U, r.y + 11 * U, 22, sel ? gfx::kText : gfx::kBlue);
            gfx::text(pickBudget ? gfx::title(it.label) : it.label, r.x + 48 * U, r.y + 7 * U, 16, gfx::kText);
            gfx::text(gfx::cut(gfx::say(it.hint), r.width - 58 * U, 11.5f), r.x + 48 * U, r.y + 27 * U, 11.5f, sel ? Color{200, 214, 238, 255} : gfx::kFaint);
        }
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { act = it.act; hot_ = i; }
        y += r.height + 4 * U;
    }
    if ((IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) && act == MenuAction::None) act = items[hot_].act;
    if (pickBudget) {
        if (IsKeyPressed(KEY_ESCAPE) || act == MenuAction::Quit) { pickBudget = false; hot_ = 0; act = MenuAction::None; }
        else if (act == MenuAction::New) { budget = hot_; pickBudget = false; hot_ = 0; }
    } else if (act == MenuAction::New) { pickBudget = true; hot_ = BUDGET_STANDARD; act = MenuAction::None; }
    gfx::end();
    return act;
}
