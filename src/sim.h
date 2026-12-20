// sim.h - airport operations: airline contracts, the flight schedule planner, and every aircraft's
// journey from the approach to the stand and back to the runway, with the ground services,
// vehicles and passengers of the turnaround. The rules are listed in simRules() (shown in game).
#pragma once
#include "aircraft3d.h"
#include "airport.h"
#include "raylib.h"
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace h5 { class File; }

// ---------------------------------------------------------------- airlines and contracts

// What kind of business an airline runs: it decides the aircraft it flies, the cabin, the stand it
// asks for and the routes.
enum CarrierKind { CR_FULL = 0, CR_LOWCOST, CR_REGIONAL, CR_LONGHAUL, CR_LEISURE, CR_KINDS };
struct Airline { const char* name; const char* code; int livery; int kind; };
constexpr int kAirlineCount = 240;   // (airlines.cpp)
const char* carrierName(int kind);
const std::vector<const char*>& destinationNames();

// A contract an airline offers: so many rotations a day with one aircraft type, each staying a
// fixed time on the stand, arriving in slots spread between firstMin and lastMin (minutes of day).
struct Offer {
    int airline;
    const char* type;
    int perDay;
    int stayMin;
    bool needJetway;
    int firstMin, lastMin;
    bool active = false;   // signed by the player
    bool intl = false;     // international: needs a stand whose gate lies in an international zone
    int want = SC_CONTACT; // the stand class the airline asks and pays for (StandClass)
    int shift = 0;         // minutes by which the COO moved all its slots
    int cabin = CAB_STANDARD;   // how the cabin is fitted out (CabinCfg): that many passengers come and go
    int distKm = 800;      // the route flown from here: it sets the runway it needs and the fuel it takes
    const char* dest = ""; // where the route goes
    std::string key;       // its name in the save file: airline, type and cabin (and the route, after the first)
    int num = 100;         // its flight numbers: num, num + 1, ... (one a rotation)
    float maxTariff = 1.5f;   // the airport's fee level (1 = the list prices) above which the airline will not fly here
    bool night = false;    // a night stop: the aircraft comes in the evening and leaves the next morning
    bool hubOnly = false;  // offered only while this airport is the airline's hub
    int visits = 0;        // flights of this contract that have come and gone since it was signed
    // ---- the market moves (sim_airlines.cpp): what an airline offers today it may offer no more tomorrow
    bool open = true;      // it is on the table (a signed contract always is)
    int base = 0;          // the flights a day it began with
    bool open0 = true;     // ... and whether it was on the table then
    int trend = 0;         // the last change: 2 new on the table, +1 more flights a day, -1 fewer
    double changed = -1e9; // ... and when
    int ask = 0;           // a signed contract: the airline would like to fly that many times a day (0 = it is content)
    double askUntil = 0;   // ... and waits for an answer until then
};
// What happened on the market: for the list of the latest changes.
enum MarketKind { MK_NEW = 0, MK_GONE, MK_MORE, MK_FEWER, MK_ASK, MK_CUT };
struct MarketEvent { double t = 0; int kind = MK_NEW, airline = 0, count = 1; std::string key, text; };
// What an offer needs and whether it can be signed (worked out once, then remembered).
struct OfferCheck { unsigned ver = 0; std::string prob; int conflicts = 0, downgrades = 0; };

// The taxi path and runway width an aircraft of a code letter needs (metres).
float taxiWidthNeed(char code);
float runwayWidthNeed(char code);

// ---------------------------------------------------------------- management: times, money, staff

// Operating times the COO may change (all in minutes).
enum { OT_GROUNDWAIT = 0, OT_BUFBEFORE, OT_BUFAFTER, OT_CIOPEN, OT_CICLOSE, OT_LATEWAIT, OT_DIVERT, OT_COUNT };
struct OpTimeDef { const char* name; const char* help; int def, mn, mx, step; };

// The books the CFO keeps. Income first, then costs. Investments (vehicles, construction, what is
// sold off) are booked here too; the cash flow statement keeps them apart from the operations.
enum Ledger { L_PAX = 0, L_STAND, L_PARKING, L_GA, L_RENT, L_FUEL, L_VEHSOLD, L_LANDING, L_HANDLING, L_CONCESSION, L_SALVAGE, L_NIGHT, L_HUB, L_TRANSPORT, L_INCOME_END,
              L_WAGES = L_INCOME_END, L_UPKEEP, L_FUELBUY, L_VEHBUY, L_PEN_STAND, L_PEN_MISSED, L_PEN_DIVERT, L_PEN_BREACH, L_PEN_BAGS, L_BUILD, L_INTEREST,
              L_FUELSTOCK, L_COUNT };   // fuel into the depot's stock (bought, less what went into the trucks)
inline bool ledgerInvest(int cat) { return cat == L_VEHSOLD || cat == L_SALVAGE || cat == L_VEHBUY || cat == L_BUILD || cat == L_FUELSTOCK; }
// The estimated maximum take-off weight (tonnes): landing fees are charged by it.
float mtowTonnes(const AircraftInfo* ac);
// How the passengers like the airport: 0 to 100 (sim_mood.cpp). Everybody who flies off, or walks out
// of the door after a flight, gives his opinion: it starts at kMoodBase and these things move it.
enum MoodReason { MR_LINES = 0, MR_SEAT, MR_LATE, MR_MISSED, MR_BAGWAIT, MR_BAGLOST, MR_SHOPS, MR_WC, MR_ACCESS, MR_COUNT };
constexpr float kMoodBase = 74, kMoodNeutral = 65;   // neutral: as many seats are sold as usual
const char* moodReason(int r, bool good);
// Where passengers go while they wait: rooms with a use, and the small things on the floor.
enum PlaceKind { PL_WC = 0, PL_CAFE, PL_RESTAURANT, PL_SHOP, PL_DUTYFREE, PL_LOUNGE, PL_VENDING, PL_WATER, PL_MONEY, PL_RENTAL, PL_COUNT };
struct PlaceDef { const char* name; float want; int stayMin, stayMax; float spend; };   // how many want it, how long they stay (seconds), what they leave there
const PlaceDef& placeDef(int kind);
constexpr int kAccessModes = 7;   // how people come and go: 0 = set down at the door by car, else a FreeKind (landside.h)
struct MoodBook {
    int n = 0;                         // passengers asked
    double sum = 0;                    // their opinions added up
    double by[MR_COUNT] = {};          // points each reason gave (+) or took (-)
    int hit[MR_COUNT] = {};            // ... passengers who complained about it
    int mode[kAccessModes] = {};       // how they came and left
    int visits[PL_COUNT] = {};
    double spent = 0;                  // in all of the shops and cafes
    int bagsOut = 0, bagsIn = 0, bagsMissed = 0;   // bags loaded, bags on the belts, bags that missed their flight
    double bagWait = 0;                // minutes at the belts, added up
    int bagWaits = 0;
    float avg() const { return n ? (float)(sum / n) : 0.0f; }
    void add(const MoodBook& o);
};
// What goes on at one car park or station (landside.h), by the id of its free zone.
struct LandUse {
    int id = 0;
    double cars = -1;                  // cars parked there (-1: not opened yet)
    int hour = -1, in = 0, out = 0;    // people who came and left with it this hour
    int day = -1, people = 0, peopleY = 0;        // ... today, the day before
    double income = 0, incomeY = 0;
};
enum VehKind { V_STAIRS = 0, V_BUS, V_FUEL, V_BAGS, V_TUG, V_KINDS };
struct DayBook {
    int day = 0;
    double v[L_COUNT] = {};
    int flights = 0, late = 0, standChanges = 0, downgrades = 0, groundWaits = 0, skyHolds = 0;
    double delayMin = 0, groundWaitMin = 0, skyHoldMin = 0;
    double fuelKg = 0;                 // fuel pumped into aircraft
    int pax = 0;                       // passengers carried (in and out)
    double vehWait[V_KINDS] = {};      // aircraft-minutes spent waiting for a vehicle of that kind
    double teamWait[2] = {};           // ... for a ramp team, for a cleaning team
    double borrowed = 0, repaid = 0;   // from and to the bank
    double gaPax = 0;                  // general aviation: visits (counted in flights too)
    MoodBook mood;                     // how the passengers liked it, and what they did here
    double income() const { double s = 0; for (int i = 0; i < L_INCOME_END; i++) s += v[i]; return s; }
    double cost() const { double s = 0; for (int i = L_INCOME_END; i < L_COUNT; i++) s += v[i]; return s; }
    // the operations alone, without what was bought, built or sold off
    double opIncome() const { double s = 0; for (int i = 0; i < L_INCOME_END; i++) if (!ledgerInvest(i)) s += v[i]; return s; }
    double opCost() const { double s = 0; for (int i = L_INCOME_END; i < L_COUNT; i++) if (!ledgerInvest(i)) s += v[i]; return s; }
    double invest() const { return v[L_BUILD] + v[L_VEHBUY] + v[L_FUELSTOCK] - v[L_VEHSOLD] - v[L_SALVAGE]; }
    void add(const DayBook& o);
};
struct AirlineBook { int flights = 0, late = 0, downgrades = 0, missed = 0, diverted = 0; double income = 0, penalty = 0, delayMin = 0; };

// How an airline gets on with the airport: 0 to 100, it starts at 50. Every visit moves it - up when
// the aircraft leaves on time, down when it is late, passengers are left behind, the stand is worse
// than contracted or a flight has to divert; high fees weigh on it. A good relation makes an airline
// stand higher fees and, at kHubRelation, want to make this airport its hub. A bad one ends contracts.
struct RelEvent { double t = 0; float d = 0; std::string why; };
struct Relation { float v = 50; std::vector<RelEvent> log; };   // the last few events, the newest last
constexpr float kHubRelation = 80, kHubLost = 55;    // a hub is offered from here on, and given up below this
constexpr float kRelRefuse = 20, kRelQuit = 10;      // it signs nothing new / ends what it has
constexpr int kMaxHubs = 2;
const char* relationName(float v);
enum HubState { HUB_NONE = 0, HUB_OFFERED, HUB_SIGNED };

// Somebody with a private aircraft asks for a parking place for longer: the day, the night or a few days.
struct GaRequest {
    int id = 0;
    const AircraftInfo* ac = nullptr;
    int livery = 0;
    std::string call, owner;
    double sta = 0, sdt = 0, until = 0;   // comes, leaves, waits for the answer until
};

// What happened while the player looked elsewhere: shown for a while in the 3D view.
enum NewsKind { NW_INFO = 0, NW_GOOD, NW_BAD, NW_HUB, NW_GA, NW_AIRLINE };
struct News { double t = 0; int kind = NW_INFO; int airline = -1; std::string text; };

// The people HR hires. Every position needs somebody, otherwise it stays closed.
enum StaffRole { SR_CHECKIN = 0, SR_GATE, SR_SECURITY, SR_POLICE, SR_RAMP, SR_DRIVER, SR_CLEANER, SR_COUNT };
struct StaffDef { const char* name; const char* where; int wage; };

// One line of what a parked aircraft needs. state: 0 not due yet, 1 in progress, 2 done, 3 waiting for something.
struct SvcLine { const char* name; int state; std::string text; float frac; };
// How one kind of desk or checkpoint is doing (for the COO's performance report).
struct QueueReport { int kind = 0; int positions = 0, open = 0, inLine = 0, longest = 0, served = 0; float avgWait = 0, maxWait = 0; };

// ---------------------------------------------------------------- flights

enum class Phase {
    Scheduled,   // not yet in the airport's airspace
    Holding,     // in the holding pattern, waiting for approach clearance
    Approach,    // on final
    GoAround,    // climbing away after a missed approach
    Rollout,     // on the runway, braking
    TaxiIn,
    Parked,      // on stand: the turnaround
    PushWait,    // ready, waiting for pushback clearance
    Pushback,
    StartUp,     // engines starting after the push
    TaxiOut,
    HoldShort,   // at the runway holding point
    LineUp,
    Takeoff,
    Climb,
    Done,
    Cancelled
};
const char* phaseName(Phase p);

struct RouteStep { int edge; bool fwd; float sEnd; };
// Where a taxi route crosses a runway strip: the aircraft holds short of it (its nose at sIn) until
// the tower clears it across, and the runway is not used for take-offs or landings until its tail is
// past sOut.
struct RwyCrossing { int rwy = -1; float sIn = 0, sOut = 0; bool cleared = false, done = false; double since = 0; };

// Wake turbulence categories, from the aircraft's size: 0 light, 1 medium, 2 heavy, 3 super.
int wakeCat(const AircraftInfo* ac);
const char* wakeName(int cat);
// Seconds between two aircraft using the same runway (or two parallel runways closer than 760 m):
// the leader's category first.
int arrivalSpacing(int leader, int follower);
int departureSpacing(int leader, int follower);
struct NodeEvent { int node; float s; bool locked = false, passed = false; };

struct Flight {
    int id = 0;
    std::string call;
    int airline = -1;            // -1 = general aviation
    int offer = -1;
    const AircraftInfo* ac = nullptr;
    int livery = 0;
    double sta = 0, sdt = 0;     // scheduled on-stand and off-stand times (seconds)
    double sta0 = 0, sdt0 = 0;   // ... as the airline asked for them (before the COO moved anything)
    int stand = -1;              // stand id
    int stand0 = -1;             // the stand the planner gave it first
    bool manualStand = false;    // the COO chose the stand
    int standChanges = 0;
    // waiting on the ground for a stand that is still occupied
    double pushFrom = 0;         // ready for pushback but the taxi route is not free since then
    int gHold = -1;              // >= 0: it stops at the end of this step of its route until the stand is free
    std::vector<RouteStep> restRoute;   // the part of the route that is not reserved yet
    std::vector<NodeEvent> restNodes;
    float sFinal = 0;
    double gSince = 0;           // since when it stands at the holding point (0 = not there)
    float gWaited = 0;           // seconds it waited on the ground for a stand
    bool ramp = false, cleanTeam = false;   // has a ramp team / a cleaning team
    double tSvc = 0;             // when the ramp team took it over
    Phase ph = Phase::Scheduled;
    AircraftPose pose;
    float v = 0;
    std::string status, wait, plan, note;
    double waitSince = 0, holdFrom = 0, notBefore = 0;
    int goArounds = 0;

    // runway
    int rwy = -1, rwyDir = 0;    // runway index, 0 = from a towards b
    std::vector<RwyCrossing> xings;   // other runways its taxi route crosses
    float x = 0;                 // approach: distance to go to the aiming point
    bool decided = false;
    float rollDecel = 2;
    float rollTrans = 0;   // metres after touchdown before the wheel brakes go on hard
    // ground path
    std::vector<Vec2> path;
    std::vector<float> cum, vlim, segV;
    std::vector<int> pmap;       // the points the path was built from -> the rounded path's points (finishPath)
    float s = 0, sStop = 0, sHold = -1, sLine = 0;
    bool reverse = false;
    std::vector<RouteStep> route;
    int routeIdx = 0;
    int exclEdge = -1;
    std::vector<NodeEvent> nodes;
    int entryNode = -1, tailNode = -1, tailEdge = -1;
    float tailDist = 0, swing = 0, swingFrom = 0, sExcl = 0;
    bool needSwing = false, backtrack = false;
    std::vector<Vec2> resume;    // from the end of the pushback forward to the next taxi node
    int resumeStep = 0, resumeNode = -1;

    // turnaround
    double tPark = 0, tPhase = 0, tReady = 0, tBoard = 0, tBags = -1;
    float deb = 0, brd = 0, bagOff = 0, bagOn = 0, fuel = 0, clean = 0, bridge = 0;
    bool connected = false, doorsClosed = false, paid = false, crewOff = false, crewOn = false;
    int vStairs = -1, vBus = -1, vFuel = -1, vBags = -1, vTug = -1;
    bool wantStairs = false, wantBus = false, wantFuel = false, wantBags = false, wantTug = false;
    int streamDeb = -1, streamBrd = -1;
    double tDebEnd = 0, tBoardPlan = 0;
    double tRwyFree = 0;         // estimate: when it will have left the runway
    bool brdOpen = false, bagsOut = false;
    int debTotal = 0;            // passengers that had to get off (0 when the day starts on stand)

    // what this flight carries (set when it is planned)
    int paxIn = 0, paxOut = 0;   // passengers it brings and takes away
    int cabin = CAB_STANDARD;
    float fuelKg = 0;            // the fuel it takes on here (0 = it carries enough for the way back)
    float fuelGot = 0;           // ... pumped so far
    float rwyNeed = 0;           // the runway length it needs for its route
    int fuelTrucks = 0;          // fuel trucks that have come to it
    // apron buses carry kBusSeats at a time: a flight on a remote stand needs several loads
    struct BusTrip { int veh = -1; int n = 0; int stream = -1; bool there = false, board = false; int door = 0; };
    std::vector<BusTrip> busTrips;   // buses on their way with a load (to the terminal, or to the aircraft)
    int vBusNext = -1;           // the next bus, waiting beside the stand for its turn
    int busDoor = 0;             // the door (0 = the front one) the bus that loads at the gate will drive to
    // The further doors of a big aircraft. On a stand without a bridge each has a stair truck of its own (and
    // on a remote stand buses of its own); at a double bridge there is one: the second tunnel. The front
    // door is vStairs, vBus, streamDeb, debLoad.
    struct DoorWork {
        int door = 1;            // index into aircraftDoors()
        int vStairs = -1, vBus = -1;
        bool up = false;         // the stairs are in place (the tunnel has docked)
        int stream = -1, load = 0, board = -1;   // passengers getting off here, how many, and the stream of those getting on
        double tEnd = 0;         // when the last one steps off
    };
    std::vector<DoorWork> more;
    bool lifted = false;         // taken out of the game (Sim::flyAway): it climbs away from where it stood
    double through = 0;          // until then it does not give way: the lock it is part of has lasted too long (breakLocks)
    int served = 0;              // how it is served: 1 by apron bus, 2 not (0 = not known yet). The player may rebuild the stand meanwhile
    float brdSeen = -1;          // how many were aboard when that last changed, and when: an aircraft never waits for ever
    double brdAt = 0;
    int lackKind = -1;           // the kind of vehicle it waited for last, and when
    double lackAt = 0;
    template <class Fn> void eachVehicle(Fn fn) {   // every vehicle that works for it
        fn(vTug); fn(vStairs); fn(vFuel); fn(vBags); fn(vBus); fn(vBusNext);
        for (auto& d : more) { fn(d.vStairs); fn(d.vBus); }
        for (auto& t : busTrips) fn(t.veh);
    }
    int debBase = 0;             // arriving passengers that left in earlier bus loads
    int debLoad = 0;             // ... in the load that is filling now
    int gateBase = 0;            // departing passengers that went through the gate into earlier buses
    int gateLoad = 0;          // passengers given to the bus that loads at the gate now
    double gateLast = 0;       // when the last of them walked out to it
    bool busBoard = false;     // boarding by bus: who is through the gate waits at the door for the next bus     // how many more the gate agents may let through (the seats left in the bus at the gate)
    int brdDone = 0;             // boarded from buses that have left again
    std::vector<int> termStreams;   // streams whose walkers step into the terminal at their end

    // passengers inside the terminal (sim_pax.cpp)
    int gateTerm = -1, gateItem = -1;   // the gate they use (terminal index, item id); -1 = not followed indoors
    int arrGate = -1;            // the gate arriving passengers come in through (the lower floor of a two-floor bridge)
    // the terminal its passengers come in and go out through, check in and collect their bags: the
    // gate's own, or - for a satellite without an entrance - the one an airside connector joins it to
    int landTerm = -1;
    bool paxInit = false;        // the departing passengers exist
    bool gateOpen = false;       // the gate desks take passengers
    bool ciOpen = false, ciDone = false, cutDone = false, lastCall = false;
    int paxDep = 0;              // departing passengers booked
    int paxGate = 0;             // ... of them through the gate
    int paxPre = 0;              // ... of them already aboard when the day started
    int paxMissed = 0;           // ... left behind
    int paxNoShow = 0;           // ... of those: had not checked in yet
    bool ciCut = false;          // those who have not checked in are not waited for any more
    double tThrough = 0;         // when the last one went through the gate
    int debSpawned = 0;          // arriving passengers that have stepped into the terminal
    int streamGate = -1;         // the stream that takes the passengers coming through the gate
    int belt = -1;               // baggage belt of the arriving passengers
    std::vector<int> desks;      // check-in lines given to this flight
    // baggage, piece by piece. Departing: dropped at check-in, sorted in the baggage hall of the terminal, driven out
    // by the baggage train, loaded. Arriving: unloaded, driven to the hall, then out on the belt one after the other.
    int bagChk = 0;              // checked in
    float bagSort = 0;           // ... of them sorted: ready to be driven out
    int bagLoad = 0;             // ... of them in the hold
    int bagCarry = 0;            // ... on the train at the aircraft now
    float bagMove = 0;           // ... of those already lifted in
    int bagMiss = 0;             // left behind in the hall
    int bagTrips = 0;            // trains that have come for them
    float beltOut = 0;           // arriving bags that have come out on the belt
    std::string owner;           // private aircraft: who comes
    bool rest = false;           // it stays long and everything is done: nobody works at it until shortly before it leaves
    bool gateMoved = false;      // it was sent to another ground gate because its own was still taken
};

// ---------------------------------------------------------------- vehicles and people

struct SimVehicle {
    int kind = V_TUG;
    Vec2 home, pos;
    float homeRot = 0, rot = 0, v = 0, sill = 3;
    int flight = -1;             // flight it works for (-1 = idle)
    int localStand = -1;         // stand-based equipment (airport without a vehicle park of this kind)
    int state = 0;               // 0 at home, 1 driving to the job, 2 at the job, 3 driving home
    std::vector<Vec2> path;
    std::vector<float> cum;
    float s = 0;
    bool attached = false;       // pushback tug coupled to the aircraft
    Vec2 cart[3];
    float cartRot[3] = {0, 0, 0};
    float finalRot = 0;
    std::vector<Vec2> exitPath;  // the way out of the stand again (first leg in reverse gear)
    float revUntil = 0;
    int pauseIdx = -1;           // path point where it stops for a while (bus at the bus gate)
    float pause = 0;
    bool atPause = false;
    bool working = false;        // beacon on
    std::vector<unsigned char> anchor;   // per path point: 1 = a fixed point (stop, way into a stand, home): the way is planned up to it
    float bayFront = 4, bayBack = 6;     // its parking bay: how far it reaches ahead of / behind home (it leaves forwards, backs in)
    float bayOut() const { return bayFront + (bay >= 0 ? kBayOut : 5.0f); }   // where it turns, ahead of home
    float revFrom = 1e9f;        // from here on along the path it drives backwards (backing into its bay)
    float blocked = 0;           // seconds it has stood behind another vehicle
    int blockedBy = -1;          // ... that one (index into the vehicles)
    float ghost = 0;             // seconds left in which it no longer waits for other vehicles (a deadlock is broken)
    Vec2 stopAt;                 // the bus: its place at the bus gate
    bool hasStop = false;
    float tank = 0;              // fuel truck: kilograms in its tank
    bool refuel = false;         // fuel truck: its stop on the way home is the depot (it fills up there)
    int aboard = 0;              // apron bus: passengers inside
    int park = -1;               // the vehicle park it belongs to (index), -1 = none
    int bay = -1;                // ... and its bay there (index into the bays)
};

constexpr double kDoubleBridgeFee = 0.25;  // what an airline pays on top of the stand's price when a wide-body uses both tunnels
constexpr double kConcession = 0.25;     // the airport's share of what is spent in shops and cafes (besides the rent)
constexpr int kTrainBags = 160;          // bags one baggage train carries
constexpr double kBagShare = 0.7;        // of the passengers who check in at a desk or a machine have a bag
constexpr int kBusSeats = 40;            // passengers one apron bus carries
constexpr float kTruckTank = 40000.0f;   // kilograms of fuel one fuel truck carries

// Where ground vehicles may drive (sim_drive.cpp): the aprons, the vehicle parks and the service
// roads, as a grid of 3 m cells - never a building, a runway or a stand other than the one they
// serve. route() finds the way around the boxes in `avoid` (vehicles standing still).
struct GroundBox;
struct DriveGrid {
    float cell = 3.0f;
    Vec2 org;
    int w = 0, h = 0;
    std::vector<unsigned char> flag;   // 1 = vehicles may drive here, 2 = a parking bay (they drive round it when they can)
    std::vector<short> stand;          // the stand a cell belongs to (-1 none): only for that stand's vehicles
    void build(const Airport& ap);
    int cellAt(Vec2 p) const;
    Vec2 centre(int c) const;
    bool open(int c, int standA, int standB, const std::vector<unsigned char>* blocked = nullptr) const;
    bool route(Vec2 from, Vec2 to, int standA, int standB, const std::vector<GroundBox>& avoid, std::vector<Vec2>& out) const;
    bool reach(Vec2 from, Vec2 to, int standA, int standB) const;
};
// Stands the service vehicles cannot drive to from their vehicle park on aprons and service roads,
// and what to do about it. Empty = every stand is reached (or there is nothing to check).
std::string vehicleReachProblem(const Airport& ap);

enum Role { R_PAX = 0, R_BUSINESS, R_AGENT, R_SECURITY, R_POLICE, R_CREW, R_PILOT, R_RAMP, R_FUEL, R_STAFF };

struct SimPerson {
    Vec2 pos;
    float h = 0, rot = 0, phase = 0;
    int role = R_PAX;
    unsigned seed = 0;
    bool walking = true;
    int gesture = 0;             // 1 = marshalling wands
    int carry = 0;               // passengers: 1 a cup in the hand, 2 a shopping bag (added up); 4 no suitcase any more (checked in)
    int floor = -1;              // -1 = outdoors, otherwise the terminal floor the person is on
    bool seated = false;
    int pax = -1;                // a passenger inside a terminal: the handle for Sim::paxInfo
};

// What takes up space on the ground (sim_clear.cpp): oriented boxes, c = centre, ax = unit vector
// along the length, hl / hw = half length / half width.
struct GroundBox { Vec2 c, ax; float hl, hw; };
bool boxesOverlap(const GroundBox& a, const GroundBox& b);
// An aircraft: fuselage, wings, tailplane. grow = a safety margin added all round.
void aircraftBoxes(const AircraftInfo* ac, Vec2 pos, float rot, std::vector<GroundBox>& out, float grow = 0);
void vehicleBoxes(const SimVehicle& v, std::vector<GroundBox>& out, float grow = 0);
// Two things in each other's space right now: indexes into flights or vehicles.
struct GroundOverlap { int a = -1, b = -1; bool vehA = false, vehB = false; Vec2 at; std::string text; };

// The apron bus at a stand stops beside the foot of the stairs, this far ahead of the door: clear of
// the lane the stair truck comes in by.
constexpr float kBusAhead = 8.5f;

// Jetway geometry of a stand (shared by the 3D view and the passenger paths).
// (second: the second tunnel of a double bridge, to the second door ahead of the wing)
struct JetGeom { bool ok = false; Vec2 gate, out, rotunda, cab, door; float hGate = 0, hDoor = 3.4f; };
JetGeom jetGeom(const Airport& ap, const Stand& s, const AircraftInfo* ac, bool second = false);
float floorBaseOf(const PolyArea& t, int fi);
// Stands without a bridge or a gate nearby: where their passengers go through the terminal wall.
bool standWalkDoor(const Airport& ap, const Stand& s, Vec2& pos, Vec2& out);

// ---------------------------------------------------------------- the simulation

struct PaxWorld;   // every passenger inside the terminals (sim_pax.cpp)
struct PaxOps;
// A check on the passengers' books. outside: people who stand outside the walls of their terminal
// (and are not walking in or out of a door); lost: booked passengers that nobody can account for -
// not aboard, not in the building, not counted as left behind. Both must be 0 at all times.
struct PaxAudit { int outside = 0, lost = 0; };
struct PaxCount { int inside = 0, queuing = 0, seated = 0, standing = 0, walking = 0, visiting = 0, outside = 0; };   // visiting: in shops, cafes, WCs; outside: on the way between the door and a car park or station

class Sim {
public:
    Sim();
    // Call whenever operations are shown. When the design was edited it rebuilds what changed and
    // keeps the aircraft, vehicles and passengers (see refresh()).
    void attach(const Airport* ap, const std::string& savePath);
    // Another airport is loaded into the same Airport object: the next attach() starts from nothing.
    void forget() { fresh_ = true; }
    void update(float realDt);

    // clock, weather
    double now = 6.5 * 3600;
    int speedIdx = 0;
    bool paused = false;
    float speed() const;                  // simulated seconds a second, as chosen
    static constexpr int kSpeeds = 8;     // x1 2 5 15 60 120 300 600
    float realSpeed = 0;                  // ... and as it really runs: from x120 on a full airport may ask more of the computer than it has
    void faster();
    void slower();
    float windDir = 250, windSpd = 5;     // where the wind comes from (compass degrees), m/s
    // ---- the runways, run by the tower. Every runway lands and takes off into the wind (parallel
    // ones the same way); what each one is used for is the COO's choice (AUTO decides by itself).
    enum { RM_AUTO = 0, RM_MIXED, RM_ARR, RM_DEP, RM_CLOSED, RM_COUNT };
    static const char* rwyModeName(int m);
    std::map<int, int> rwyModes;          // runway id -> RM_..., missing = RM_AUTO (saved with the operations)
    int rwyModeOf(int ri) const;
    void setRwyMode(int ri, int mode);
    std::vector<int> rwyUse;              // per runway now: bit 1 = arrivals, bit 2 = departures, 0 = not in use
    std::vector<int> rwyDirs;             // per runway now: 0 = towards its end b, 1 = towards a
    std::string runwayName() const;       // the runways in use, e.g. "27L ARR  27R DEP"
    std::string rwyEndName(int ri, int dir) const;   // "27R"
    // How two runways depend on each other: 0 not at all, 1 they cross (one at a time), 2 parallel
    // closer than 760 m (wake turbulence spacing as if one runway), 3 parallel 760 to 1035 m apart
    // (approaches staggered), 4 parallel 1035 m or more apart (independent).
    int rwyRelation(int ri, int rj) const;
    std::string rwyRelationText(int ri, int rj) const;
    std::string rwyStatus(int ri) const;  // what the runway is doing right now
    int rwyQueue(int ri, bool arrivals) const;   // aircraft due to use it next
    int rwyCrossings(int ri) const;       // aircraft crossing it or waiting to
    double money = 250000;
    int handled = 0, goArounds = 0, diverted = 0;

    // ---- money: a new airport, building, the fees, the bank (sim_money.cpp)
    // A new airport: its start budget, nothing built, signed, hired or bought yet (the books empty).
    void newGame(double budget, bool sandbox);
    // Reads the saved operations of the airport at savePath (once): the cash is known in the editor.
    void bindSave(const std::string& savePath);
    // The operations do not write to that file any more (saved games: savegame.h).
    void detachSave() { savePath_.clear(); stateLoaded_ = true; }
    bool sandbox = false;                 // money never runs out (the books still show it all)
    double paidValue = -1;                // what the built airport has been paid for (-1 = an airport from before building cost money: taken as paid)
    double unpaidBuild(const Airport& a) const;   // what the changes since then cost (< 0: something was pulled down)
    // May the changes be built? Empty = yes, else why not.
    std::string buildProblem(const Airport& a) const;
    void payBuild();                      // pays for the changes (attach() does it)
    float tariff = 1.0f;                  // the airline fees against the list prices (CFO)
    float gaTariff = 1.0f;                // ... the general-aviation fees
    void setTariff(float v);
    void setGaTariff(float v);
    double loan = 0;                      // owed to the bank
    double creditLimit() const;           // the most the bank lends (loan and overdraft together)
    double creditLeft() const;            // what can still be borrowed
    std::string borrow(double amount);
    std::string repay(double amount);
    static double loanRate();             // a year, on the loan
    static double overdraftRate();        // a year, on cash below zero
    bool broke() const;                   // the bank lends no more: nothing is bought, nothing is built
    // Money per day as it goes now: the signed contracts' fees, general aviation, rent and shops
    // against wages, upkeep and interest.
    struct Forecast { double airlines = 0, ga = 0, rent = 0, shops = 0, fuel = 0, hubs = 0, wages = 0, upkeep = 0, interest = 0;
                      double in() const { return airlines + ga + rent + shops + fuel + hubs; } double out() const { return wages + upkeep + interest; } };
    Forecast forecastDay() const;
    // What one turnaround of an aircraft brings, fee by fee (at today's fee level): for the panels.
    struct Fees { double landing = 0, pax = 0, stand = 0, parking = 0, handling = 0, fuel = 0, night = 0;
                  double total() const { return landing + pax + stand + parking + handling + fuel + night; } };
    Fees turnFees(const AircraftInfo* ac, int cabin, int paxIn, int paxOut, int standCls, double stayMin, float fuelKg) const;
    static double nightFee(const AircraftInfo* ac, double stayMin);   // for a long stay (over five hours), on top of the parking, at the list prices
    // General aviation: the private aircraft that come, and what they pay.
    double gaDemand() const;              // visits a day the GA stands would get at today's fees (the fee level scares some away)
    Fees gaFees(const AircraftInfo* ac, double stayMin, float fuelKg) const;
    double concessionPerPax() const;      // what a departing passenger leaves in the shops for the airport (as it was the last days, else about)
    // ---- what passengers and airlines think of the airport (sim_mood.cpp)
    float paxMood = kMoodNeutral;         // the last thousand or so passengers
    float airlineMood() const;            // the airlines that fly here, by their flights; 50 = nobody does yet
    double demand() const;                // seats sold against the usual: 1 = as usual, happy passengers come back
    void opinion(float v, const float by[MR_COUNT]);   // one passenger has left
    std::string moodAdvice(int* reason = nullptr) const;   // the thing that spoils it most, and what to do; "" = nothing
    // ---- car parks and stations
    LandUse landUse(int id) const;
    LandUse& landBook(int id);            // ... to write into: today's line is started by itself
    std::vector<LandUse> landUses;
    // ---- the baggage halls: bags a terminal sorts an hour (by hand, and with sorting machines), bags waiting
    int sortPerHour(int term) const;
    int bagsWaiting(int term) const;
    std::string bagWarning() const;
    double shopArea() const;              // square metres of shops, cafes ... that have a tenant (sim_pax.cpp)
    std::string moneyNote;                // the last thing the money did on its own (contracts ended by the fees ...)

    // ---- private aircraft (general aviation). They park on the GA stands; with gaShare also on remote
    // and contact stands of the airlines while no flight is planned there.
    bool gaShare = true;
    bool gaAuto = false;                  // requests for a longer stay are accepted by themselves
    std::vector<GaRequest> gaRequests;
    std::string answerGa(int id, bool yes);
    double gaRequestFee(const GaRequest& r) const;   // what the whole visit pays
    int gaStands(int* linked = nullptr) const;       // stands for private aircraft, and how many of them have a taxi path
    int gaSharedStands() const;                      // airline stands they may use besides
    std::string gaProblem() const;                   // why no private aircraft come, and what to do; empty = they do

    // ---- how the airlines get on with the airport, and the hubs (sim_market.cpp)
    std::vector<Relation> relations = std::vector<Relation>(kAirlineCount);
    void relate(int airline, float d, const std::string& why);
    float maxTariffOf(const Offer& o) const;         // the fee level it stands, with its relation
    int hub[kAirlineCount] = {};                     // HubState
    int hubs() const;
    double hubPay(int airline) const;                // what a hub airline pays a day for its base here
    // ---- the market lives: every few hours an airline goes over its offers - new routes, routes that are
    // gone, more or fewer flights a day. Contracts too: an airline that is content asks for more flights
    // (the player answers), one that is not flies less.
    bool liveMarket = true;                          // false = the offers stay as they are (tests)
    std::vector<MarketEvent> market;                 // the latest changes, the newest last
    unsigned marketNo = 0;                           // how many there have been
    std::string answerAsk(int offer, bool yes);      // a signed contract: more flights a day, as the airline asked
    int asking() const;                              // contracts whose airline waits for such an answer
    // An aircraft that is stuck for no fault of the player's is taken out of the game: it lifts off from where it
    // stands, the visit counts as a perfect one - everybody aboard, on time, paid in full. Returns what happened.
    std::string flyAway(int flightId);
    std::string answerHub(int airline, bool yes);    // takes or declines the offer; yes = false on a hub: gives it up
    std::string hubNeeds(int airline) const;         // what is still missing before it asks, "" = nothing
    std::vector<News> news;
    unsigned newsNo = 0;                             // how many there have been (the screen shows the new ones)
    void tell(int kind, const std::string& text, int airline = -1);
    // The unsigned offers that pay best a day and fit the stands that are free, signed one after the
    // other: up to n of them. Returns what happened.
    std::string signBest(int n);
    // The next one signBest would take, with its slots moved by `shift` minutes to where there is room on
    // the stands and on the runway. offer -1 = none.
    struct Pick { int offer = -1, shift = 0; };
    Pick bestOffer() const;
    // Landings and take-offs planned in the busiest hour of the day (a sliding one) with the signed
    // contracts, and with one more (also >= 0); at = its first minute. And how many the runways take.
    int busiestHour(int also = -1, int* at = nullptr, int alsoShift = kOwnShift) const;
    static constexpr int kOwnShift = 99999;
    int hourlyCapacity() const;

    // ---- open or closed. A closed airport gets no aircraft at all. Opening it starts the schedule:
    // the first flights arrive three quarters of an hour later, in the order of their slots.
    bool opened = false;
    // warm = the old way of starting, for tests and pictures: every stand is occupied at once.
    void setOpen(bool on, bool warm = false);
    std::string openProblem() const;      // what is still missing before it can open, empty = nothing
    std::vector<std::string> openChecklist(std::vector<int>* state = nullptr) const;   // every line of the check, state 0 ok / 1 advice / 2 missing

    // ---- the aircraft market: which types fly in this year, and who offers them
    int year = 2026;
    void setYear(int y);
    // Why a type on a route of distKm cannot use this airport (stand, taxi path, runway, fuel), empty = it can.
    // intl: 1 international, 0 domestic, -1 either.
    std::string typeProblem(const AircraftInfo* ac, float distKm, int intl = -1) const;
    int offerPax(int i) const;            // passengers per flight (cabin seats x the usual load)

    // ---- the vehicle fleet (COO). The vehicles stand in the vehicle parks.
    int fleet[V_KINDS];
    bool autoFleet = true;                // the COO buys what the stands need
    // How an aircraft on a stand without a bridge is served, by its size (0: up to code C, 1: code D and E,
    // 2: code F): how many stair trucks come to it (one a door), how many apron buses drive for it at once.
    int svcStairs[3] = {1, 2, 3}, svcBuses[3] = {2, 4, 6};
    static int sizeGroup(char code) { return code <= 'C' ? 0 : code <= 'E' ? 1 : 2; }
    static int maxStairs(int group) { return group == 0 ? 2 : group == 1 ? 3 : 4; }
    static constexpr int kMaxBuses = 8;
    std::string setService(int group, int stairs, int buses);   // what it means, for the status line
    int doorsFor(const Flight& f, const Stand& s) const;        // doors it uses at the same time there
    static int vehiclePrice(int kind);
    static const char* vehicleName(int kind);
    int fleetNeed(int kind) const;        // what the stands ask for
    int fleetParked(int kind) const;      // ... of the owned ones, how many found a bay
    int parkBays() const;                 // bays in all vehicle parks
    std::string buyVehicle(int kind);     // what happened, for the status line
    std::string sellVehicle(int kind);
    std::string fleetWarning() const;

    // ---- fuel (CFO). Bought from outside into the depots, sold into the aircraft by the fuel trucks.
    double fuelStock = 0;                 // kilograms in the depots ...
    double fuelStockCost = 0;             // ... what they and the fuel trucks hold was bought for
    bool autoFuel = true;                 // the CFO orders when the depots run low
    double fuelCapacity() const;          // what the depots hold (0 = no depot)
    double fuelPrice() const;             // today's buying price per kilogram
    static double fuelPriceOn(int day);   // ... of any day
    double fuelSellPrice() const;         // what the airlines pay per kilogram into the aircraft: today's price and a fee
    double fuelSellPriceGA() const;       // ... and private aircraft (a bigger fee)
    std::string buyFuel(double kg);
    void sellFuel(double kg, bool ga);    // into an aircraft: the sale, and what that fuel cost (the stock is the depot and the trucks)
    std::string fuelWarning() const;

    // ---- the COO: operating times, and changes to single flights and contracts
    int opt[OT_COUNT];
    static const OpTimeDef& optDef(int i);
    void setOpt(int i, int v);
    bool shiftOffer(int i, int minutes);              // moves every slot of a contract
    // what: 0 = arrival time (the whole rotation moves), 1 = departure time, 2 = next / previous stand.
    // Returns what happened, for the status line.
    std::string moveFlight(int flightId, int what, int delta);
    void flightServices(const Flight& f, std::vector<SvcLine>& out) const;   // what the aircraft needs and waits for
    void queueReports(std::vector<QueueReport>& out) const;                  // lines and waiting times, by kind of desk
    int standsOfClass(int cls, bool intl) const;

    // ---- the CFO: the books
    std::vector<DayBook> books;           // one per day, the last one is today
    DayBook total;                        // the days that are older than those in 'books'
    DayBook sumDays(int n) const;         // the last n days added up; n <= 0 = all time
    std::vector<AirlineBook> airlineBook = std::vector<AirlineBook>(kAirlineCount);
    static const char* ledgerName(int cat);
    void book(int cat, double amount);    // amount > 0: income is added to the cash, a cost is taken from it
    DayBook& today();
    float standFee(const AircraftInfo* ac, int cls) const;   // what an airline pays for one turnaround on a stand of that class
    float downgradeFee(const AircraftInfo* ac, int steps) const;
    double wagesPerDay() const;
    double upkeepPerDay() const;

    // ---- HR: the staff
    int hired[SR_COUNT];
    bool autoHire = true;                 // the HR manager keeps every position filled
    static const StaffDef& staffDef(int role);
    int staffNeed(int role) const;
    int staffPeak[SR_COUNT] = {};         // the most that were at work at the same time today
    int peakDay = -1;        // positions the airport has
    int staffBusy(int role) const;        // of the hired people: at work right now
    void hire(int role, int delta);
    std::string staffWarning() const;     // the most urgent shortage, empty = none
    void saveState() const;               // contracts, times, staff and the books (next to the airport file)

    // contracts
    std::vector<Offer> offers;
    static const Airline& airline(int i);
    // Empty = can be signed. conflicts = flights of the offer that find no free stand in their slot,
    // downgrades = flights that only find a stand of a worse class than the airline asks for.
    std::string offerProblem(int i, int* conflicts = nullptr, int* downgrades = nullptr) const;
    void setOffer(int i, bool on);
    float offerIncome(int i) const;       // per turnaround, at today's fee level
    int offerByKey(const std::string& key) const;

    // state for drawing
    const Airport* ap = nullptr;
    std::vector<Flight> flights;
    std::vector<SimVehicle> vehicles;
    const Flight* flightOnStand(int standId) const;   // aircraft physically on the stand
    const Flight* flightById(int id) const;
    void people(std::vector<SimPerson>& out) const;
    bool onGround(const Flight& f) const;
    bool visible(const Flight& f) const;
    std::string graphReport() const;      // what is connected, for the schedule screen
    std::string clockText() const;
    static std::string hhmm(double t);
    std::string dump() const;             // every flight in one line, for the self-test
    int vehiclesFree(int kind) const;
    // Aircraft and vehicles that are in each other's space right now (sim_clear.cpp). A vehicle at
    // work at its own aircraft does not count.
    void overlaps(std::vector<GroundOverlap>& out, bool withVehicles = true) const;

    // passengers inside the terminals
    int secBreaches = 0;                  // boarded without a security check
    int borderBreaches = 0;               // crossed the border without passport control
    int missedPax = 0;                    // left behind by their flight
    int trapped = 0;                      // found no way to where they had to go
    int respawned = 0;                    // ended up where nobody can be (a wall was drawn there) and were put back at their gate
    static double missedPenalty(const Flight& f);   // what the passengers it left behind cost the airport
    double paxWaitUntil(const Flight& f) const;     // how long it waits for passengers who have checked in
    int offroad = 0;                      // vehicle trips that found no way on aprons and roads (drove over the grass)
    std::string offroadWhy;               // ... the last one: where to
    std::string separationWarning() const;   // aircraft in each other's space right now, empty = none
    PaxCount paxCount() const;
    PaxAudit paxAudit() const;
    float rentPerDay() const;             // what the tenants of shops, cafes ... pay
    // What a check-in desk, gate desk or checkpoint is doing right now (for labels). Empty = nothing to say.
    std::string deskLabel(int termId, int itemId) const;
    int lineAt(int termId, int itemId) const;          // people in the line of that object
    std::string paxWarning() const;       // the most urgent passenger problem, empty = none
    std::string flightPax(const Flight& f) const;      // where the passengers of a flight are
    std::string paxDump() const;          // counts and line lengths, for the self-test
    std::string groundDump(int flightId) const;   // a taxiing flight's junctions and who holds them (tests)
    // One passenger (SimPerson::pax + seed): what they are doing, have done and want next.
    // False = that passenger has left the building.
    bool paxInfo(int idx, unsigned seed, std::vector<std::string>& lines, Vec2* pos = nullptr, int* floor = nullptr, float* h = nullptr,
                 int* flightId = nullptr) const;

private:
    friend struct PaxOps;
    friend struct SimIO;                               // the saved games (savegame_sim.cpp)
    void paxIo(h5::File& f, bool write);               // ... the passengers (sim_pax.cpp)
    void signatures();                                 // what the design looks like now (sigGraph ...)
    std::shared_ptr<PaxWorld> pw;
    void paxReset();
    void paxRehome();                                  // the terminals were edited: everybody stays (sim_pax.cpp)
    void paxUpdate(float dt);
    void paxSync();                                    // the walking grids may have been built again since the last frame
    void paxGate(Flight& f) const;                     // which gate the flight's passengers use
    void standGate(Flight& f) const;                   // ... the one that goes with its stand
    int groundGate(const Flight& f, const Stand& s, bool onlyFree) const;   // the free ground gate that suits the flight best (-1 = none)
    static int gateAgentsWanted(int pax);
    void paxPeople(std::vector<SimPerson>& out) const;
    float paxBoardSecs(const Flight& f) const;         // seconds per passenger at the gate
    std::vector<signed char> standServe;  // per stand index: 1 = domestic flights, 2 = international ones, 3 = both (Airport::standServes)
    std::vector<float> standPathW;        // per stand index: the widest aircraft path from a runway to it (its narrowest piece), 0 = none
    mutable std::vector<OfferCheck> offerCache_;
    std::set<std::string> offerKeys_;     // (buildMarket)
    // one whole day of the signed contracts (basePlan): per stand the times it is taken, how many of
    // their flights found no stand, per offer how many of its own found none / a worse one
    mutable unsigned baseVer_ = 0;
    mutable int baseFail_ = 0;
    mutable std::vector<std::vector<std::pair<double, double>>> baseBusy_;
    mutable std::vector<int> baseOwnFail_, baseOwnDown_;
    void basePlan() const;
    int bestFreeStand(int offer, double a, double d, const std::vector<std::vector<std::pair<double, double>>>* extra, int* cls) const;
    void fitOffer(int i, int* fail, int* down, int shift = kOwnShift) const;
    std::string offerBar(int i) const;    // why it cannot be signed whatever the stands do (the type, the fees, the relation, no hub)
public:
    int plannedStands() const;   // airline stands that get flights in a whole day of the signed contracts
private:
    mutable unsigned planVer_ = 1;        // goes up whenever the contracts, the stands or the times change
    float clearMax_ = 52;                 // how far short of a junction to wait for the widest aircraft that may cross it
    bool junctionNode(int n) const;       // where other traffic can come in: a junction, a stand, a runway
    std::vector<int> pushNodes;           // planDeparture: the junctions a push stands on
    const Flight* junctionTaken(int n, const Flight& f) const;   // who holds the junction or stands on it (null = free for f)
    bool warm_ = false;                   // the next plan starts with every stand occupied
    bool fleetInit = false, fuelInit = false;
    struct Bay : ParkBay { int park = -1; };
    std::vector<Bay> bays_;               // every parking bay of the vehicle parks
    std::vector<int> depots_;             // indexes into ap->vparks: the fuel depots
    double autoBuyAt_ = 0;
    void buildMarket();
    void flightNumbers(Flight& f) const;  // passengers, fuel and runway of a flight, from its contract
    void planFlights(double from);        // (re)plans the scheduled flights from that time on
    void fleetTick();
    void fuelTick();
    bool depotBayOf(const SimVehicle& v, Vec2& pos, float& rot) const;
    bool hrInit = false;                  // the staff numbers were set once
    int need_[SR_COUNT] = {0, 0, 0, 0, 0, 0, 0};
    double upkeep_ = 0;
    int servicesOpen(int role, int* positions = nullptr) const;   // staffed desks / lanes / booths of a role
    void paxStaffNeed(int need[SR_COUNT]) const;
    struct DepPlan { std::vector<RouteStep> best; float cost = 1e18f; int entry = -1; bool bt = false; int nk = -1, altEdge = -1, kStep = 0; int rwy = -1, dir = 0; };
    // ri < 0: the best runway that is open for departures.
    bool departPlan(const Flight& f, DepPlan& d, int ri = -1) const;
    int holdStep(const Flight& f, const std::vector<RouteStep>& r, const Flight& holder, int ri) const;
    double offEst(const Flight& d) const;
    void groundHold(Flight& f, bool tick);
    bool replanFromHold(Flight& f, int standId);
    void standChoices(const Flight& f, bool nowFree, std::vector<int>& out) const;
    void settle(Flight& f);               // the airline pays for the turnaround
    int teamsBusy(bool cleaning) const;
    const char* lackOf(int kind) const;   // why acquire() gave no vehicle
    void mgmtReset();
    void mgmtTick(float h, bool tick);
    struct Node { Vec2 p; std::vector<int> edges; int rwy = -1; float rwyU = 0; int stand = -1; int owner = -1; };
    struct Edge { int a = 0, b = 0; std::vector<Vec2> pts; float len = 0; int dir = 0; int rwy = -1; float width = 20; std::string name; };
    struct Stream {
        int flight = -1;
        std::vector<Vector3> pts;         // x, y on the map, z = height
        std::vector<float> cum;
        std::vector<double> start;        // per walker
        std::vector<signed char> where;   // per path point: -1 outdoors, -2 hidden (inside a bridge or bus), else floor
        float holdS = -1;                 // distance along the path where walkers wait (-1 = nowhere)
        float gap2 = 1;                   // seconds between walkers when the wait ends
        int holdTag = -1;
        float holdH = 0;
        bool done = false;
        float speed = 1.35f;
        int role = -1;                    // -1 = mixed passengers
        unsigned seed = 0;
        double holdUntil = -1;            // walkers wait at the end (baggage reclaim) until then
        Vec2 crowdAt, crowdF;             // where they wait
        float crowdW = 0, crowdD = 0;
        bool crowd = false;
        bool open = false;                // walkers are still being added (passengers coming through the gate)
    };

    std::string savePath_;
    bool stateLoaded_ = false;            // the saved operations were read (bindSave / attach)
    void moneyTick(float h, bool tick);   // interest, the bank (sim_money.cpp)
    int feeDay_ = -1;                     // the day the contracts were last held against the fee level
    double upkeepFor(const Airport& a) const;   // upkeep a day of what is built, and of the vehicles
    // what the running operations were built from: the taxi network (runways, taxi paths, stands),
    // the vehicle parks, where vehicles drive (roads, aprons, taxiways) and the terminals
    unsigned sigGraph = 0, sigParks = 0, sigDrive = 0, sigTerms = 0;
    bool fresh_ = true;                   // the next attach() starts from nothing
    void refresh(bool graph, bool parks, bool drive, bool terms);   // the airport was edited: what is flying, standing and walking stays
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<int> standNode;           // per stand index
    std::vector<int> rwyLock;             // flight id per runway
    std::vector<double> rwyLastRelease;   // per runway: the last approach clearance (later for a backtrack)
    std::vector<double> rwyLastDep;       // ... the last take-off roll
    std::vector<int> rwyLastArrCat, rwyLastDepCat;   // ... and their wake categories
    std::vector<std::vector<int>> rwyCross;   // ... the flights crossing it now
    std::vector<signed char> rwyRel_;     // n x n: rwyRelation()
    void buildRwyRel();
    bool rwyBusy(int ri, int self, std::string* why) const;   // a landing or take-off is on it, or on a runway that crosses it
    bool arrivalReady(const Flight& f, int ri, std::string& why) const;
    bool crossClear(const Flight& f, const RwyCrossing& x, std::string& why) const;
    void findCrossings(Flight& f, bool arrival);
    void dropCross(int ri, int flightId);
    int routeCrossings(const std::vector<RouteStep>& r, int own) const;
    std::vector<Stream> streams;
    double paxAcc = 0;
    int nextFlight = 1;
    int plannedDay = -1;
    double lastPlanCheck = 0, lastWind = 0, lastGA = 0;
    unsigned rng = 12345u;
    bool starterDone = false;

    unsigned rnd();
    float frand();
    void reset();
    void buildGraph();
    void buildVehicles();
    void layBays(std::vector<Bay>& out) const;   // the bays of every vehicle park, as they are now
    void planDay(int day, bool first);
    void spawnGA();
    void gaRequestTick(double rate);
    bool freeFor(int si, double from, double to, int self) const;   // nobody is planned on the stand then (the flights, and the day's plan)
    void dayClose(int day);               // midnight: the relations, the hubs
    void marketTick();                    // lets the airlines whose time has come go over their offers
    bool stirAirline(int airline);        // true = something changed
    void marketNote(int kind, const Offer& o, int count, const std::string& text);
    std::vector<double> marketNext_;      // per airline: when it looks at its offers again
    void hubCheck(int airline);           // asks for a hub when everything for it is there
    void loadState();
    void step(float h);
    void chooseRunway(bool force = false);

    int nodeAt(Vec2 p, float tol, bool create);
    bool findRoute(int from, int to, std::vector<RouteStep>& out, float* len = nullptr, int banEdge = -1, float minWidth = 0) const;
    int starvedConflict(const std::vector<RouteStep>& r, int self) const;
    int routeConflict(const std::vector<RouteStep>& r, int self, int excl) const;
    std::string routeNames(const std::vector<RouteStep>& r) const;
    int standIndex(int standId) const;
    bool standFits(const Stand& s, const AircraftInfo* ac, const Offer* o) const;
    const Flight* standHolder(int standId, int except) const;
    int pickStand(const Flight& f, bool nowFree) const;
    void runwayGeom(int ri, int dir, Vec2& thr, Vec2& d, float& len) const;
    bool runwayUsable(int ri) const;

    // holder != nullptr: its stand is still occupied by that flight - it lands and holds short on the
    // ground. noHold is set when there is no place to do that.
    // ri < 0: any runway open for arrivals. cost: how long the way to the stand is (metres, with a
    // charge for every runway it crosses).
    bool planArrival(Flight& f, bool commit, const Flight* holder = nullptr, bool* noHold = nullptr, int ri = -1, float* cost = nullptr);
    bool planDeparture(Flight& f, bool commit);
    void buildTaxiOut(Flight& f);
    // Rounds the corners (taxiTurnRadius), then works out the distances and the speed limits. sv: the
    // speed of each piece as built (else 12 m/s). Afterwards f.pmap turns a point index of the path as
    // built into one of the rounded path.
    void finishPath(Flight& f, float w, const std::vector<float>* sv = nullptr);
    Vec2 pathPoint(const Flight& f, float s) const;
    void follow(Flight& f, float h, float vmax, float brake);
    void placeOnPath(Flight& f);
    void releaseAll(Flight& f);
    void yieldBeyond(Flight& f, float limit);   // the junctions past the point where it has to hold are not its own yet
    void breakLocks();                    // aircraft that wait for each other in a ring: one of them goes
    void paxFlyAway(int flightId);        // its departing passengers are aboard
    void setWait(Flight& f, const std::string& w);

    void updHolding(Flight& f);
    void updApproach(Flight& f, float h);
    void updGoAround(Flight& f, float h);
    void updGround(Flight& f, float h);
    void updParked(Flight& f, float h);
    void updTakeoff(Flight& f, float h);
    double etaThreshold(const Flight& f) const;

    int acquire(int kind, Flight& f, bool staged = false, int door = 0);   // staged: it waits beside the stand for its turn
    bool spare(int kind, const Flight& f) const;   // one more is free and nobody else waits for his first one
    int busesOf(const Flight& f) const;            // buses that drive for it now
    void tendDoors(Flight& f, bool jet, bool trucks, bool tick);   // the stairs (the tunnel) at the further doors
    void serveAnew(Flight& f, bool bus, bool agents);   // its stand was rebuilt in the middle of it: from bus to bridge or stairs, or back
    void toAircraft(Flight& f);                    // a passenger has gone through the gate: out to the door with the shortest line
    void releaseVeh(int& v);
    void sendVeh(int v, const std::vector<Vec2>& via, float finalRot);
    void updVehicle(SimVehicle& v, float h);
    DriveGrid drive;                      // where vehicles may drive (sim_drive.cpp)
    // Appends the way from `from` to `to` over aprons and roads (not `to` itself) to p.
    void driveLeg(int vi, Vec2 from, Vec2 to, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const;
    int vehicleAhead(const SimVehicle& v, int self) const;     // another vehicle right in front of it (its index), -1 = none
    void replanLeg(int vi);               // the way to its next fixed point again, around the vehicles that stand in it
    void homeLeg(int vi, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const;   // to in front of its bay, then backing in
    void jobPath(const Flight& f, int kind, std::vector<Vec2>& via, float& rot, int door = 0) const;

    // The walk outside the terminal. part: 0 = between the aircraft and the terminal door, 1 = between
    // the aircraft and the bus, 2 = between the bus at the bus gate and the door.
    // open = walkers are added one by one later (count may be 0).
    int addStream(Flight& f, bool boarding, int count, double t0, float gap, int role, int part, bool open = false, int busVeh = -1, int door = 0);
    int streamCount(int si, bool finished) const;
    double streamEnd(int si) const;
    void killStreams(int flightId);
    void busRun(int v, const Flight& f, bool toStand, int door = 0);
    float bagRun(int v, const Flight& f, bool toStand);   // the baggage train by way of the baggage hall; seconds until it is there
    bool bagDock(int v, const Flight& f, Vec2& at) const;   // where it stops at the terminal
    void bagTick();                       // the sorting in the halls (once a second)
    void eraseVehicle(int vi);            // takes one vehicle out of the list and keeps every index right
    bool addFleetVehicle(int kind);       // a new vehicle into a free bay; false = no bay takes it
    void sendToDepot(int vi);             // a fuel truck: to the depot's loading bay, fill up, then home
    double openAt_ = -1e9;                // when the airport was opened (the first arrivals come 45 minutes later)
    bool gaSetup(Flight& f, const Stand& s);
    int nextRequest = 1;
};

// The radius an aircraft of that code letter turns on while taxiing (metres).
float taxiTurnRadius(char code);

// How well a stand suits a flight whose airline asks for class 'want' (smaller = better).
float standScore(const Stand& s, int want);

// Slot k of an offer, as a minute of the day.
double offerSlotMinute(const Offer& o, int offerIdx, int k);

// The operating rules, one line each (shown on the RULES page). Lines starting with # are headings.
const char* const* simRules(int& count);
