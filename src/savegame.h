// savegame.h - saved games: one HDF5 file (h5.h) holds the whole airport as it stands - the design,
// and the operations to the last passenger: the clock, every aircraft, vehicle and person, the lines,
// the runways, contracts, relations, staff and the books. A loaded game goes on where it was saved.
//     meta/       what the list of saved games shows, with a picture
//     airport/    the design (the text of an .apt file)
//     sim/        the operations, one group for every kind of thing
// Saves from before (airport.apt with its .ops file) are still read; they hold only the design, the
// contracts and the books.
#pragma once
#include "airport.h"
#include "sim.h"
#include <string>
#include <vector>

constexpr int kSaveVersion = 1;

struct SaveInfo {
    std::string file, title;     // the file, and the name the player gave it
    std::string airport, clock;  // the airport's name, "DAY 3  14:20:00"
    double money = 0, savedAt = 0;   // cash, when it was saved (seconds since 1970)
    int stands = 0, contracts = 0, flights = 0, people = 0;
    bool open = false, sandbox = false, autosave = false;
    bool old = false;            // an .apt file from before
    std::string problem;         // why it cannot be read, "" = it can
    int picW = 0, picH = 0;
    std::vector<unsigned char> pic;   // RGB
};

// title = the name in the list. picture = RGB pixels (may be empty). "" = saved, else why not.
std::string saveGame(const std::string& file, const std::string& title, const Airport& ap, const Sim& sim, const std::vector<unsigned char>& picture = {}, int picW = 0,
                     int picH = 0, bool autosave = false);
// Nothing is changed when it fails. ap must stay where it is: the operations point into it.
std::string loadGame(const std::string& file, Airport& ap, Sim& sim);
bool loadDesign(const std::string& file, Airport& ap);   // only the airport, without its operations
SaveInfo saveInfo(const std::string& file);
// Every saved game in the folder, the newest first (with the old .apt files that hold an airport).
std::vector<SaveInfo> listSaves(const std::string& dir);
// A file name in the folder for that title: letters, digits, - and _ stay.
std::string saveFileFor(const std::string& dir, const std::string& title);
