# AERODROME

An airport management game in C++ with raylib: design the airport free-form on a CAD-style 2D map,
fit out the terminal floor by floor, then watch and run live operations in 3D.
(AERODROME is a working title.)

## The screens

The bar at the top leads everywhere: **Design** (the map), **Airport** (the live 3D view),
**Operations**, **Finance**, **Staff** (keys Tab, O, B, H), the clock and its speed, open and closed,
the cash, and the disk and the folder: save and load. A red number on Operations: that many airlines or
private pilots wait for an answer. Hold the mouse on anything to have it explained.

- **Operations**: Contracts (a card with a picture for every offer), Airlines (how they get on with you,
  hubs), Private jets, Schedule (every stand as a row, every aircraft as a bar), Vehicles, Runways,
  Performance, Aircraft, Times, Rules.
- **Finance**: Income, Airlines, Fuel, Cash flow, Fees and bank.

Nothing in the menus is a picture file: the icons and the airlines' logos are shapes in the code
(`src\gfx_icons.cpp`), the photographs are taken of the game's own 3D models (`src\gfx.cpp`).

## Saved games

**Ctrl+S** or the disk saves; the first time you give the game a name. The folder shows every saved
game with a picture, the day, the cash, the stands and contracts. A save holds the **whole airport as it
stands**: the design, the clock, every aircraft, vehicle and passenger in its place and its line, the
contracts, relations, staff, loans and the books of every day. A loaded game goes on where it was saved.

The game also saves by itself every five minutes, when you go to the main menu, load another game or close
the window (`autosave.h5`): **Continue** in the main menu opens the newest one.

The files are HDF5 (`bin\saves\<name>.h5`): HDFView, h5py or MATLAB open them, one dataset for every
field (`sim/flights/sta`, `sim/books/WAGES` ...). The writer and reader are the game's own (`src\h5.cpp`,
`src\table.h`), without a library. Saves from before (`airport.apt` with its `.ops` file) are in the
list too and can be loaded; they hold only the design, the contracts and the books.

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
test.bat              builds bin\tests.exe and runs every test (about 8 minutes)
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
| `tests\test_airport.cpp`     | saving and loading a design, the placing and linking rules               |
| `tests\test_savegame.cpp`    | saved games: the file format, a busy airport comes back to the last passenger and goes on like the original, damaged files are refused, old files |
| `tests\test_airlines.cpp`    | relations, hubs, night stops, private aircraft on free stands, ground gates shared out one by one, taxi paths for stands without one, one-click signing never overloads the runway; the market of 240 airlines that moves |
| `tests\test_service.cpp`     | two to four stair trucks and several buses at one aircraft, double bridges, big aircraft at the gates with the most agents |
| `tests\test_parking.cpp`     | a vehicle park is used up to its edges, its bays never overlap, the vehicles leave on every side that touches an apron or a road |
| `tests\test_usersave.cpp`    | a saved two-floor terminal whose floors were never joined (`tests\data`) |
| `tests\test_tut2.cpp`        | the airport of TUTORIAL 2: no problem, every stand used, nobody trapped or left behind |
| `tests\test_lines.cpp`       | a player's terminal with five lanes for 2,500 passengers an hour: the lines stay indoors, nobody gets lost, an edit moves nobody who need not move, no flight waits more than ten minutes |
| `tests\test_outline.cpp`     | upper floors over the apron: joining and cutting areas, what may lie under them, gates and jetways, vehicles pass; the taxiway that comes with a taxi path |
| `tests\test_stands.cpp`      | stand sizes, where the aircraft stops, bridges to two floors             |
| `tests\test_ground.cpp`      | aircraft never overlap (also wide-bodies), vehicles keep clear, drive on aprons and roads only |
| `tests\test_pier.cpp`        | a player's two-pier airport: two pushbacks onto one junction never lock; AUTOGATES rebuilds its 46 two-floor bridges and names the gates; GATEKITS: more desks for bigger stands, every agent a line, a second run adds nothing |
| `tests\test_edit.cpp`        | an edit during play keeps the aircraft, vehicles and passengers; a moved stand keeps its aircraft |
| `tests\test_walkway.cpp`     | passengers take a moving walkway and it saves time; a one-way belt is not walked backwards |
| `tests\test_satellite.cpp`   | a satellite terminal with an airside connector: no door problem, passengers ride over and back and board |
| `tests\test_sim.cpp`         | the operations on the demo airport                                       |
| `tests\test_lane.cpp`        | a player's lane with 16 stands whose lead-ins join 10-60 m apart: nobody waits for other traffic more than a few minutes, nothing locks (`LANEAPT=file.apt` runs a saved airport with its contracts) |
| `tests\test_turns.cpp`       | aircraft turn on arcs while they taxi, never tighter than their code's radius |
| `tests\test_economy.cpp`     | building is paid when the operations start (and a quarter back for what is pulled down), a design the money cannot pay is refused, loans and interest, thousands of offers from 240 airlines, high fees send airlines away at midnight, GA stands bring private aircraft, one day of the tutorial airport against its price |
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
departing aircraft already pushed back count as gone, vehicles are rebuilt. Passengers stay where
they are: in their line at their place, on their seat, at their desk - unless just that was moved.
One who would be outside the walls or inside a new one is put back at the gate (checked in) or at the
entrance (not yet).
When passengers cannot get somewhere, the terminal editor marks it with `!` and says why and, after
`DO THIS:`, what to build; the 3D view shows the same for stuck passengers.

## Lines, and who is left behind

A **queue line** drawn with the tool belongs to the kind of desk it was drawn for and stays theirs,
whatever is put beside it. A line longer than it was drawn, or with none drawn, goes on straight and
then back and forth in rows as far as the floor goes - never through a wall; a desk's properties say
how many people there is FLOOR FOR. A lane or desk nobody works at is avoided, and its line goes over
to one that is open. With a long line at the check-in desks most passengers take a free machine. When
a line takes more than 20 minutes the 3D view says how many more desks or lanes it needs.

A flight does not wait for passengers who have **not checked in**: when its doors could close (four
minutes before departure) they are left behind. For those who **have checked in** and are not at the
gate it waits until ten minutes after departure time, no longer (Operations > Times can make it less). Who
is at the gate by then still boards. Everybody left behind costs a penalty: 40 for one who had not
checked in, 90 for one who had; the flight's note says how many and how much.

## Upper floors over the apron

Floors need not have the same shape. In the terminal, pick an upper floor and draw **FLOOR AREA: ADD**
(or `ADDAREA`) over its edge, or **CUT** (`CUTAREA`); CHANGE ITS OUTLINE in the floor's properties
lets you drag its corners and walls, `SAMEAREA` takes the ground floor's shape again. Gates and doors
go along with the wall they are in. The floor may reach out over the apron, on columns: service roads
and vehicles pass under it (the ground floor must be 4.5 m high). A parking area, a vehicle park, a
taxi path, a runway or a tower cannot lie there - the editor refuses it, both ways round. Jetways
start at the wall of their gate's own floor, so a stand counts as near when it is within 10 m of that.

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
  farm (`DEPOT` command draws one directly). Vehicles are bought and sold in Operations > Vehicles,
  fuel for the depot in Finance > Fuel; fuel trucks fill up there and give each flight what its
  route needs. An apron bus carries 40 passengers.
- **A vehicle park is a car park**: rows of bays and aisles fill the whole area (the design map and the 3D view
  show them, the panel counts them), and the vehicles drive in and out on every side that touches an apron or
  a service road (green on the design map).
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
- **Ground gates belong to no stand, and nobody assigns them.** Like a check-in desk, a flight on a remote or
  contact stand is given one when it needs it: the gate with the fewest flights, so no gate takes a second
  flight before every gate has one. Among equals the size counts: up to 150 passengers a gate with one desk
  (two agents), up to 330 one with two desks, more than that one with three. Select a ground gate and click
  1 DESK, 2 DESKS or 3 DESKS. International flights get gates in an international zone, domestic ones the
  others. A remote stand uses any ground gate, a stand at the terminal those within 120 m. Is the gate still
  full of another flight shortly before boarding, the flight moves to a free one.
- **Several doors at once** (Operations > Vehicles): on a stand without a bridge a single-aisle aircraft can
  have one or two stair trucks, a wide-body up to three, a giant up to four - one at each door the type has
  there - and one to eight apron buses at a time. The further stairs only come when no other aircraft waits
  for its first ones.
- **Double jetway**: a stand of code D, E or F with a jetway can have a second tunnel to the second door ahead
  of the wing. Select the stand (DOUBLE), or type `DOUBLEJET` for all of them. Wide-bodies get on and off
  through both, the airline pays a quarter more for the stand and likes the airport better. Boarding is as
  fast as the gate: give it two or three desks.
- **Stands without a taxi path**: nobody can get there. JOIN THEM TO THE PATH BEHIND in the design guide
  (or `LINKSTANDS`, or the button in Operations > Private jets) draws one straight back from every such
  stand to the taxi path behind it.
- **Aircraft types**: Operations > Aircraft lists every type of the airliner catalogue with the stand
  (width x length = wingspan and length plus wingtip room) and runway it needs, and whether it can
  come to this airport.
- **Joining a taxi path in its middle**: while drawing a taxi path, put the cross on another path.
  The line shows where the join can go: SQUARE (a right angle to that path), MIDDLE (the middle of
  the stretch between two junctions), 45 and 30 (a high-speed turn-off angle, on either side).
  `JOIN` (on a phone: the JOIN button in the bottom bar) goes through FREE (the cursor is pulled to
  the nearest of them) and one of them only (the point is put there, wherever the cross is on that line).
- **Taxiway pavement**: a taxi path drawn over grass gets its taxiway by itself (the width of the path
  and a shoulder of 1.5 m), up to the apron, taxiway or runway it meets. For a path of an older
  airport: select it, LAY A TAXIWAY UNDER IT, or type `PAVE` with nothing selected for all of them.
- **A taxi path's size code**: a path is as wide as the wheels of the biggest aircraft that may use
  it - code A 7.5 m, B 10.5, C 15, D 18, E and F 23. With the TAXIPATH tool in hand, the panel at the
  bottom right shows **WIDTH FOR CODE (CLICK): A B C D E + F**; the code clicked sets the width of the
  next path (the lit one is the current code). E and F need the same width, so a path made for a 777
  takes an A380 too; only the room for its wings is bigger (see below). To
  change a path that is already drawn, select it:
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
elsewhere (ICAO), rounded up to 5 m - C 25 / 30 m, D 35 / 40, E 40 / 45, F 50 / 50 (100 m from side to side). While a taxi path is drawn or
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
  sold at the day's price plus a fee. Finance > Fees, bank sets one fee level for the airlines
  (50-250 %): each airline pays up to its own limit (low-cost carriers the least, long-haul the
  most). Above it, an offer does not sign, and a signed contract ends at midnight.
- **Night stops**: some contracts leave the aircraft here overnight (a moon on the card). It comes in the
  evening, sleeps on its stand without crews or stairs, takes the first flight out, and pays for the
  parking and a night fee.
- **Private aircraft**: select a stand and press GENERAL AVIATION (or type `GA`) to keep it for them. They
  also use the airlines' remote and contact stands while no flight is planned there (Operations > Private
  jets switches that off). Some ask for a place for the day, the night or a few days and wait for your
  answer. Private aircraft
  (King Air, Citation, Beech 1900, Twin Otter, Legacy, Challenger, now and then a 737 or A319
  fitted out as a private jet - each only where the stand is big enough) come mostly in the morning
  and the evening, for half an hour up to a night. They pay landing, parking by the hour and handling
  (lounge, crew room, customs) at the GA fee level (50-300 %): higher fees bring fewer of them.
- **Costs**: wages (HR), upkeep (2.5 % a year of what is built, power and cleaning of the terminal
  floors, the vehicles), the fuel sold (the depot's stock is valued at what it was bought for),
  compensation (worse stand than contracted, passengers left behind), interest.
- **The bank** (Finance > Fees, bank): loans at 6 % a year, cash below zero is an overdraft at 14 %. It lends up
  to half of what the airport is worth, plus a month of its operating income, plus 2 M.
- **Finance > Cash flow**: what came in and went out today, in 7 days and all time - operations,
  investments (building, salvage, vehicles, fuel into stock) and the bank - and the next 30 days as
  things stand, day by day.
- **Contracts** (Operations > Contracts): 240 airlines in five businesses (full service, low-cost, regional,
  long-haul, leisure) fly about 9,300 routes; about half of them are on the table at any time. Every card shows the aircraft, the route, what it
  brings a day, how often it comes, how long it stays and the stand it wants; a card that is locked says
  why. SIGN THE BEST signs the one that pays best of those that fit, FILL FREE STANDS up to eight of
  them. Both look for room on the stands **and** on the runway: BUSIEST HOUR shows how many landings and
  take-offs fall into one hour, and one runway takes about 30. More than that only wait in the air. A new
  airport signs nothing on its own.
- **The market moves**: every few hours an airline goes over its offers. New routes appear, others are taken
  back, the flights a day go up or down. A line above the cards tells the latest changes, a mark on the card
  says NEW, MORE FLIGHTS or FEWER FLIGHTS, and the clock sorts by what changed last. Contracts move too: from
  55 % on an airline may ask for more flights a day (answer on the card, within twelve hours; a red number on
  Contracts says how many wait), below 45 % it cuts some by itself.

## Airlines and hubs

Every airline has a **relation** with your airport, 0 to 100 %, from 50. It grows with every flight that
leaves on time and with low fees; delays, passengers left behind, a worse stand than contracted, a
diverted flight, high fees and a contract you end bring it down. A good one makes the airline accept
higher fees. Below 20 % it signs nothing new, below 10 % it leaves.

From 80 % on, with two contracts, a dozen visits and few delays, an airline asks to make your airport its
**hub**: it pays for its base every day and offers routes it flies from nowhere else, some of them
overnight. Below 55 % it gives the hub up. An airport can be the hub of two airlines.

## Taxiing

Aircraft turn on arcs, not on the spot: every corner of a taxi route becomes a curve of the radius
of the aircraft's code (A 12 m, B 16, C 25, D 35, E 40, F 45; a pushback 0.6 of it). A shallow bend
is taken wider; when two bends are close, they share the straight between them. Turns round on a
runway stay tight, at walking pace.

## The tower and the runways

- **Who may enter a runway**: an aircraft takes the junctions on and behind a runway only once the runway is
  its own, and lines up only when every junction on the way is free. It is cleared to cross only as the first
  at the line, and when there is room for it on the other side. Aircraft that still wait for each other in a
  ring for five minutes are let through one by one.
- **Remove** (click an aircraft, then Remove twice): an aircraft that is stuck flies away from where it stands.
  The visit counts as a perfect one: on time, everybody aboard, paid in full.
- **ATC TOWER** (tool or `TOWER`): draw its footprint; EYE HEIGHT (15-150 m, default 45) is where the
  controllers sit. It must see every runway end within 4.5 km over the terminals and other towers.
  When it is selected, a dashed line goes to each runway end: green = in sight, red = hidden, and why.
  The design guide asks for one.
- **Parallel runways** get L / C / R in their names (09L/27R, 09R/27L).
- **Operations > Runways**: for each runway, AUTO, MIXED, ARR (arrivals only), DEP (departures only) or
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
uses the old pixel font) (`--load <file.apt or .h5>` first: of a saved airport instead of
the demo), for example `menu`, `saves`, `cad`, `3d`, `simapron`, `gfx` (every icon and logo),
`simpage_1_0` (a page of a loaded game as it is: office and tab), `simcoo1` (contracts after some hours), `simcfo1` (finance), `simcfo4` (cash flow), `simcfo5` (fees and bank), `simhr` (staff), `simdepot` (the fuel depot),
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
