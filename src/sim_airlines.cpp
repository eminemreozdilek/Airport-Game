// sim_airlines.cpp - the people behind the aircraft.
//   Relations: every airline remembers how its visits went (Relation in sim.h). On time, with everybody
//   aboard, on the stand it asked for: it likes the airport better. Late, passengers left behind, a worse
//   stand, a flight sent elsewhere: less. From kHubRelation on - with two contracts, a dozen visits and
//   few delays - it asks to make this airport its hub.
//   Hubs: a hub airline pays for its base every day, flies routes it offers nowhere else and leaves
//   aircraft here for the night. It expects the airport to work: below kHubLost it moves away.
//   The market: every few hours an airline goes over what it offers (marketTick). Routes come and go,
//   with more or fewer flights a day; whoever likes the airport offers more. With a contract it asks for
//   more flights when it is content, and cuts some when it is not.
//   Private aircraft: they call in on their own for an hour or a day (Sim::spawnGA), and some ask
//   for a parking place for longer: those wait for an answer (GaRequest).
#include "economy.h"
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

const char* relationName(float v) {
    return v < kRelQuit ? "HOSTILE" : v < kRelRefuse ? "ANGRY" : v < 40 ? "COOL" : v < 60 ? "NEUTRAL" : v < kHubRelation ? "GOOD" : "EXCELLENT";
}

// ---------------------------------------------------------------- news

void Sim::tell(int kind, const std::string& text, int al) {
    news.push_back({now, kind, al, text});
    newsNo++;
    if (news.size() > 30) news.erase(news.begin());
}

// ---------------------------------------------------------------- relations

void Sim::relate(int al, float d, const std::string& why) {
    if (al < 0 || al >= kAirlineCount || fabsf(d) < 0.005f) return;
    Relation& r = relations[al];
    float was = r.v;
    r.v = std::max(0.0f, std::min(100.0f, r.v + d));
    r.log.push_back({now, r.v - was, why});
    if (r.log.size() > 6) r.log.erase(r.log.begin());
    // the offers it makes, and the fees it stands, depend on it
    if ((int)(was / 5) != (int)(r.v / 5)) planVer_++;
    if (was >= kRelRefuse && r.v < kRelRefuse) tell(NW_BAD, std::string(airline(al).name) + " IS ANGRY: IT SIGNS NOTHING NEW HERE", al);
    if (was < kHubRelation && r.v >= kHubRelation) tell(NW_GOOD, std::string(airline(al).name) + " LIKES YOUR AIRPORT: THE RELATION IS EXCELLENT", al);
}

float Sim::maxTariffOf(const Offer& o) const {
    return o.maxTariff + (relations[o.airline].v - 50.0f) * 0.005f + (hub[o.airline] == HUB_SIGNED ? 0.15f : 0.0f);
}

// ---------------------------------------------------------------- hubs

int Sim::hubs() const {
    int n = 0;
    for (int h : hub) if (h == HUB_SIGNED) n++;
    return n;
}

double Sim::hubPay(int al) const {
    int perDay = 0;
    for (auto& o : offers) if (o.active && o.airline == al) perDay += o.perDay;
    return 10000.0 + 1500.0 * perDay;
}

std::string Sim::hubNeeds(int al) const {
    const AirlineBook& b = airlineBook[al];
    int act = 0;
    for (auto& o : offers) if (o.active && o.airline == al) act++;
    if (relations[al].v < kHubRelation) return TextFormat("A RELATION OF %d %% (NOW %d %%)", (int)kHubRelation, (int)relations[al].v);
    if (act < 2) return TextFormat("TWO CONTRACTS (NOW %d)", act);
    if (b.flights < 12) return TextFormat("12 VISITS (SO FAR %d)", b.flights);
    if (b.late * 7 > b.flights) return TextFormat("FEWER DELAYS: %d OF ITS %d VISITS LEFT LATE", b.late, b.flights);
    if (hubs() >= kMaxHubs) return TextFormat("A FREE PLACE: THE AIRPORT IS THE HUB OF %d AIRLINES ALREADY", kMaxHubs);
    return "";
}

void Sim::hubCheck(int al) {
    if (al < 0 || al >= kAirlineCount || hub[al] != HUB_NONE || !hubNeeds(al).empty()) return;
    hub[al] = HUB_OFFERED;
    tell(NW_HUB, std::string(airline(al).name) + " WANTS TO MAKE YOUR AIRPORT ITS HUB: OPERATIONS, AIRLINES", al);
}

std::string Sim::answerHub(int al, bool yes) {
    if (al < 0 || al >= kAirlineCount) return "";
    std::string name = airline(al).name;
    if (yes) {
        if (hub[al] != HUB_OFFERED) return name + " HAS NOT ASKED FOR A HUB HERE";
        if (hubs() >= kMaxHubs) return TextFormat("THE AIRPORT IS THE HUB OF %d AIRLINES ALREADY: GIVE ONE UP FIRST", kMaxHubs);
        hub[al] = HUB_SIGNED;
        relate(al, 5, "THIS AIRPORT IS ITS HUB NOW");
        tell(NW_HUB, "YOUR AIRPORT IS THE HUB OF " + name + " NOW", al);
        planVer_++;
        saveState();
        return "YOUR AIRPORT IS THE HUB OF " + name + ": IT PAYS " + moneyText(hubPay(al)) + " A DAY FOR ITS BASE AND OFFERS ITS HUB ROUTES";
    }
    if (hub[al] == HUB_OFFERED) {
        hub[al] = HUB_NONE;
        relate(al, -3, "YOU DECLINED ITS HUB");
        return name + " TAKES ITS HUB ELSEWHERE FOR NOW";
    }
    if (hub[al] != HUB_SIGNED) return "";
    hub[al] = HUB_NONE;
    relate(al, -25, "YOU GAVE UP ITS HUB");
    for (auto& o : offers) if (o.airline == al && o.hubOnly) o.active = false;
    planVer_++;
    if (ap && opened) planFlights(now + 420);
    saveState();
    return name + " LEAVES ITS HUB: ITS HUB ROUTES END";
}

// Midnight. Airlines that have nothing to do with the airport forget, slowly; the others ask for a
// hub, give it up, or end their contracts.
void Sim::dayClose(int day) {
    (void)day;
    std::vector<char> here(kAirlineCount, 0);
    for (auto& o : offers) if (o.active) here[o.airline] = 1;
    bool replan = false;
    for (int al = 0; al < kAirlineCount; al++) {
        Relation& r = relations[al];
        if (!here[al]) r.v += std::max(-2.0f, std::min(2.0f, 50.0f - r.v));
        if (here[al] && r.v < kRelQuit) {
            for (auto& o : offers) if (o.airline == al) o.active = false;
            hub[al] = HUB_NONE;
            replan = true;
            tell(NW_BAD, std::string(airline(al).name) + " HAS HAD ENOUGH OF DELAYS AND LOST PASSENGERS: ALL ITS CONTRACTS END", al);
        } else if (hub[al] == HUB_SIGNED && r.v < kHubLost) {
            hub[al] = HUB_NONE;
            for (auto& o : offers) if (o.airline == al && o.hubOnly && o.active) { o.active = false; replan = true; }
            tell(NW_BAD, std::string(airline(al).name) + " GIVES UP ITS HUB HERE: THE RELATION FELL BELOW " + std::to_string((int)kHubLost) + " %", al);
        } else if (hub[al] == HUB_OFFERED && r.v < kHubRelation - 10) hub[al] = HUB_NONE;
        else hubCheck(al);
    }
    planVer_++;
    if (replan && ap && opened) planFlights(now);
}

// ---------------------------------------------------------------- the market moves

namespace {
unsigned mixU(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
}  // namespace

void Sim::marketNote(int kind, const Offer& o, int count, const std::string& text) {
    MarketEvent e;
    e.t = now;
    e.kind = kind;
    e.airline = o.airline;
    e.count = count;
    e.key = o.key;
    e.text = text;
    market.push_back(e);
    marketNo++;
    if (market.size() > 40) market.erase(market.begin());
}

void Sim::marketTick() {
    if (!liveMarket) return;
    if (marketNext_.size() != (size_t)kAirlineCount) {
        marketNext_.resize(kAirlineCount, 0);
        for (int a = 0; a < kAirlineCount; a++) if (marketNext_[a] <= 0) marketNext_[a] = now + (mixU((unsigned)a * 977u + 5u) % 360 + 10) * 60.0;
    }
    std::vector<char> here(kAirlineCount, 0);
    for (auto& o : offers) {
        if (o.active) here[o.airline] = 1;
        if (o.ask && (now > o.askUntil || !o.active)) o.ask = 0;   // it does not wait any longer
    }
    bool any = false;
    for (int a = 0; a < kAirlineCount; a++) {
        if (now < marketNext_[a]) continue;
        // who flies here looks every two to four hours, the others every four to nine
        unsigned h = mixU((unsigned)a * 2654435761u + (unsigned)(now / 60));
        marketNext_[a] = now + (here[a] ? 120 + h % 120 : 240 + h % 300) * 60.0;
        any = stirAirline(a) || any;
    }
    if (!any) return;
    offerCache_.clear();
    planVer_++;
}

bool Sim::stirAirline(int al) {
    const float rel = relations[al].v, like = std::max(-1.0f, std::min(1.0f, (rel - 50) / 50 + (paxMood - kMoodNeutral) / 70));   // (full aircraft please it too)
    const std::string who = airline(al).name;
    int fresh = 0, gone = 0, more = 0, fewer = 0;
    const Offer *aNew = nullptr, *aGone = nullptr, *aMore = nullptr, *aFewer = nullptr;
    bool replan = false, changed = false;
    for (size_t i = 0; i < offers.size(); i++) {
        Offer& o = offers[i];
        if (o.airline != al) continue;
        unsigned h = mixU((unsigned)i * 3266489917u ^ mixU((unsigned)(now / 60) + (unsigned)al * 131u));
        float u = (float)(h & 0xffff) / 65536.0f;
        int step = (h >> 18) & 3 ? 1 : 2;
        if (o.active) {
            if (o.night || o.ask || o.visits < 2 || now - o.changed < 16 * 3600) continue;   // (once a day at most)
            if (rel < 45 && o.perDay > 1 && u < 0.40f) {   // not content: it flies less
                o.perDay--;
                o.trend = -1;
                o.changed = now;
                replan = changed = true;
                std::string t = who + TextFormat(" FLIES LESS: %d A DAY TO %s INSTEAD OF %d (THE RELATION IS DOWN TO %d %%)", o.perDay, o.dest, o.perDay + 1, (int)rel);
                tell(NW_BAD, t, al);
                marketNote(MK_CUT, o, 1, t);
            } else if (rel >= 55 && o.perDay < std::min(12, o.base + 4) && u > 0.90f - 0.30f * like) {   // content: it would like to fly more
                o.ask = o.perDay + (rel >= kHubRelation ? step : 1);
                o.askUntil = now + 12 * 3600;
                changed = true;
                std::string t = who + TextFormat(" WOULD LIKE %d FLIGHTS A DAY TO %s INSTEAD OF %d: OPERATIONS, CONTRACTS", o.ask, o.dest, o.perDay);
                tell(NW_AIRLINE, t, al);
                marketNote(MK_ASK, o, o.ask - o.perDay, t);
            } else if (rel < 70 && o.perDay > 2 && u < 0.025f) {   // a thin season
                o.perDay--;
                o.trend = -1;
                o.changed = now;
                replan = changed = true;
                std::string t = who + TextFormat(" HAS A THIN SEASON: %d FLIGHTS A DAY TO %s INSTEAD OF %d", o.perDay, o.dest, o.perDay + 1);
                tell(NW_AIRLINE, t, al);
                marketNote(MK_CUT, o, 1, t);
            }
            continue;
        }
        if (o.hubOnly) continue;
        if (!o.open) {
            if (u < 0.075f + 0.03f * like) {
                o.open = true;
                o.perDay = o.night ? 1 : std::max(1, o.base + (int)(h >> 20) % 3 - 1);
                o.trend = 2;
                o.changed = now;
                fresh++;
                aNew = &o;
            }
        } else if (u < 0.105f - 0.035f * like) {
            o.open = false;
            o.changed = now;
            gone++;
            aGone = &o;
        } else if (!o.night && u > 0.87f) {
            int was = o.perDay, d = (h >> 21) & 1 ? step : -step;
            o.perDay = std::max(1, std::min(o.base + 3, o.perDay + d));
            if (o.perDay == was) continue;
            o.trend = o.perDay > was ? 1 : -1;
            o.changed = now;
            if (o.trend > 0) { more++; aMore = &o; } else { fewer++; aFewer = &o; }
        }
    }
    // one line for all of it: a single change with its route, several of them counted
    const int n = fresh + gone + more + fewer;
    if (n == 1) {
        const Offer* o = fresh ? aNew : gone ? aGone : more ? aMore : aFewer;
        const char* what = fresh ? " HAS A NEW ROUTE: %s TO %s, %d A DAY" : gone ? " TAKES A ROUTE BACK: %s TO %s" : more ? " OFFERS MORE FLIGHTS: %s TO %s, %d A DAY" : " OFFERS FEWER FLIGHTS: %s TO %s, %d A DAY";
        marketNote(fresh ? MK_NEW : gone ? MK_GONE : more ? MK_MORE : MK_FEWER, *o, 1, who + TextFormat(what, o->type, o->dest, o->perDay));
    } else if (n) {
        std::string t;
        auto part = [&](int k, const char* one, const char* many) { if (k) t += (t.empty() ? ": " : ", ") + (k == 1 ? std::string(one) : TextFormat(many, k)); };
        part(fresh, "1 NEW ROUTE", "%d NEW ROUTES");
        part(more, "MORE FLIGHTS ON 1", "MORE FLIGHTS ON %d");
        part(fewer, "FEWER ON 1", "FEWER ON %d");
        part(gone, "1 TAKEN BACK", "%d TAKEN BACK");
        marketNote(fresh ? MK_NEW : more ? MK_MORE : fewer ? MK_FEWER : MK_GONE, *(fresh ? aNew : more ? aMore : fewer ? aFewer : aGone), n, who + t);
    }
    if (replan) {
        planVer_++;
        if (ap && opened) planFlights(now + 420);
    }
    return changed || fresh || gone || more || fewer;
}

int Sim::asking() const {
    int n = 0;
    for (auto& o : offers) if (o.active && o.ask) n++;
    return n;
}

std::string Sim::answerAsk(int i, bool yes) {
    if (i < 0 || i >= (int)offers.size() || !offers[i].active || !offers[i].ask) return "THE AIRLINE DOES NOT ASK FOR ANYTHING ANY MORE";
    Offer& o = offers[i];
    std::string who = airline(o.airline).name;
    int ask = o.ask, was = o.perDay;
    o.ask = 0;
    if (!yes) {
        relate(o.airline, -0.5f, "YOU DID NOT WANT MORE OF ITS FLIGHTS");
        planVer_++;
        return who + TextFormat(" STAYS AT %d FLIGHTS A DAY", was);
    }
    o.perDay = ask;
    o.trend = 1;
    o.changed = now;
    relate(o.airline, 1.0f, TextFormat("YOU GAVE IT %d MORE FLIGHTS A DAY", ask - was));
    planVer_++;
    int conf = 0;
    offerProblem(i, &conf);
    if (ap && opened) planFlights(now + 420);
    saveState();
    std::string r = who + TextFormat(" FLIES %d TIMES A DAY TO %s NOW", ask, o.dest);
    if (conf) r += TextFormat(": %d OF THEM FIND NO STAND - MOVE ITS SLOTS OR BUILD STANDS", conf);
    return r;
}

// ---------------------------------------------------------------- signing without reading a list

int Sim::busiestHour(int also, int* at, int alsoShift) const {
    static thread_local std::vector<int> n;   // movements in every five minutes of the day
    n.assign(288, 0);
    for (size_t i = 0; i < offers.size(); i++) {
        const Offer& o = offers[i];
        if (!o.active && (int)i != also) continue;
        for (int k = 0; k < o.perDay; k++) {
            double m = offerSlotMinute(o, (int)i, k) + ((int)i == also && alsoShift != kOwnShift ? alsoShift - o.shift : 0);
            for (double t : {m, m + o.stayMin}) n[(size_t)(((int)(t / 5) % 288 + 288) % 288)]++;
        }
    }
    int sum = 0, most = 0, where = 0;
    for (int k = 0; k < 12; k++) sum += n[(size_t)k];
    for (int k = 0; k < 288; k++) {
        if (sum > most) { most = sum; where = k; }
        sum += n[(size_t)((k + 12) % 288)] - n[(size_t)k];
    }
    if (at) *at = where * 5;
    return most;
}

int Sim::hourlyCapacity() const {
    int usable = 0;
    for (size_t i = 0; ap && i < ap->runways.size(); i++) if (runwayUsable((int)i) && rwyModeOf((int)i) != RM_CLOSED) usable++;
    return 30 * usable;
}

// The offer that brings the most a day of those that can come at all, find a stand for every flight, and
// do not push the busiest hour past what the runways take: more flights there would only wait in the
// air and fly elsewhere. Its slots may be moved up to three hours to find such a place. (No hub
// routes: those are a decision of their own.)
Sim::Pick Sim::bestOffer() const {
    Pick best;
    if (!ap || standNode.size() != ap->stands.size()) return best;
    std::vector<std::pair<double, int>> c;
    for (size_t i = 0; i < offers.size(); i++)
        if (!offers[i].active && !offers[i].hubOnly && offers[i].open) c.push_back({-offerIncome((int)i) * offers[i].perDay, (int)i});
    std::sort(c.begin(), c.end());
    basePlan();
    const int room = std::max(hourlyCapacity(), busiestHour());
    double bv = 0;
    int tried = 0;
    for (auto& e : c) {
        double v = -e.first;
        if (v <= bv || tried > 250) break;
        if (!offerBar(e.second).empty()) continue;
        tried++;
        for (int s : {0, -30, 30, -60, 60, -90, 90, -135, 135, -180, 180}) {
            if (offers[e.second].night && s) break;   // a night stop keeps its evening
            int fail = 0, down = 0;
            fitOffer(e.second, &fail, &down, s);
            if (fail || busiestHour(e.second, nullptr, s) > room) continue;
            double w = v * (1.0 - 0.6 * down / offers[e.second].perDay) * (s ? 0.98 : 1.0);   // a worse stand than it asks for costs money and goodwill
            if (w > bv) { bv = w; best.offer = e.second; best.shift = s; }
            if (!down) break;
        }
    }
    return best;
}

std::string Sim::signBest(int n) {
    int done = 0;
    double sum = 0;
    std::string names;
    for (; done < n; done++) {
        Pick p = bestOffer();
        if (p.offer < 0) break;
        Offer& o = offers[p.offer];
        o.active = true;
        o.shift = p.shift;
        o.visits = 0;
        sum += offerIncome(p.offer) * o.perDay;
        starterDone = true;
        planVer_++;
        if (done < 3) names += std::string(done ? ", " : "") + airline(o.airline).name + " " + o.type;
    }
    if (!done) return busiestHour() >= hourlyCapacity() ? "THE RUNWAYS ARE FULL IN THE BUSIEST HOUR: MORE FLIGHTS WOULD ONLY WAIT IN THE AIR. BUILD ANOTHER RUNWAY, OR MOVE A CONTRACT TO A QUIETER HOUR"
                                                        : "NO OTHER OFFER FITS THE STANDS THAT ARE FREE: BUILD STANDS, OR END A CONTRACT";
    if (ap && opened) planFlights(now + 420);
    saveState();
    return TextFormat("SIGNED %d: %s%s - ABOUT %s A DAY", done, names.c_str(), done > 3 ? " ..." : "", moneyText(sum).c_str());
}

// ---------------------------------------------------------------- private aircraft

int Sim::gaStands(int* linked) const {
    int n = 0, l = 0;
    for (size_t i = 0; ap && i < ap->stands.size(); i++)
        if (ap->stands[i].use == 1) { n++; if (i < standNode.size() && standNode[i] >= 0 && standPathW[i] > 0) l++; }
    if (linked) *linked = l;
    return n;
}

int Sim::gaSharedStands() const {
    if (!gaShare || !ap) return 0;
    int n = 0;
    for (size_t i = 0; i < ap->stands.size(); i++)
        if (ap->stands[i].use == 0 && ap->stands[i].boarding != Boarding::Jetway && i < standNode.size() && standNode[i] >= 0 && standPathW[i] > 0) n++;
    return n;
}

std::string Sim::gaProblem() const {
    if (!ap) return "";
    int linked = 0, n = gaStands(&linked), shared = gaSharedStands();
    if (n && linked < n)
        return TextFormat("%d OF %d STANDS FOR PRIVATE AIRCRAFT HAVE NO TAXI PATH: NOBODY CAN GET THERE. DO THIS: OPERATIONS, PRIVATE JETS, DRAW THE TAXI PATHS (OR THE COMMAND LINKSTANDS ON THE DESIGN MAP)", n - linked, n);
    if (linked || shared) return "";
    return "NO STAND FOR PRIVATE AIRCRAFT. DO THIS: SELECT A STAND ON THE DESIGN MAP AND PRESS GENERAL AVIATION - OR LET THEM USE THE AIRLINES' FREE REMOTE STANDS";
}

// Nobody is planned on the stand between the two times: neither one of today's flights nor - every
// day is the same - the signed contracts of the days after.
bool Sim::freeFor(int si, double from, double to, int self) const {
    const Stand& s = ap->stands[si];
    const double room = 20 * 60;
    for (auto& g : flights) {
        if (g.id == self || g.stand != s.id || g.ph >= Phase::Pushback) continue;
        if (from < g.sdt + room && g.sta - room < to) return false;
    }
    if (s.use == 1) return true;
    basePlan();
    if (si >= (int)baseBusy_.size()) return true;
    for (auto& u : baseBusy_[si])
        for (double day = floor(from / 86400) - 1; day <= floor(to / 86400) + 1; day++)
            if (from < u.second + day * 86400 + room && u.first + day * 86400 - room < to) return false;
    return true;
}

double Sim::gaRequestFee(const GaRequest& r) const {
    double stay = (r.sdt - r.sta) / 60.0;
    return gaFees(r.ac, stay, 0).total() + nightFee(r.ac, stay) * gaTariff;
}

// Every few hours somebody asks for a longer stay, when there is a stand to ask for.
void Sim::gaRequestTick(double rate) {
    gaRequests.erase(std::remove_if(gaRequests.begin(), gaRequests.end(), [&](const GaRequest& r) { return now > r.until; }), gaRequests.end());
    if (gaRequests.size() >= 4 || frand() >= 120.0 / 9000.0 * rate) return;
    static const char* const who[] = {"A COMPANY BOARD", "A FILM CREW", "A FOOTBALL TEAM", "A SURGEON ON CALL", "A FAMILY ON HOLIDAY", "A TRADE DELEGATION",
                                      "A RACING DRIVER", "A ROCK BAND", "AN AIR TAXI FIRM", "A MINISTER'S OFFICE", "AN ART DEALER", "A SURVEY COMPANY"};
    GaRequest r;
    r.sta = now + 45 * 60 + frand() * 5 * 3600;
    float u = frand();
    double day = floor(r.sta / 86400) * 86400;
    if (u < 0.40f) r.sdt = r.sta + (5 + 5 * frand()) * 3600;                                 // the day
    else if (u < 0.80f) r.sdt = day + 86400 + (7 + 4 * frand()) * 3600;                      // until the next morning
    else r.sdt = day + 86400 * (2 + (int)(frand() * 2)) + (8 + 8 * frand()) * 3600;          // a few days
    Flight f;
    for (size_t k = 0, n = ap->stands.size(); k < n; k++) {
        size_t si = (k + rnd() % n) % n;
        const Stand& s = ap->stands[si];
        if (standNode[si] < 0 || (s.use != 1 && (!gaShare || s.boarding == Boarding::Jetway)) || !freeFor((int)si, r.sta, r.sdt, -1)) continue;
        if (!gaSetup(f, s)) continue;
        r.id = nextRequest++;
        r.ac = f.ac;
        r.livery = f.livery;
        r.call = f.call;
        r.owner = who[rnd() % 12];
        r.until = std::min(now + 3 * 3600.0, r.sta - 20 * 60);
        gaRequests.push_back(r);
        if (gaAuto) answerGa(r.id, true);
        else tell(NW_GA, r.owner + " ASKS FOR A PARKING PLACE (" + r.call + "): OPERATIONS, PRIVATE AIRCRAFT");
        return;
    }
}

std::string Sim::answerGa(int id, bool yes) {
    auto it = std::find_if(gaRequests.begin(), gaRequests.end(), [&](const GaRequest& r) { return r.id == id; });
    if (it == gaRequests.end()) return "THAT REQUEST HAS RUN OUT";
    GaRequest r = *it;
    if (!yes) { gaRequests.erase(it); return r.owner + " LOOKS FOR ANOTHER AIRPORT"; }
    Flight f;
    f.ac = r.ac;
    f.airline = f.offer = -1;
    f.livery = r.livery;
    f.call = r.call;
    f.owner = r.owner;
    f.sta = f.sta0 = r.sta;
    f.sdt = f.sdt0 = r.sdt;
    // a private stand first, then one of the airlines' that is free all that time
    int best = -1;
    float bs = 1e18f;
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (standNode[si] < 0 || !standFits(s, f.ac, nullptr) || !freeFor((int)si, f.sta, f.sdt, -1)) continue;
        float sc = s.width * s.length + (s.use == 1 ? 0.0f : 50000.0f);
        if (sc < bs) { bs = sc; best = (int)si; }
    }
    if (best < 0) return "NO STAND IS FREE FROM " + hhmm(r.sta) + " FOR THAT LONG ANY MORE";
    f.id = nextFlight++;
    f.stand = f.stand0 = ap->stands[best].id;
    flightNumbers(f);
    f.note = "A LONGER STAY, AGREED WITH " + r.owner;
    flights.push_back(f);
    gaRequests.erase(it);
    return r.owner + " COMES AT " + hhmm(r.sta) + " TO STAND " + ap->stands[best].name + " AND PAYS ABOUT " + moneyText(gaRequestFee(r));
}
