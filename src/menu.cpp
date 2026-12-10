#include "menu.h"
#include "mobile.h"
#include "ui.h"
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

    // ---- overlay
    // ---- overlay: the same DOS-CAD chrome as the design map (blue panels, text rows, inverse highlight)
    DrawRectangleRec({0, 0, W, 16.0f * U}, cDosBlue);
    txt("AERODROME", 6.0f * U, 3.0f * U, cDosYel);
    const char* ver = "v0.5  design prototype";
    txt(ver, W - txtW(ver) - 8.0f * U, 3.0f * U, cDosCyan);
    DrawRectangleRec({0, H - 16.0f * U, W, 16.0f * U}, cDosBlue);
    txt("Up/Down = select    Enter = open    mouse = click", 6.0f * U, H - 13.0f * U, WHITE);

    float pw = 400.0f * U, ph = 304.0f * U;   // wide enough for the longest item at heading size
    float px = 40.0f * U + mobileLeft(), py = fmaxf(30.0f * U, H * 0.5f - ph * 0.5f);
    DrawRectangleRec({px + 6.0f * U, py + 6.0f * U, pw, ph}, Fade(BLACK, 0.6f));  // drop shadow
    DrawRectangleRec({px, py, pw, ph}, cDosBlue);
    DrawRectangleLinesEx({px + 3.0f * U, py + 3.0f * U, pw - 6.0f * U, ph - 6.0f * U}, (float)U, cDosCyan);
    DrawRectangleLinesEx({px + 6.0f * U, py + 6.0f * U, pw - 12.0f * U, ph - 12.0f * U}, (float)U, cDosCyan);

    float x = px + 22.0f * U, y = py + 20.0f * U;
    txt("AERODROME", x, y, cDosYel, 4);
    y += 44.0f * U;
    txt("AIRPORT DESIGN & MANAGEMENT", x, y, cDosCyan);
    y += 14.0f * U;
    txt("* * * *", x, y, WHITE);
    y += 20.0f * U;

    struct Item { const char* label; const char* hint; MenuAction act; bool enabled; };
    std::vector<Item> items = {
        {"RESUME DESIGN", "back to the airport you are working on", MenuAction::Resume, canResume},
        {"TUTORIAL", "build a small airport step by step - start here", MenuAction::Tutorial, true},
        {"TUTORIAL 2: FULL AIRPORT", "2 runways, 4 jetway stands, 3 floors, 4 remote stands - then fill it with flights", MenuAction::Tutorial2, true},
        {"NEW AIRPORT", "start from an empty design map", MenuAction::New, true},
        {"LOAD AIRPORT", "open the saved airport", MenuAction::Load, canLoad},
        {"DEMO AIRPORT", "explore a ready-made layout", MenuAction::Demo, true},
        {"EXIT", "quit to desktop", MenuAction::Quit, true},
    };
    int n = (int)items.size();
    if (hot < 0 || hot >= n || !items[hot].enabled) {
        hot = 0;
        while (hot < n && !items[hot].enabled) hot++;
    }
    auto step = [&](int d) {
        for (int k = 0; k < n; k++) {
            hot = (hot + d + n) % n;
            if (items[hot].enabled) break;
        }
    };
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) step(1);
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) step(-1);

    MenuAction act = MenuAction::None;
    Vector2 m = GetMousePosition();
    Vector2 md = GetMouseDelta();
    float bw = pw - 44.0f * U, bh = 24.0f * U;
    const char* hint = "";
    for (int i = 0; i < n; i++) {
        Rectangle r = {x, y, bw, bh};
        const Item& it = items[i];
        uiNote(it.label, r);
        bool over = it.enabled && CheckCollisionPointRec(m, r);
        if (over && (md.x != 0 || md.y != 0)) hot = i;
        bool sel = hot == i && it.enabled;
        Color c = !it.enabled ? Color{90, 90, 200, 255} : WHITE;
        if (sel) { DrawRectangleRec(r, cDosCyan); c = BLACK; hint = it.hint; }
        txt(it.label, x + 8.0f * U, y + 2.0f * U, c, 2);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) act = it.act;
        y += bh + 2.0f * U;
    }
    if ((IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE)) && hot < n && items[hot].enabled)
        act = items[hot].act;
    txt(hint, W - txtW(hint) - 8.0f * U, H - 13.0f * U, cDosYel);
    return act;
}
