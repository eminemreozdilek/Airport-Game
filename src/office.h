// office.h - the offices that run the airport, as full pages of pictures, icons and cards:
//   Operations (COO): contracts, airlines and hubs, private aircraft, the schedule, vehicles, runways,
//                     how things are going, the operating times, the aircraft types, the rules
//   Finance (CFO):    income and costs, the airlines' accounts, fuel, cash flow, fees and the bank
//   Staff (HR)
// office_ops.cpp, office_run.cpp, office_money.cpp. The 3D view shows them (view3d_office.cpp).
#pragma once
#include "airport.h"
#include "raylib.h"
#include "sim.h"
#include <string>
#include <vector>

// The tabs of the Operations office. The numbers stay as they were; the order on the screen is kOpsOrder.
enum OpsTab { OP_CONTRACTS = 0, OP_SCHEDULE, OP_RESULTS, OP_TIMES, OP_RULES, OP_FLEET, OP_AIRCRAFT, OP_RUNWAYS, OP_AIRLINES, OP_PRIVATE, OP_PASSENGERS, OP_TABS };
enum FinTab { FI_PROFIT = 0, FI_AIRLINES, FI_FUEL, FI_CASH, FI_BANK, FI_TABS };

namespace gfx { enum class Ico; }
Color moodColour(float v);       // how content somebody is, 0 to 100: the colour and the face
gfx::Ico moodIcon(float v);

class Office {
public:
    int page = 0;                // 0 = closed, 1 operations, 2 finance, 3 staff
    int tab[4] = {0, 0, 0, 0};
    // What the player asked for that the office cannot do itself:
    int showFlight = -1;         // a flight to look at in the 3D view
    bool linkStands = false;     // taxi paths for the stands that have none (the design map draws them)
    int flight = -1;             // the flight picked in the schedule

    void draw(Sim& sim, const Airport& ap, Rectangle area, Vector2 mouse, bool rail = true);
    static const std::vector<int>& order(int page);          // the tabs of a page, as they are shown
    static const char* tabName(int page, int tab);
    static int tabIcon(int page, int tab);                   // gfx::Ico

private:
    Sim* sim = nullptr;
    const Airport* ap = nullptr;
    float scroll[16] = {};
    std::string msg;             // what the last click did
    double msgAt = -100;
    void did(const std::string& s);
    // contracts
    int show = 0;                // 0 can be signed, 1 signed, 2 all
    int kind = 0;                // 0 any, 1 by day, 2 night stops, 3 hub routes
    int size = 0;                // 0 any, 1 code A-B, 2 C, 3 D-E, 4 F
    int order_ = 0;              // 0 income, 1 relation, 2 size, 3 the latest changes
    int who = 0;                 // airlines: 0 all, 1 those with contracts, 2 ... by what they fly (CarrierKind + 2)
    int airline = -1;            // only this one's
    std::vector<int> list;       // the offers shown, kept until something changes
    unsigned listKey = 0;
    double listAt = -1;
    Sim::Pick best;              // what SIGN THE BEST would take
    int rush = 0, rushAt = 0, rushRoom = 0;   // the busiest hour, when it begins, what the runways take
    void makeList();
    void offerCard(int i, Rectangle r);
    void newsStrip(Rectangle r);  // the latest changes of the market
    void service(Rectangle b);    // stairs and buses per aircraft, by its size
    int picked = -1;             // airlines: the one looked at
    int fleetNo = 0;
    int acShow = 1;              // aircraft: 0 in service, 1 can come, 2 cannot, 3 all
    float hour0 = -1;            // schedule: the first hour shown (since the clock started), -1 = now
    int span = 0;                // finance: 0 today, 1 yesterday, 2 seven days, 3 all time

    void contracts(Rectangle b);
    void airlines(Rectangle b);
    void privates(Rectangle b);
    void schedule(Rectangle b);
    void fleet(Rectangle b);
    void runways(Rectangle b);
    void results(Rectangle b);
    void times(Rectangle b);
    void aircraft(Rectangle b);
    void rules(Rectangle b);
    void passengers(Rectangle b);
    void profit(Rectangle b);
    void accounts(Rectangle b);
    void fuel(Rectangle b);
    void cashflow(Rectangle b);
    void bank(Rectangle b);
    void staff(Rectangle b);
};
