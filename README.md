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

## Android (phones and tablets)

| Command                          | Result               | Notes                                               |
|----------------------------------|----------------------|-----------------------------------------------------|
| `bash android/setup_android.sh`  | `tools\android\...`  | once: NDK, SDK build tools, JDK, raylib source, font |
| `bash android/build_android.sh`  | `bin\Aerodrome.apk`  | 64/32-bit ARM + x86_64, signed, about 1 minute      |

Run both from Git Bash. `ABIS=x86_64 bash android/build_android.sh` builds only the emulator one.
The APK is signed with `tools\android\aerodrome.keystore`, made on the first build: keep that file,
because Android installs an update over the old app only when the key is the same.

Install: copy the APK to the device, open it and allow "install unknown apps" (or `adb install -r`).
Android 7.0 or newer with OpenGL ES 3; the game runs in landscape.

On a phone the game has its own screens, made of big finger-sized buttons (`src/touchui.*`, sized in
millimetres of the screen; BUTTONS - / + on the main menu, BUTTON SIZE in OPTIONS):

- **Main menu**: big tiles (resume, tutorials, new, load, demo).
- **Design map** (`src/cad_touch.cpp`): a top bar (MENU, TOOLS, FLOOR, UNDO, REDO, FIT, 3D, SAVE,
  KEYS, OPTIONS, HELP), a bottom bar with the buttons of what one is doing, and sheets that slide in at
  the right (tools, info, options, objects, help). Things go where the **cross** in the middle of the map
  is: drag the map with one finger, pinch to zoom, a tap slides the tapped spot under the cross, PLACE
  puts the point there. With SELECT a tap picks what is under the finger (again on the same spot = the
  next thing there); MOVE and POINTS carry the thing or one of its corners with the map, `<` `>` go from
  point to point, OK keeps it, CANCEL puts it back. Typing (names, sizes) uses a big keyboard with an
  edit bar and OK.
- **3D view and offices** (`src/view3d_touch.cpp`): a bar of big buttons; an office page is drawn
  large and moved about with one finger.
- The **Back** key closes the keyboard, a sheet or a move, else goes back. Saves go to the app's own
  folder; leaving the app saves the airport.

Under it, the touch layer (`src/mobile.cpp`, compiled with `AERO_MOBILE`) turns fingers into the mouse
and keys the game reads (the macros of `src/mobile_input.h`): a tap = a click, a drag on a list noted
with `uiScrollArea` scrolls it, a drag on a map noted with `uiCanvas(r, true)` pans it (middle button),
two fingers pan and pinch (wheel). Taps quicker than a frame are caught from Android's input queue.
`tui::button` takes a tap only when nothing drawn after it covers the spot, and the map takes no tap
where a control was drawn (`tui::over`).

Desktop test of the phone screens: compile with `-DAERO_MOBILE -include src/mobile_input.h` and run
with `--size 2000x923`; the mouse acts as one finger.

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
| `tests\test_pier.cpp`        | a player's two-pier airport: two pushbacks onto one junction never lock; AUTOGATES rebuilds its 46 two-floor bridges and names the gates; GATEKITS: more desks for bigger stands, every agent a line, a second run adds nothing |
| `tests\test_edit.cpp`        | an edit during play keeps the aircraft, vehicles and passengers; a moved stand keeps its aircraft |
| `tests\test_walkway.cpp`     | passengers take a moving walkway and it saves time; a one-way belt is not walked backwards |
| `tests\test_satellite.cpp`   | a satellite terminal with an airside connector: no door problem, passengers ride over and back and board |
| `tests\test_sim.cpp`         | the operations on the demo airport                                       |
| `tests\test_lane.cpp`        | a player's lane with 16 stands whose lead-ins join 10-60 m apart: nobody waits for other traffic more than a few minutes, nothing locks (`LANEAPT=file.apt` runs a saved airport with its contracts) |
| `tests\test_turns.cpp`       | aircraft turn on arcs while they taxi, never tighter than their code's radius |
| `tests\test_economy.cpp`     | building is paid when the operations start (and a quarter back for what is pulled down), a design the money cannot pay is refused, loans and interest, about ten times the offers from 48 airlines, high fees send airlines away at midnight, GA stands bring private aircraft, one day of the tutorial airport against its price |
| `tests\test_clearance.cpp`   | the room the wings need beside a taxi path, the code a path is planned for, and CODE A-F setting a path's width |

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
`AUTOGATES` (or AUTO LINK + NAME GATES in a floor's properties) links every jetway gate on floor 1
or 2 that has no stand to the stand in front of it - the closest pairs first, one gate per stand and
floor, a gate on each upper floor makes a two-floor bridge - and names every jetway gate after its
stand: `B10`; the second gate of a two-floor bridge `B10A` (arrivals) or `B10I` (international). UNDO
takes it back.
In the 3D cutaway the upper end shows as the opening the stairs or escalator come up through.
While an object is being placed, its outline shows which way it faces: the arrow points to where
passengers queue (or walk through), the staff side is behind. R turns it 90 degrees, Shift+R 15.
A gate desk has 1 or 2 agents (select it: AGENTS); each agent has a line of its own.
`GATEKIT` (select a gate: STANDARD GATE) puts a standard gate in place: desks set by the code of its
biggest stand (C 1, D/E 2, F 3, two agents each), a 12 m queue line per agent and seating behind;
the gate's old desks and lines go. `GATEKITS` (STANDARD GATES (ALL) in a floor's properties) does
every gate on the floor; running it again adds nothing. UNDO takes it back.
`WALKWAY` places a moving walkway: select it for LENGTH (6-300 m) and ONE WAY / BOTH WAYS.
Passengers on it go 1.3 + 0.65 m/s.

## Satellites and several terminals

Draw a second terminal (a satellite) with gates but no entrance, and put a `CONNECTOR` (airside
connector, under ACCESS) in it and one in the main terminal, in the same zone (secured or
international). Passengers check in at the main terminal, ride across (time from the distance:
walk/walkway up to 300 m, a train beyond) and board at the satellite; arriving passengers ride back
to the belts and exits. A gate in a terminal without doors is fine as long as a connector joins it
to one with doors.

## Editing during play

Changing the airport while it runs keeps the operation going: aircraft at a stand stay (moved with
it), aircraft on approach go back to the hold, aircraft taxiing in are towed to their stand,
departing aircraft already pushed back count as gone, vehicles are rebuilt, and passengers are
placed back in their terminal where they were. Only LOAD or a new design start from empty.
When passengers cannot get somewhere, the terminal editor marks it with `!` and says why and, after
`DO THIS:`, what to build; the 3D view shows the same for stuck passengers.

## On the ground

- **Aircraft** keep their distance on the taxi paths and wait short of a junction by more than half
  the crossing aircraft's wingspan. If two ever overlap, the 3D view says so on the `GROUND:` line.
- **Junctions close together** (a lane whose stand lead-ins join it 10-60 m apart): an aircraft
  takes the junctions ahead a block at a time - a junction and every one after it that is too close
  to stop between (its length, room for its tail behind, and the wings of the biggest stand's type
  ahead). It takes the whole block or waits short of it, and never one that another aircraft still
  stands on. A pushback starts only when the junctions it will stand on are free, and holds them
  until it taxies off. So no aircraft stops with its nose or tail in a junction it has not got, and
  two never each hold one the other needs. On such a lane a wide-body has the lane to itself while
  it passes.
- **Vehicles** drive on aprons, in their vehicle parks and on service roads only - never over grass,
  a runway, a building or a stand other than the one they work at. They wait for the vehicle in front
  and take another way round one that stands still; buses calling at one ground gate get stops of
  their own; vehicles leave their bay forwards and back into it. The design guide checks that every
  stand is reached from the vehicle parks (`DO THIS: DRAW A SERVICE ROAD ...`). Without a vehicle park
  a stand keeps its own equipment in its front corners, clear of the aircraft that fit it.
- **Vehicle parks and the fuel depot**: one kind of VEHICLE PARK holds every vehicle (buses, fuel
  trucks, tugs, stair trucks, baggage trains); select one and click FUEL DEPOT to make it the fuel
  farm (`DEPOT` command draws one directly). The COO buys and sells vehicles (COO > 6 FLEET); the CFO
  buys fuel into the depot (CFO > 3 FUEL); fuel trucks fill up there and give each flight what its
  route needs. An apron bus carries 40 passengers.
- **Stands**: CODE A-F sets the standard size (A 20 x 25 m, B 30 x 35, C 45 x 55, D 60 x 75, E 75 x 90,
  F 90 x 90); WIDTH and LENGTH (or the grips) set any size - in 5 m steps (the grips: 1 m with SNAP
  off, or type a figure). The letter a stand shows is the biggest code whose widest aircraft fits it. The
  front edge stays where it is. The aircraft stops with its nose 10 m short of the front edge (5 m
  for one under 25 m long) - less when the stand is shorter than that needs: a type still fits a
  stand 1 m longer than itself. The standard lengths are the longest type of the code + 10 m. NOSE
  ROOM in the stand's properties says how much the biggest type that fits gets; `STANDS+ [m]` (or
  ALL STANDS +10 M LONGER) makes the selected stand, else every stand, m metres (10) longer at the
  tail, where there is apron behind it and no other stand. A jetway still reaches a short aircraft
  on a long stand. FITS UP TO shows the biggest type that fits, and the
  map draws that aircraft to scale inside the stand, with W / L dimension lines when it is selected.
  Stand headings snap square to the nearest terminal edge, to nearby stands, or in steps (5-90 deg,
  STANDANGLE). STAND ROW (or ROW) lays a whole row: two clicks for the line the noses stand on, one
  for the side; as many stands of the chosen code as fit, a typed number sets the gap. A selected
  stand copies itself with +1 LEFT / +1 RIGHT / FILL ROW. Overlapping stands show in red.
- **A bridge to two floors**: link a stand to jetway gates on two floors (JETWAY tool on each). Select
  the stand to choose what the gates are for: ARRIVALS / DEPARTURES (either way round) or DOMESTIC /
  INTERNATIONAL - one gate in an international zone and one outside it, and the stand takes both
  kinds of flight. The bridge docks on the side of the aircraft its gate is on.
- **A remote stand with two ground gates**: link it to a ground gate in the international zone and to
  one outside it; domestic flights board at one, international flights at the other.
- **Aircraft types**: COO > 7 AIRCRAFT lists every type of the airliner catalogue with the stand
  (width x length = wingspan and length plus wingtip room) and runway it needs, and whether it can
  come to this airport.
- **Joining a taxi path in its middle**: while drawing a taxi path, put the cross on another path.
  The line shows where the join can go: SQUARE (a right angle to that path), MIDDLE (the middle of
  the stretch between two junctions), 45 and 30 (a high-speed turn-off angle, on either side).
  `JOIN` (on a phone: the JOIN button in the bottom bar) goes through FREE (the cursor is pulled to
  the nearest of them) and one of them only (the point is put there, wherever the cross is on that line).
- **A taxi path's size code**: a path is as wide as the wheels of the biggest aircraft that may use
  it - code A 7.5 m, B 10.5, C 15, D 18, E 23, F 25. With the TAXIPATH tool in hand, the panel at the
  bottom right shows **WIDTH FOR CODE (CLICK): A B C D E F**; the code clicked sets the width of the
  next path (the lit one is the current code). To change a path that is already drawn, select it:
  its panel has the same row of buttons (UNDO takes it back). Below them the panel says which wheels
  fit, how wide their wings are, the biggest stand whose aircraft taxi on the path, and
  `TOO NARROW: CLICK E` when that stand needs more. Typing `CODE D` does the same (with the tool in
  hand or a path selected), and `WIDTH 20` or a number still sets the metres. On a phone the width
  stepper of the tool steps from one code to the next, and INFO on a selected path shows the buttons.

## Hints while you build

`F10` (or `HINTS`, or HINTS in the menu) shows the rules of the tool in hand - or of the selected
thing - in a panel at the top left of the map; on a phone the RULES button opens them, and the line
under the prompt gives the one that matters now. The first lines are worked out live: the codes a
width takes, the share of airliners a runway length takes, how far the runway beside is and what the
tower makes of the two, what the tower sees from the cross, what a stand fits and whether a jetway
reaches it. Inside the terminal it explains jetway gates, two-floor bridges, ground gates and the
international zone.

**Room for the wings** (a hint, not enforced): the paved width of a taxi path is for the wheels. The
wings need a clear strip from its centre line to any building, tower, vehicle park or parked aircraft:
half the code's largest wingspan plus 4.5 m (codes A-C) or 7.5 m (D-F) on an apron, 8 m or 11 m
elsewhere (ICAO), rounded up to 5 m - C 25 / 30 m, D 35 / 40, E 40 / 45, F 50 / 55. While a taxi path is drawn or
selected, dashed lines show that strip (green = clear, red with the distance = something in the way).
The stretch into a stand is not checked against its neighbours: the stand sizes already keep their
wings apart.

The strip is drawn for the biggest aircraft that taxies on the path - the path's width code, held
to the biggest stand whose shortest way from a runway runs over it. A lead-in to one stand is drawn
for that stand; a taxilane is drawn for the biggest stand behind it. The label then says
`= ITS BIGGEST STAND`.

## Money

**NEW AIRPORT** asks for the budget first: SMALL (25 M), STANDARD (60 M), LARGE (150 M) or SANDBOX
(the cash never runs out; the books still show everything). Airports from before money keep what
they have built for free.

- **Building**: everything has a price (runways by area and lights, taxi paths, aprons, stands,
  bridges, terminal floors, interior objects, roads, depots, towers). The selected thing shows
  PRICE in its properties; with nothing selected the panel shows the cash, what the airport was
  built for and what the changes since then cost. The top bar shows `CASH` and `BUILD -x`. The
  changes are paid when the 3D view (the operations) opens; what was pulled down brings a quarter
  of its price back. A change the cash and the bank cannot pay for together is refused, with the sums.
- **Income** for each turnaround: a landing fee by take-off weight, a fee for each departing
  passenger (more for business and first) and a smaller one for each arriving one, the stand
  (jetway, contact, remote), parking by the hour, and ground handling. On top of that: shop rent
  and a share of what the departing passengers spend (more shop floor, more is spent), and fuel
  sold at the day's price plus a fee. CFO > 5 FEES AND BANK sets one fee level for the airlines
  (50-250 %): each airline pays up to its own limit (low-cost carriers the least, long-haul the
  most). Above it, an offer does not sign, and a signed contract ends at midnight.
- **General aviation**: select a stand and press GENERAL AVIATION (or type `GA`). Private aircraft
  (King Air, Citation, Beech 1900, Twin Otter, Legacy, Challenger, now and then a 737 or A319
  fitted out as a private jet - each only where the stand is big enough) come mostly in the morning
  and the evening, for half an hour up to a night. They pay landing, parking by the hour and handling
  (lounge, crew room, customs) at the GA fee level (50-300 %): higher fees bring fewer of them.
- **Costs**: wages (HR), upkeep (2.5 % a year of what is built, power and cleaning of the terminal
  floors, the vehicles), the fuel sold (the depot's stock is valued at what it was bought for),
  compensation (worse stand than contracted, passengers left behind), interest.
- **The bank** (CFO > 5): loans at 6 % a year, cash below zero is an overdraft at 14 %. It lends up
  to half of what the airport is worth, plus a month of its operating income, plus 2 M.
- **CFO > 4 CASH FLOW**: what came in and went out today, in 7 days and all time - operations,
  investments (building, salvage, vehicles, fuel into stock) and the bank - and the next 30 days as
  things stand, day by day.
- **Contracts** (COO > 1): 48 airlines in five businesses (full service, low-cost, regional,
  long-haul, leisure) offer about 1500 rotations, filtered by size code, business, and what can be
  signed, and sorted by airline, income a day or seats. PgUp / PgDn scroll. A new airport signs
  nothing on its own.

## Taxiing

Aircraft turn on arcs, not on the spot: every corner of a taxi route becomes a curve of the radius
of the aircraft's code (A 12 m, B 16, C 25, D 35, E 40, F 45; a pushback 0.6 of it). A shallow bend
is taken wider; when two bends are close, they share the straight between them. Turns round on a
runway stay tight, at walking pace.

## The tower and the runways

- **ATC TOWER** (tool or `TOWER`): draw its footprint; EYE HEIGHT (15-150 m, default 45) is where the
  controllers sit. It must see every runway end within 4.5 km over the terminals and other towers.
  When it is selected, a dashed line goes to each runway end: green = in sight, red = hidden, and why.
  The design guide asks for one.
- **Parallel runways** get L / C / R in their names (09L/27R, 09R/27L).
- **COO > 8 RUNWAYS**: for each runway, AUTO, MIXED, ARR (arrivals only), DEP (departures only) or
  CLOSED; what it is in use as now, which way, and the aircraft waiting to land, to take off and
  to cross. AUTO: the runways line up into the wind (parallel ones the same way); with two or more
  parallel ones, the one nearest the stands takes the departures and the others the arrivals.
- **How the runways depend on each other**: two that cross (or converge closer than 600 m) take one
  movement at a time between them; parallels less than 760 m apart share wake spacing; 760-1035 m
  apart, approaches are staggered by 30 s; 1035 m or more apart, they are independent.
- **Wake turbulence**: arrivals 75 s apart, 120 s behind a HEAVY, 150 s for a LIGHT behind a HEAVY;
  departures 60 s apart, 120 s behind a HEAVY (HEAVY = code D-E, SUPER = A380, LIGHT = code A-B).
- **Crossing a runway**: a taxi route across another runway (the outer parallel's arrivals going to
  the stands) holds short of it and crosses when nothing lands or takes off there until it is
  across; no take-off or landing while it crosses. A crosser that has waited a long time goes
  before the next departure and the next arrival is spaced for it. An arrival that finds its runway
  not free at 55 m goes around.
- **Which runway a flight gets**: the one in use for it with the shortest taxi route (a turn back on
  the runway and every crossing count against it) and, for departures, the shortest queue.
- **The landing roll** follows ICAO's Three Segment Method (Aerodrome Design Manual, Doc 9157
  Part 2, 1.3.12):
  1. Touchdown 450 m past the threshold (over 120 kt: approach categories C and D), 250 m for slower
     types.
  2. 10 s of transition: spoilers up and reverse thrust, about 10 kt lost.
  3. Wheel brakes down to the speed the exit can be taken at. That speed comes from the exit's bend
     and its taxi speed, so a sharp turn-off needs more runway than a 30-45 degree rapid exit.

  It leaves at the first exit that normal braking (1.5-2.2 m/s², like autobrake LO / 3) reaches;
  else firm braking (up to 3 m/s², MED / 4); else it stops, turns round and taxies back. First rapid
  exit from the threshold, normal (firm) braking:

  | Type      | Normal | Firm   |
  |-----------|--------|--------|
  | ATR 72    | 1310 m | 1170 m |
  | A320      | 1840 m | 1640 m |
  | 737-800   | 1930 m | 1710 m |
  | A330      | 2120 m | 1860 m |
  | 777-300ER | 2230 m | 1950 m |
  | A380      | 2190 m | 1920 m |

  A taxi path that starts or ends on a runway gets a hint line for each landing direction: who
  takes it with normal braking, who with firm braking, and who can't stop in time.

## Screenshots without playing

```
bin\Aerodrome_debug.exe --shot <mode> <file.png>
```

renders one situation and saves a picture (the lettering is the system's Consolas; `--pixelfont`
uses the old pixel font) (`--load <file.apt>` first: of a saved airport instead of
the demo), for example `menu`, `cad`, `3d`, `simapron`,
`simcoo1` (operations office), `simcfo1` (finance), `simcfo4` (cash flow), `simcfo5` (fees and bank), `simhr` (staff), `simdepot` (the fuel depot),
`simesc` (the top of an escalator), `cadtp_1_-10_460_600_90` (placing a gate desk). The modes are listed in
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
