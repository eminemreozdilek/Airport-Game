// menu.h - main menu: a live 3D airport behind a neon CAD-style menu.
#pragma once
#include "airport.h"

enum class MenuAction { None, Resume, New, Tutorial, Tutorial2, Load, Demo, Quit };

class MainMenu {
public:
    void setScene(const Airport& a) { scene = a; }
    MenuAction frame(bool canResume, bool canLoad);
    int budget = 1;   // NEW AIRPORT: the start budget picked (BudgetKind, economy.h)

private:
    Airport scene;
    int hot = 0;
    bool pickBudget = false;   // NEW AIRPORT was chosen: the start budgets are listed
    float t = 0;
};
