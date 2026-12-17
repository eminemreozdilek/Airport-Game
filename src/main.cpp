// AERODROME - airport design & management game (prototype)
// main.cpp - window, game states (main menu / 2D design map / 3D view).
#include "raylib.h"
#include "rlgl.h"
#include "airport.h"
#include "cad.h"
#include "menu.h"
#include "view3d.h"
#include "aircraft3d.h"
#include "render3d.h"
#include "sim.h"
#include "economy.h"
#include "demo.h"
#include "ui.h"
#include "mobile.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

float U = 1;

#ifdef _WIN32
// Ask hybrid-graphics laptops for the discrete GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

enum class State { Menu, Design, View3D };

// Self-test picture of the aircraft models: --shot acgal_<first type>[_<how many>[_<view>]] <file.png>
// (types in the order of the table, smallest first; view 0 = from the front left, 1 = from the side,
// 2 = from above, 3 = from behind). --shot acone_<TYPE ID>_<view>[_<pose>] shows one type large; pose is a
// sum of 1 flaps out, 2 spoilers up, 4 reversers open, 8 gear up, 16 lights on.
// --shot aclist_<view>_<TYPE ID>_<TYPE ID>... shows the types named.
static void drawAircraftGallery(const std::string& mode) {
    int first = 0, count = 12, view = 0, pose = -1;
    std::vector<const AircraftInfo*> list;
    if (mode.rfind("acone_", 0) == 0) {
        // (a type's ID may hold an underscore itself, as B738_WS: the numbers are taken off its end)
        std::string id = mode.substr(6);
        int num[2] = {0, 0}, nn = 0;
        for (; nn < 2; nn++) {
            size_t u = id.rfind('_');
            if (u == std::string::npos || u + 1 >= id.size() || id.find_first_not_of("0123456789", u + 1) != std::string::npos) break;
            sscanf(id.c_str() + u + 1, "%d", &num[nn]);
            id.erase(u);
        }
        view = nn == 2 ? num[1] : num[0];
        pose = nn == 2 ? num[0] : 0;
        if (const AircraftInfo* a = aircraftById(id.c_str())) list.push_back(a);
    } else if (mode.rfind("aclist_", 0) == 0) {   // aclist_<view>_<TYPE ID>_<TYPE ID>...: the types named
        sscanf(mode.c_str(), "aclist_%d", &view);
        for (size_t a = mode.find('_', 7); a != std::string::npos;) {
            size_t b = mode.find('_', a + 1);
            std::string id = mode.substr(a + 1, b == std::string::npos ? b : b - a - 1);
            if (b != std::string::npos) {   // B738_WS is one type, not two
                size_t c = mode.find('_', b + 1);
                std::string two = mode.substr(a + 1, c == std::string::npos ? c : c - a - 1);
                if (aircraftById(two.c_str())) { id = two; b = c; }
            }
            if (const AircraftInfo* t = aircraftById(id.c_str())) list.push_back(t);
            a = b;
        }
    } else {
        sscanf(mode.c_str(), "acgal_%d_%d_%d", &first, &count, &view);
        for (int i = first; i < first + count && i < aircraftTypeCount(); i++) list.push_back(aircraftType(i));
    }
    if (list.empty()) return;
    // The picture is drawn without perspective, and the aircraft stand in a grid laid out on the screen, not on
    // the ground: every one is seen from the same side and fills its cell, however flat the view.
    const float yaw[4] = {0.9f, 1.5708f, 0.9f, -2.3f}, pit[4] = {0.42f, 0.10f, 1.35f, 0.35f};
    const float yw = yaw[view & 3], pt = pit[view & 3], sp = sinf(pt), cp = cosf(pt);
    const Vector3 toEye = {cosf(yw) * cp, sp, sinf(yw) * cp};
    const Vector3 right = {sinf(yw), 0, -cosf(yw)}, away = {-cosf(yw), 0, -sinf(yw)};   // on the ground: to the right of the screen, up the screen
    const float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight(), label = 16.0f * U;
    // What each aircraft takes on the screen (metres from its middle): from, to across, from, to upward. Its
    // outline is taken roughly: the nose, the tail with the fin (which reaches a little behind the fuselage), and
    // the wingtips, which lie anywhere from a little ahead of the middle (a straight wing) to well aft of it
    // (a swept one; those of a delta are at the tail).
    struct Ext { float r0, r1, u0, u1; };
    std::vector<Ext> ext;
    float cw = 0, ch = 0;
    for (auto* a : list) {
        const float L = a->L, b2 = a->span / 2, aft = (a->layout[0] == 'd' ? 0.42f : 0.26f) * L;
        const float hTail = std::min(0.36f * L, 0.22f * L + 5.0f), hTip = std::min(0.16f * L, 0.08f * L + 4.0f), hNose = 0.12f * L + 1.5f;
        const float pts[6][3] = {{L / 2, 0, hNose}, {-0.56f * L, 0, hTail}, {0.05f * L, b2, hTip}, {0.05f * L, -b2, hTip}, {-aft, b2, hTip}, {-aft, -b2, hTip}};
        Ext e = {1e9f, -1e9f, 1e9f, -1e9f};
        for (auto& q : pts) {
            float r = q[0] * right.x + q[1] * right.z, u = (q[0] * away.x + q[1] * away.z) * sp;
            e.r0 = std::min(e.r0, r);
            e.r1 = std::max(e.r1, r);
            e.u0 = std::min(e.u0, u);
            e.u1 = std::max(e.u1, u + q[2] * cp);
        }
        ext.push_back(e);
        cw = std::max(cw, e.r1 - e.r0);
        ch = std::max(ch, e.u1 - e.u0);
    }
    cw *= 1.05f;
    ch *= 1.05f;
    // the grid that shows them largest
    int n = (int)list.size(), cols = 1, rows = n;
    float ppm = 0;   // pixels to the metre
    for (int c = 1; c <= n; c++) {
        int r = (n + c - 1) / c;
        float k = std::min(sw / (c * cw), (sh - r * label) / (r * ch));
        if (k > ppm) { ppm = k; cols = c; rows = r; }
    }
    const float cellH = ch + label / ppm, deep = rows * cellH / sp;   // a cell with its label; the grid's depth on the ground
    auto cellMid = [&](int i) { return Vector2{((i % cols) + 0.5f - cols / 2.0f) * cw, (rows / 2.0f - (i / cols) - 0.5f) * cellH}; };
    // the aircraft's place on the ground for a place on the screen
    auto ground = [&](Vector2 s) { return Vector3{right.x * s.x + away.x * s.y / sp, 0, right.z * s.x + away.z * s.y / sp}; };
    Camera3D cam{};
    cam.up = {0, 1, 0};
    cam.projection = CAMERA_ORTHOGRAPHIC;
    cam.fovy = sh / ppm;
    cam.target = {0, 0, 0};
    float d = deep / 2 + std::max(cw, ch) * 2 + 150;
    cam.position = {toEye.x * d, toEye.y * d, toEye.z * d};
    ClearBackground(BLACK);
    r3dRender(cam, {0, 0}, std::max(deep, cols * cw) * 0.6f, [&]() {
        if (!r3dShadowPass()) {
            Color g = mt(Color{150, 153, 158, 255}, MAT_CONCRETE);
            float e = (deep + cols * cw + 200) * 2;
            rlBegin(RL_QUADS);
            rlColor4ub(g.r, g.g, g.b, g.a);
            rlNormal3f(0, 1, 0);
            rlVertex3f(-e, 0, -e); rlVertex3f(-e, 0, e); rlVertex3f(e, 0, e); rlVertex3f(e, 0, -e);
            rlEnd();
        }
        for (int i = 0; i < n; i++) {
            Vector2 m = cellMid(i);
            // the aircraft stands where its outline is in the middle of the cell, above the label
            Vector3 w = ground({m.x - (ext[i].r0 + ext[i].r1) / 2, m.y + label / ppm / 2 - (ext[i].u0 + ext[i].u1) / 2});
            AircraftPose p;
            p.pos = {w.x, -w.z};
            p.rot = 0;
            int ps = pose >= 0 ? pose : (i % 4 == 1) ? 1 : (i % 4 == 3) ? 6 : 0;
            p.flaps = (ps & 1) ? 1.0f : 0.0f;
            p.spoilers = (ps & 2) ? 1.0f : 0.0f;
            p.reversers = (ps & 4) ? 1.0f : 0.0f;
            p.gear = !(ps & 8);
            p.lights = p.beacon = p.landing = (ps & 16) != 0;
            p.propAngle = 0.3f * i;
            drawAircraftPose(list[i], p, pose >= 0 ? 0 : first + i);
        }
    });
    for (int i = 0; i < n; i++) {
        Vector2 m = cellMid(i);
        const AircraftInfo* a = list[i];
        const char* t = TextFormat("%s  %s  %s", a->id, aircraftFullName(a), a->layout);
        int fs = 10 * U, x = (int)(sw / 2 + m.x * ppm) - MeasureText(t, fs) / 2, y = (int)(sh / 2 - (m.y - cellH / 2) * ppm) - fs - 3 * U;
        DrawText(t, x + U, y + U, fs, BLACK);
        DrawText(t, x, y, fs, YELLOW);
    }
    if (*r3dProblem()) DrawText(r3dProblem(), 10, 10, 10 * U, RED);
}

int main(int argc, char** argv) {
    // Self-test:  Aerodrome.exe --shot <menu|cad|cadsel|3d|3dstand|3djet|3dplane|3dcut|3dgate|3dterm> <file.png>
    // Operations: --shot <simapron|simwide|simfinal|simland|simtaxi|simpush|simtakeoff|simqueue|simstairs|simboard|simturn|simbus|simcut|simbag|simflights|simops1|simops2|simops3> <file.png>
    // How to play, played by the game itself (demo.cpp): TUTORIAL 2 click by click.
    //   --video <file.mp4>     record it (needs ffmpeg on the PATH)
    //   --autoplay test        as fast as it goes, then check the airport it built (exit code 1 = failed)
    //   --autoplay watch       at the pace of the video, without recording
    std::string shotMode, shotFile, videoFile, autoplay, loadFile;
    int winW = 0, winH = 0;
    float uiScale = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--shot" && i + 2 < argc) { shotMode = argv[i + 1]; shotFile = argv[i + 2]; }
        if (a == "--video" && i + 1 < argc) videoFile = argv[i + 1];
        if (a == "--autoplay" && i + 1 < argc) autoplay = argv[i + 1];
        if (a == "--load" && i + 1 < argc) loadFile = argv[i + 1];
        if (a == "--pixelfont") gPixelFont = true;   // the old small pixel lettering   // --shot of a saved airport instead of the demo
        if (a == "--size" && i + 1 < argc) sscanf(argv[i + 1], "%dx%d", &winW, &winH);   // --size 1200x540: the window (phone tests)
        if (a == "--uiscale" && i + 1 < argc) uiScale = (float)atof(argv[i + 1]);         // --uiscale 1.4: U
    }
    bool shot = !shotMode.empty();
    DemoPlayer::Mode demoMode = !videoFile.empty() ? DemoPlayer::Video : autoplay == "test" ? DemoPlayer::Test
                              : autoplay.empty() ? DemoPlayer::Off : DemoPlayer::Watch;
    bool demo = demoMode != DemoPlayer::Off;

#ifdef __ANDROID__
    // no MSAA: raylib asks EGL for it without a fallback, and a GPU that has no such mode (emulators,
    // some phones) then gives no screen at all. The pixels of a phone are small enough without it.
    SetConfigFlags(FLAG_VSYNC_HINT);
#else
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | (demoMode == DemoPlayer::Test ? FLAG_WINDOW_HIDDEN : 0));
#endif
    SetTraceLogLevel(LOG_WARNING);
#ifdef __ANDROID__
    InitWindow(0, 0, "AERODROME");   // 0 x 0: the whole screen, not a letterboxed 1600 x 900
#else
    InitWindow(1600, 900, "AERODROME - Airport Design & Management");
#endif
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
#ifdef __ANDROID__
    mobileInit();   // full screen; U for the size of the screen, or the one the player chose (A- / A+)
#else
    SetWindowMinSize(winW ? 400 : 1000, winH ? 300 : 640);
    U = GetWindowScaleDPI().x >= 1.4f ? 2 : 1;
    if (winW > 0 && winH > 0) SetWindowSize(winW, winH);
    else if (shot || demo) SetWindowSize(1600 * U, 900 * U);
    else MaximizeWindow();
    if (mobileOn()) mobileInit();   // the desktop test of the touch build
#endif
    if (uiScale > 0) U = uiScale;
    if (demoMode == DemoPlayer::Video) SetTargetFPS(30);   // one game frame = one video frame, in real time
    rlDisableBackfaceCulling();

    // the demo keeps its airport apart from the player's: demo_saves, emptied first, with no contract
    // signed yet (the tutorial signs them)
    // (on Android: the app's own storage - the program's folder cannot be written there)
    std::string savesDir = (mobileOn() ? mobileDataDir() : std::string(GetApplicationDirectory())) + (demo ? "demo_saves" : "saves");
    std::error_code ec;
    std::filesystem::create_directories(savesDir, ec);
    std::string savePath = savesDir + "/airport.apt";
    if (demo) {
        std::filesystem::remove(savePath, ec);
        std::filesystem::remove(savesDir + "/autosave.apt", ec);
        std::ofstream(savePath + ".ops") << "OPS 3\nSTARTER 1\n";
    }

    Airport airport;
    bool session = false;
    MainMenu menu;
    CadEditor cad;
    View3D view3d;
    Sim sim;   // airport operations: runs while the 3D view is open
    State state = State::Menu;
    DemoPlayer player;
    if (demo && !player.begin(demoMode, videoFile)) {
        fprintf(stderr, "demo: %s\n", player.report.c_str());
        CloseWindow();
        return 2;
    }

    auto refreshMenuScene = [&]() {
        Airport s;
        if (session && !airport.empty()) s = airport;
        else if (!s.load(savePath) || s.empty()) s = Airport::demo();
        menu.setScene(s);
    };
    auto startDesign = [&]() {
        sim.forget();   // a new, loaded or demo airport: its operations start from nothing
        if (!shot) sim.bindSave(savePath);   // the cash is known in the editor (screenshots touch no save file)
        cad.setSim(&sim);
        cad.open(&airport, savePath);
        session = true;
        state = State::Design;
    };
    refreshMenuScene();

    if (shot) {
        if (loadFile.empty() || !airport.load(loadFile)) airport = Airport::demo();
        if (shotMode != "menu" && shotMode.rfind("ac", 0) != 0) startDesign();
        if (shotMode == "cadhelp") cad.debugHelp();
        if (shotMode == "cadsel") { cad.debugView({0, 330}, 1.15f * U); cad.debugSelect(EntType::TaxiPath, 2); }
        if (shotMode.rfind("cadsel_", 0) == 0) {   // cadsel_<EntType number>_<index>_<x>_<y>_<px per m x100>
            int ty = 5, ix = 0, x = 0, y = 400, z = 115;
            sscanf(shotMode.c_str(), "cadsel_%d_%d_%d_%d_%d", &ty, &ix, &x, &y, &z);
            cad.debugView({(float)x, (float)y}, z * 0.01f * U);
            cad.debugSelect((EntType)ty, ix);
        }
        if (shotMode.rfind("cadt_", 0) == 0) {   // terminal interior: cadt_<floor>_<x>_<y>_<px per m x100>_<select>
            int fl = 0, x = 0, y = 500, z = 300, se = -1;
            sscanf(shotMode.c_str(), "cadt_%d_%d_%d_%d_%d", &fl, &x, &y, &z, &se);
            cad.debugTerminal(fl, {(float)x, (float)y}, z * 0.01f * U, se);
        }
        if (shotMode.rfind("cadtp_", 0) == 0) {   // placing a gate desk: cadtp_<floor>_<x>_<y>_<px per m x100>_<turn deg>
            int fl = 0, x = 0, y = 500, z = 300, r = 0;
            sscanf(shotMode.c_str(), "cadtp_%d_%d_%d_%d_%d", &fl, &x, &y, &z, &r);
            cad.debugTerminal(fl, {(float)x, (float)y}, z * 0.01f * U);
            cad.debugPlace(r);
        }
        if (shotMode.rfind("cadrow_", 0) == 0) {   // laying a stand row: cadrow_<n clicked>_<x0>_<y0>_<x1>_<y1>_<mx>_<my>_<px per m x100>
            int n = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0, mx = 0, my = 0, z = 60;
            sscanf(shotMode.c_str(), "cadrow_%d_%d_%d_%d_%d_%d_%d_%d", &n, &x0, &y0, &x1, &y1, &mx, &my, &z);
            std::vector<Vec2> cl;
            if (n >= 1) cl.push_back({(float)x0, (float)y0});
            if (n >= 2) cl.push_back({(float)x1, (float)y1});
            cad.debugView({(x0 + x1) * 0.5f, (float)y0 - 60}, z * 0.01f * U);
            cad.debugStandTool(n >= 0, cl, {(float)mx, (float)my});
        }
        if (shotMode.rfind("cadjoin_", 0) == 0) {   // a taxi path meeting another one: cadjoin_<x0>_<y0>_<mx>_<my>_<join mode>_<px per m x100>
            int x0 = 0, y0 = 0, mx = 0, my = 0, j = 0, z = 100;
            sscanf(shotMode.c_str(), "cadjoin_%d_%d_%d_%d_%d_%d", &x0, &y0, &mx, &my, &j, &z);
            cad.debugView({(x0 + mx) * 0.5f, (y0 + my) * 0.5f}, z * 0.01f * U);
            cad.debugPathTool({(float)x0, (float)y0}, {(float)mx, (float)my}, j);
        }
        if (shotMode.rfind("cadtool_", 0) == 0) {   // a tool with one click made: cadtool_<Tool number>_<x0>_<y0>_<mx>_<my>_<px per m x100>[_noclick]
            int t = 0, x0 = 0, y0 = 0, mx = 0, my = 0, z = 100;
            sscanf(shotMode.c_str(), "cadtool_%d_%d_%d_%d_%d_%d", &t, &x0, &y0, &mx, &my, &z);
            std::vector<Vec2> cl;
            if (shotMode.find("_noclick") == std::string::npos) cl.push_back({(float)x0, (float)y0});
            cad.debugView({(x0 + mx) * 0.5f, (y0 + my) * 0.5f}, z * 0.01f * U);
            cad.debugTool(t, cl, {(float)mx, (float)my});
            if (shotMode.find("_rules") != std::string::npos) cad.debugRulesSheet();
        }
        if (shotMode.rfind("3d", 0) == 0) { view3d.open(&airport); state = State::View3D; }
        if (shotMode.rfind("sim", 0) == 0) {   // operations self-test: no save file is touched
            sim.money = budgetAmount(BUDGET_STANDARD);   // the cash a standard new airport has left
            view3d.open(&airport, &sim, "");
            view3d.debugSim(shotMode);
            state = State::View3D;
        }
        if (shotMode == "3dstand") view3d.debugView({-5, 415}, -0.7f, 0.30f, 85);       // a jetway stand
        if (shotMode == "3djet") view3d.debugView({-10, 430}, -1.1f, 0.30f, 36);          // the bridge, close
        if (shotMode == "3dplane") view3d.debugView({100, 405}, 0.9f, 0.16f, 46);        // an aircraft, close
        if (shotMode == "3dcut") view3d.debugView({0, 560}, 0.5f, 0.75f, 95, 1);         // check-in hall, cut open
        if (shotMode == "3dgate") view3d.debugView({0, 458}, 0.4f, 0.6f, 42, 1);         // gate lounge, cut open
        if (shotMode == "3dtower") view3d.debugView({-748, 418}, 2.2f, 0.18f, 150);       // the ATC tower
        if (shotMode == "3dterm") view3d.debugView({0, 620}, 3.4f, 0.22f, 150);          // landside facade
    }

    bool quit = false;
    int frameNo = 0;
    while (!quit && !WindowShouldClose()) {
        BeginDrawing();
        uiNewFrame();
        mobileFrame();
        tui::newFrame();   // (after the touch layer: the big buttons see this frame's finger)
#ifdef __ANDROID__
        {   // Android may close an app in the background without asking: save when it leaves the screen
            static bool wasFocused = true;
            bool focused = IsWindowFocused();
            if (wasFocused && !focused) {
                if (session && cad.dirty && airport.save(savePath)) cad.dirty = false;
                sim.saveState();
            }
            wasFocused = focused;
        }
#endif
        player.beforeFrame(state == State::Menu ? 0 : state == State::Design ? 1 : 2, cad, view3d, sim, airport);
        if (shot && shotMode.rfind("ac", 0) == 0) {
            drawAircraftGallery(shotMode);
            if (++frameNo == 6) {
                Image img = grabScreen();
                ExportImage(img, shotFile.c_str());
                UnloadImage(img);
                quit = true;
            }
            EndDrawing();
            continue;
        }
        switch (state) {
            case State::Menu: {
                ClearBackground(BLACK);
                // the saved airport, or else what was autosaved when the design map was left
                bool canLoad = std::filesystem::exists(savePath, ec) || std::filesystem::exists(savesDir + "/autosave.apt", ec);
                switch (menu.frame(session, canLoad)) {
                    case MenuAction::Resume: state = State::Design; break;
                    case MenuAction::New:
                        airport = Airport();
                        startDesign();
                        sim.newGame(budgetAmount(menu.budget), menu.budget == BUDGET_SANDBOX);
                        break;
                    case MenuAction::Tutorial:
                        airport = Airport();
                        airport.name = "MY_FIRST_AIRPORT";
                        startDesign();
                        sim.newGame(budgetAmount(BUDGET_STANDARD), false);
                        cad.startTutorial();
                        break;
                    case MenuAction::Tutorial2:
                        airport = Airport();
                        airport.name = "FULL_AIRPORT";
                        startDesign();
                        sim.newGame(budgetAmount(BUDGET_STANDARD), false);
                        cad.startTutorial(2);
                        break;
                    case MenuAction::Load:
                        if (airport.load(savePath) || airport.load(savesDir + "/autosave.apt")) startDesign();
                        break;
                    case MenuAction::Demo:   // a ready-made airport: built and paid for, the standard budget left
                        airport = Airport::demo();
                        startDesign();
                        sim.newGame(budgetAmount(BUDGET_STANDARD), false);
                        sim.paidValue = airportCost(airport).total();
                        break;
                    case MenuAction::Quit: quit = true; break;
                    default: break;
                }
                break;
            }
            case State::Design: {
                switch (cad.frame()) {
                    case CadEditor::Result::Menu:
                        if (cad.dirty) airport.save(savesDir + "/autosave.apt");
                        refreshMenuScene();
                        state = State::Menu;
                        break;
                    case CadEditor::Result::View3D:
                        if (cad.reloaded) { sim.forget(); sim.paidValue = -1; cad.reloaded = false; }   // a loaded airport counts as paid for
                        view3d.open(&airport, &sim, savePath);
                        if (cad.tutWants3D()) {   // tutorial 2 goes on in the 3D view: contracts until every stand is used
                            cad.endTutorial();
                            view3d.startTutorial();
                        }
                        state = State::View3D;
                        break;
                    default: break;
                }
                break;
            }
            case State::View3D: {
                ClearBackground(BLACK);
                if (view3d.frame()) { sim.saveState(); state = State::Design; }   // the books and settings are kept
                break;
            }
        }
        player.afterFrame(state == State::Menu ? 0 : state == State::Design ? 1 : 2);
        if (player.finished()) quit = true;
        mobileDraw();
        if (shot && ++frameNo == 40) {
            Image img = grabScreen();
            ExportImage(img, shotFile.c_str());
            UnloadImage(img);
            quit = true;
        }
        EndDrawing();
    }

#ifdef __ANDROID__
    if (session && cad.dirty) airport.save(savePath);   // a phone has no "save before you quit" habit
#else
    if (session && cad.dirty && !shot) airport.save(savesDir + "/autosave.apt");
#endif
    if (!shot) sim.saveState();
    unloadAircraftModels();
    r3dUnload();
    CloseWindow();
    if (demo) {
        printf("%s", player.report.c_str());
        return player.exitCode();
    }
    return 0;
}
