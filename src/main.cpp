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
#include <filesystem>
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
    std::string shotMode, shotFile;
    for (int i = 1; i + 2 < argc + 0; i++)
        if (std::string(argv[i]) == "--shot") { shotMode = argv[i + 1]; shotFile = argv[i + 2]; }
    bool shot = !shotMode.empty();

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1600, 900, "AERODROME - Airport Design & Management");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    SetWindowMinSize(1000, 640);
    U = GetWindowScaleDPI().x >= 1.4f ? 2 : 1;
    if (shot) SetWindowSize(1600 * U, 900 * U);
    else MaximizeWindow();
    rlDisableBackfaceCulling();

    std::string savesDir = std::string(GetApplicationDirectory()) + "saves";
    std::error_code ec;
    std::filesystem::create_directories(savesDir, ec);
    std::string savePath = savesDir + "/airport.apt";

    Airport airport;
    bool session = false;
    MainMenu menu;
    CadEditor cad;
    View3D view3d;
    Sim sim;   // airport operations: runs while the 3D view is open
    State state = State::Menu;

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
        airport = Airport::demo();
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
        switch (state) {
            case State::Menu: {
                ClearBackground(BLACK);
                bool canLoad = std::filesystem::exists(savePath, ec);
                switch (menu.frame(session, canLoad)) {
                    case MenuAction::Resume: state = State::Design; break;
                    case MenuAction::New: airport = Airport(); startDesign(); break;
                    case MenuAction::Tutorial:
                        airport = Airport();
                        airport.name = "MY_FIRST_AIRPORT";
                        startDesign();
                        cad.startTutorial();
                        break;
                    case MenuAction::Load:
                        if (airport.load(savePath)) startDesign();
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
        if (shot && ++frameNo == 40) {
            rlDrawRenderBatchActive();
            Image img = LoadImageFromScreen();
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
    return 0;
}
