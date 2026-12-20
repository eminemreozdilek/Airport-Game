// view3d_touch.cpp - the 3D view on a phone or a tablet: a bar of big buttons at the top (instead
// of the rows of small ones and the keys), a line of figures under it, and the offices drawn
// larger into a picture of their own - the lens - that one finger moves about.
#include "view3d.h"
#include "gfx.h"
#include "mobile.h"
#include "sim.h"
#include "touchui.h"
#include "ui.h"
#include "view3d_ui.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

Nav View3D::phoneBar(float W, float H) {
    (void)H;
    float T = tui::unit(), g = tui::pad();
    Rectangle bar = {0, 0, W, T + 2 * g};
    DrawRectangleRec(bar, cDosBlue);
    DrawLineEx({0, bar.height}, {W, bar.height}, 2, cDosCyan);
    enum { MAP, OPEN, CLOSE, OPS, FIN, STAFF, BOARD, PAUSE, SLOWER, FASTER, SAVE, CUT, FLOORDN, FLOORUP, NAMES, FOLLOW, BACK3D };
    struct B { std::string label, sub; int id; bool on; float w; int style; };
    std::vector<B> bs;
    const Flight* sf = sim ? sim->flightById(sel) : nullptr;
    if (page == 0) {
        bs.push_back({"< MAP", "DESIGN", MAP, false, 1.1f, tui::Normal});
        if (sim) {
            if (sim->opened) bs.push_back({"CLOSE", "THE AIRPORT", CLOSE, false, 1.3f, tui::Normal});
            else bs.push_back({"OPEN", "THE AIRPORT", OPEN, false, 1.3f, sim->openProblem().empty() ? tui::Accent : tui::Danger});
            bs.push_back({"OPERATIONS", "COO", OPS, false, 1.4f, tui::Normal});
            bs.push_back({"FINANCE", "CFO", FIN, false, 1.2f, tui::Normal});
            bs.push_back({"STAFF", "HR", STAFF, false, 1, tui::Normal});
            bs.push_back({"FLIGHTS", board ? "SHOWN" : "HIDDEN", BOARD, board, 1.1f, tui::Normal});
            bs.push_back({sim->paused ? "RESUME" : "PAUSE", TextFormat("SPEED x%d", (int)sim->speed()), PAUSE, sim->paused, 1.2f, tui::Normal});
            bs.push_back({"-", "SLOWER", SLOWER, false, 0.8f, tui::Normal});
            bs.push_back({"+", "FASTER", FASTER, false, 0.8f, tui::Normal});
            bs.push_back({"SAVE", unsaved ? "NOT SAVED" : "THE GAME", SAVE, false, 1, tui::Normal});
        }
        bs.push_back({"CUTAWAY", cut ? "ON" : "OFF", CUT, cut, 1.2f, tui::Normal});
        if (cut) {
            bs.push_back({"FLOOR", "DOWN", FLOORDN, false, 0.9f, tui::Normal});
            bs.push_back({"FLOOR", "UP", FLOORUP, false, 0.9f, tui::Normal});
            bs.push_back({"NAMES", labels ? "ON" : "OFF", NAMES, labels, 0.9f, tui::Normal});
        }
        if (sf || selPax >= 0) bs.push_back({"FOLLOW", follow ? "ON" : "OFF", FOLLOW, follow, 1, tui::Normal});
    } else {
        bs.push_back({"< 3D", "VIEW", BACK3D, false, 1, tui::Normal});
        bs.push_back({"OPERATIONS", "COO", OPS, page == 1, 1.4f, tui::Normal});
        bs.push_back({"FINANCE", "CFO", FIN, page == 2, 1.2f, tui::Normal});
        bs.push_back({"STAFF", "HR", STAFF, page == 3, 1, tui::Normal});
    }
    float sum = 0;
    for (auto& b : bs) sum += b.w;
    // the offices' tabs take the rest of the bar
    const std::vector<int> tabs = page == 1 || page == 2 ? Office::order(page) : std::vector<int>();
    int nTabs = (int)tabs.size();
    float tabsW = nTabs ? W * 0.56f : 0;
    float uw = std::min(T * 1.6f, (W - tabsW - g * (bs.size() + 2)) / sum);
    float x = g;
    Nav go = Nav::None;
    for (auto& b : bs) {
        Rectangle r = {x, g, uw * b.w, T};
        x += r.width + g;
        if (!tui::button(r, b.label.c_str(), b.on ? tui::On : b.style, b.sub.c_str())) continue;
        switch (b.id) {
            case MAP: go = Nav::Design; break;
            case SAVE: go = Nav::Save; break;
            case OPEN: if (sim->openProblem().empty()) sim->setOpen(true); break;
            case CLOSE: sim->setOpen(false); break;
            case OPS: page = 1; break;
            case FIN: page = 2; break;
            case STAFF: page = 3; break;
            case BOARD: board = !board; break;
            case PAUSE: sim->paused = !sim->paused; break;
            case SLOWER: sim->slower(); break;
            case FASTER: sim->faster(); break;
            case CUT:
                cut = !cut;
                if (cut && distance > 300)   // fly in so the inside can be seen
                    for (auto& t : ap->terminals)
                        if (!t.floors.empty()) {
                            target = polyCentroid(t.pts);
                            distance = 160;
                            pitch = std::max(pitch, 0.8f);
                            follow = false;
                            break;
                        }
                break;
            case FLOORDN: cutFloor = std::max(0, cutFloor - 1); break;
            case FLOORUP: cutFloor++; break;
            case NAMES: labels = !labels; break;
            case FOLLOW: follow = !follow; break;
            case BACK3D: page = 0; break;
        }
    }
    if (nTabs) {
        // an icon for every page, its name small under it
        float bw = (tabsW - g * (nTabs - 1)) / nTabs, x0 = W - tabsW - g, saveU = U;
        for (int i = 0; i < nTabs; i++) {
            Rectangle r = {x0 + i * (bw + g), g, bw, T};
            bool on = tabs[i] == office.tab[page];
            if (tui::button(r, "", on ? tui::On : tui::Normal)) office.tab[page] = tabs[i];
            float ic = std::min(bw * 0.62f, T * 0.5f);
            U = 1;   // (the icon's size is in pixels here)
            gfx::icon((gfx::Ico)Office::tabIcon(page, tabs[i]), r.x + (bw - ic) / 2, r.y + T * 0.10f, ic, on ? BLACK : cDosYel);
            U = saveU;
            const char* nm = Office::tabName(page, tabs[i]);
            float np = tui::fitPx(nm, T * 0.2f, bw - 4);
            tui::text(nm, r.x + (bw - txtPxW(nm, np)) / 2, r.y + T * 0.70f, np, on ? BLACK : WHITE);
        }
    }
    // the figures, in a line under the bar
    Rectangle fig = {0, bar.height, W, topY - bar.height};
    DrawRectangleRec(fig, Fade(BLACK, 0.75f));
    float px = tui::smallPx();
    std::string f = TextFormat("3D VIEW   %s", ap->name.c_str());
    if (sim)
        f = sim->clockText() + std::string(sim->paused ? "   PAUSED" : TextFormat("   x%d", (int)sim->speed())) +
            TextFormat("   WIND %03d/%02d KT   %s IN USE   CASH %s   HANDLED %d   GO-AROUNDS %d   DIVERTED %d", (int)sim->windDir,
                       (int)(sim->windSpd * 1.944f), sim->runwayName().c_str(), sim->sandbox ? "SANDBOX" : std::string(hud::money(sim->money)).c_str(), sim->handled,
                       sim->goArounds, sim->diverted);
    if (page) f += "      ONE FINGER MOVES THE PAGE";
    else f += "      DRAG = TURN   PINCH = ZOOM   2 FINGERS = MOVE   TAP AN AIRCRAFT / A PERSON = WHAT IT DOES";
    tui::text(f.c_str(), 2 * g, fig.y + (fig.height - px) * 0.5f, tui::fitPx(f.c_str(), px, W - 4 * g), WHITE);
    return go;
}

void View3D::phoneOffice(float W, float H, Vector2 mp) {
    Rectangle area = {0, topY, W, H - topY};
    // the offices were made for 1280 x 720 at U = 1: drawn that large with readable lettering, they are
    // bigger than a phone's screen - the picture is moved about with a finger
    float lu = std::max(U, mobileMM(2.0f) / 12.0f);
    float vw = std::min(4096.0f, std::max(W, 1280.0f * lu)), vh = std::min(4096.0f, std::max(area.height, 720.0f * lu));
    lu = std::min(lu, std::min(vw / 1280.0f, vh / 720.0f));
    int iw = (int)vw, ih = (int)vh;
    if (lens.id == 0 || lens.texture.width != iw || lens.texture.height != ih) {
        if (lens.id) UnloadRenderTexture(lens);
        lens = LoadRenderTexture(iw, ih);
        SetTextureFilter(lens.texture, TEXTURE_FILTER_BILINEAR);
    }
    uiCanvas(area, true);   // one finger dragged on it: the touch layer's middle button
    bool on = CheckCollisionPointRec(mp, area);
    if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) && on) {
        Vector2 d = GetMouseDelta();
        lensX -= d.x;
        float ny = lensY - d.y;
        float cy = clampf(ny, 0, std::max(0.0f, vh - area.height));
        // what the picture cannot move any further up or down scrolls the office's lists
        if (fabsf(ny - cy) > 0) mobileAddScroll(-(ny - cy) / (48.0f * lu));
        lensY = cy;
    }
    lensX = clampf(lensX, 0, std::max(0.0f, vw - W));
    lensY = clampf(lensY, 0, std::max(0.0f, vh - area.height));
    Vector2 mv = on ? Vector2{mp.x + lensX, mp.y - area.y + lensY} : Vector2{-1e5f, -1e5f};
    float saveU = U;
    U = lu;
    uiMute(true);
    BeginTextureMode(lens);
    ClearBackground(BLACK);
    officePage(vw, vh, mv);
    EndTextureMode();
    uiMute(false);
    U = saveU;
    // (a render texture is upside down)
    DrawTexturePro(lens.texture, {lensX, vh - lensY - area.height, std::min(W, vw), -std::min(area.height, vh)},
                   {area.x, area.y, std::min(W, vw), std::min(area.height, vh)}, {0, 0}, 0, WHITE);
    // where there is more of the page: a bar along the edge
    float g = tui::pad();
    if (vw > W + 1) {
        float w = W * W / vw, x = (W - w) * (lensX / (vw - W));
        DrawRectangleRec({x, H - g * 1.5f, w, g * 1.2f}, Fade(cDosCyan, 0.8f));
    }
    if (vh > area.height + 1) {
        float h = area.height * area.height / vh, y = area.y + (area.height - h) * (lensY / (vh - area.height));
        DrawRectangleRec({W - g * 1.5f, y, g * 1.2f, h}, Fade(cDosCyan, 0.8f));
    }
}
