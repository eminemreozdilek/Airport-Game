// sim.h - airport operations: airline contracts, the flight schedule planner, and every aircraft's
// journey from the approach to the stand and back to the runway, with the ground services,
// vehicles and passengers of the turnaround. The rules are listed in simRules() (shown in game).
#pragma once
#include "aircraft3d.h"
#include "airport.h"
#include "raylib.h"
#include <memory>
#include <string>
#include <vector>

// ---------------------------------------------------------------- airlines and contracts

struct Airline { const char* name; const char* code; int livery; };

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
    std::string key;       // its name in the save file: airline, type and cabin
};
// What an offer needs and whether it can be signed (worked out once, then remembered).
struct OfferCheck { unsigned ver = 0; std::string prob; int conflicts = 0, downgrades = 0; };

// The taxi path and runway width an aircraft of a code letter needs (metres).
float taxiWidthNeed(char code);
float runwayWidthNeed(char code);

// ---------------------------------------------------------------- management: times, money, staff

// Operating times the COO may change (all in minutes).
enum { OT_GROUNDWAIT = 0, OT_BUFBEFORE, OT_BUFAFTER, OT_CIOPEN, OT_CICLOSE, OT_LATEWAIT, OT_DIVERT, OT_COUNT };
struct OpTimeDef { const char* name; const char* help; int def, mn, mx, step; };

// The books the CFO keeps. Income first, then costs.
enum Ledger { L_PAX = 0, L_STAND, L_PARKING, L_GA, L_RENT, L_FUEL, L_VEHSOLD, L_INCOME_END,
              L_WAGES = L_INCOME_END, L_UPKEEP, L_FUELBUY, L_VEHBUY, L_PEN_STAND, L_PEN_MISSED, L_PEN_DIVERT, L_PEN_BREACH, L_COUNT };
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
    double income() const { double s = 0; for (int i = 0; i < L_INCOME_END; i++) s += v[i]; return s; }
    double cost() const { double s = 0; for (int i = L_INCOME_END; i < L_COUNT; i++) s += v[i]; return s; }
    void add(const DayBook& o);
};
struct AirlineBook { int flights = 0, late = 0, downgrades = 0; double income = 0, penalty = 0, delayMin = 0; };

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
    float x = 0;                 // approach: distance to go to the aiming point
    bool decided = false;
    float rollDecel = 2;
    // ground path
    std::vector<Vec2> path;
    std::vector<float> cum, vlim, segV;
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
    struct BusTrip { int veh = -1; int n = 0; int stream = -1; bool there = false, board = false; };
    std::vector<BusTrip> busTrips;   // buses on their way with a load (to the terminal, or to the aircraft)
    int vBusNext = -1;           // the next bus, waiting beside the stand for its turn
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
    bool paxInit = false;        // the departing passengers exist
    bool gateOpen = false;       // the gate desks take passengers
    bool ciOpen = false, ciDone = false, cutDone = false, lastCall = false;
    int paxDep = 0;              // departing passengers booked
    int paxGate = 0;             // ... of them through the gate
    int paxPre = 0;              // ... of them already aboard when the day started
    int paxMissed = 0;           // ... left behind
    int debSpawned = 0;          // arriving passengers that have stepped into the terminal
    int streamGate = -1;         // the stream that takes the passengers coming through the gate
    int belt = -1;               // baggage belt of the arriving passengers
    std::vector<int> desks;      // check-in lines given to this flight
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
    std::vector<unsigned char> flag;   // 1 = vehicles may drive here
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
struct JetGeom { bool ok = false; Vec2 gate, out, rotunda, cab, door; float hGate = 0, hDoor = 3.4f; };
JetGeom jetGeom(const Airport& ap, const Stand& s, const AircraftInfo* ac);
float floorBaseOf(const PolyArea& t, int fi);
// Stands without a bridge or a gate nearby: where their passengers go through the terminal wall.
bool standWalkDoor(const Airport& ap, const Stand& s, Vec2& pos, Vec2& out);

// ---------------------------------------------------------------- the simulation

struct PaxWorld;   // every passenger inside the terminals (sim_pax.cpp)
struct PaxOps;
struct PaxCount { int inside = 0, queuing = 0, seated = 0, standing = 0, walking = 0; };

class Sim {
public:
    Sim();
    // Call whenever operations are shown. Rebuilds the taxi network when the design has changed.
    void attach(const Airport* ap, const std::string& savePath);
    void update(float realDt);

    // clock, weather
    double now = 6.5 * 3600;
    int speedIdx = 0;
    bool paused = false;
    float speed() const;
    void faster();
    void slower();
    float windDir = 250, windSpd = 5;     // where the wind comes from (compass degrees), m/s
    int activeRwy = -1, activeDir = 0;
    std::string runwayName() const;
    double money = 250000;
    int handled = 0, goArounds = 0, diverted = 0;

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
    static int vehiclePrice(int kind);
    static const char* vehicleName(int kind);
    int fleetNeed(int kind) const;        // what the stands ask for
    int fleetParked(int kind) const;      // ... of the owned ones, how many found a bay
    int parkBays() const;                 // bays in all vehicle parks
    std::string buyVehicle(int kind);     // what happened, for the status line
    std::string sellVehicle(int kind);
    std::string fleetWarning() const;

    // ---- fuel (CFO). Bought from outside into the depots, sold into the aircraft by the fuel trucks.
    double fuelStock = 0;                 // kilograms in the depots
    bool autoFuel = true;                 // the CFO orders when the depots run low
    double fuelCapacity() const;          // what the depots hold (0 = no depot)
    double fuelPrice() const;             // today's buying price per kilogram
    static double fuelSellPrice();        // what the airlines pay per kilogram into the aircraft
    std::string buyFuel(double kg);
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
    AirlineBook airlineBook[8];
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
    float offerIncome(int i) const;       // per turnaround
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
    int offroad = 0;                      // vehicle trips that found no way on aprons and roads (drove over the grass)
    std::string offroadWhy;               // ... the last one: where to
    std::string separationWarning() const;   // aircraft in each other's space right now, empty = none
    PaxCount paxCount() const;
    float rentPerDay() const;             // what the tenants of shops, cafes ... pay
    // What a check-in desk, gate desk or checkpoint is doing right now (for labels). Empty = nothing to say.
    std::string deskLabel(int termId, int itemId) const;
    int lineAt(int termId, int itemId) const;          // people in the line of that object
    std::string paxWarning() const;       // the most urgent passenger problem, empty = none
    std::string flightPax(const Flight& f) const;      // where the passengers of a flight are
    std::string paxDump() const;          // counts and line lengths, for the self-test
    // One passenger (SimPerson::pax + seed): what they are doing, have done and want next.
    // False = that passenger has left the building.
    bool paxInfo(int idx, unsigned seed, std::vector<std::string>& lines, Vec2* pos = nullptr, int* floor = nullptr, float* h = nullptr,
                 int* flightId = nullptr) const;

private:
    friend struct PaxOps;
    std::shared_ptr<PaxWorld> pw;
    void paxReset();
    void paxUpdate(float dt);
    void paxGate(Flight& f) const;                     // which gate the flight's passengers use
    void paxPeople(std::vector<SimPerson>& out) const;
    float paxBoardSecs(const Flight& f) const;         // seconds per passenger at the gate
    std::vector<signed char> standServe;  // per stand index: 1 = domestic flights, 2 = international ones, 3 = both (Airport::standServes)
    std::vector<float> standPathW;        // per stand index: the widest aircraft path from a runway to it (its narrowest piece), 0 = none
    mutable std::vector<OfferCheck> offerCache_;
    mutable unsigned baseVer_ = 0;      // the signed contracts alone: how many of their flights find no stand
    mutable int baseFail_ = 0;
    int dayFail(int extra, int* own, int* down, int* standsUsed = nullptr) const;   // one day planned with the signed contracts (and offer extra)
public:
    int plannedStands() const;   // airline stands that get flights in a whole day of the signed contracts
private:
    mutable unsigned planVer_ = 1;        // goes up whenever the contracts, the stands or the times change
    bool warm_ = false;                   // the next plan starts with every stand occupied
    bool fleetInit = false, fuelInit = false;
    struct Bay { Vec2 pos; float rot = 0, depth = 16; int park = -1; };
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
    struct DepPlan { std::vector<RouteStep> best; float cost = 1e18f; int entry = -1; bool bt = false; int nk = -1, altEdge = -1, kStep = 0; };
    bool departPlan(const Flight& f, DepPlan& d) const;
    int holdStep(const Flight& f, const std::vector<RouteStep>& r, const Flight& holder) const;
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
    unsigned sig = 0;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<int> standNode;           // per stand index
    std::vector<int> rwyLock;             // flight id per runway
    std::vector<double> rwyLastRelease;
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
    void planDay(int day, bool first);
    void spawnGA();
    void loadState();
    void step(float h);
    void chooseRunway();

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
    bool planArrival(Flight& f, bool commit, const Flight* holder = nullptr, bool* noHold = nullptr);
    bool planDeparture(Flight& f, bool commit);
    void buildTaxiOut(Flight& f);
    void finishPath(Flight& f, float w);
    Vec2 pathPoint(const Flight& f, float s) const;
    void follow(Flight& f, float h, float vmax, float brake);
    void placeOnPath(Flight& f);
    void releaseAll(Flight& f);
    void setWait(Flight& f, const std::string& w);

    void updHolding(Flight& f);
    void updApproach(Flight& f, float h);
    void updGoAround(Flight& f, float h);
    void updGround(Flight& f, float h);
    void updParked(Flight& f, float h);
    void updTakeoff(Flight& f, float h);
    double etaThreshold(const Flight& f) const;

    int acquire(int kind, Flight& f, bool staged = false);   // staged: it waits beside the stand for its turn
    void releaseVeh(int& v);
    void sendVeh(int v, const std::vector<Vec2>& via, float finalRot);
    void updVehicle(SimVehicle& v, float h);
    DriveGrid drive;                      // where vehicles may drive (sim_drive.cpp)
    // Appends the way from `from` to `to` over aprons and roads (not `to` itself) to p.
    void driveLeg(int vi, Vec2 from, Vec2 to, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const;
    int vehicleAhead(const SimVehicle& v, int self) const;     // another vehicle right in front of it (its index), -1 = none
    void replanLeg(int vi);               // the way to its next fixed point again, around the vehicles that stand in it
    void homeLeg(int vi, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const;   // to in front of its bay, then backing in
    void jobPath(const Flight& f, int kind, std::vector<Vec2>& via, float& rot) const;

    // The walk outside the terminal. part: 0 = between the aircraft and the terminal door, 1 = between
    // the aircraft and the bus, 2 = between the bus at the bus gate and the door.
    // open = walkers are added one by one later (count may be 0).
    int addStream(Flight& f, bool boarding, int count, double t0, float gap, int role, int part, bool open = false, int busVeh = -1);
    int streamCount(int si, bool finished) const;
    double streamEnd(int si) const;
    void killStreams(int flightId);
    void busRun(int v, const Flight& f, bool toStand);
    void eraseVehicle(int vi);            // takes one vehicle out of the list and keeps every index right
    bool addFleetVehicle(int kind);       // a new vehicle into a free bay; false = no bay takes it
    void sendToDepot(int vi);             // a fuel truck: to the depot's loading bay, fill up, then home
    double openAt_ = -1e9;                // when the airport was opened (the first arrivals come 45 minutes later)
    bool gaSetup(Flight& f, const Stand& s);
};

// How well a stand suits a flight whose airline asks for class 'want' (smaller = better).
float standScore(const Stand& s, int want);

// Slot k of an offer, as a minute of the day.
double offerSlotMinute(const Offer& o, int offerIdx, int k);

// The operating rules, one line each (shown on the RULES page). Lines starting with # are headings.
const char* const* simRules(int& count);
