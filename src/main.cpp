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
#include "demo.h"
#include "ui.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int U = 1;

// Ask hybrid-graphics laptops for the discrete GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

enum class State { Menu, Design, View3D };

int main(int argc, char** argv) {
    // Self-test:  Aerodrome.exe --shot <menu|cad|cadsel|3d|3dstand|3djet|3dplane|3dcut|3dgate|3dterm> <file.png>
    // Operations: --shot <simapron|simwide|simfinal|simland|simtaxi|simpush|simtakeoff|simqueue|simstairs|simboard|simturn|simbus|simcut|simbag|simflights|simops1|simops2|simops3> <file.png>
    // How to play, played by the game itself (demo.cpp): TUTORIAL 2 click by click.
    //   --video <file.mp4>     record it (needs ffmpeg on the PATH)
    //   --autoplay test        as fast as it goes, then check the airport it built (exit code 1 = failed)
    //   --autoplay watch       at the pace of the video, without recording
    std::string shotMode, shotFile, videoFile, autoplay, loadFile;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--shot" && i + 2 < argc) { shotMode = argv[i + 1]; shotFile = argv[i + 2]; }
        if (a == "--video" && i + 1 < argc) videoFile = argv[i + 1];
        if (a == "--autoplay" && i + 1 < argc) autoplay = argv[i + 1];
        if (a == "--load" && i + 1 < argc) loadFile = argv[i + 1];   // --shot of a saved airport instead of the demo
    }
    bool shot = !shotMode.empty();
    DemoPlayer::Mode demoMode = !videoFile.empty() ? DemoPlayer::Video : autoplay == "test" ? DemoPlayer::Test
                              : autoplay.empty() ? DemoPlayer::Off : DemoPlayer::Watch;
    bool demo = demoMode != DemoPlayer::Off;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | (demoMode == DemoPlayer::Test ? FLAG_WINDOW_HIDDEN : 0));
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1600, 900, "AERODROME - Airport Design & Management");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    SetWindowMinSize(1000, 640);
    U = GetWindowScaleDPI().x >= 1.4f ? 2 : 1;
    if (shot || demo) SetWindowSize(1600 * U, 900 * U);
    else MaximizeWindow();
    if (demoMode == DemoPlayer::Video) SetTargetFPS(30);   // one game frame = one video frame, in real time
    rlDisableBackfaceCulling();

    // the demo keeps its airport apart from the player's: demo_saves, emptied first, with no contract
    // signed yet (the tutorial signs them)
    std::string savesDir = std::string(GetApplicationDirectory()) + (demo ? "demo_saves" : "saves");
    std::error_code ec;
    std::filesystem::create_directories(savesDir, ec);
    std::string savePath = savesDir + "/airport.apt";
    if (demo) {
        std::filesystem::remove(savePath, ec);
        std::filesystem::remove(savesDir + "/autosave.apt", ec);
        std::ofstream(savePath + ".ops") << "OPS 2\nSTARTER 1\n";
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
        cad.open(&airport, savePath);
        session = true;
        state = State::Design;
    };
    refreshMenuScene();

    if (shot) {
        if (loadFile.empty() || !airport.load(loadFile)) airport = Airport::demo();
        if (shotMode != "menu") startDesign();
        if (shotMode == "cadsel") { cad.debugView({0, 330}, 1.15f * U); cad.debugSelect(EntType::TaxiPath, 2); }
        if (shotMode.rfind("cadt_", 0) == 0) {   // terminal interior: cadt_<floor>_<x>_<y>_<px per m x100>_<select>
            int fl = 0, x = 0, y = 500, z = 300, se = -1;
            sscanf(shotMode.c_str(), "cadt_%d_%d_%d_%d_%d", &fl, &x, &y, &z, &se);
            cad.debugTerminal(fl, {(float)x, (float)y}, z * 0.01f * U, se);
        }
        if (shotMode.rfind("3d", 0) == 0) { view3d.open(&airport); state = State::View3D; }
        if (shotMode.rfind("sim", 0) == 0) {   // operations self-test: no save file is touched
            view3d.open(&airport, &sim, "");
            view3d.debugSim(shotMode);
            state = State::View3D;
        }
        if (shotMode == "3dstand") view3d.debugView({-5, 415}, -0.7f, 0.30f, 85);       // a jetway stand
        if (shotMode == "3djet") view3d.debugView({-10, 430}, -1.1f, 0.30f, 36);          // the bridge, close
        if (shotMode == "3dplane") view3d.debugView({100, 405}, 0.9f, 0.16f, 46);        // an aircraft, close
        if (shotMode == "3dcut") view3d.debugView({0, 560}, 0.5f, 0.75f, 95, 1);         // check-in hall, cut open
        if (shotMode == "3dgate") view3d.debugView({0, 458}, 0.4f, 0.6f, 42, 1);         // gate lounge, cut open
        if (shotMode == "3dterm") view3d.debugView({0, 620}, 3.4f, 0.22f, 150);          // landside facade
    }

    bool quit = false;
    int frameNo = 0;
    while (!quit && !WindowShouldClose()) {
        BeginDrawing();
        uiNewFrame();
        player.beforeFrame(state == State::Menu ? 0 : state == State::Design ? 1 : 2, cad, view3d, sim, airport);
        switch (state) {
            case State::Menu: {
                ClearBackground(BLACK);
                // the saved airport, or else what was autosaved when the design map was left
                bool canLoad = std::filesystem::exists(savePath, ec) || std::filesystem::exists(savesDir + "/autosave.apt", ec);
                switch (menu.frame(session, canLoad)) {
                    case MenuAction::Resume: state = State::Design; break;
                    case MenuAction::New: airport = Airport(); startDesign(); break;
                    case MenuAction::Tutorial:
                        airport = Airport();
                        airport.name = "MY_FIRST_AIRPORT";
                        startDesign();
                        cad.startTutorial();
                        break;
                    case MenuAction::Tutorial2:
                        airport = Airport();
                        airport.name = "FULL_AIRPORT";
                        startDesign();
                        cad.startTutorial(2);
                        break;
                    case MenuAction::Load:
                        if (airport.load(savePath) || airport.load(savesDir + "/autosave.apt")) startDesign();
                        break;
                    case MenuAction::Demo: airport = Airport::demo(); startDesign(); break;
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
        if (shot && ++frameNo == 40) {
            Image img = grabScreen();
            ExportImage(img, shotFile.c_str());
            UnloadImage(img);
            quit = true;
        }
        EndDrawing();
    }

    if (session && cad.dirty && !shot) airport.save(savesDir + "/autosave.apt");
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
