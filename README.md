# AERODROME

An airport management game in C++ with raylib: design the airport free-form on a CAD-style 2D map,
fit out the terminal floor by floor, then watch and run live operations in 3D.
(AERODROME is a working title.)

## Setup on a new computer

Needs Windows 10 or 11 (64 bit) and internet access for the first step. Nothing is installed
system-wide; everything lands inside this folder.

```
setup.bat          downloads the compiler and raylib (about 80 MB, once)
build.bat          builds bin\Aerodrome.exe
bin\Aerodrome.exe  starts the game
```

`setup.bat` reads `requirements.txt`, downloads each package, checks its SHA-256 and unpacks it:

| Package   | Version | Goes to           | What it is                                  |
|-----------|---------|-------------------|---------------------------------------------|
| raylib    | 5.5     | `external\raylib` | graphics library (win64 MinGW build)        |
| w64devkit | 1.23.0  | `tools\w64devkit` | portable g++ 14.1 and gdb, no install needed |

Running it again is safe: what is already there is kept. `setup.bat -Force` downloads again.
To move to another version, change the version and checksum in `requirements.txt`.

## Building

| Command           | Result                     | Notes                                           |
|-------------------|----------------------------|-------------------------------------------------|
| `build.bat`       | `bin\Aerodrome.exe`        | optimised, no console window                    |
| `build_debug.bat` | `bin\Aerodrome_debug.exe`  | debug symbols, console window, for the debugger |

Both compile every `src\*.cpp`, so a new source file needs no change to any build file.

`build_debug.bat` uses MSYS2 UCRT64 when it is installed in `C:\msys64` (newer g++, and a gdb
that shows the contents of `std::vector` and `std::string`), otherwise the downloaded w64devkit.
MSYS2 is optional: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb`.

## Visual Studio Code

Open the folder and accept the recommended "C/C++" extension.

- **Ctrl+Shift+B** builds the debug version.
- **F5** builds and starts it under gdb. Choose the configuration once in *Run and Debug*:
  "Debug Aerodrome (MSYS2 gdb)" or "Debug Aerodrome (bundled gdb, no MSYS2 needed)".
- *Terminal > Run Task* also offers the release build and the setup.

## Tests

```
test.bat              builds bin\tests.exe and runs every test (about 20 s)
test.bat nav_         only the tests whose name contains nav_
test.bat --tutorial   the tests, then the game plays TUTORIAL 2 by itself and checks the result
bin\tests.exe --diag bin\saves\autosave.apt   what the walking grid finds in a saved airport, with the advice
```

`tests\Makefile` compiles every `src\*.cpp` (except `main.cpp`) and `tests\*.cpp` into `build\obj`,
so only what changed is compiled again. The tests build airports in code through the same functions
the editor calls (`placeItem`, `linkStandToGate`, the floor-link rules in `airport.h`):

| File                         | What it checks                                                           |
|------------------------------|--------------------------------------------------------------------------|
| `tests\test_floorlinks.cpp`  | stairs, escalators and lifts: which ends join which floors, LINKFLOORS   |
| `tests\test_nav.cpp`         | who gets where; the advice for a missing lane, exit, door, passport booth; escalators between secured, free and international zones of two floors |
| `tests\test_airport.cpp`     | saving and loading, the placing and linking rules                        |
| `tests\test_usersave.cpp`    | a saved two-floor terminal whose floors were never joined (`tests\data`) |
| `tests\test_tut2.cpp`        | the airport of TUTORIAL 2: no problem, every stand used, nobody trapped or left behind |
| `tests\test_stands.cpp`      | stand sizes, where the aircraft stops, bridges to two floors             |
| `tests\test_ground.cpp`      | aircraft never overlap (also wide-bodies), vehicles keep clear, drive on aprons and roads only |
| `tests\test_sim.cpp`         | the operations on the demo airport                                       |

`bin\Aerodrome_test.exe --autoplay test` plays TUTORIAL 2 with injected mouse clicks and keys,
through the same code as a player's clicks, then checks the airport and runs it for four hours
(exit code 1 when anything is wrong). The demo modes use `bin\demo_saves`, never `bin\saves`.

## How-to-play video

```
bin\Aerodrome_test.exe --video how_to_play.mp4
```

records TUTORIAL 2 being played: the mouse pointer, every click, every key, from the empty map to a
full airport in operation (about four and a half minutes). It needs `ffmpeg` on the PATH.
`--autoplay watch` shows the same without recording.

## Floors, stairs and the advice

A stair, escalator or lift has one end on each floor, at the same spot (within 10 m). Placing one
adds its other end on the next floor; moving, turning or erasing one end does the same to the others.
`LINKFLOORS` gives every end that joins nothing its partner (airports saved before this needed it).
When passengers cannot get somewhere, the terminal editor marks it with `!` and says why and, after
`DO THIS:`, what to build; the 3D view shows the same for stuck passengers.

## On the ground

- **Aircraft** keep their distance on the taxi paths and wait short of a junction by more than half
  the crossing aircraft's wingspan. If two ever overlap, the 3D view says so on the `GROUND:` line.
- **Vehicles** drive on aprons, in their vehicle parks and on service roads only - never over grass,
  a runway, a building or a stand other than the one they work at. They wait for the vehicle in front
  and take another way round one that stands still; buses calling at one ground gate get stops of
  their own; vehicles leave their bay forwards and back into it. The design guide checks that every
  stand is reached from the vehicle parks (`DO THIS: DRAW A SERVICE ROAD ...`). Without a vehicle park
  a stand keeps its own equipment in its front corners, clear of the aircraft that fit it.
- **Stands**: CODE A-F sets the standard size; WIDTH and LENGTH (or the grips) set any size. The
  front edge stays where it is and the aircraft stops with its nose at the front, so a jetway still
  reaches a short aircraft on a long stand. FITS UP TO shows the biggest type that fits.
- **A bridge to two floors**: link a stand to jetway gates on two floors (JETWAY tool on each). Select
  the stand to choose what the gates are for: ARRIVALS / DEPARTURES (either way round) or DOMESTIC /
  INTERNATIONAL - one gate in an international zone and one outside it, and the stand takes both
  kinds of flight.

## Screenshots without playing

```
bin\Aerodrome_debug.exe --shot <mode> <file.png>
```

renders one situation and saves a picture (`--load <file.apt>` first: of a saved airport instead of
the demo), for example `menu`, `cad`, `3d`, `simapron`,
`simcoo1` (operations office), `simcfo1` (finance), `simhr` (staff). The modes are listed in
`src\main.cpp` and in `View3D::debugSim` (`src\view3d_ui.cpp`).

## Folders

| Folder      | In git | Contents                                                        |
|-------------|--------|-----------------------------------------------------------------|
| `src\`      | yes    | the game                                                        |
| `.vscode\`  | yes    | build tasks and debugger settings                               |
| `bin\`      | no     | built programs, `bin\saves\` (your airports), shader error log  |
| `build\`    | no     | test objects (`tests\Makefile`)                                 |
| `tests\`    | yes    | the tests, `tests\data\` saved airports they use                 |
| `external\` | no     | raylib, downloaded by `setup.bat`                               |
| `tools\`    | no     | compiler, downloaded by `setup.bat`                             |

Saved airports live in `bin\saves\` and are not part of the repository: copy that folder to
take them to another computer.
