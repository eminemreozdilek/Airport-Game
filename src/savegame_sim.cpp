// savegame_sim.cpp - the operations in a saved game. What a flight, a vehicle or a line of walkers
// consists of is listed once, for writing and for reading (table.h). The passengers are in sim_pax.cpp.
#include "h5.h"
#include "savegame_sim.h"
#include "table.h"
#include <algorithm>
#include <map>

namespace {

void io(Rec& r, RouteStep& s) { r("edge", s.edge); r("fwd", s.fwd); r("sEnd", s.sEnd); }
void io(Rec& r, NodeEvent& e) { r("node", e.node); r("s", e.s); r("locked", e.locked); r("passed", e.passed); }
void io(Rec& r, RwyCrossing& x) {
    r("runway", x.rwy); r("sIn", x.sIn); r("sOut", x.sOut); r("cleared", x.cleared); r("done", x.done); r("since", x.since);
}
void io(Rec& r, Flight::BusTrip& t) { r("vehicle", t.veh); r("people", t.n); r("stream", t.stream); r("there", t.there); r("boarding", t.board); r("door", t.door); }
void io(Rec& r, Flight::DoorWork& d) {
    r("door", d.door); r("vStairs", d.vStairs); r("vBus", d.vBus); r("up", d.up); r("stream", d.stream); r("load", d.load); r("board", d.board); r("tEnd", d.tEnd);
}

void io(Rec& r, const AircraftInfo*& ac) {
    std::string id = ac ? ac->id : "";
    r("aircraft", id);
    if (r.reading) ac = aircraftById(id.c_str());
}

void io(Rec& r, AircraftPose& p) {
    r("pose.pos", p.pos); r("pose.alt", p.alt); r("pose.rot", p.rot); r("pose.pitch", p.pitch); r("pose.roll", p.roll);
    r("pose.flaps", p.flaps); r("pose.spoilers", p.spoilers); r("pose.reversers", p.reversers); r("pose.prop", p.propAngle);
    r("pose.gear", p.gear); r("pose.lights", p.lights); r("pose.beacon", p.beacon); r("pose.strobe", p.strobe); r("pose.landing", p.landing);
}

void io(Rec& r, Flight& f) {
    auto steps = [](Rec& q, RouteStep& s) { io(q, s); };
    auto events = [](Rec& q, NodeEvent& e) { io(q, e); };
    r("id", f.id); r("call", f.call); r("airline", f.airline);
    io(r, f.ac);
    r("livery", f.livery); r("sta", f.sta); r("sdt", f.sdt); r("sta0", f.sta0); r("sdt0", f.sdt0);
    r("stand", f.stand); r("stand0", f.stand0); r("manualStand", f.manualStand); r("standChanges", f.standChanges);
    r("pushFrom", f.pushFrom); r("gHold", f.gHold); r.list("restRoute", f.restRoute, steps); r.list("restNodes", f.restNodes, events);
    r("sFinal", f.sFinal); r("gSince", f.gSince); r("gWaited", f.gWaited); r("ramp", f.ramp); r("cleanTeam", f.cleanTeam); r("tSvc", f.tSvc);
    r("phase", f.ph);
    io(r, f.pose);
    r("v", f.v); r("status", f.status); r("wait", f.wait); r("plan", f.plan); r("note", f.note);
    r("waitSince", f.waitSince); r("holdFrom", f.holdFrom); r("notBefore", f.notBefore); r("goArounds", f.goArounds);
    r("runway", f.rwy); r("runwayDir", f.rwyDir); r.list("crossings", f.xings, [](Rec& q, RwyCrossing& x) { io(q, x); });
    r("x", f.x); r("decided", f.decided); r("rollDecel", f.rollDecel); r("rollTrans", f.rollTrans);
    r("path", f.path); r("cum", f.cum); r("vlim", f.vlim); r("segV", f.segV); r("pmap", f.pmap);
    r("s", f.s); r("sStop", f.sStop); r("sHold", f.sHold); r("sLine", f.sLine); r("reverse", f.reverse);
    r.list("route", f.route, steps); r("routeIdx", f.routeIdx); r("exclEdge", f.exclEdge); r.list("nodes", f.nodes, events);
    r("entryNode", f.entryNode); r("tailNode", f.tailNode); r("tailEdge", f.tailEdge); r("tailDist", f.tailDist); r("swing", f.swing);
    r("swingFrom", f.swingFrom); r("sExcl", f.sExcl); r("needSwing", f.needSwing); r("backtrack", f.backtrack);
    r("resume", f.resume); r("resumeStep", f.resumeStep); r("resumeNode", f.resumeNode);
    r("tPark", f.tPark); r("tPhase", f.tPhase); r("tReady", f.tReady); r("tBoard", f.tBoard); r("tBags", f.tBags);
    r("deb", f.deb); r("brd", f.brd); r("bagOff", f.bagOff); r("bagOn", f.bagOn); r("fuel", f.fuel); r("clean", f.clean); r("bridge", f.bridge);
    r("connected", f.connected); r("doorsClosed", f.doorsClosed); r("paid", f.paid); r("crewOff", f.crewOff); r("crewOn", f.crewOn);
    r("vStairs", f.vStairs); r("vBus", f.vBus); r("vFuel", f.vFuel); r("vBags", f.vBags); r("vTug", f.vTug);
    r("wantStairs", f.wantStairs); r("wantBus", f.wantBus); r("wantFuel", f.wantFuel); r("wantBags", f.wantBags); r("wantTug", f.wantTug);
    r("streamDeb", f.streamDeb); r("streamBrd", f.streamBrd); r("tDebEnd", f.tDebEnd); r("tBoardPlan", f.tBoardPlan); r("tRwyFree", f.tRwyFree);
    r("brdOpen", f.brdOpen); r("bagsOut", f.bagsOut); r("debTotal", f.debTotal);
    r("paxIn", f.paxIn); r("paxOut", f.paxOut); r("cabin", f.cabin); r("fuelKg", f.fuelKg); r("fuelGot", f.fuelGot); r("rwyNeed", f.rwyNeed); r("fuelTrucks", f.fuelTrucks);
    r.list("busTrips", f.busTrips, [](Rec& q, Flight::BusTrip& t) { io(q, t); });
    r("busDoor", f.busDoor); r.list("doors", f.more, [](Rec& q, Flight::DoorWork& d) { io(q, d); });
    r("vBusNext", f.vBusNext); r("debBase", f.debBase); r("debLoad", f.debLoad); r("gateBase", f.gateBase); r("gateLoad", f.gateLoad); r("gateLast", f.gateLast);
    r("busBoard", f.busBoard); r("brdDone", f.brdDone); r("termStreams", f.termStreams);
    r("gateTerm", f.gateTerm); r("gateItem", f.gateItem); r("arrGate", f.arrGate); r("landTerm", f.landTerm);
    r("paxInit", f.paxInit); r("gateOpen", f.gateOpen); r("ciOpen", f.ciOpen); r("ciDone", f.ciDone); r("cutDone", f.cutDone); r("lastCall", f.lastCall);
    r("paxDep", f.paxDep); r("paxGate", f.paxGate); r("paxPre", f.paxPre); r("paxMissed", f.paxMissed); r("paxNoShow", f.paxNoShow); r("ciCut", f.ciCut);
    r("tThrough", f.tThrough); r("debSpawned", f.debSpawned); r("streamGate", f.streamGate); r("belt", f.belt); r("desks", f.desks);
    r("bagChk", f.bagChk); r("bagSort", f.bagSort); r("bagLoad", f.bagLoad); r("bagCarry", f.bagCarry); r("bagMove", f.bagMove); r("bagMiss", f.bagMiss); r("bagTrips", f.bagTrips); r("beltOut", f.beltOut);
    r("owner", f.owner); r("rest", f.rest); r("gateMoved", f.gateMoved); r("lackKind", f.lackKind); r("lackAt", f.lackAt); r("lifted", f.lifted); r("through", f.through); r("served", f.served); r("brdSeen", f.brdSeen); r("brdAt", f.brdAt);
}

void io(Rec& r, SimVehicle& v) {
    r("kind", v.kind); r("home", v.home); r("pos", v.pos); r("homeRot", v.homeRot); r("rot", v.rot); r("v", v.v); r("sill", v.sill);
    r("flight", v.flight); r("localStand", v.localStand); r("state", v.state); r("path", v.path); r("cum", v.cum); r("s", v.s); r("attached", v.attached);
    r("cart", v.cart); r("cartRot", v.cartRot); r("finalRot", v.finalRot); r("exitPath", v.exitPath); r("revUntil", v.revUntil);
    r("pauseIdx", v.pauseIdx); r("pause", v.pause); r("atPause", v.atPause); r("working", v.working); r("anchor", v.anchor);
    r("bayFront", v.bayFront); r("bayBack", v.bayBack); r("revFrom", v.revFrom); r("blocked", v.blocked); r("blockedBy", v.blockedBy); r("ghost", v.ghost);
    r("stopAt", v.stopAt); r("hasStop", v.hasStop); r("tank", v.tank); r("refuel", v.refuel); r("aboard", v.aboard); r("park", v.park); r("bay", v.bay);
}

void io(Rec& r, DayBook& b) {
    r("day", b.day);
    for (int i = 0; i < L_COUNT; i++) r(Sim::ledgerName(i), b.v[i]);   // by name: a heading added later does not shift the others
    r("FLIGHTS", b.flights); r("LATE", b.late); r("STAND CHANGES", b.standChanges); r("DOWNGRADES", b.downgrades); r("GROUND WAITS", b.groundWaits);
    r("SKY HOLDS", b.skyHolds); r("DELAY MINUTES", b.delayMin); r("GROUND WAIT MINUTES", b.groundWaitMin); r("SKY HOLD MINUTES", b.skyHoldMin);
    r("FUEL KG", b.fuelKg); r("PASSENGERS", b.pax); r("VEHICLE WAIT", b.vehWait); r("TEAM WAIT", b.teamWait); r("BORROWED", b.borrowed); r("REPAID", b.repaid);
    r("GA VISITS", b.gaPax);
    MoodBook& m = b.mood;
    r("OPINIONS", m.n); r("MOOD SUM", m.sum); r("MOOD BY", m.by); r("MOOD HIT", m.hit); r("ACCESS", m.mode); r("VISITS", m.visits); r("SPENT", m.spent);
    r("BAGS OUT", m.bagsOut); r("BAGS IN", m.bagsIn); r("BAGS MISSED", m.bagsMissed); r("BAG WAIT", m.bagWait); r("BAG WAITS", m.bagWaits);
}

void io(Rec& r, GaRequest& g) {
    r("id", g.id); io(r, g.ac); r("livery", g.livery); r("call", g.call); r("owner", g.owner); r("sta", g.sta); r("sdt", g.sdt); r("until", g.until);
}

void io(Rec& r, LandUse& u) {
    r("id", u.id); r("cars", u.cars); r("hour", u.hour); r("in", u.in); r("out", u.out); r("day", u.day); r("people", u.people); r("peopleY", u.peopleY);
    r("income", u.income); r("incomeY", u.incomeY);
}

void io(Rec& r, News& n) { r("t", n.t); r("kind", n.kind); r("airline", n.airline); r("text", n.text); }

struct RwyState { int id = 0, mode = 0, use = 0, dir = 0, lock = -1, arrCat = 1, depCat = 1; double release = -1e9, dep = -1e9; std::vector<int> cross; };
void io(Rec& r, RwyState& w) {
    r("id", w.id); r("mode", w.mode); r("use", w.use); r("dir", w.dir); r("lock", w.lock); r("lastArrivalCat", w.arrCat); r("lastDepartureCat", w.depCat);
    r("lastRelease", w.release); r("lastDeparture", w.dep); r("crossing", w.cross);
}

// What is agreed, and what is on the table: every offer that is not as the market began.
struct Deal { std::string key; int active = 0, shift = 0, visits = 0, open = 1, perDay = 0, trend = 0, ask = 0; double changed = -1e9, askUntil = 0; };
void io(Rec& r, Deal& d) {
    r("key", d.key); r("active", d.active); r("shift", d.shift); r("visits", d.visits);
    r("open", d.open); r("perDay", d.perDay); r("trend", d.trend); r("changed", d.changed); r("ask", d.ask); r("askUntil", d.askUntil);
}
void io(Rec& r, MarketEvent& e) { r("t", e.t); r("kind", e.kind); r("airline", e.airline); r("count", e.count); r("key", e.key); r("text", e.text); }

const int kBayLayout = 2;   // how the bays of a park are laid out: a game saved with another layout lets its vehicles start from their bays again

struct Line { int airline = 0, hub = 0; Relation rel; AirlineBook book; };
void io(Rec& r, Line& l) {
    r("airline", l.airline); r("hub", l.hub); r("relation", l.rel.v);
    r.list("events", l.rel.log, [](Rec& q, RelEvent& e) { q("t", e.t); q("change", e.d); q("why", e.why); });
    r("visits", l.book.flights); r("late", l.book.late); r("downgrades", l.book.downgrades); r("missed", l.book.missed); r("diverted", l.book.diverted);
    r("income", l.book.income); r("penalty", l.book.penalty); r("delayMin", l.book.delayMin);
}

}  // namespace

// ---------------------------------------------------------------- what lies inside Sim

void SimIO::stream(Rec& r, Sim::Stream& s) {
    r("flight", s.flight); r("pts", s.pts); r("cum", s.cum); r("start", s.start); r("where", s.where); r("holdS", s.holdS); r("gap2", s.gap2);
    r("holdTag", s.holdTag); r("holdH", s.holdH); r("done", s.done); r("speed", s.speed); r("role", s.role); r("seed", s.seed); r("holdUntil", s.holdUntil);
    r("crowdAt", s.crowdAt); r("crowdF", s.crowdF); r("crowdW", s.crowdW); r("crowdD", s.crowdD); r("crowd", s.crowd); r("open", s.open);
}

void SimIO::state(Rec& r, Sim& s) {
    r("now", s.now); r("speed", s.speedIdx); r("windDir", s.windDir); r("windSpd", s.windSpd);
    r("money", s.money); r("handled", s.handled); r("goArounds", s.goArounds); r("diverted", s.diverted);
    r("sandbox", s.sandbox); r("paidValue", s.paidValue); r("tariff", s.tariff); r("gaTariff", s.gaTariff); r("loan", s.loan); r("moneyNote", s.moneyNote);
    r("opened", s.opened); r("year", s.year); r("fleet", s.fleet); r("autoFleet", s.autoFleet);
    r("fuelStock", s.fuelStock); r("fuelStockCost", s.fuelStockCost); r("autoFuel", s.autoFuel); r("times", s.opt); r("svcStairs", s.svcStairs); r("svcBuses", s.svcBuses);
    r("hired", s.hired); r("autoHire", s.autoHire); r("staffPeak", s.staffPeak); r("peakDay", s.peakDay);
    r("gaShare", s.gaShare); r("gaAuto", s.gaAuto); r("nextRequest", s.nextRequest);
    r("secBreaches", s.secBreaches); r("borderBreaches", s.borderBreaches); r("missedPax", s.missedPax); r("trapped", s.trapped); r("respawned", s.respawned);
    r("offroad", s.offroad); r("offroadWhy", s.offroadWhy);
    r("fleetInit", s.fleetInit); r("fuelInit", s.fuelInit); r("hrInit", s.hrInit); r("autoBuyAt", s.autoBuyAt_); r("feeDay", s.feeDay_);
    r("paxAcc", s.paxAcc); r("nextFlight", s.nextFlight); r("plannedDay", s.plannedDay); r("lastWind", s.lastWind); r("lastGA", s.lastGA);
    float mood = r.reading ? -1.0f : s.paxMood;
    r("paxMood", mood);
    if (r.reading && mood < 0) {   // a game from before passengers had an opinion: they came an hour and a half before departure at the earliest
        mood = kMoodNeutral;
        if (s.opt[OT_CIOPEN] == 90) s.opt[OT_CIOPEN] = Sim::optDef(OT_CIOPEN).def;
    }
    s.paxMood = std::max(0.0f, std::min(100.0f, mood));
    r("rng", s.rng); r("starterDone", s.starterDone); r("openAt", s.openAt_);
    r("sigGraph", s.sigGraph); r("sigParks", s.sigParks); r("sigDrive", s.sigDrive); r("sigTerms", s.sigTerms);
}

void SimIO::write(h5::File& f, const Sim& cs) {
    Sim& s = const_cast<Sim&>(cs);   // (a record is listed by reference: nothing is changed while writing)
    auto any = [](Rec& r, auto& x) { io(r, x); };
    {
        Rec r;
        state(r, s);
        r.at = 1;
        r.write(f, "sim/state");
    }
    std::vector<Deal> deals;
    const bool moved = !s.marketNext_.empty();   // (else the clock never ran: the market is as it began)
    for (auto& o : s.offers) if (o.active || o.shift || o.visits || o.open != o.open0 || o.perDay != o.base || s.now - o.changed < 86400) deals.push_back({o.key, o.active, o.shift, o.visits, o.open, o.perDay, o.trend, o.ask, o.changed, o.askUntil});
    writeList(f, "sim/contracts", deals, any);
    if (moved) f.put("sim/marketNext", s.marketNext_);
    writeList(f, "sim/market", s.market, any);
    std::vector<Line> lines;
    for (int a = 0; a < kAirlineCount; a++) lines.push_back({a, s.hub[a], s.relations[a], s.airlineBook[a]});
    writeList(f, "sim/airlines", lines, any);
    std::vector<RwyState> rw;
    for (size_t i = 0; i < s.rwyLock.size() && s.ap && i < s.ap->runways.size(); i++) {
        RwyState w;
        w.id = s.ap->runways[i].id;
        w.mode = s.rwyModeOf((int)i);
        if (i < s.rwyUse.size()) w.use = s.rwyUse[i];
        if (i < s.rwyDirs.size()) w.dir = s.rwyDirs[i];
        w.lock = s.rwyLock[i];
        w.release = s.rwyLastRelease[i];
        w.dep = s.rwyLastDep[i];
        w.arrCat = s.rwyLastArrCat[i];
        w.depCat = s.rwyLastDepCat[i];
        w.cross = s.rwyCross[i];
        rw.push_back(w);
    }
    for (auto& m : s.rwyModes) {   // (an airport that was never shown running has no runways in use yet)
        bool have = false;
        for (auto& w : rw) have = have || w.id == m.first;
        if (!have) { RwyState w; w.id = m.first; w.mode = m.second; rw.push_back(w); }
    }
    writeList(f, "sim/runways", rw, any);
    writeList(f, "sim/nodes", s.nodes, [](Rec& r, Sim::Node& n) { r("pos", n.p); r("owner", n.owner); });
    std::vector<std::string> keys;
    for (auto& fl : s.flights) keys.push_back(fl.offer >= 0 ? s.offers[fl.offer].key : "");
    writeList(f, "sim/flights", s.flights, [&](Rec& r, Flight& fl) { r("contract", keys[r.at]); io(r, fl); });
    writeList(f, "sim/vehicles", s.vehicles, any);
    f.put("sim/bays", std::vector<int>{(int)s.bays_.size(), kBayLayout});
    writeList(f, "sim/walkers", s.streams, stream);
    writeList(f, "sim/books", s.books, any);
    writeList(f, "sim/olderDays", std::vector<DayBook>{s.total}, any);
    writeList(f, "sim/gaRequests", s.gaRequests, any);
    writeList(f, "sim/news", s.news, any);
    writeList(f, "sim/carParks", s.landUses, any);
    s.paxIo(f, true);
}

// Into a Sim that has just been made.
bool SimIO::read(const h5::File& f, Sim& s, const Airport* a) {
    auto any = [](Rec& r, auto& x) { io(r, x); };
    Rec r;
    r.read(f, "sim/state");
    if (r.rows < 1) return false;
    state(r, s);
    s.year = std::max(1950, std::min(2035, s.year));
    s.detachSave();
    s.buildMarket();   // (the year decides which types fly)
    std::vector<Deal> deals;
    readList(f, "sim/contracts", deals, any);
    std::map<std::string, int> at;   // (thousands of them)
    for (size_t i = 0; i < s.offers.size(); i++) at[s.offers[i].key] = (int)i;
    for (auto& d : deals) {
        auto it = at.find(d.key);
        if (it == at.end()) continue;
        Offer& o = s.offers[it->second];
        o.active = d.active != 0;
        o.shift = d.shift;
        o.visits = d.visits;
        if (d.perDay <= 0) { o.open = o.open || o.active; continue; }   // (a game from before the market moved)
        o.open = d.open != 0 || o.active;
        o.perDay = d.perDay;
        o.trend = d.trend;
        o.changed = d.changed;
        o.ask = d.ask;
        o.askUntil = d.askUntil;
    }
    f.get("sim/marketNext", s.marketNext_);
    if (s.marketNext_.size() != (size_t)kAirlineCount) s.marketNext_.clear();
    readList(f, "sim/market", s.market, any);
    s.market.erase(std::remove_if(s.market.begin(), s.market.end(), [](const MarketEvent& e) { return e.airline < 0 || e.airline >= kAirlineCount; }), s.market.end());
    std::vector<Line> lines;
    readList(f, "sim/airlines", lines, any);
    for (auto& l : lines)
        if (l.airline >= 0 && l.airline < kAirlineCount) { s.hub[l.airline] = l.hub; s.relations[l.airline] = l.rel; s.airlineBook[l.airline] = l.book; }
    readList(f, "sim/books", s.books, any);
    std::vector<DayBook> older;
    if (readList(f, "sim/olderDays", older, any) && !older.empty()) s.total = older[0];
    readList(f, "sim/gaRequests", s.gaRequests, any);
    s.gaRequests.erase(std::remove_if(s.gaRequests.begin(), s.gaRequests.end(), [](const GaRequest& g) { return !g.ac; }), s.gaRequests.end());
    readList(f, "sim/news", s.news, any);
    readList(f, "sim/carParks", s.landUses, any);
    std::vector<RwyState> rw;
    readList(f, "sim/runways", rw, any);
    s.rwyModes.clear();
    for (auto& w : rw) if (w.mode > Sim::RM_AUTO && w.mode < Sim::RM_COUNT) s.rwyModes[w.id] = w.mode;
    std::vector<Sim::Node> nodes;
    readList(f, "sim/nodes", nodes, [](Rec& q, Sim::Node& n) { q("pos", n.p); q("owner", n.owner); });
    if (!f.has("sim/terminals/rows")) { s.fresh_ = true; return true; }   // it was never shown running: the operations start when they are

    // the flights, with what they point to
    std::vector<std::string> keys;
    readList(f, "sim/flights", s.flights, [&](Rec& q, Flight& fl) { std::string k; q("contract", k); keys.push_back(k); io(q, fl); });
    for (size_t i = 0; i < s.flights.size(); i++) s.flights[i].offer = keys[i].empty() ? -1 : s.offerByKey(keys[i]);
    s.flights.erase(std::remove_if(s.flights.begin(), s.flights.end(), [](const Flight& fl) { return !fl.ac || (fl.airline >= 0 && fl.offer < 0); }), s.flights.end());
    std::vector<SimVehicle> veh;
    readList(f, "sim/vehicles", veh, any);
    readList(f, "sim/walkers", s.streams, stream);

    // What is made from the design is made again; what stands and moves on it is put back. Has the
    // design changed since the operations last looked at it (saved on the design map), refresh() goes
    // over what that concerns, just as when the 3D view is opened after an edit.
    unsigned g = s.sigGraph, p = s.sigParks, d = s.sigDrive;
    s.ap = a;
    s.signatures();
    bool cg = g != s.sigGraph, cp = p != s.sigParks, cd = d != s.sigDrive;
    s.buildGraph();
    s.standServe.assign(a->stands.size(), 0);
    for (size_t i = 0; i < a->stands.size(); i++) s.standServe[i] = (signed char)a->standServes(a->stands[i]);
    bool same = nodes.size() == s.nodes.size();
    for (size_t i = 0; i < nodes.size() && same; i++) same = dist(nodes[i].p, s.nodes[i].p) < 0.05f;
    if (!same) cg = true;
    else for (size_t i = 0; i < nodes.size(); i++) s.nodes[i].owner = nodes[i].owner;
    size_t nr = a->runways.size();
    s.rwyLock.assign(nr, -1);
    s.rwyLastRelease.assign(nr, -1e9);
    s.rwyLastDep.assign(nr, -1e9);
    s.rwyLastArrCat.assign(nr, 1);
    s.rwyLastDepCat.assign(nr, 1);
    s.rwyCross.assign(nr, {});
    s.rwyDirs.assign(nr, 0);
    s.rwyUse.assign(nr, 0);
    for (size_t i = 0; i < nr; i++)
        for (auto& w : rw) {
            if (w.id != a->runways[i].id) continue;
            s.rwyLock[i] = w.lock;
            s.rwyLastRelease[i] = w.release;
            s.rwyLastDep[i] = w.dep;
            s.rwyLastArrCat[i] = w.arrCat;
            s.rwyLastDepCat[i] = w.depCat;
            s.rwyCross[i] = w.cross;
            s.rwyDirs[i] = w.dir;
            s.rwyUse[i] = w.use;
        }
    s.buildRwyRel();
    int offroad = s.offroad;
    std::string offroadWhy = s.offroadWhy;
    s.buildVehicles();
    s.offroad = offroad;
    s.offroadWhy = offroadWhy;
    std::vector<int> bays;
    if (f.get("sim/bays", bays) && !bays.empty() && (bays[0] != (int)s.bays_.size() || bays.size() < 2 || bays[1] != kBayLayout) && !(bays[0] == 0 && s.bays_.empty())) cp = true;
    s.vehicles = veh;
    std::vector<std::vector<int>> desks;   // (paxReset() takes them away)
    for (auto& fl : s.flights) desks.push_back(fl.desks);
    s.paxReset();
    for (size_t i = 0; i < desks.size(); i++) s.flights[i].desks = desks[i];
    s.paxIo(const_cast<h5::File&>(f), false);   // (a changed terminal: everybody is put in a place that is there)
    s.mgmtReset();
    s.fresh_ = false;
    s.planVer_++;
    if (cg || cp || cd) s.refresh(cg, cp, cd, false);
    return true;
}
