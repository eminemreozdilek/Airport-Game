// economy.h - what building costs. Every part of the airport has a price (the construction
// company's bill: pavement by the square metre, buildings by the floor area, equipment by the
// piece), and the airport is worth what all of it cost. The operations (sim.h) pay for what was
// added since the last time, and get a little back for what was taken away.
#pragma once
#include "airport.h"
#include <string>

// What the bill is made of.
enum CostCat { CC_RUNWAY = 0, CC_TAXI, CC_APRON, CC_STANDS, CC_BRIDGES, CC_TERMINAL, CC_INTERIOR, CC_ROADS, CC_VPARKS, CC_DEPOT, CC_TOWER, CC_LANDSIDE, CC_COUNT };
const char* costCatName(int c);
struct BuildCost {
    double v[CC_COUNT] = {};
    double total() const { double s = 0; for (double x : v) s += x; return s; }
};
BuildCost airportCost(const Airport& ap);

// Prices of single parts (also shown in the editor).
double runwayPrice(const Runway& r);
double standPrice(const Stand& s);
double bridgePrice(const Stand& s);            // its passenger bridge(s), 0 for a stand without one
double itemPrice(const TermItem& it);           // one object inside a terminal
double landsidePrice(const PolyArea& freeZone);  // a car park, garage or station (plain ground: nothing)
double terminalShellPrice(const PolyArea& t);   // the building: floor area of every floor
double entityPrice(const Airport& ap, EntType t, int id);   // what one thing on the design map cost (a terminal: with its interior)

// What is given back when something is pulled down: a part of what it cost.
constexpr double kSalvage = 0.25;

// The money a new airport starts with.
enum BudgetKind { BUDGET_SMALL = 0, BUDGET_STANDARD, BUDGET_LARGE, BUDGET_SANDBOX, BUDGET_COUNT };
double budgetAmount(int kind);
const char* budgetName(int kind);
const char* budgetHint(int kind);

// Money as the panels show it: 1 234, 12.3 K, 4.56 M.
std::string moneyText(double v);
