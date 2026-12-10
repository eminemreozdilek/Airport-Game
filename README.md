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

## Screenshots without playing

```
bin\Aerodrome_debug.exe --shot <mode> <file.png>
```

renders one situation and saves a picture, for example `menu`, `cad`, `3d`, `simapron`,
`simcoo1` (operations office), `simcfo1` (finance), `simhr` (staff). The modes are listed in
`src\main.cpp` and in `View3D::debugSim` (`src\view3d_ui.cpp`).

## Folders

| Folder      | In git | Contents                                                        |
|-------------|--------|-----------------------------------------------------------------|
| `src\`      | yes    | the game                                                        |
| `.vscode\`  | yes    | build tasks and debugger settings                               |
| `bin\`      | no     | built programs, `bin\saves\` (your airports), shader error log  |
| `external\` | no     | raylib, downloaded by `setup.bat`                               |
| `tools\`    | no     | compiler, downloaded by `setup.bat`                             |

Saved airports live in `bin\saves\` and are not part of the repository: copy that folder to
take them to another computer.
