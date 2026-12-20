// savemenu.h - the screen of the saved games: a card for each, with a picture of the airport. To load
// one, or to save the game that is running, under a name.
#pragma once
#include "savegame.h"
#include <string>
#include <vector>

class SaveMenu {
public:
    enum Act { Stay, Back, Load, Save };
    // saving: the running game is to be saved (title = the name it has now). canSave: there is one.
    void open(bool saving, const std::string& dir, const std::string& title, bool canSave);
    Act frame();
    std::string file, title;   // what to load, or where to save and under which name
    std::string error;         // why the last attempt failed: shown at the top

private:
    std::string dir, confirm;  // confirm: the file whose second click is waited for ("d" + file = delete it)
    std::vector<SaveInfo> list;
    bool saving = false, canSave = false, typing = false;
    float scroll = 0;
    void read();
};
