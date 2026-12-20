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
#include "gfx.h"
#include "ui.h"
#include "mobile.h"
#include "savegame.h"
#include "savemenu.h"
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

enum class State { Menu, Design, View3D, Saves };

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

// --shot gfx <file.png>: every icon and logo, and some photographs.
static void drawGfxSheet() {
    using namespace gfx;
    ClearBackground(kPage);
    begin({-1, -1});
    for (int i = 1; i < (int)Ico::Count; i++) {
        float x = (20 + ((i - 1) % 18) * 62) * U, y = (16 + ((i - 1) / 18) * 62) * U;
        box({x, y, 52 * U, 52 * U}, 8, kCard);
        icon((Ico)i, x + 6 * U, y + 6 * U, 28, kText);
        icon((Ico)i, x + 36 * U, y + 34 * U, 14, kBlue);
    }
    for (int a = -1; a < kAirlineCount; a++) {
        float x = (20 + ((a + 1) % 17) * 66) * U, y = (275 + ((a + 1) / 17) * 72) * U;
        logo(a, x, y, 44);
        text(a < 0 ? "Private" : cut(title(Sim::airline(a).name), 62 * U, 9), x, y + 48 * U, 9, kDim);
    }
    const char* ids[] = {"A320", "B77W", "AT72", "A388", "C25B"};
    for (int i = 0; i < 5; i++) planePicture(aircraftById(ids[i]), i * 9, {(20 + i * 230) * U, 500 * U, 216 * U, 122 * U});
    for (int i = 0; i < V_KINDS; i++) vehiclePicture(i, {(20 + i * 230) * U, 636 * U, 216 * U, 122 * U});
    text(say("YOUR FEES ARE TOO HIGH FOR BLUEWING: IT PAYS UP TO 130 % OF THE LIST PRICES. CODE C NEEDS 15 M ALL THE WAY TO STAND D10 (TO NEW YORK, 5500 KM, FLIGHT BW104)"), 20 * U, 780 * U, 14, kText);
    button({20 * U, 810 * U, 110 * U, 28 * U}, "Sign", Ico::Check, Good);
    button({140 * U, 810 * U, 110 * U, 28 * U}, "Finance", Ico::Coins, Primary);
    button({260 * U, 810 * U, 110 * U, 28 * U}, "Cancel", Ico::Cross, Danger);
    button({380 * U, 810 * U, 110 * U, 28 * U}, "Plain", Ico::Gear, Plain);
    button({500 * U, 810 * U, 110 * U, 28 * U}, "Locked", Ico::Lock, Off);
    toggle({630 * U, 810 * U, 200 * U, 28 * U}, "Automatic", true);
    tile({850 * U, 800 * U, 190 * U, 52 * U}, Ico::Coins, kYellow, "1.24 M", "Cash");
    end();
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
    double bench = 0;      // --bench 20 (with --shot simpage_..): runs that long at the saved speed and says how the frames went
    int benchSpeed = 4;
    float uiScale = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--shot" && i + 2 < argc) { shotMode = argv[i + 1]; shotFile = argv[i + 2]; }
        if (a == "--bench" && i + 2 < argc) { bench = atof(argv[i + 1]); benchSpeed = atoi(argv[i + 2]); }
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
    // The screen's own rhythm paces the game (VSYNC). A timer of exactly 60 beside it made every third picture
    // miss its turn; this one only keeps a driver without VSYNC from running wild.
    {
        int hz = GetMonitorRefreshRate(GetCurrentMonitor());
        SetTargetFPS((hz >= 30 && hz <= 400 ? hz : 60) * 3 / 2);
    }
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
    const std::string autoFile = savesDir + "/autosave.h5";
    if (demo)
        for (auto& e : std::filesystem::directory_iterator(savesDir, ec)) if (e.is_regular_file()) std::filesystem::remove(e.path(), ec);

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

    // ---- the game that is running, and its file (savegame.h)
    std::string slotFile, slotTitle;       // where it was saved last ("" = never)
    double savedClock = -1, autosaveAt = 0;
    SaveMenu saves;
    State savesFrom = State::Menu;         // where the list of saved games was opened
    State resumeTo = State::Design;        // the screen that was left for the main menu
    auto unsaved = [&]() { return session && (cad.dirty || fabs(sim.now - savedClock) > 60); };
    auto picture = [&]() { return gfx::airportPicture(airport, sim.ap == &airport ? &sim : nullptr, 400, 225); };
    auto saveTo = [&](const std::string& file, const std::string& title) -> std::string {
        std::string err = saveGame(file, title, airport, sim, picture(), 400, 225, file == autoFile);
        if (err.empty() && file != autoFile) {
            slotFile = file;
            slotTitle = title;
            cad.dirty = false;
            savedClock = sim.now;
        }
        return err;
    };
    auto autosave = [&]() {   // beside the player's own files, and only when there is something to lose
        autosaveAt = GetTime();
        if (shot || !session || airport.empty() || !unsaved()) return;
        std::string err = saveTo(autoFile, slotTitle.empty() ? airport.name : slotTitle);
        if (!err.empty()) TraceLog(LOG_WARNING, "autosave: %s", err.c_str());
    };
    auto refreshMenuScene = [&]() {
        menu.last = SaveInfo();
        for (auto& i : listSaves(savesDir)) if (i.problem.empty()) { menu.last = i; break; }
        gfx::forgetFilePictures();
        Airport s;
        if (session && !airport.empty()) s = airport;
        else if (menu.last.file.empty() || !loadDesign(menu.last.file, s) || s.empty()) s = Airport::demo();
        menu.setScene(s);
    };
    // the screens of a game whose airport and operations are in place
    auto startDesign = [&]() {
        cad.setSim(&sim);
        cad.open(&airport);
        session = true;
        state = State::Design;
        savedClock = sim.now;
        autosaveAt = GetTime();
    };
    // a new game: its operations start from nothing
    auto startNew = [&](const Airport& a, int budget, const std::string& title) {
        autosave();   // (what was running before)
        airport = a;
        sim = Sim();
        sim.detachSave();
        sim.newGame(budgetAmount(budget), budget == BUDGET_SANDBOX);
        slotFile.clear();
        slotTitle = title;
        startDesign();
    };
    auto load = [&](const std::string& file, const std::string& title) -> std::string {
        std::string err = loadGame(file, airport, sim);
        if (!err.empty()) return err;
        const bool own = file != autoFile && file.size() > 3 && file.compare(file.size() - 3, 3, ".h5") == 0;
        slotFile = own ? file : "";   // (an autosave, or an old file, is saved under a name of its own next)
        slotTitle = title;
        startDesign();
        if (sim.opened || !sim.flights.empty()) {   // an airport that runs is shown running
            view3d.open(&airport, &sim);
            state = State::View3D;
        }
        return "";
    };
    auto openSaves = [&](bool saving) {
        autosave();
        savesFrom = state;
        saves.open(saving, savesDir, slotTitle.empty() ? (airport.name == "UNTITLED" ? "My airport" : airport.name) : slotTitle, session);
        state = State::Saves;
    };
    // Ctrl+S, and the disk in the bar: into its file at once; the first time the player gives it a name
    auto quickSave = [&]() {
        if (slotFile.empty()) { openSaves(true); return; }
        std::string err = saveTo(slotFile, slotTitle);
        std::string s = err.empty() ? "SAVED: " + slotTitle : "NOT SAVED: " + err;
        if (state == State::Design) cad.say1(s);
        else sim.tell(err.empty() ? NW_GOOD : NW_BAD, s);
    };
    refreshMenuScene();

    if (shot) {
        bool game = loadFile.size() > 3 && loadFile.compare(loadFile.size() - 3, 3, ".h5") == 0;   // a whole saved game, as it stands
        if (game) {
            std::string err = loadGame(loadFile, airport, sim);
            if (!err.empty()) { fprintf(stderr, "%s: %s\n", loadFile.c_str(), err.c_str()); CloseWindow(); return 2; }
        } else if (loadFile.empty() || !airport.load(loadFile)) airport = Airport::demo();
        if (shotMode != "menu" && shotMode != "menugame" && shotMode != "gfx" && shotMode.rfind("ac", 0) != 0) startDesign();
        if (shotMode == "saves") { saves.open(false, loadFile.empty() ? savesDir : std::filesystem::path(loadFile).parent_path().string(), "My airport", true); state = State::Saves; }
        if (shotMode == "savesnew") { saves.open(true, loadFile.empty() ? savesDir : std::filesystem::path(loadFile).parent_path().string(), "My airport", true); state = State::Saves; }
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
            if (!game) { sim.detachSave(); sim.money = budgetAmount(BUDGET_STANDARD); }   // the cash a standard new airport has left
            view3d.open(&airport, &sim);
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
            if (wasFocused && !focused) autosave();
            wasFocused = focused;
        }
#endif
        if (session && GetTime() - autosaveAt > 300) autosave();   // every five minutes
        player.beforeFrame(state == State::Menu || state == State::Saves ? 0 : state == State::Design ? 1 : 2, cad, view3d, sim, airport);
        gfx::makePictures();
        if (shot && shotMode == "gfx") {
            drawGfxSheet();
            if (++frameNo == 20) {
                Image img = grabScreen();
                ExportImage(img, shotFile.c_str());
                UnloadImage(img);
                quit = true;
            }
            EndDrawing();
            continue;
        }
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
                MenuAction act_ = menu.frame(session, !menu.last.file.empty());
                switch (act_) {
                    case MenuAction::Resume: state = resumeTo; break;
                    case MenuAction::Continue:
                        if (std::string err = load(menu.last.file, menu.last.title); !err.empty()) { openSaves(false); saves.error = "It cannot be loaded: " + err; }
                        break;
                    case MenuAction::Load: openSaves(false); break;
                    case MenuAction::Save: openSaves(true); break;
                    case MenuAction::New: startNew(Airport(), menu.budget, ""); break;
                    case MenuAction::Tutorial:
                    case MenuAction::Tutorial2: {
                        bool two = act_ == MenuAction::Tutorial2;
                        Airport a;
                        a.name = two ? "FULL_AIRPORT" : "MY_FIRST_AIRPORT";
                        startNew(a, BUDGET_STANDARD, two ? "Full airport" : "My first airport");
                        // saved with one key, as the tutorial says: under a name that is still free
                        std::string t = slotTitle;
                        for (int i = 2; std::filesystem::exists(saveFileFor(savesDir, t), ec); i++) t = slotTitle + " " + std::to_string(i);
                        slotTitle = t;
                        slotFile = saveFileFor(savesDir, t);
                        cad.startTutorial(two ? 2 : 1);
                        break;
                    }
                    case MenuAction::Demo:   // a ready-made airport: built and paid for, the standard budget left
                        startNew(Airport::demo(), BUDGET_STANDARD, "Demo airport");
                        sim.paidValue = airportCost(airport).total();
                        break;
                    case MenuAction::Quit: quit = true; break;
                    default: break;
                }
                break;
            }
            case State::Design: {
                CadEditor::Result r = cad.frame();
                switch (r) {
                    case CadEditor::Result::Menu:
                        autosave();
                        refreshMenuScene();
                        resumeTo = state;
                        state = State::Menu;
                        break;
                    case CadEditor::Result::Save: quickSave(); break;
                    case CadEditor::Result::Load: openSaves(false); break;
                    case CadEditor::Result::View3D:
                    case CadEditor::Result::Operations:
                    case CadEditor::Result::Finance:
                    case CadEditor::Result::Staff:
                        view3d.open(&airport, &sim);
                        if (cad.tutWants3D()) {   // tutorial 2 goes on in the 3D view: contracts until every stand is used
                            cad.endTutorial();
                            view3d.startTutorial();
                        }
                        if (r != CadEditor::Result::View3D) view3d.showOffice(r == CadEditor::Result::Operations ? 1 : r == CadEditor::Result::Finance ? 2 : 3);
                        state = State::View3D;
                        break;
                    default: break;
                }
                break;
            }
            case State::View3D: {
                ClearBackground(BLACK);
                view3d.unsaved = unsaved();
                switch (view3d.frame()) {
                    case Nav::Design:
                        state = State::Design;
                        if (view3d.wantLinkStands()) cad.joinStands();
                        break;
                    case Nav::Menu:
                        autosave();
                        refreshMenuScene();
                        resumeTo = state;
                        state = State::Menu;
                        break;
                    case Nav::Save: quickSave(); break;
                    case Nav::Load: openSaves(false); break;
                    default: break;
                }
                break;
            }
            case State::Saves: {
                switch (saves.frame()) {
                    case SaveMenu::Back:
                        state = savesFrom;
                        if (state == State::Menu) refreshMenuScene();
                        break;
                    case SaveMenu::Load: {
                        std::string err = load(saves.file, saves.title);
                        if (!err.empty()) saves.error = "It cannot be loaded: " + err;
                        break;
                    }
                    case SaveMenu::Save: {
                        std::string err = saveTo(saves.file, saves.title);
                        if (!err.empty()) { saves.error = "It was not saved: " + err; break; }
                        state = savesFrom;
                        if (state == State::Menu) refreshMenuScene();
                        else if (state == State::Design) cad.say1("SAVED: " + saves.title);
                        else sim.tell(NW_GOOD, "SAVED: " + saves.title);
                        break;
                    }
                    default: break;
                }
                break;
            }
        }
        player.afterFrame(state == State::Menu || state == State::Saves ? 0 : state == State::Design ? 1 : 2);
        if (player.finished()) quit = true;
        mobileDraw();
        if (shot && bench > 0) {
            static double t0 = 0, sim0 = 0, worst = 0, last = 0;
            static int frames = 0, slow = 0;
            double t = GetTime();
            if (++frameNo == 60) { if (benchSpeed >= 10) { ClearWindowState(FLAG_VSYNC_HINT); SetTargetFPS(0); benchSpeed -= 10; } t0 = last = t; sim.paused = false; sim.speedIdx = benchSpeed; sim0 = sim.now; }
            if (frameNo > 60) {
                frames++;
                worst = std::max(worst, t - last);
                slow += t - last > 0.034;
                last = t;
                if (t - t0 > bench) {
                    printf("%s speed x%d: %.1f frames a second, worst %.0f ms, %d of %d slower than 34 ms, really x%.0f\n", shotMode.c_str(), (int)sim.speed(), frames / (t - t0), worst * 1000, slow, frames, (sim.now - sim0) / (t - t0));
                    fflush(stdout);
                    quit = true;
                }
            }
        } else if (shot && ++frameNo == 40) {
            Image img = grabScreen();
            ExportImage(img, shotFile.c_str());
            UnloadImage(img);
            quit = true;
        }
        EndDrawing();
    }

    autosave();   // who closes the window loses nothing: CONTINUE in the main menu
    gfx::unload();
    unloadAircraftModels();
    r3dUnload();
    CloseWindow();
    if (demo) {
        printf("%s", player.report.c_str());
        return player.exitCode();
    }
    return 0;
}
