// menu.h - main menu: a live 3D airport behind the list of what one can do.
#pragma once
#include "airport.h"
#include "savegame.h"

enum class MenuAction { None, Resume, Continue, New, Tutorial, Tutorial2, Load, Save, Demo, Quit };

class MainMenu {
public:
    void setScene(const Airport& a) { scene = a; }
    MenuAction frame(bool canResume, bool canLoad);
    int budget = 1;          // NEW AIRPORT: the start budget picked (BudgetKind, economy.h)
    SaveInfo last;           // the newest saved game ("" = none): CONTINUE

private:
    Airport scene;
    int hot_ = 0;
    bool pickBudget = false;   // NEW AIRPORT was chosen: the start budgets are listed
    float t = 0;
};
