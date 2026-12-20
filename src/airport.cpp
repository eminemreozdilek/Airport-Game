#include "airport.h"
#include "landside.h"
#include "termnav.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

Zone zoneOf(EntType t) {
    switch (t) {
        case EntType::Apron:
        case EntType::Road:
        case EntType::VehiclePark:
        case EntType::Stand: return Zone::Apron;
        case EntType::Terminal: return Zone::Terminal;
        case EntType::FreeZone:
        case EntType::Tower: return Zone::Free;
        default: return Zone::Runway;  // runways, taxiways, taxi paths
    }
}

const char* zoneName(Zone z) {
    switch (z) {
        case Zone::Runway: return "RUNWAY ZONE";
        case Zone::Apron: return "APRON ZONE";
        case Zone::Terminal: return "TERMINAL ZONE";
        default: return "FREE ZONE";
    }
}

const char* typeName(EntType t) {
    switch (t) {
        case EntType::Runway: return "RUNWAY";
        case EntType::Taxiway: return "TAXIWAY";
        case EntType::TaxiPath: return "TAXIPATH";
        case EntType::Apron: return "APRON";
        case EntType::Stand: return "STAND";
        case EntType::Terminal: return "TERMINAL";
        case EntType::FreeZone: return "FREEZONE";
        case EntType::Road: return "SERVICE ROAD";
        case EntType::VehiclePark: return "VEHICLE PARK";
        case EntType::Tower: return "ATC TOWER";
        default: return "NONE";
    }
}

const char* vparkName(int kind) { return kind == VP_DEPOT ? "FUEL DEPOT" : "VEHICLE PARK"; }

int depotTanks(const std::vector<Vec2>& outline) {
    if (outline.size() < 3) return 0;
    return std::max(1, std::min(6, (int)(fabsf(polyArea(outline)) / 450.0f)));
}

void depotBay(const std::vector<Vec2>& outline, Vec2& pos, float& rot) {
    pos = {0, 0};
    rot = 0;
    size_t n = outline.size();
    if (n < 3) return;
    size_t bi = 0;
    float best = -1;
    for (size_t i = 0; i < n; i++) {
        float l = dist(outline[i], outline[(i + 1) % n]);
        if (l > best) { best = l; bi = i; }
    }
    Vec2 a = outline[bi], b = outline[(bi + 1) % n], ax = normalize(b - a), in = perp(ax);
    Vec2 mid = (a + b) * 0.5f;
    if (dot(polyCentroid(outline) - mid, in) < 0) in = in * -1.0f;
    pos = mid + in * 5.0f;
    rot = atan2f(ax.y, ax.x);
}

bool depotLane(const std::vector<Vec2>& outline, Vec2 p) {
    size_t n = outline.size();
    if (n < 3) return false;
    size_t bi = 0;
    float best = -1;
    for (size_t i = 0; i < n; i++) {
        float l = dist(outline[i], outline[(i + 1) % n]);
        if (l > best) { best = l; bi = i; }
    }
    return distPointSeg(p, outline[bi], outline[(bi + 1) % n]) <= 10.0f;
}

TaxiPath* Airport::findRoad(int id) {
    for (auto& r : roads) if (r.id == id) return &r;
    return nullptr;
}
const TaxiPath* Airport::findRoad(int id) const {
    for (auto& r : roads) if (r.id == id) return &r;
    return nullptr;
}

int Airport::busGateCount() const {
    int n = 0;
    for (auto& t : terminals)
        for (auto& f : t.floors)
            for (auto& it : f.items) if (it.type == ItemType::BusGate) n++;   // ground gates
    return n;
}

void Runway::corners(Vec2 out[4]) const {
    Vec2 n = perp(dir()) * (width * 0.5f);
    out[0] = a + n; out[1] = b + n; out[2] = b - n; out[3] = a - n;
}

void Stand::corners(Vec2 out[4]) const {
    Vec2 f = nose() * (length * 0.5f), s = side() * (width * 0.5f);
    out[0] = pos - f + s; out[1] = pos + f + s; out[2] = pos + f - s; out[3] = pos - f - s;
}

// Round figures (5 m steps), each a little more than the biggest aircraft of the code needs.
void standSizeForCode(char code, float& w, float& l) {
    switch (code) {
        // length: the longest type of the code + 10 m in front of its nose (5 m under 25 m long)
        case 'A': w = 20; l = 25; break;
        case 'B': w = 30; l = 35; break;
        case 'D': w = 60; l = 75; break;   // a 767-400 is 61 m long
        case 'E': w = 75; l = 90; break;   // a 777-9 is 77 m long
        case 'F': w = 90; l = 90; break;   // an A380 spans 80 m (+7 m wingtip room); a 747-8 is 76 m long
        default: w = 45; l = 55; break;    // C: an A321 is 44.5 m long
    }
}

bool standsOverlap(const Stand& a, const Stand& b) {
    Vec2 ca[4], cb[4];
    a.corners(ca);
    b.corners(cb);
    const Vec2 axes[4] = {a.nose(), a.side(), b.nose(), b.side()};
    for (const Vec2& ax : axes) {   // separating axis test of the two rectangles
        float a0 = 1e30f, a1 = -1e30f, b0 = 1e30f, b1 = -1e30f;
        for (int i = 0; i < 4; i++) {
            float p = dot(ca[i], ax), q = dot(cb[i], ax);
            a0 = std::min(a0, p); a1 = std::max(a1, p);
            b0 = std::min(b0, q); b1 = std::max(b1, q);
        }
        if (a1 <= b0 + 0.1f || b1 <= a0 + 0.1f) return false;
    }
    return true;
}

float TaxiPath::length() const {
    float l = 0;
    for (size_t i = 0; i + 1 < pts.size(); i++) l += dist(pts[i], pts[i + 1]);
    return l;
}

bool Airport::empty() const {
    return runways.empty() && taxiways.empty() && aprons.empty() && terminals.empty() &&
           freezones.empty() && stands.empty() && paths.empty() && roads.empty() && vparks.empty() && towers.empty();
}

std::vector<PolyArea>& Airport::polys(EntType t) {
    switch (t) {
        case EntType::Taxiway: return taxiways;
        case EntType::Apron: return aprons;
        case EntType::Terminal: return terminals;
        case EntType::VehiclePark: return vparks;
        case EntType::Tower: return towers;
        default: return freezones;
    }
}
const std::vector<PolyArea>& Airport::polys(EntType t) const {
    return const_cast<Airport*>(this)->polys(t);
}

template <class V> static auto findById(V& v, int id) -> decltype(&v[0]) {
    for (auto& e : v) if (e.id == id) return &e;
    return nullptr;
}

Runway* Airport::findRunway(int id) { return findById(runways, id); }
const Runway* Airport::findRunway(int id) const { return findById(runways, id); }
Stand* Airport::findStand(int id) { return findById(stands, id); }
const Stand* Airport::findStand(int id) const { return findById(stands, id); }
TaxiPath* Airport::findPath(int id) { return findById(paths, id); }
const TaxiPath* Airport::findPath(int id) const { return findById(paths, id); }
PolyArea* Airport::findPoly(EntType t, int id) { return findById(polys(t), id); }
const PolyArea* Airport::findPoly(EntType t, int id) const { return findById(polys(t), id); }

int Airport::apronAt(Vec2 p) const {
    for (auto& a : aprons) if (pointInPoly(p, a.pts)) return a.id;
    return -1;
}

bool Airport::nameUsed(const std::string& n) const {
    for (auto& e : runways) if (e.name == n) return true;
    for (auto& e : taxiways) if (e.name == n) return true;
    for (auto& e : aprons) if (e.name == n) return true;
    for (auto& e : terminals) if (e.name == n) return true;
    for (auto& e : freezones) if (e.name == n) return true;
    for (auto& e : stands) if (e.name == n) return true;
    for (auto& e : paths) if (e.name == n) return true;
    for (auto& e : roads) if (e.name == n) return true;
    for (auto& e : vparks) if (e.name == n) return true;
    for (auto& e : towers) if (e.name == n) return true;
    return false;
}

bool Airport::anchorPos(const Anchor& a, Vec2& out) const {
    switch (a.type) {
        case AnchorType::RunwayCL: {
            const Runway* r = findRunway(a.ref);
            if (!r) return false;
            out = lerp(r->a, r->b, a.t);
            return true;
        }
        case AnchorType::StandEntry: {
            const Stand* s = findStand(a.ref);
            if (!s) return false;
            out = s->entrance();
            return true;
        }
        case AnchorType::PathJoin: {
            const TaxiPath* p = findPath(a.ref);
            if (!p || p->pts.size() < 2) return false;
            int seg = std::max(0, std::min(a.seg, (int)p->pts.size() - 2));
            out = lerp(p->pts[seg], p->pts[seg + 1], a.t);
            return true;
        }
        default: return false;
    }
}

std::string Airport::anchorDesc(const Anchor& a) const {
    char buf[96];
    switch (a.type) {
        case AnchorType::RunwayCL: {
            const Runway* r = findRunway(a.ref);
            if (!r) break;
            snprintf(buf, sizeof buf, "RWY %s CL @%.0fm", r->name.c_str(), a.t * r->length());
            return buf;
        }
        case AnchorType::StandEntry: {
            const Stand* s = findStand(a.ref);
            if (!s) break;
            snprintf(buf, sizeof buf, "STAND %s ENTRY", s->name.c_str());
            return buf;
        }
        case AnchorType::PathJoin: {
            const TaxiPath* p = findPath(a.ref);
            if (!p) break;
            snprintf(buf, sizeof buf, "JOIN %s", p->name.c_str());
            return buf;
        }
        default: break;
    }
    return "OPEN";
}

void Airport::resolve() {
    for (auto& r : runways) {
        int n = (int)std::lround(r.heading() / 10.0f);
        if (n <= 0) n = 36;
        if (n > 36) n -= 36;
        int m = n + 18;
        if (m > 36) m -= 36;
        char buf[16];
        snprintf(buf, sizeof buf, "%02d/%02d", n, m);
        r.name = buf;
    }
    // Parallel runways with the same number: L, C and R as the pilot sees them on final, looking
    // along the runway towards that number (the other end swaps L and R).
    for (size_t i = 0; i < runways.size(); i++) {
        int ni = atoi(runways[i].name.c_str()), lo = std::min(ni, ni > 18 ? ni - 18 : ni + 18);
        if (runways[i].name.find_first_of("LCR") != std::string::npos) continue;
        std::vector<size_t> grp;
        for (size_t j = 0; j < runways.size(); j++) {
            int nj = atoi(runways[j].name.c_str());
            if (std::min(nj, nj > 18 ? nj - 18 : nj + 18) == lo) grp.push_back(j);
        }
        if (grp.size() < 2 || grp.size() > 3) continue;
        Vec2 D = dirOfHeading(lo * 10.0f), left = perp(D);
        std::sort(grp.begin(), grp.end(), [&](size_t a, size_t b) {
            return dot((runways[a].a + runways[a].b) * 0.5f, left) > dot((runways[b].a + runways[b].b) * 0.5f, left);
        });
        const char* sfx = grp.size() == 2 ? "LR" : "LCR";
        for (size_t k = 0; k < grp.size(); k++) {
            Runway& r = runways[grp[k]];
            char lo1 = sfx[k], hi1 = lo1 == 'L' ? 'R' : lo1 == 'R' ? 'L' : 'C';
            int a = atoi(r.name.c_str()), b = atoi(r.name.c_str() + r.name.find('/') + 1);
            char buf[16];
            snprintf(buf, sizeof buf, "%02d%c/%02d%c", a, a == lo ? lo1 : hi1, b, b == lo ? lo1 : hi1);
            r.name = buf;
        }
    }
    // Two kinds of gate: a gate on the ground floor is a ground gate (bus or walk), a jetway gate
    // belongs upstairs. Old files had walk-out gates downstairs: they become ground gates.
    for (auto& t : terminals) {
        if (t.floors.empty()) continue;
        float h = 0;
        for (auto& f : t.floors) h += f.height;
        t.height = h;
        for (auto& it : t.floors[0].items) if (it.type == ItemType::Gate) it.type = ItemType::BusGate;
        t.floors[0].outline.clear();   // the ground floor is the terminal's own outline
        for (auto& f : t.floors) if (f.outline.size() < 3) f.outline.clear();
        for (auto& f : t.floors) for (auto& it : f.items) it.use = 0;
    }
    for (auto& s : stands) {
        s.apronId = apronAt(s.pos);
        const PolyArea* gt = nullptr;
        int gf = 0;
        const TermItem* g = findGate(s.gateId, &gt, &gf);
        // a bridge is measured to the floor of its gate, the walk out to the ground floor
        float ground = 1e9f;
        for (auto& t : terminals) if (t.pts.size() >= 3) ground = std::min(ground, standTerminalGap(s, t));
        bool near = (g && gt && g->type == ItemType::Gate ? standTerminalGap(s, *gt, gf) : ground) <= kJetwayMaxGap + 0.01f;
        if (!g) {                                     // its gate was removed
            if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar;
            s.gateId = -1;
        } else if (g->type == ItemType::Gate) {       // a jetway gate: a bridge or nothing
            if (gf < 1 || gf > kJetwayMaxFloor || !near) { s.gateId = -1; if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar; }
            else s.boarding = Boarding::Jetway;
        } else {                                      // a ground gate (older files): it belongs to no stand any more
            s.gateId = -1;
            if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar;
        }
        // on foot only where the stand lies right at the terminal; otherwise the apron bus
        if (s.use == 0 && !near && (s.boarding == Boarding::Walk || s.boarding == Boarding::StairCar)) s.boarding = Boarding::Bus;
        // the second floor of a bridge: another jetway gate, on another floor of the same terminal
        if (s.gate2Id >= 0) {
            const PolyArea* t2 = nullptr;
            int f2 = 0;
            const TermItem* g2 = findGate(s.gate2Id, &t2, &f2);
            bool jet = s.boarding == Boarding::Jetway && g2 && g2->type == ItemType::Gate && t2 == gt && f2 != gf && f2 >= 1 && f2 <= kJetwayMaxFloor;
            if (!jet || s.gate2Id == s.gateId) s.gate2Id = -1;
        }
        if (s.bridges != 1 && !canDoubleBridge(s)) s.bridges = 1;
    }
    // a jetway gate through which only arriving passengers come: the arrival gate of a two-floor
    // bridge that splits arrivals and departures (domestic / international bridges board at both)
    for (auto& s : stands) {
        if (s.gate2Id < 0 || s.bridgeUse == BU_DOM_INTL) continue;
        const TermItem* dep = gateOfStand(s, nullptr, nullptr, false);
        const TermItem* arr = gateOfStand(s, nullptr, nullptr, true);
        if (!dep || !arr || dep == arr) continue;
        bool boards = false;
        for (auto& o : stands) if (gateOfStand(o, nullptr, nullptr, false) == arr) boards = true;
        if (!boards) const_cast<TermItem*>(arr)->use = 1;
    }
    // Two passes so that a path joined to another pinned path settles.
    for (int pass = 0; pass < 2; pass++) {
        for (auto& p : paths) {
            if (p.pts.size() < 2) continue;
            Vec2 q;
            if (p.start.type != AnchorType::Free) {
                if (p.start.ref != p.id && anchorPos(p.start, q)) p.pts.front() = q;
                else p.start = Anchor{};
            }
            if (p.end.type != AnchorType::Free) {
                if (p.end.ref != p.id && anchorPos(p.end, q)) p.pts.back() = q;
                else p.end = Anchor{};
            }
        }
    }
}

template <class V> static void eraseId(V& v, int id) {
    v.erase(std::remove_if(v.begin(), v.end(), [id](const typename V::value_type& e) { return e.id == id; }), v.end());
}

void Airport::erase(EntType t, int id) {
    switch (t) {
        case EntType::Runway: eraseId(runways, id); break;
        case EntType::Stand: eraseId(stands, id); break;
        case EntType::TaxiPath: eraseId(paths, id); break;
        case EntType::Apron:
            resolve();
            stands.erase(std::remove_if(stands.begin(), stands.end(),
                                        [id](const Stand& s) { return s.apronId == id; }), stands.end());
            eraseId(aprons, id);
            break;
        case EntType::Road: eraseId(roads, id); break;
        case EntType::Taxiway:
        case EntType::Terminal:
        case EntType::VehiclePark:
        case EntType::Tower:
        case EntType::FreeZone: eraseId(polys(t), id); break;
        default: break;
    }
    resolve();
}

bool Airport::bounds(Vec2& mn, Vec2& mx) const {
    bool any = false;
    auto add = [&](Vec2 p) {
        if (!any) { mn = mx = p; any = true; return; }
        mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y);
        mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y);
    };
    for (auto& r : runways) { Vec2 c[4]; r.corners(c); for (auto& p : c) add(p); }
    for (auto t : {EntType::Taxiway, EntType::Apron, EntType::Terminal, EntType::FreeZone, EntType::VehiclePark, EntType::Tower})
        for (auto& a : polys(t)) for (auto& p : a.pts) add(p);
    for (auto& t : terminals) for (auto& f : t.floors) for (auto& p : f.outline) add(p);
    for (auto& s : stands) { Vec2 c[4]; s.corners(c); for (auto& p : c) add(p); }
    for (auto& p : paths) for (auto& q : p.pts) add(q);
    for (auto& p : roads) for (auto& q : p.pts) add(q);
    return any;
}

// ---------------------------------------------------------------- save / load

static std::string san(std::string s) {
    for (auto& c : s) if (c == ' ' || c == '\t' || c == '\n' || c == '\r') c = '_';
    if (s.empty()) s = "-";
    return s;
}

bool Airport::save(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    write(f);
    return f.good();
}

void Airport::write(std::ostream& f) const {
    f.precision(9);   // every position comes back exactly as it was
    f << "AIRPORTCAD 1\n";
    f << "NAME " << san(name) << "\n";
    f << "NEXTID " << nextId << "\n";
    for (auto& r : runways)
        f << "RUNWAY " << r.id << ' ' << r.a.x << ' ' << r.a.y << ' ' << r.b.x << ' ' << r.b.y << ' ' << r.width << "\n";
    auto wp = [&](const char* tag, const std::vector<PolyArea>& v, bool kind = false) {
        for (auto& p : v) {
            f << tag << ' ' << p.id << ' ' << san(p.name) << ' ' << p.height << ' ' << p.pts.size();
            for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
            if (kind) f << ' ' << p.kind;
            f << "\n";
        }
    };
    wp("TAXIWAY", taxiways);
    wp("APRON", aprons);
    wp("TERMINAL", terminals);
    wp("FREEZONE", freezones, true);   // (what it is stands at the end: older files have nothing there)
    wp("TOWER", towers);
    for (auto& p : vparks) {
        f << "VPARK " << p.id << ' ' << san(p.name) << ' ' << p.kind << ' ' << p.pts.size();
        for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
        f << "\n";
    }
    for (auto& p : roads) {
        f << "ROAD " << p.id << ' ' << san(p.name) << ' ' << p.width << ' ' << p.pts.size();
        for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
        f << "\n";
    }
    for (auto& t : terminals) {
        for (size_t fi = 0; fi < t.floors.size(); fi++) {
            const Floor& fl = t.floors[fi];
            f << "FLOOR " << t.id << ' ' << san(fl.label) << ' ' << fl.height << "\n";
            if (fl.outline.size() >= 3) {
                f << "FLOORPLAN " << t.id << ' ' << fi << ' ' << fl.outline.size();
                for (auto& q : fl.outline) f << ' ' << q.x << ' ' << q.y;
                f << "\n";
            }
            for (auto& z : fl.zones) {
                f << "TZONE " << t.id << ' ' << fi << ' ' << z.id << ' ' << (int)z.type << ' ' << z.pts.size();
                for (auto& q : z.pts) f << ' ' << q.x << ' ' << q.y;
                f << "\n";
            }
            for (auto& w : fl.walls) {
                f << "TWALL " << t.id << ' ' << fi << ' ' << w.id << ' ' << w.pts.size();
                for (auto& q : w.pts) f << ' ' << q.x << ' ' << q.y;
                f << ' ' << w.kind << ' ' << w.svc << "\n";
            }
            for (auto& it : fl.items)
                f << "TITEM " << t.id << ' ' << fi << ' ' << it.id << ' ' << (int)it.type << ' ' << san(it.name) << ' '
                  << it.pos.x << ' ' << it.pos.y << ' ' << deg(it.rot) << ' ' << it.staff << ' ' << it.airline << ' ' << it.len << "\n";
        }
    }
    for (auto& s : stands)
        f << "STAND " << s.id << ' ' << san(s.name) << ' ' << s.pos.x << ' ' << s.pos.y << ' ' << s.width << ' '
          << s.length << ' ' << deg(s.rot) << ' ' << s.code << ' ' << (int)s.boarding << ' ' << s.gateId << ' ' << s.use << ' ' << s.gate2Id << ' '
          << s.bridgeUse << ' ' << s.bridges << "\n";
    for (auto& p : paths) {
        f << "TAXIPATH " << p.id << ' ' << san(p.name) << ' ' << p.width << ' '
          << (int)p.start.type << ' ' << p.start.ref << ' ' << p.start.seg << ' ' << p.start.t << ' '
          << (int)p.end.type << ' ' << p.end.ref << ' ' << p.end.seg << ' ' << p.end.t << ' ' << p.pts.size();
        for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
        f << ' ' << p.dir << "\n";
    }
}

bool Airport::load(const std::string& path) {
    std::ifstream f(path);
    return f && read(f);
}

bool Airport::read(std::istream& f) {
    std::string line, tag;
    if (!std::getline(f, line) || line.rfind("AIRPORTCAD", 0) != 0) return false;
    Airport a;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        if (!(in >> tag)) continue;
        if (tag == "NAME") in >> a.name;
        else if (tag == "NEXTID") in >> a.nextId;
        else if (tag == "RUNWAY") {
            Runway r;
            if (in >> r.id >> r.a.x >> r.a.y >> r.b.x >> r.b.y >> r.width) a.runways.push_back(r);
        } else if (tag == "TAXIWAY" || tag == "APRON" || tag == "TERMINAL" || tag == "FREEZONE" || tag == "TOWER") {
            PolyArea p;
            size_t n = 0;
            if (!(in >> p.id >> p.name >> p.height >> n) || n > 100000) continue;
            p.pts.resize(n);
            bool ok = true;
            for (auto& q : p.pts) if (!(in >> q.x >> q.y)) ok = false;
            if (!ok || n < 3) continue;
            EntType t = tag == "TAXIWAY" ? EntType::Taxiway : tag == "APRON" ? EntType::Apron
                      : tag == "TERMINAL" ? EntType::Terminal : tag == "TOWER" ? EntType::Tower : EntType::FreeZone;
            int kind = 0;
            if (t == EntType::FreeZone && in >> kind && kind > 0 && kind < FK_KINDS) p.kind = kind;
            a.polys(t).push_back(p);
        } else if (tag == "STAND") {
            Stand s;
            float rd = 90;
            if (in >> s.id >> s.name >> s.pos.x >> s.pos.y >> s.width >> s.length >> rd >> s.code) {
                s.rot = rad(rd);
                int b = 1, g = -1;
                if (in >> b >> g) {  // newer files
                    if (b >= 0 && b <= 3) s.boarding = (Boarding)b;
                    s.gateId = g;
                    int u = 0;
                    if (in >> u) s.use = u == 1 ? 1 : 0;
                    int g2 = -1;
                    if (in >> g2) s.gate2Id = g2;
                    int bu = 0;
                    if (in >> bu) s.bridgeUse = bu >= 0 && bu <= 2 ? bu : 0;
                    int nb = 1;
                    if (in >> nb) s.bridges = nb == 2 ? 2 : 1;
                }
                a.stands.push_back(s);
            }
        } else if (tag == "VPARK" || tag == "ROAD") {
            int id = 0;
            std::string nm;
            float num = 0;
            size_t n = 0;
            if (!(in >> id >> nm >> num >> n) || n > 100000) continue;
            std::vector<Vec2> pts(n);
            bool ok = true;
            for (auto& q : pts) if (!(in >> q.x >> q.y)) ok = false;
            if (!ok) continue;
            if (tag == "VPARK" && n >= 3) {
                PolyArea p;
                p.id = id; p.name = nm; p.kind = (int)num; p.pts = pts;
                a.vparks.push_back(p);
            } else if (tag == "ROAD" && n >= 2) {
                TaxiPath p;
                p.id = id; p.name = nm; p.width = num; p.pts = pts;
                a.roads.push_back(p);
            }
        } else if (tag == "FLOOR") {
            int tid = 0;
            Floor fl;
            if (!(in >> tid >> fl.label >> fl.height)) continue;
            for (auto& c : fl.label) if (c == '_') c = ' ';
            if (PolyArea* t = a.findPoly(EntType::Terminal, tid)) t->floors.push_back(fl);
        } else if (tag == "FLOORPLAN") {   // an upper floor with an outline of its own
            int tid = 0;
            size_t fi = 0, n = 0;
            if (!(in >> tid >> fi >> n) || n < 3 || n > 10000) continue;
            std::vector<Vec2> pts(n);
            bool ok = true;
            for (auto& q : pts) if (!(in >> q.x >> q.y)) ok = false;
            PolyArea* t = a.findPoly(EntType::Terminal, tid);
            if (ok && t && fi >= 1 && fi < t->floors.size()) t->floors[fi].outline = pts;
        } else if (tag == "TZONE" || tag == "TWALL" || tag == "TITEM") {
            int tid = 0;
            size_t fi = 0;
            if (!(in >> tid >> fi)) continue;
            PolyArea* t = a.findPoly(EntType::Terminal, tid);
            if (!t || fi >= t->floors.size()) continue;
            Floor& fl = t->floors[fi];
            if (tag == "TITEM") {
                TermItem it;
                int ty = 0;
                float rd = 0;
                if (!(in >> it.id >> ty >> it.name >> it.pos.x >> it.pos.y >> rd)) continue;
                if (ty < 0 || ty >= (int)ItemType::Count) continue;
                it.type = (ItemType)ty;
                it.rot = rad(rd);
                int st = 1, al = -1;
                if (in >> st >> al) { it.staff = st == 2 ? 2 : 1; it.airline = al; }  // newer files
                float ln = 0;
                if (in >> ln && ln >= 0 && ln <= 1000) it.len = ln;   // newer still: a moving walkway's length
                fl.items.push_back(it);
            } else {
                int id = 0, ty = 0;
                size_t n = 0;
                if (!(in >> id)) continue;
                if (tag == "TZONE" && !(in >> ty)) continue;
                if (!(in >> n) || n > 100000) continue;
                std::vector<Vec2> pts(n);
                bool ok = true;
                for (auto& q : pts) if (!(in >> q.x >> q.y)) ok = false;
                if (!ok) continue;
                if (tag == "TZONE" && ty >= 0 && ty < (int)TZoneType::Count && (n >= 3 || (n >= 1 && isRoom((TZoneType)ty)))) {
                    TermZone z;
                    z.id = id; z.type = (TZoneType)ty; z.pts = pts;
                    fl.zones.push_back(z);
                } else if (tag == "TWALL" && n >= 2) {
                    TermWall w;
                    w.id = id; w.pts = pts;
                    int wk = 0;
                    if (in >> wk) w.kind = wk >= 0 && wk <= 2 ? wk : 0;  // newer files
                    int sv = -1;
                    if (in >> sv && sv >= 0 && sv < SV_KINDS) w.svc = sv;   // newer still: what a queue line is for
                    fl.walls.push_back(w);
                }
            }
        } else if (tag == "TAXIPATH") {
            TaxiPath p;
            int st = 0, et = 0;
            size_t n = 0;
            if (!(in >> p.id >> p.name >> p.width >> st >> p.start.ref >> p.start.seg >> p.start.t >> et >>
                  p.end.ref >> p.end.seg >> p.end.t >> n) || n > 100000) continue;
            if (st < 0 || st > 3 || et < 0 || et > 3) continue;
            p.start.type = (AnchorType)st;
            p.end.type = (AnchorType)et;
            p.pts.resize(n);
            bool ok = true;
            for (auto& q : p.pts) if (!(in >> q.x >> q.y)) ok = false;
            int dr = 0;
            if (ok && (in >> dr) && dr >= 0 && dr <= 2) p.dir = dr;
            if (ok && n >= 2) a.paths.push_back(p);
        }
    }
    // Never hand out an id that is already in use, whatever the file said.
    int maxId = 0;
    for (auto& e : a.runways) maxId = std::max(maxId, e.id);
    for (auto t : {EntType::Taxiway, EntType::Apron, EntType::Terminal, EntType::FreeZone, EntType::VehiclePark, EntType::Tower})
        for (auto& e : a.polys(t)) maxId = std::max(maxId, e.id);
    for (auto& e : a.stands) maxId = std::max(maxId, e.id);
    for (auto& e : a.paths) maxId = std::max(maxId, e.id);
    for (auto& e : a.roads) maxId = std::max(maxId, e.id);
    for (auto& t : a.terminals)
        for (auto& fl : t.floors) {
            for (auto& e : fl.zones) maxId = std::max(maxId, e.id);
            for (auto& e : fl.walls) maxId = std::max(maxId, e.id);
            for (auto& e : fl.items) maxId = std::max(maxId, e.id);
        }
    a.nextId = std::max(a.nextId, maxId + 1);
    a.normalizeJoins();
    *this = a;
    return true;
}

// ---------------------------------------------------------------- demo layout

Airport Airport::demo() {
    Airport ap;
    ap.name = "DEMO_FIELD";
    auto rect = [](float x0, float y0, float x1, float y1) {
        return std::vector<Vec2>{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    };
    auto poly = [&](EntType t, const char* name, std::vector<Vec2> pts, float h = 15) {
        PolyArea p;
        p.id = ap.newId(); p.name = name; p.pts = std::move(pts); p.height = h;
        ap.polys(t).push_back(p);
        return p.id;
    };

    Runway r1; r1.id = ap.newId(); r1.a = {-1500, 0}; r1.b = {1500, 0}; r1.width = 45;
    ap.runways.push_back(r1);
    Runway r2; r2.id = ap.newId(); r2.a = {-1250, -150}; r2.b = {-250, -1150}; r2.width = 30;
    ap.runways.push_back(r2);

    poly(EntType::Taxiway, "TWY1", rect(-1500, 160, 1500, 190));
    poly(EntType::Taxiway, "TWY2", rect(-1467, 22.5f, -1433, 160));
    poly(EntType::Taxiway, "TWY3", rect(-17, 22.5f, 17, 160));
    poly(EntType::Taxiway, "TWY4", rect(1433, 22.5f, 1467, 160));
    poly(EntType::Taxiway, "TWY5", rect(-1265, -150, -1235, -22.5f));

    poly(EntType::Apron, "A", {{-560, 190}, {560, 190}, {640, 300}, {540, 440}, {-540, 440}, {-640, 300}});
    int termId = poly(EntType::Terminal, "T1",
         {{-420, 445}, {420, 445}, {470, 520}, {70, 520}, {70, 610}, {-70, 610}, {-70, 520}, {-470, 520}}, 18);

    // Terminal interior: arrivals below, departures above. Walls are what keeps people out of a
    // zone; doors, security lanes and passport booths are the openings in them.
    int jetGate[10] = {0}, walkGate[10] = {0}, busGate = -1, busGate2 = -1;
    {
        PolyArea* t = ap.findPoly(EntType::Terminal, termId);
        auto item = [&](Floor& fl, ItemType ty, const char* name, Vec2 pos, float rotDeg) {
            TermItem it;
            it.id = ap.newId(); it.type = ty; it.name = name; it.pos = pos; it.rot = rad(rotDeg);
            fl.items.push_back(it);
            return it.id;
        };
        auto zone = [&](Floor& fl, TZoneType ty, std::vector<Vec2> pts) {
            TermZone z;
            z.id = ap.newId(); z.type = ty; z.pts = std::move(pts);
            fl.zones.push_back(z);
        };
        auto wall = [&](Floor& fl, int kind, std::vector<Vec2> pts) {
            TermWall w;
            w.id = ap.newId(); w.kind = kind; w.pts = std::move(pts);
            fl.walls.push_back(w);
        };
        int doorNo = 1;
        // a room: three or four walls, a door in one of them, and its use
        auto room = [&](Floor& fl, TZoneType ty, std::vector<Vec2> walls, Vec2 door, float doorRot) {
            wall(fl, WK_WALL, walls);
            std::string dn = "DR" + std::to_string(doorNo++);
            item(fl, ItemType::Door, dn.c_str(), door, doorRot);
            Vec2 c{0, 0};
            for (auto& q : walls) c += q;
            zone(fl, ty, {c / (float)walls.size()});
        };
        auto gateSet = [&](Floor& fl, const char* gn, ItemType ty, float gx, int no, bool block) {
            int id = item(fl, ty, gn, {gx, 445}, 270);
            std::string dn = "GD" + std::to_string(no);
            item(fl, ItemType::GateDesk, dn.c_str(), {gx + 5, 450}, 90);
            fl.items.back().staff = 2;
            std::string sn = "SEATS" + std::to_string(no);
            if (block) item(fl, ItemType::SeatBlock, sn.c_str(), {gx + 27, 466}, 270);
            else {
                item(fl, ItemType::Seats, sn.c_str(), {gx + 22, 456}, 90);
                item(fl, ItemType::Seats, (sn + "B").c_str(), {gx + 22, 460}, 90);
                item(fl, ItemType::Seats, (sn + "C").c_str(), {gx + 30, 456}, 90);
                item(fl, ItemType::Seats, (sn + "D").c_str(), {gx + 30, 460}, 90);
            }
            return id;
        };

        // ---- ground floor: reclaim hall (secured), landside hall with the exits, walk-out and bus gates
        Floor arr;
        arr.label = "ARRIVALS";
        arr.height = 8;
        zone(arr, TZoneType::Secured, {{-420, 445}, {420, 445}, {470, 520}, {-470, 520}});
        zone(arr, TZoneType::Intl, {{140, 445}, {420, 445}, {470, 520}, {140, 520}});
        wall(arr, WK_WALL, {{-70, 520}, {70, 520}});                  // reclaim hall | landside hall
        item(arr, ItemType::ExitDoor, "EXIT1", {-45, 520}, 90);
        item(arr, ItemType::ExitDoor, "EXIT2", {-15, 520}, 90);
        item(arr, ItemType::ExitDoor, "EXIT3", {15, 520}, 90);
        wall(arr, WK_WALL, {{140, 445}, {140, 520}});                 // the border: international | domestic
        item(arr, ItemType::Passport, "PAS1", {140, 470}, 180);
        item(arr, ItemType::Passport, "PAS2", {140, 476}, 180);
        item(arr, ItemType::EGate, "EGT1", {140, 484}, 180);
        wall(arr, WK_QUEUE, {{146, 472}, {178, 472}});
        item(arr, ItemType::Baggage, "BAG1", {-200, 495}, 90);
        item(arr, ItemType::Baggage, "BAG2", {-120, 495}, 90);
        item(arr, ItemType::Baggage, "BAG3", {95, 495}, 90);
        item(arr, ItemType::TrolleyBay, "TRL1", {-160, 512}, 90);
        item(arr, ItemType::TrolleyBay, "TRL2", {55, 512}, 90);
        item(arr, ItemType::Entrance, "DOOR1", {-20, 610}, 90);
        item(arr, ItemType::Entrance, "DOOR2", {20, 610}, 90);
        item(arr, ItemType::Stairs, "STR1", {58, 535}, 90);
        item(arr, ItemType::Elevator, "LIFT1", {-58, 535}, 90);
        item(arr, ItemType::Stairs, "STR2", {-40, 468}, 0);
        item(arr, ItemType::Stairs, "STR3", {-300, 468}, 180);
        item(arr, ItemType::Stairs, "STR5", {300, 468}, 0);
        item(arr, ItemType::CarRental, "CAR1", {35, 560}, 180);
        item(arr, ItemType::InfoDesk, "INFO1", {-30, 560}, 0);
        item(arr, ItemType::FIDS, "FIDS1", {0, 585}, 90);
        item(arr, ItemType::Seats, "SEAT1", {-20, 540}, 90);
        item(arr, ItemType::Seats, "SEAT2", {20, 540}, 90);
        room(arr, TZoneType::WC, {{-70, 560}, {-56, 560}, {-56, 574}, {-70, 574}}, {-56, 567}, 0);
        room(arr, TZoneType::Cafe, {{-70, 582}, {-48, 582}, {-48, 610}}, {-48, 596}, 0);
        room(arr, TZoneType::Office, {{70, 560}, {54, 560}, {54, 582}, {70, 582}}, {54, 571}, 0);
        room(arr, TZoneType::RampOffice, {{-262, 445}, {-262, 458}, {-238, 458}, {-238, 445}}, {-250, 458}, 90);
        room(arr, TZoneType::Police, {{140, 500}, {120, 500}, {120, 520}}, {120, 510}, 0);
        // ground gates: G3, G6, G9 for the stands at the building without a bridge (on foot),
        // BUS1 (domestic) and BUS2 (international) for the remote stands (apron bus)
        walkGate[3] = gateSet(arr, "G3", ItemType::BusGate, -213, 3, false);
        walkGate[6] = gateSet(arr, "G6", ItemType::BusGate, 87, 6, false);
        walkGate[9] = gateSet(arr, "G9", ItemType::BusGate, 387, 9, false);
        busGate = gateSet(arr, "BUS1", ItemType::BusGate, -350, 10, false);
        busGate2 = gateSet(arr, "BUS2", ItemType::BusGate, 330, 11, false);

        // ---- upper floor: check-in hall, security, the gates with their lounges
        Floor dep;
        dep.label = "DEPARTURES";
        dep.height = 10;
        zone(dep, TZoneType::Secured, {{-420, 445}, {420, 445}, {450, 490}, {-450, 490}});
        zone(dep, TZoneType::Intl, {{140, 445}, {420, 445}, {450, 490}, {140, 490}});
        item(dep, ItemType::Entrance, "ENT1", {-20, 610}, 90);
        item(dep, ItemType::Entrance, "ENT2", {20, 610}, 90);
        wall(dep, WK_WALL, {{-70, 520}, {-25, 520}});
        wall(dep, WK_WALL, {{25, 520}, {70, 520}});
        wall(dep, WK_WALL, {{-450, 490}, {450, 490}});                // the security line
        for (int k = 0; k < 4; k++) {
            std::string sn = "SEC" + std::to_string(k + 1);
            item(dep, ItemType::Security, sn.c_str(), {-7.5f + 5.0f * k, 490}, 270);
        }
        wall(dep, WK_QUEUE, {{0.9f, 496}, {0.9f, 499}, {-14, 499}, {-14, 502}, {16, 502}, {16, 505}, {-14, 505}, {-14, 508},
                             {16, 508}, {16, 511}, {-14, 511}, {-14, 514}, {16, 514}});
        wall(dep, WK_WALL, {{140, 445}, {140, 490}});                 // the border
        item(dep, ItemType::Passport, "PAS1", {140, 462}, 0);
        item(dep, ItemType::Passport, "PAS2", {140, 468}, 0);
        item(dep, ItemType::EGate, "EGT1", {140, 476}, 0);
        wall(dep, WK_QUEUE, {{134, 466}, {100, 466}});
        // check-in: two rows of small desks, each group of four with its own line
        for (int side = 0; side < 2; side++) {
            float sx = side == 0 ? -1.0f : 1.0f;
            for (int k = 0; k < 8; k++) {
                std::string cn = "CHK" + std::to_string(side * 8 + k + 1);
                item(dep, ItemType::CheckIn, cn.c_str(), {40 * sx, 544.0f + 3.0f * k + (k >= 4 ? 3.0f : 0.0f)}, side == 0 ? 0.0f : 180.0f);
                if (side == 1 && k >= 4) dep.items.back().airline = 5;   // NORDSTAR's own desks
            }
            wall(dep, WK_CONVEYOR, {{43.5f * sx, 542}, {43.5f * sx, 573}});
            wall(dep, WK_QUEUE, {{34 * sx, 548.5f}, {12 * sx, 548.5f}});
            wall(dep, WK_QUEUE, {{34 * sx, 563.5f}, {12 * sx, 563.5f}});
        }
        item(dep, ItemType::Kiosk, "KSK1", {-30, 592}, 90);
        item(dep, ItemType::Kiosk, "KSK2", {30, 592}, 90);
        item(dep, ItemType::TicketDesk, "TKT1", {-55, 596}, 0);
        item(dep, ItemType::InfoDesk, "INFO1", {45, 600}, 180);
        item(dep, ItemType::FIDS, "FIDS1", {0, 582}, 90);
        item(dep, ItemType::Seats, "SEAT1", {-52, 528}, 90);
        item(dep, ItemType::Seats, "SEAT2", {42, 528}, 90);
        item(dep, ItemType::Stairs, "STR1", {58, 535}, 90);
        item(dep, ItemType::Elevator, "LIFT1", {-58, 535}, 90);
        item(dep, ItemType::Stairs, "STR2", {-40, 468}, 0);
        item(dep, ItemType::Stairs, "STR3", {-300, 468}, 180);
        item(dep, ItemType::Stairs, "STR5", {300, 468}, 0);
        // landside concourse
        room(dep, TZoneType::Shop, {{-270, 520}, {-270, 496}, {-240, 496}, {-240, 520}}, {-255, 496}, 90);
        room(dep, TZoneType::Cafe, {{-200, 520}, {-200, 496}, {-172, 496}, {-172, 520}}, {-186, 496}, 90);
        room(dep, TZoneType::WC, {{80, 520}, {80, 505}, {96, 505}, {96, 520}}, {88, 505}, 90);
        room(dep, TZoneType::Restaurant, {{230, 520}, {230, 497}, {270, 497}, {270, 520}}, {250, 497}, 90);
        room(dep, TZoneType::Office, {{-372, 520}, {-372, 498}, {-340, 498}, {-340, 520}}, {-356, 498}, 90);
        // airside
        room(dep, TZoneType::Cafe, {{-162, 490}, {-162, 473}, {-140, 473}, {-140, 490}}, {-151, 473}, 90);
        room(dep, TZoneType::WC, {{-80, 490}, {-80, 477}, {-64, 477}, {-64, 490}}, {-72, 477}, 90);
        room(dep, TZoneType::Shop, {{40, 490}, {40, 474}, {64, 474}, {64, 490}}, {52, 474}, 90);
        room(dep, TZoneType::DutyFree, {{150, 490}, {150, 471}, {182, 471}, {182, 490}}, {166, 471}, 90);
        room(dep, TZoneType::Lounge, {{330, 490}, {330, 473}, {362, 473}, {362, 490}}, {346, 473}, 90);
        int g = 1;
        for (float x = -400; x <= 400.5f; x += 100, g++) {
            if (g % 3 == 0) continue;   // those stands are walk-out stands with a gate downstairs
            std::string gn = "G" + std::to_string(g);
            jetGate[g] = gateSet(dep, gn.c_str(), ItemType::Gate, x - 13, g, true);
        }
        t->floors.push_back(arr);
        t->floors.push_back(dep);
    }
    poly(EntType::FreeZone, "LANDSIDE", {{-330, 630}, {330, 630}, {420, 800}, {-420, 800}});

    auto path = [&](const char* name, std::vector<Vec2> pts, Anchor s, Anchor e, float w = 23) {
        TaxiPath p;
        p.id = ap.newId(); p.name = name; p.pts = std::move(pts); p.start = s; p.end = e; p.width = w;
        ap.paths.push_back(p);
        return p.id;
    };
    auto onRwy = [](int id, float t) { return Anchor{AnchorType::RunwayCL, id, 0, t}; };
    auto join = [](int id, int seg, float t) { return Anchor{AnchorType::PathJoin, id, seg, t}; };

    // Parallel taxiway loop: runway -> west connector -> parallel -> east connector -> runway.
    int tpA = path("TP1", {{-1450, 0}, {-1450, 175}, {1450, 175}, {1450, 0}},
                   onRwy(r1.id, 50.0f / 3000.0f), onRwy(r1.id, 2950.0f / 3000.0f));
    path("TP2", {{0, 0}, {0, 175}}, onRwy(r1.id, 0.5f), join(tpA, 1, 0.5f));
    // Apron taxilane.
    int tpC = path("TP3", {{-450, 175}, {-450, 330}, {450, 330}, {450, 175}},
                   join(tpA, 1, 1000.0f / 2900.0f), join(tpA, 1, 1900.0f / 2900.0f), 18);
    // Crosswind runway link.
    path("TP4", {{-1250, -150}, {-1250, 0}}, onRwy(r2.id, 0.0f), onRwy(r1.id, 250.0f / 3000.0f), 15);

    int n = 1;
    for (float x = -400; x <= 400.5f; x += 100, n++) {
        Stand s;
        s.id = ap.newId();
        s.name = "A" + std::to_string(n);
        s.pos = {x, 413};
        s.rot = kPi / 2;
        s.code = 'C';
        s.width = 45;   // the demo's stands: 50 m long, room for an A321 and 5 m in front of it
        s.length = 50;
        if (n % 3 != 0) {  // two out of three stands get a jetway, the rest use stair cars and a gate downstairs
            s.boarding = Boarding::Jetway;
            s.gateId = jetGate[n];
        } else s.gateId = walkGate[n];
        ap.stands.push_back(s);
        Anchor se{AnchorType::StandEntry, s.id, 0, 0};
        std::string pn = "TP" + std::to_string(4 + n);
        path(pn.c_str(), {{x, 330}, s.entrance()}, join(tpC, 1, (x + 450.0f) / 900.0f), se, 15);
    }
    // Remote stand served by apron buses from the bus gate, plus the ground-service layout.
    {
        Stand s;
        s.id = ap.newId();
        s.name = "R1";
        s.pos = {-530, 290};
        s.rot = kPi;
        s.code = 'C';
        s.width = 45; s.length = 50;   // the demo's own sizes (older than the standard ones)
        s.boarding = Boarding::Bus;
        s.gateId = busGate;
        ap.stands.push_back(s);
        path("TP14", {{-450, 290}, s.entrance()}, join(tpC, 0, (290.0f - 175.0f) / 155.0f),
             Anchor{AnchorType::StandEntry, s.id, 0, 0}, 15);
    }
    // The remote apron: cheap stands far from the building, reached by apron bus.
    poly(EntType::Apron, "B", rect(700, 190, 960, 320));
    for (int k = 0; k < 3; k++) {
        Stand s;
        s.id = ap.newId();
        s.name = "R" + std::to_string(k + 2);
        s.pos = {760.0f + 70.0f * k, 270};
        s.rot = kPi / 2;
        s.code = 'C';
        s.width = 45; s.length = 50;   // the demo's own sizes (older than the standard ones)
        s.boarding = Boarding::Bus;
        s.gateId = k == 0 ? busGate : busGate2;
        ap.stands.push_back(s);
        std::string pn = "TP" + std::to_string(20 + k);
        path(pn.c_str(), {{s.pos.x, 175}, s.entrance()}, join(tpA, 1, (s.pos.x + 1450.0f) / 2900.0f),
             Anchor{AnchorType::StandEntry, s.id, 0, 0}, 15);
    }
    for (int k = 0; k < 2; k++) {  // general aviation parking
        Stand s;
        s.id = ap.newId();
        s.name = "GA" + std::to_string(k + 1);
        s.pos = {-530, 250.0f - k * 32.0f};
        s.rot = kPi;
        s.code = 'B';
        s.width = 30; s.length = 30;
        s.boarding = Boarding::Walk;
        s.use = 1;
        ap.stands.push_back(s);
        std::string pn = "TP" + std::to_string(15 + k);
        path(pn.c_str(), {{-450, s.pos.y}, s.entrance()}, join(tpC, 0, (s.pos.y - 175.0f) / 155.0f),
             Anchor{AnchorType::StandEntry, s.id, 0, 0}, 12);
    }
    auto road = [&](const char* name, std::vector<Vec2> pts) {
        TaxiPath r;
        r.id = ap.newId(); r.name = name; r.pts = std::move(pts); r.width = 8;
        ap.roads.push_back(r);
    };
    road("RD1", {{-350, 442}, {-350, 352}, {-480, 352}, {-480, 255}, {-560, 255}});
    road("RD2", {{-480, 352}, {-500, 382}});
    road("RD3", {{-350, 352}, {510, 352}, {530, 270}});
    road("RD4", {{530, 270}, {600, 205}, {700, 205}, {930, 205}, {968, 225}});
    auto vpark = [&](const char* name, int kind, std::vector<Vec2> pts) {
        PolyArea p;
        p.id = ap.newId(); p.name = name; p.kind = kind; p.pts = std::move(pts);
        ap.vparks.push_back(p);
    };
    vpark("VP1", VP_GSE, rect(-545, 382, -480, 420));
    vpark("VP2", VP_GSE, rect(480, 358, 545, 400));
    vpark("FD1", VP_DEPOT, rect(500, 220, 560, 268));   // the fuel depot: the trucks fill up at its loading bay
    vpark("VP3", VP_GSE, rect(968, 205, 1026, 247));    // vehicles for the remote apron
    vpark("VP4", VP_GSE, rect(960, 256, 1000, 304));    // against the remote apron: they drive straight out onto it
    poly(EntType::Tower, "TWR", rect(-765, 400, -730, 435), 45);   // the controllers' eyes 45 m up: every runway end in sight
    ap.normalizeJoins();
    return ap;
}

// ---------------------------------------------------------------- path graph

bool Airport::endAttached(const TaxiPath& p, bool start) const {
    const Anchor& a = start ? p.start : p.end;
    if (a.type != AnchorType::Free) return true;
    int lastSeg = (int)p.pts.size() - 2;
    for (auto& o : paths) {
        if (o.id == p.id) continue;
        for (const Anchor* b : {&o.start, &o.end}) {
            if (b->type != AnchorType::PathJoin || b->ref != p.id) continue;
            bool atStart = b->seg <= 0 && b->t <= 1e-3f;
            bool atEnd = b->seg >= lastSeg && b->t >= 1.0f - 1e-3f;
            if (start ? atStart : atEnd) return true;
        }
    }
    return false;
}

std::string Airport::endDesc(const TaxiPath& p, bool start) const {
    const Anchor& a = start ? p.start : p.end;
    if (a.type == AnchorType::Free && endAttached(p, start)) return "JUNCTION NODE";
    return anchorDesc(a);
}

bool Airport::splitPath(int pathId, int seg, float t) {
    TaxiPath* p = findPath(pathId);
    if (!p) return false;
    int n = (int)p->pts.size();
    if (n < 2) return false;
    seg = std::max(0, std::min(seg, n - 2));
    const float eps = 1e-3f;
    bool atVertex = false;
    int v = -1;
    if (t <= eps) { atVertex = true; v = seg; }
    else if (t >= 1.0f - eps) { atVertex = true; v = seg + 1; }
    if (atVertex && (v <= 0 || v >= n - 1)) return false;  // already an end of the path

    TaxiPath first = *p, second = *p;
    if (atVertex) {
        first.pts.assign(p->pts.begin(), p->pts.begin() + v + 1);
        second.pts.assign(p->pts.begin() + v, p->pts.end());
    } else {
        Vec2 q = lerp(p->pts[seg], p->pts[seg + 1], t);
        first.pts.assign(p->pts.begin(), p->pts.begin() + seg + 1);
        first.pts.push_back(q);
        second.pts.clear();
        second.pts.push_back(q);
        second.pts.insert(second.pts.end(), p->pts.begin() + seg + 1, p->pts.end());
    }
    int firstLast = (int)first.pts.size() - 2;
    second.id = newId();
    for (int i = 1;; i++) {
        second.name = "TP" + std::to_string(i);
        if (!nameUsed(second.name)) break;
    }
    second.start = Anchor{AnchorType::PathJoin, pathId, firstLast, 1.0f};
    second.end = p->end;
    first.end = Anchor{};  // the new node: other paths attach to this end

    // Re-point everything that was joined to the old path.
    float us = atVertex ? (float)v : seg + t;
    for (auto& o : paths) {
        if (o.id == pathId) continue;
        for (Anchor* a : {&o.start, &o.end}) {
            if (a->type != AnchorType::PathJoin || a->ref != pathId) continue;
            float u = a->seg + a->t;
            if (std::fabs(u - us) <= 2e-3f) {
                a->seg = firstLast; a->t = 1.0f;                       // at the split point
            } else if (u < us) {
                if (!atVertex && a->seg == seg) a->t = a->t / t;       // same segment, before the split
            } else {
                a->ref = second.id;
                if (atVertex) a->seg -= v;
                else if (a->seg == seg) { a->t = (a->t - t) / (1.0f - t); a->seg = 0; }
                else a->seg -= seg;
            }
        }
    }
    *p = first;
    paths.push_back(second);
    return true;
}

void Airport::normalizeJoins() {
    resolve();
    for (int guard = 0; guard < 2000; guard++) {
        bool did = false;
        for (size_t i = 0; i < paths.size() && !did; i++)
            for (int e = 0; e < 2 && !did; e++) {
                Anchor a = e ? paths[i].end : paths[i].start;
                if (a.type != AnchorType::PathJoin || a.ref == paths[i].id) continue;
                if (splitPath(a.ref, a.seg, a.t)) did = true;
            }
        if (!did) break;
    }
    resolve();
}

// ---------------------------------------------------------------- terminal interior

namespace {
struct ItemDef {
    const char* name;
    const char* code;
    float w, d;      // width (across the front) and depth, metres
    int cat;
    char shape;      // 3D shape class
    unsigned char r, g, b;
};
// Same order as ItemType.
const ItemDef kItems[] = {
    {"ENTRANCE DOOR", "ENT", 8, 2, IC_ACCESS, 'n', 120, 200, 220},
    {"CHECK-IN DESK", "CHK", 2.6f, 3.2f, IC_CHECKIN, 'k', 230, 200, 70},
    {"SECURITY LANE", "SEC", 5, 7, IC_SECURITY, 'a', 150, 160, 175},
    {"PASSPORT BOOTH", "PAS", 4, 3, IC_SECURITY, 'o', 150, 110, 200},
    {"JETWAY GATE", "G", 6, 4, IC_GATES, 'g', 60, 190, 220},
    {"BAGGAGE CLAIM", "BAG", 22, 7, IC_BAGGAGE, 'b', 150, 155, 165},
    {"SHOP", "SHOP", 12, 9, IC_SHOPS, 'r', 230, 120, 180},
    {"CAFE", "CAFE", 12, 9, IC_SHOPS, 'r', 200, 140, 90},
    {"WC", "WC", 7, 5, IC_SERVICES, 'r', 130, 170, 210},
    {"STAIRS", "STR", 6, 9, IC_ACCESS, 'x', 170, 170, 175},
    {"GATE DESK", "GD", 4, 2, IC_GATES, 'd', 60, 150, 200},
    {"SELF CHECK-IN", "KSK", 3, 1.5f, IC_CHECKIN, 'm', 240, 210, 80},
    {"AUTO E-GATE", "EG", 3, 3, IC_SECURITY, 'g', 170, 110, 220},
    {"STAFF OFFICE", "OFF", 12, 8, IC_STAFF, 'r', 150, 170, 230},
    {"RAMP OFFICE", "RMP", 12, 8, IC_STAFF, 'r', 90, 200, 180},
    {"GROUND GATE", "GG", 8, 4, IC_GATES, 'g', 40, 170, 230},
    {"SEAT ROW", "SEAT", 6, 1.6f, IC_SEATING, 's', 60, 110, 180},
    {"SEATING AREA", "SEATS", 10, 8, IC_SEATING, 's', 60, 110, 180},
    {"LOUNGE SOFA", "SOFA", 3, 1.2f, IC_SEATING, 's', 170, 90, 70},
    {"TABLE + CHAIRS", "TBL", 2.5f, 2.5f, IC_SEATING, 't', 190, 150, 100},
    {"ESCALATOR", "ESC", 3, 12, IC_ACCESS, 'e', 120, 125, 135},
    {"ELEVATOR", "LIFT", 3, 3, IC_ACCESS, 'l', 150, 190, 210},
    {"MOVING WALKWAY", "WALK", 3, 24, IC_ACCESS, 'w', 110, 115, 125},
    {"QUEUE BARRIER", "QUE", 6, 0.6f, IC_ACCESS, 'q', 200, 60, 60},
    {"TICKET OFFICE", "TKT", 6, 3, IC_CHECKIN, 'd', 220, 170, 60},
    {"SELF BAG DROP", "DROP", 3, 3, IC_CHECKIN, 'm', 220, 190, 90},
    {"BAGGAGE WRAPPING", "WRAP", 3, 3, IC_CHECKIN, 'm', 90, 200, 120},
    {"INFORMATION DESK", "INFO", 4, 2, IC_ACCESS, 'd', 70, 140, 230},
    {"CUSTOMS CHECK", "CUS", 5, 4, IC_SECURITY, 'o', 100, 150, 110},
    {"BAGGAGE TROLLEYS", "TRL", 4, 2, IC_CHECKIN, 'f', 170, 175, 185},
    {"OVERSIZE BAGGAGE", "OVS", 6, 4, IC_BAGGAGE, 'd', 170, 150, 120},
    {"LOST & FOUND", "L+F", 6, 5, IC_BAGGAGE, 'r', 190, 170, 110},
    {"BAGGAGE SORTING", "SORT", 12, 6, IC_BAGGAGE, 'f', 120, 125, 135},
    {"RESTAURANT", "REST", 16, 12, IC_SHOPS, 'r', 210, 110, 70},
    {"BAR", "BAR", 8, 6, IC_SHOPS, 'r', 150, 80, 120},
    {"DUTY FREE SHOP", "DUTY", 18, 12, IC_SHOPS, 'r', 230, 190, 80},
    {"PHARMACY", "PHAR", 8, 6, IC_SHOPS, 'r', 90, 200, 120},
    {"CURRENCY EXCHANGE", "FX", 4, 3, IC_SHOPS, 'd', 100, 190, 110},
    {"VENDING MACHINE", "VEND", 1.5f, 1, IC_SHOPS, 'm', 210, 70, 70},
    {"ATM", "ATM", 1.2f, 1, IC_SHOPS, 'm', 70, 120, 200},
    {"VIP LOUNGE", "VIP", 18, 12, IC_SERVICES, 'r', 190, 160, 90},
    {"FLIGHT INFO SCREEN", "FIDS", 4, 0.6f, IC_ACCESS, 'c', 40, 50, 70},
    {"CHARGING STATION", "CHG", 2, 1, IC_SEATING, 'm', 90, 210, 160},
    {"PLANTER", "PLNT", 2, 2, IC_SEATING, 'p', 70, 150, 70},
    {"WASTE BIN", "BIN", 1, 1, IC_SEATING, 'm', 110, 120, 110},
    {"WATER FOUNTAIN", "H2O", 1, 1, IC_SEATING, 'm', 110, 180, 230},
    {"FIRST AID ROOM", "AID", 6, 5, IC_SERVICES, 'r', 230, 90, 90},
    {"PRAYER ROOM", "PRAY", 6, 6, IC_SERVICES, 'r', 170, 150, 200},
    {"SMOKING ROOM", "SMOK", 5, 4, IC_SERVICES, 'r', 150, 150, 150},
    {"KIDS PLAY AREA", "KIDS", 8, 6, IC_SERVICES, 'f', 250, 180, 60},
    {"BABY CARE ROOM", "BABY", 4, 3, IC_SERVICES, 'r', 240, 170, 200},
    {"CAR RENTAL DESK", "CAR", 6, 3, IC_SHOPS, 'd', 230, 130, 50},
    {"POLICE OFFICE", "POL", 8, 6, IC_STAFF, 'r', 70, 90, 170},
    {"STAFF BREAK ROOM", "BRK", 8, 6, IC_STAFF, 'r', 160, 190, 150},
    {"OPERATIONS ROOM", "OPS", 10, 8, IC_STAFF, 'r', 110, 130, 190},
    {"STORAGE ROOM", "STOR", 6, 5, IC_STAFF, 'r', 140, 130, 120},
    {"DOOR", "DR", 2, 0.6f, IC_ACCESS, 'D', 205, 210, 220},
    {"ONE-WAY EXIT", "EXIT", 3, 0.8f, IC_SECURITY, 'D', 90, 220, 120},
    {"AIRSIDE CONNECTOR", "CONN", 8, 6, IC_ACCESS, 'l', 230, 140, 60},
};
static_assert(sizeof(kItems) / sizeof(kItems[0]) == (size_t)ItemType::Count, "kItems must match ItemType");
const ItemDef& itemDef(ItemType t) {
    int i = (int)t;
    return kItems[i >= 0 && i < (int)ItemType::Count ? i : 0];
}
}  // namespace

const char* itemCatName(int cat) {
    static const char* n[] = {"ACCESS + WAYFINDING", "CHECK-IN", "SECURITY + BORDER", "GATES", "BAGGAGE",
                              "SEATING + FURNITURE", "SHOPS + FOOD", "PASSENGER SERVICES", "STAFF"};
    return cat >= 0 && cat < IC_COUNT ? n[cat] : "?";
}
int itemCat(ItemType t) { return itemDef(t).cat; }
const char* itemName(ItemType t) { return itemDef(t).name; }
const char* itemCode(ItemType t) { return itemDef(t).code; }
void itemSize(ItemType t, float& w, float& d) { w = itemDef(t).w; d = itemDef(t).d; }
char itemShape(ItemType t) { return itemDef(t).shape; }
void itemRGB(ItemType t, unsigned char& r, unsigned char& g, unsigned char& b) {
    const ItemDef& d = itemDef(t);
    r = d.r; g = d.g; b = d.b;
}

float connectorSecs(float m) {
    if (m <= kConnectorTunnel) return m / (1.3f + kWalkwaySpeed) + 15.0f;   // through the tunnel on the walkways
    return 90.0f + m / 12.0f;   // a minute's wait on average, the doors, then the train at 12 m/s
}

void itemSize(const TermItem& it, float& w, float& d) {
    itemSize(it.type, w, d);
    if (it.type == ItemType::MovingWalk && it.len > 0) d = it.len;
}

void TermItem::corners(Vec2 out[4]) const {
    float w, d;
    itemSize(*this, w, d);
    Vec2 f = Vec2{std::cos(rot), std::sin(rot)} * (d * 0.5f);
    Vec2 s = Vec2{-std::sin(rot), std::cos(rot)} * (w * 0.5f);
    out[0] = pos - f + s; out[1] = pos + f + s; out[2] = pos + f - s; out[3] = pos - f - s;
}

const char* boardingName(Boarding b) {
    switch (b) {
        case Boarding::Walk: return "WALK";
        case Boarding::Jetway: return "JETWAY";
        case Boarding::Bus: return "BUS";
        default: return "STAIRCAR";
    }
}

const char* standClassName(int c) { return c == SC_JETWAY ? "JETWAY" : c == SC_CONTACT ? "CONTACT" : "REMOTE"; }

const char* bridgeUseName(int u) {
    return u == BU_DOM_INTL ? "DOMESTIC / INTERNATIONAL" : u == BU_DEP_DOWN ? "DEPARTURES BELOW, ARRIVALS ABOVE" : "DEPARTURES ABOVE, ARRIVALS BELOW";
}

char standCodeForSize(float width, float length) {
    // the code letter goes by wingspan, so by the width: the biggest code whose widest aircraft fits
    // (its largest wingspan, 15 / 24 / 36 / 52 / 65 / 80 m, plus the wingtip room of the code)
    static const float need[6] = {18, 27, 40.5f, 59, 72, 87};
    char best = 'A';
    for (int i = 0; i < 6; i++) if (need[i] <= width + 0.01f) best = (char)('A' + i);
    (void)length;   // whether a type also fits the length is asked of the type (aircraftFitsStand)
    return best;
}

const char* paxZoneName(PaxZone z) {
    switch (z) {
        case PaxZone::Secured: return "SECURED";
        case PaxZone::Intl: return "INTERNATIONAL";
        default: return "FREE";
    }
}

static float edgeDist(Vec2 p, const std::vector<Vec2>& poly) {
    float best = 1e9f;
    size_t n = poly.size();
    for (size_t i = 0; i < n; i++) best = std::min(best, distPointSeg(p, poly[i], poly[(i + 1) % n]));
    return best;
}

bool insideOrOn(Vec2 p, const std::vector<Vec2>& poly, float tol) {
    if (poly.size() < 3) return false;
    return pointInPoly(p, poly) || edgeDist(p, poly) <= tol;
}

bool itemOnWall(ItemType t) { return t == ItemType::Entrance || t == ItemType::Gate || t == ItemType::BusGate; }

bool itemLegacy(ItemType t) { return itemDef(t).shape == 'r' || t == ItemType::QueueBarrier; }

bool itemOpening(ItemType t) {
    return t == ItemType::Door || t == ItemType::ExitDoor || t == ItemType::Security || t == ItemType::Passport ||
           t == ItemType::EGate || t == ItemType::Customs;
}

namespace {
struct RoomDef { const char* name; float rent; unsigned char r, g, b; };
// Same order as TZoneType, starting at Office.
const RoomDef kRooms[] = {
    {"OFFICE", 0, 150, 170, 230}, {"WC", 0, 130, 170, 210}, {"SHOP", 6, 230, 120, 180}, {"CAFE", 8, 200, 140, 90},
    {"RESTAURANT", 7, 210, 110, 70}, {"DUTY FREE", 14, 230, 190, 80}, {"VIP LOUNGE", 5, 190, 160, 90},
    {"STAFF ROOM", 0, 160, 190, 150}, {"STORAGE", 0, 140, 130, 120}, {"POLICE", 0, 70, 90, 170}, {"RAMP OFFICE", 0, 90, 200, 180},
};
const RoomDef& roomDef(TZoneType t) {
    int i = (int)t - (int)TZoneType::Office;
    return kRooms[i >= 0 && i < (int)(sizeof(kRooms) / sizeof(kRooms[0])) ? i : 0];
}
}  // namespace

const char* roomName(TZoneType t) { return t == TZoneType::Secured ? "SECURED ZONE" : t == TZoneType::Intl ? "INTERNATIONAL ZONE" : roomDef(t).name; }
float roomRent(TZoneType t) { return isRoom(t) ? roomDef(t).rent : 0.0f; }
void roomRGB(TZoneType t, unsigned char& r, unsigned char& g, unsigned char& b) {
    const RoomDef& d = roomDef(t);
    r = d.r; g = d.g; b = d.b;
}

bool nearestInnerWall(const Floor& f, Vec2 p, Vec2& onWall, Vec2& along) {
    float best = 1e18f;
    for (auto& w : f.walls) {
        if (w.kind != WK_WALL) continue;
        for (size_t i = 0; i + 1 < w.pts.size(); i++) {
            Vec2 a = w.pts[i], b = w.pts[i + 1];
            if (dist(a, b) < 1e-3f) continue;
            float t = 0;
            float d = distPointSeg(p, a, b, &t);
            if (d < best) { best = d; onWall = lerp(a, b, t); along = normalize(b - a); }
        }
    }
    return best < 1e17f;
}

bool nearestWall(const PolyArea& term, Vec2 p, Vec2& onWall, Vec2& outward, int floor) {
    const std::vector<Vec2>& pts = floorPts(term, floor);
    size_t n = pts.size();
    if (n < 3) return false;
    bool ccw = polyArea(pts) > 0;
    float best = 1e18f;
    for (size_t i = 0; i < n; i++) {
        Vec2 a = pts[i], b = pts[(i + 1) % n];
        if (dist(a, b) < 1e-3f) continue;
        float t = 0;
        float d = distPointSeg(p, a, b, &t);
        if (d < best) {
            best = d;
            onWall = lerp(a, b, t);
            Vec2 e = normalize(b - a);
            outward = ccw ? Vec2{e.y, -e.x} : Vec2{-e.y, e.x};
        }
    }
    return best < 1e17f;
}

void jetwayLayout(Vec2 gate, Vec2 outward, Vec2 door, Vec2 doorOut, Vec2& rotunda, Vec2& cab) {
    cab = door + doorOut * 1.3f;
    // ideal rotunda: abeam the door, a bridge length away from the fuselage
    Vec2 ideal = door + doorOut * 11.0f;
    // prefer a fixed corridor that leaves the building square to its wall
    float t = std::max(4.0f, dot(ideal - gate, outward));
    Vec2 square = gate + outward * t;
    float reach = dist(square, cab);
    rotunda = (dist(square, ideal) < 8.0f && reach > 5.0f && reach < 20.0f) ? square : ideal;
}

PaxZone zoneAt(const Floor& f, Vec2 p) {
    PaxZone z = PaxZone::Free;
    for (auto& zn : f.zones) {
        if (!insideOrOn(p, zn.pts, 0.05f)) continue;
        if (zn.type == TZoneType::Intl) return PaxZone::Intl;
        z = PaxZone::Secured;
    }
    return z;
}

std::string zoneProblem(const PolyArea& term, const Floor& f, const TermZone& z) {
    for (auto& p : z.pts) if (!insideOrOn(p, floorPts(term, floorIndexOf(term, f)))) return "OUTSIDE TERMINAL";
    if (isRoom(z.type)) return "";   // whether walls close it is checked on the walking grid (termnav)
    if (z.type == TZoneType::Intl) {
        for (auto& s : f.zones) {
            if (s.type != TZoneType::Secured) continue;
            bool all = true;
            for (auto& p : z.pts) if (!insideOrOn(p, s.pts)) { all = false; break; }
            if (all) return "";
        }
        return "MUST BE INSIDE A SECURED ZONE";
    }
    return "";
}

int floorIndexOf(const PolyArea& term, const Floor& f) {
    for (size_t i = 0; i < term.floors.size(); i++) if (&term.floors[i] == &f) return (int)i;
    return 0;
}

bool itemSticksOut(const PolyArea& term, int floor, const TermItem& it) {
    const std::vector<Vec2>& out = floorPts(term, floor);
    Vec2 c[4];
    it.corners(c);
    for (auto& p : c) if (!insideOrOn(p, out, 0.6f)) return true;
    // the places in front of and behind it where the passengers stand
    float w, d;
    itemSize(it, w, d);
    bool through = it.type == ItemType::Security || it.type == ItemType::Passport || it.type == ItemType::EGate || it.type == ItemType::Customs;
    bool desk = it.type == ItemType::CheckIn || it.type == ItemType::Kiosk || it.type == ItemType::BagDrop || it.type == ItemType::TicketDesk || it.type == ItemType::GateDesk;
    if (through || desk) if (!insideOrOn(it.at(d * 0.5f + 1.0f, 0), out, 0.3f)) return true;
    if (through) if (!insideOrOn(it.at(-d * 0.5f - 1.0f, 0), out, 0.3f)) return true;
    return false;
}

std::string itemProblem(const PolyArea& term, const Floor& f, const TermItem& it) {
    // doors and gates are part of the outer wall; their zone is the one just inside it
    Vec2 probe = it.pos;
    if (itemOnWall(it.type)) {
        Vec2 q, o;
        if (!nearestWall(term, it.pos, q, o, floorIndexOf(term, f)) || dist(q, it.pos) > 1.0f) return "MUST BE IN THE OUTER WALL";
        probe = q - o * 2.0f;
    } else if (!insideOrOn(it.pos, floorPts(term, floorIndexOf(term, f)))) return "OUTSIDE TERMINAL";
    else if (itemSticksOut(term, floorIndexOf(term, f), it)) return "STICKS OUT THROUGH THE OUTER WALL: MOVE IT IN";
    PaxZone z = zoneAt(f, probe);
    auto nearBorder = [&](TZoneType t, float tol) {
        for (auto& zn : f.zones) if (zn.type == t && edgeDist(it.pos, zn.pts) <= tol) return true;
        return false;
    };
    switch (it.type) {
        case ItemType::Entrance:
            if (z != PaxZone::Free) return "MUST OPEN INTO THE FREE ZONE";
            break;
        case ItemType::Baggage:
            if (z == PaxZone::Free) return "MUST BE IN THE SECURED ZONE (EXIT THROUGH A ONE-WAY EXIT)";
            break;
        case ItemType::Door:
        case ItemType::ExitDoor: {
            Vec2 q, al;
            if (!nearestInnerWall(f, it.pos, q, al) || dist(q, it.pos) > 0.8f) return "MUST BE IN A WALL";
            break;
        }
        case ItemType::CheckIn:
            if (z != PaxZone::Free) return "MUST BE IN THE FREE ZONE";
            break;
        case ItemType::Security:
            if (!nearBorder(TZoneType::Secured, 6.0f)) return "PLACE ON A SECURED ZONE BORDER";
            if (zoneAt(f, it.at(-5.0f, 0)) != PaxZone::Free || zoneAt(f, it.at(5.0f, 0)) == PaxZone::Free) return "TURN IT: FRONT INTO THE SECURED ZONE";
            break;
        case ItemType::Passport:
            if (!nearBorder(TZoneType::Intl, 6.0f)) return "PLACE ON AN INTL ZONE BORDER";
            break;
        case ItemType::Gate: {
            int fi = (int)(&f - term.floors.data());
            if (fi < 1 || fi > kJetwayMaxFloor) return "A JETWAY GATE GOES ON FLOOR 1 OR 2 - DOWN HERE USE A GROUND GATE";
            if (z == PaxZone::Free) return "MUST BE IN SECURED OR INTL ZONE";
            break;
        }
        case ItemType::GateDesk:
        case ItemType::Connector:
            if (z == PaxZone::Free) return "MUST BE IN SECURED OR INTL ZONE";
            break;
        case ItemType::BusGate:
            if (&f != term.floors.data()) return "A GROUND GATE GOES ON THE GROUND FLOOR - UP HERE USE A JETWAY GATE";
            if (z == PaxZone::Free) return "MUST OPEN INTO A SECURED OR INTL ZONE";
            break;
        case ItemType::Kiosk:
        case ItemType::TicketDesk:
        case ItemType::BagDrop:
        case ItemType::BagWrap:
        case ItemType::CarRental:
            if (z != PaxZone::Free) return "MUST BE IN THE FREE ZONE";
            break;
        case ItemType::DutyFree:
            if (z != PaxZone::Intl) return "MUST BE IN THE INTL ZONE";
            break;
        case ItemType::Lounge:
            if (z == PaxZone::Free) return "MUST BE IN SECURED OR INTL ZONE";
            break;
        case ItemType::EGate:
            if (!nearBorder(TZoneType::Intl, 6.0f)) return "PLACE ON AN INTL ZONE BORDER";
            break;
        case ItemType::RampOffice:
            if (edgeDist(it.pos, floorPts(term, floorIndexOf(term, f))) > 10.0f) return "PLACE NEAR THE OUTER WALL (APRON SIDE)";
            break;
        default: break;
    }
    return "";
}

// ---------------------------------------------------------------- floor links

int floorLinkPartner(const PolyArea& t, int floor, const TermItem& it, int other) {
    int n = (int)t.floors.size();
    if (!isFloorLink(it.type) || floor < 0 || floor >= n || other < 0 || other >= n) return -1;
    if (other == floor + 1) {
        const std::vector<TermItem>& up = t.floors[other].items;
        int best = -1;
        float bd = kFloorLinkReach;
        for (size_t i = 0; i < up.size(); i++)
            if (isFloorLink(up[i].type) && dist(up[i].pos, it.pos) < bd) { bd = dist(up[i].pos, it.pos); best = (int)i; }
        return best;
    }
    if (other != floor - 1) return -1;
    const std::vector<TermItem>& below = t.floors[other].items;
    const std::vector<TermItem>& here = t.floors[floor].items;
    int best = -1;
    float bd = 1e9f;
    for (size_t i = 0; i < below.size(); i++) {
        if (!isFloorLink(below[i].type)) continue;
        int up = floorLinkPartner(t, other, below[i], floor);
        if (up >= 0 && here[up].id == it.id && dist(below[i].pos, it.pos) < bd) { bd = dist(below[i].pos, it.pos); best = (int)i; }
    }
    return best;
}

std::vector<std::pair<int, int>> floorLinkStack(const PolyArea& t, int floor, int itemId) {
    std::vector<std::pair<int, int>> out;
    int n = (int)t.floors.size();
    if (floor < 0 || floor >= n) return out;
    std::vector<std::pair<int, int>> open;   // (floor, item index)
    for (size_t i = 0; i < t.floors[floor].items.size(); i++)
        if (t.floors[floor].items[i].id == itemId) open.push_back({floor, (int)i});
    if (open.empty()) return out;
    if (!isFloorLink(t.floors[floor].items[open[0].second].type)) return {{floor, itemId}};
    std::vector<std::pair<int, int>> seen;
    while (!open.empty()) {
        std::pair<int, int> e = open.back();
        open.pop_back();
        if (std::find(seen.begin(), seen.end(), e) != seen.end()) continue;
        seen.push_back(e);
        const TermItem& it = t.floors[e.first].items[e.second];
        out.push_back({e.first, it.id});
        if (e.first + 1 < n) {
            int up = floorLinkPartner(t, e.first, it, e.first + 1);
            if (up >= 0) open.push_back({e.first + 1, up});
        }
        if (e.first > 0) {   // everything below that reaches up to this end
            const std::vector<TermItem>& below = t.floors[e.first - 1].items;
            for (size_t i = 0; i < below.size(); i++)
                if (isFloorLink(below[i].type) && floorLinkPartner(t, e.first - 1, below[i], e.first) == e.second) open.push_back({e.first - 1, (int)i});
        }
    }
    return out;
}

bool floorLinkOrphan(const PolyArea& t, int floor, const TermItem& it) {
    if (!isFloorLink(it.type) || t.floors.size() < 2) return false;
    return floorLinkPartner(t, floor, it, floor + 1) < 0 && floorLinkPartner(t, floor, it, floor - 1) < 0;
}

int floorLinkTarget(const PolyArea& t, int floor) {
    int n = (int)t.floors.size();
    if (n < 2 || floor < 0 || floor >= n) return -1;
    return floor + 1 < n ? floor + 1 : floor - 1;
}

std::string floorTitle(const PolyArea& t, int floor) {
    std::string s = "F" + std::to_string(floor);
    if (floor >= 0 && floor < (int)t.floors.size() && !t.floors[floor].label.empty()) s += " " + t.floors[floor].label;
    return s;
}

// force: add the ends even when another new end close by already joins it (LINKFLOORS gives every
// lonely end its own partner, also where several stand side by side)
static int addEnds(Airport& ap, PolyArea& t, int floor, int itemId, std::vector<int>* floors, bool force) {
    int n = (int)t.floors.size();
    if (floor < 0 || floor >= n) return 0;
    const TermItem* src = nullptr;
    for (auto& it : t.floors[floor].items) if (it.id == itemId) src = &it;
    if (!src || !isFloorLink(src->type) || n < 2 || (!force && !floorLinkOrphan(t, floor, *src))) return 0;
    TermItem proto = *src;
    std::vector<int> targets;
    if (proto.type == ItemType::Elevator) {   // a lift shaft stops on every floor
        for (int f = 0; f < n; f++) if (f != floor) targets.push_back(f);
    } else targets.push_back(floorLinkTarget(t, floor));
    int added = 0;
    for (int f : targets) {
        if (f < 0 || !insideOrOn(proto.pos, floorPts(t, f))) continue;   // (a floor that does not reach that far)
        bool taken = false;   // something already stands there
        for (auto& o : t.floors[f].items) if (isFloorLink(o.type) && dist(o.pos, proto.pos) < 1.0f) taken = true;
        if (taken) continue;
        TermItem c = proto;
        c.id = ap.newId();
        for (int i = 0;; i++) {   // keep its name when that floor does not use it yet
            c.name = i == 0 ? proto.name : std::string(itemCode(proto.type)) + std::to_string(i);
            bool used = false;
            for (auto& o : t.floors[f].items) if (o.name == c.name) used = true;
            if (!used) break;
        }
        t.floors[f].items.push_back(c);
        if (floors) floors->push_back(f);
        added++;
    }
    return added;
}

int addFloorLinkEnds(Airport& ap, PolyArea& t, int floor, int itemId, std::vector<int>* floors) {
    return addEnds(ap, t, floor, itemId, floors, false);
}

int addMissingFloorLinkEnds(Airport& ap, PolyArea& t) {
    std::vector<std::pair<int, int>> orphans;   // found first: every one of them gets its own other end
    for (size_t f = 0; f < t.floors.size(); f++)
        for (auto& it : t.floors[f].items)
            if (floorLinkOrphan(t, (int)f, it)) orphans.push_back({(int)f, it.id});
    int added = 0;
    for (auto& o : orphans) added += addEnds(ap, t, o.first, o.second, nullptr, true);
    return added;
}

// ---------------------------------------------------------------- building a terminal interior

bool snapOpening(const Floor& f, TermItem& it, bool autoFace) {
    Vec2 q, al;
    if (!itemOpening(it.type) || !nearestInnerWall(f, it.pos, q, al) || dist(q, it.pos) > 4.0f) return false;
    Vec2 n = perp(al);
    float sg = dot(Vec2{std::cos(it.rot), std::sin(it.rot)}, n) >= 0 ? 1.0f : -1.0f;
    if (autoFace && (it.type == ItemType::Security || it.type == ItemType::ExitDoor)) {
        // security is walked into the secured side, a one-way exit out of it
        int za = (int)zoneAt(f, q + n * 3.0f), zb = (int)zoneAt(f, q - n * 3.0f);
        if (za != zb) sg = ((za > zb) == (it.type == ItemType::Security)) ? 1.0f : -1.0f;
    }
    it.pos = q;
    it.rot = std::atan2(n.y * sg, n.x * sg);
    return true;
}

// A name for a new object: its code and the first free number. Gates are numbered through the whole
// terminal (G1 upstairs and G1 downstairs would be two gates of one name).
static std::string freeItemName(const PolyArea& t, int fi, ItemType type) {
    bool wide = isGate(type);
    for (int i = 1;; i++) {
        std::string n = std::string(itemCode(type)) + std::to_string(i);
        bool used = false;
        for (int f = 0; f < (int)t.floors.size(); f++) {
            if (f != fi && !wide) continue;
            for (auto& o : t.floors[f].items) if (o.name == n && (f == fi || isGate(o.type))) used = true;
        }
        if (!used) return n;
    }
}

int placeItem(Airport& ap, PolyArea& t, int fi, ItemType type, Vec2 at, float rot, std::string* why, std::vector<std::string>* notes) {
    char b[256];
    auto refuse = [&](const char* s) { if (why) *why = s; return -1; };
    auto note = [&](const std::string& s) { if (notes) notes->push_back(s); };
    if (t.floors.empty() || t.pts.size() < 3) return refuse("The terminal has no floor yet.");
    fi = std::max(0, std::min(fi, (int)t.floors.size() - 1));
    // two kinds of gate: jetway gates upstairs, ground gates on the ground floor
    if (type == ItemType::Gate && (fi < 1 || fi > kJetwayMaxFloor))
        return refuse(fi < 1 ? "A JETWAY GATE goes on floor 1 or 2, above the ground. Down here place a GROUND GATE (bus or walk) - or add a floor first."
                             : "A JETWAY GATE goes on floor 1 or 2: a bridge does not reach higher.");
    if (type == ItemType::BusGate && fi != 0) return refuse("A GROUND GATE goes on the ground floor (F0). Up here place a JETWAY GATE.");
    Vec2 ipos = at, wallOut{0, 0};
    float irot = rot;
    if (itemOnWall(type)) {   // doors and gates jump into the nearest outer wall and face outwards
        Vec2 q;
        if (!nearestWall(t, at, q, wallOut, fi) || dist(q, at) > 30.0f) {
            snprintf(b, sizeof b, "%s goes into the outer wall: click near the red terminal outline.", itemName(type));
            return refuse(b);
        }
        ipos = q;
        irot = std::atan2(wallOut.y, wallOut.x);
    } else if (!insideOrOn(at, floorPts(t, fi))) {
        snprintf(b, sizeof b, "%s must be placed inside the terminal boundary.", itemName(type));
        return refuse(b);
    } else if (itemOpening(type)) {   // doors and checkpoints go into an interior wall and make the opening in it
        TermItem probe;
        probe.type = type;
        probe.pos = at;
        probe.rot = rot;
        if (snapOpening(t.floors[fi], probe, true)) { ipos = probe.pos; irot = probe.rot; }
        else if (type == ItemType::Door || type == ItemType::ExitDoor) {
            snprintf(b, sizeof b, "%s goes into an interior wall: draw the WALL first, then click on it.", itemName(type));
            return refuse(b);
        }
    }
    if (isFloorLink(type))   // its ends are added by themselves: one placed by hand on top of one would be a second stair
        for (auto& o : t.floors[fi].items)
            if (isFloorLink(o.type) && dist(o.pos, ipos) < 1.5f) {
                snprintf(b, sizeof b, "%s already stands here%s. Stairs, escalators and lifts get their other end by themselves.", o.name.c_str(),
                         floorLinkOrphan(t, fi, o) ? "" : " - it is the end of one that joins this floor to the next");
                return refuse(b);
            }
    TermItem it;
    it.id = ap.newId();
    it.type = type;
    it.pos = ipos;
    it.rot = irot;
    it.name = freeItemName(t, fi, type);
    if (type == ItemType::MovingWalk) {
        it.staff = 2;   // a belt each way
        note("Moving walkway " + it.name + ": two belts, one each way; people walk on it half again as fast. Select it to set its LENGTH or make it one way.");
    }
    bindQueueLines(t);   // the lines drawn so far keep the desks they serve, whatever is put beside them
    t.floors[fi].items.push_back(it);
    if (isFloorLink(type)) {
        // a stair, escalator or lift has an end on two floors: the other one comes with it
        std::vector<int> fl;
        addFloorLinkEnds(ap, t, fi, it.id, &fl);
        std::string list;
        for (int k : fl) list += (list.empty() ? "" : ", ") + floorTitle(t, k);
        if (!fl.empty()) {
            std::string s = "Its other end was added on " + list + " at the same spot. Both ends move, turn and erase together.";
            int za = (int)zoneAt(t.floors[fi], ipos), zb = (int)zoneAt(t.floors[fl[0]], ipos);
            bool zoned = false;   // the other floor has its passenger zones drawn already
            for (auto& z : t.floors[fl[0]].zones) if (!isRoom(z.type)) zoned = true;
            if (za != zb && zoned)
                s += std::string("  WARNING: it joins the ") + paxZoneName((PaxZone)za) + " zone here to the " + paxZoneName((PaxZone)zb) +
                     " zone there - both ends must be in the same kind of zone.";
            else if (za != zb)
                s += std::string("  No zone is drawn on ") + floorTitle(t, fl[0]) + " yet: its end must be in the " + paxZoneName((PaxZone)za) + " zone there too.";
            note(s);
        } else if (t.floors.size() < 2) note("It joins two floors: add a floor (+ ADD FLOOR), then type LINKFLOORS to give it its other end.");
        else if (floorLinkOrphan(t, fi, it)) note("WARNING: " + floorTitle(t, floorLinkTarget(t, fi)) + " does not reach to this spot, so it has no other end. Put it where both floors are.");
        else
            for (int of : {fi - 1, fi + 1}) {
                int p = floorLinkPartner(t, fi, it, of);
                if (p >= 0) note("It is the other end of " + t.floors[of].items[p].name + " on " + floorTitle(t, of) + ": the floors are joined here.");
            }
    }
    if (isGate(type)) {
        // every gate gets a desk for the boarding-pass check, just inside and beside the door
        Vec2 along = perp(wallOut);
        for (float sg : {1.0f, -1.0f}) {
            Vec2 dp = ipos - wallOut * 4.5f + along * (5.0f * sg);
            if (!pointInPoly(dp, floorPts(t, fi))) continue;
            TermItem dk;
            dk.id = ap.newId();
            dk.type = ItemType::GateDesk;
            dk.pos = dp;
            dk.rot = std::atan2(-wallOut.y, -wallOut.x);
            dk.name = freeItemName(t, fi, ItemType::GateDesk);
            dk.staff = 2;   // two agents, two lines: a full aircraft boards in half the time
            t.floors[fi].items.push_back(dk);
            note("Gate desk " + dk.name + " added beside the gate with two agents and two lines (select it to change that; move or delete it like any object).");
            break;
        }
    }
    ap.resolve();
    return it.id;
}

static PaxZone gateZone(const PolyArea& t, int fi, const TermItem& g);

std::string linkStandToGate(Airport& ap, PolyArea& t, int fi, int gid, int sid, bool* changed) {
    if (changed) *changed = false;
    char b[256];
    fi = std::max(0, std::min(fi, (int)t.floors.size() - 1));
    const TermItem* g = nullptr;
    if (!t.floors.empty())
        for (auto& it : t.floors[fi].items) if (it.id == gid) g = &it;
    Stand* st = ap.findStand(sid);
    if (!g || !st || !isGate(g->type)) return "Click a jetway gate first (floor 1 or 2).";
    if (g->type == ItemType::BusGate)
        return "Ground gate " + g->name + " belongs to no stand: every flight on a remote or contact stand is given the ground gate that is free and suits its size.";
    std::string gname = g->name, sname = st->name;
    if (st->gateId == gid || st->gate2Id == gid) {   // linked already: unlink
        if (st->gate2Id == gid) st->gate2Id = -1;
        else if (st->gate2Id >= 0) { st->gateId = st->gate2Id; st->gate2Id = -1; }
        else {
            st->gateId = -1;
            if (st->boarding == Boarding::Jetway) st->boarding = Boarding::StairCar;
        }
        ap.resolve();
        if (changed) *changed = true;
        return "Stand " + sname + " no longer belongs to gate " + gname + ".";
    }
    float gap = standTerminalGap(*st, t, fi);
    if (fi < 1 || fi > kJetwayMaxFloor) {
        snprintf(b, sizeof b, "Gate %s is on floor %d: a jetway works from floor 1 or 2 only.", gname.c_str(), fi);
        return b;
    }
    if (gap > kJetwayMaxGap) {
        snprintf(b, sizeof b, "Stand %s is %.1f m from the terminal - a jetway reaches at most %.0f m. Out there it is a remote stand: apron buses bring its passengers from whichever GROUND GATE is free.",
                 sname.c_str(), gap, kJetwayMaxGap);
        return b;
    }
    for (auto& sd : ap.stands) {   // one bridge per gate
        if (sd.id == sid) continue;
        if (sd.gate2Id == gid) sd.gate2Id = -1;
        if (sd.gateId == gid && sd.boarding == Boarding::Jetway) {
            if (sd.gate2Id >= 0) { sd.gateId = sd.gate2Id; sd.gate2Id = -1; }
            else { sd.boarding = Boarding::StairCar; sd.gateId = -1; }
        }
    }
    st = ap.findStand(sid);
    const PolyArea* t1 = nullptr;
    int f1 = 0;
    const TermItem* g1 = st->boarding == Boarding::Jetway ? ap.findGate(st->gateId, &t1, &f1) : nullptr;
    if (g1 && t1 == &t && f1 != fi) {
        st->gate2Id = gid;
        // what the two gates are for: one in an international zone and one outside it make a
        // domestic / international bridge, otherwise departures board above and arrivals come in below
        bool i1 = gateZone(t, f1, *g1) == PaxZone::Intl, i2 = gateZone(t, fi, *g) == PaxZone::Intl;
        st->bridgeUse = i1 != i2 ? BU_DOM_INTL : BU_DEP_UP;
        if (st->bridgeUse == BU_DOM_INTL)
            snprintf(b, sizeof b, "The bridge of stand %s now serves two floors: domestic flights use F%d, international ones F%d. Select the stand to change that.",
                     sname.c_str(), i1 ? fi : f1, i1 ? f1 : fi);
        else
            snprintf(b, sizeof b, "The bridge of stand %s now serves two floors: passengers board from F%d and arrive on F%d. Select the stand to swap or make it domestic / international.",
                     sname.c_str(), std::max(fi, f1), std::min(fi, f1));
    } else {
        st->boarding = Boarding::Jetway;
        st->gateId = gid;
        st->gate2Id = -1;
        snprintf(b, sizeof b, "Jetway built: gate %s -> stand %s (%.1f m away). A jetway gate on the other upper floor can be linked to the same stand.", gname.c_str(), sname.c_str(), gap);
    }
    ap.resolve();
    if (changed) *changed = true;
    return b;
}

std::string autoGates(Airport& ap, PolyArea& t, int* linkedOut, int* renamedOut) {
    int linked = 0, renamed = 0;
    std::string firstWhy;
    auto linkedTo = [&](int gid) {
        for (auto& s : ap.stands) if (s.gateId == gid || s.gate2Id == gid) return true;
        return false;
    };
    // the stand's jetway gate on floor fi of this terminal, if any
    auto gateOnFloor = [&](const Stand& s, int fi) {
        for (int gid : {s.gateId, s.gate2Id}) {
            const PolyArea* gt = nullptr;
            int gf = -1;
            const TermItem* g = s.boarding == Boarding::Jetway ? ap.findGate(gid, &gt, &gf) : nullptr;
            if (g && gt == &t && gf == fi) return true;
        }
        return false;
    };
    // 1. every free gate with every stand its bridge reaches, the closest pairs first
    struct Pair { float score; int fi, gid, sid; };
    std::vector<Pair> pairs;
    for (int fi = 1; fi <= kJetwayMaxFloor && fi < (int)t.floors.size(); fi++)
        for (auto& g : t.floors[fi].items) {
            if (g.type != ItemType::Gate || linkedTo(g.id)) continue;
            Vec2 out = {cosf(g.rot), sinf(g.rot)};
            for (auto& s : ap.stands) {
                if (s.use != 0 || standTerminalGap(s, t, fi) > kJetwayMaxGap) continue;
                Vec2 c[4];
                s.corners(c);
                // the nose edge: the two corners farthest along the stand's nose
                std::sort(c, c + 4, [&](Vec2 a, Vec2 b) { return dot(a - s.pos, s.nose()) > dot(b - s.pos, s.nose()); });
                float edge = distPointSeg(g.pos, c[0], c[1]);
                if (edge > 15 || dot(s.front() - g.pos, out) < -5) continue;   // too far, or behind the gate
                pairs.push_back({edge + 0.1f * dist(g.pos, s.front()), fi, g.id, s.id});
            }
        }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.score < b.score; });
    std::vector<int> used;
    for (auto& p : pairs) {
        if (std::find(used.begin(), used.end(), p.gid) != used.end()) continue;
        const Stand* s = ap.findStand(p.sid);
        if (!s || gateOnFloor(*s, p.fi) || (s->gate2Id >= 0 && s->boarding == Boarding::Jetway)) continue;
        bool ch = false;
        std::string why = linkStandToGate(ap, t, p.fi, p.gid, p.sid, &ch);
        if (ch) { linked++; used.push_back(p.gid); }
        else if (firstWhy.empty()) firstWhy = why;
    }
    // 2. every jetway gate takes its stand's name (worked out first, then set: two gates may swap names)
    std::vector<std::pair<int, std::string>> want;
    for (auto& s : ap.stands) {
        if (s.boarding != Boarding::Jetway) continue;
        const PolyArea* gt = nullptr;
        if (!ap.findGate(s.gateId, &gt) || gt != &t) continue;
        if (s.gate2Id < 0 || !ap.findGate(s.gate2Id)) { want.push_back({s.gateId, s.name}); continue; }
        const TermItem* first = s.bridgeUse == BU_DOM_INTL ? ap.gateOfStand(s, nullptr, nullptr, false, 0) : ap.gateOfStand(s, nullptr, nullptr, false);
        int mainId = first ? first->id : s.gateId, other = mainId == s.gateId ? s.gate2Id : s.gateId;
        want.push_back({mainId, s.name});
        want.push_back({other, s.name + (s.bridgeUse == BU_DOM_INTL ? "I" : "A")});
    }
    std::map<int, std::string> before;
    for (auto& f : t.floors)
        for (auto& it : f.items)
            for (auto& w : want)
                if (it.id == w.first && it.name != w.second) { before[it.id] = it.name; it.name = "" + std::to_string(it.id); }
    for (auto& w : want) {
        if (!before.count(w.first)) continue;
        std::string n = w.second;
        for (int k = 2;; k++) {   // gate names are unique in the terminal
            bool clash = false;
            for (auto& f2 : t.floors) for (auto& o : f2.items) if (o.id != w.first && isGate(o.type) && o.name == n) clash = true;
            if (!clash) break;
            n = w.second + "-" + std::to_string(k);
        }
        for (auto& f : t.floors)
            for (auto& it : f.items)
                if (it.id == w.first) { it.name = n; if (n != before[w.first]) renamed++; }
    }
    ap.resolve();
    if (linkedOut) *linkedOut = linked;
    if (renamedOut) *renamedOut = renamed;
    int free = 0;
    for (int fi = 1; fi <= kJetwayMaxFloor && fi < (int)t.floors.size(); fi++)
        for (auto& g : t.floors[fi].items) if (g.type == ItemType::Gate && !linkedTo(g.id)) free++;
    char b[300];
    snprintf(b, sizeof b, "AUTOGATES: %d jetway gate(s) linked to the stand in front, %d gate(s) renamed after their stand.", linked, renamed);
    std::string r = b;
    if (free) r += " " + std::to_string(free) + " gate(s) have no stand within reach.";
    if (!firstWhy.empty()) r += " " + firstWhy;
    return r;
}

// ---------------------------------------------------------------- the standard gate

namespace {
// Two objects' footprints overlap (separating axes of the two rectangles).
bool footprintsOverlap(const TermItem& a, const TermItem& b, float margin) {
    Vec2 ca[4], cb[4];
    a.corners(ca);
    b.corners(cb);
    for (const Vec2* c : {ca, cb})
        for (int k = 0; k < 2; k++) {
            Vec2 ax = normalize(c[k + 1] - c[k]);
            float a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f;
            for (int i = 0; i < 4; i++) {
                a0 = std::min(a0, dot(ca[i], ax)); a1 = std::max(a1, dot(ca[i], ax));
                b0 = std::min(b0, dot(cb[i], ax)); b1 = std::max(b1, dot(cb[i], ax));
            }
            if (a1 + margin <= b0 || b1 + margin <= a0) return false;
        }
    return true;
}
// The desks that serve gate g (termnav.cpp: a gate desk serves the nearest gate on its floor
// within 25 m).
bool deskOfGate(const Floor& f, const TermItem& desk, const TermItem& g) {
    if (desk.type != ItemType::GateDesk) return false;
    const TermItem* best = nullptr;
    float bd = 25.0f;
    for (auto& o : f.items)
        if (isGate(o.type) && dist(o.pos, desk.pos) < bd) { bd = dist(o.pos, desk.pos); best = &o; }
    return best && best->id == g.id;
}
}  // namespace

int gateKitDesks(char code) { return code >= 'F' ? 3 : code >= 'D' ? 2 : 1; }

std::string gateKit(Airport& ap, PolyArea& t, int fi, int gid, int* desksOut, int askDesks) {
    if (desksOut) *desksOut = 0;
    if (fi < 0 || fi >= (int)t.floors.size()) return "No such floor.";
    Floor& F = t.floors[fi];
    const TermItem* gp = nullptr;
    for (auto& it : F.items) if (it.id == gid && isGate(it.type)) gp = &it;
    if (!gp) return "Select a gate on this floor first (or type GATEKITS for every gate of the floor).";
    const TermItem g = *gp;
    // the biggest aircraft it boards: the stands linked to it
    char code = 0;
    std::string stands;
    for (auto& s : ap.stands)
        if (s.gateId == gid || s.gate2Id == gid) {
            code = std::max(code, standCodeForSize(s.width, s.length));
            stands += (stands.empty() ? "" : ", ") + s.name;
        }
    char sized = code ? code : 'C';
    int want = askDesks > 0 ? std::min(3, askDesks) : gateKitDesks(sized);
    Vec2 out = {cosf(g.rot), sinf(g.rot)}, in = out * -1.0f, along = perp(out);
    // the gate's old desks and their drawn lines go
    std::vector<Vec2> oldDesks;
    for (auto& it : F.items) if (deskOfGate(F, it, g)) oldDesks.push_back(it.pos);
    F.items.erase(std::remove_if(F.items.begin(), F.items.end(), [&](const TermItem& it) { return deskOfGate(F, it, g); }), F.items.end());
    F.walls.erase(std::remove_if(F.walls.begin(), F.walls.end(), [&](const TermWall& w) {
        if (w.kind != WK_QUEUE || w.pts.empty()) return false;
        for (Vec2 p : oldDesks) if (dist(w.pts[0], p) < 4.0f) return true;
        return false;
    }), F.walls.end());
    // does a line from a to b stay inside and clear of the walls and of the other objects?
    auto lineClear = [&](Vec2 a, Vec2 b) {
        if (!pointInPoly(a, floorPts(t, fi)) || !pointInPoly(b, floorPts(t, fi))) return false;
        for (auto& w : F.walls)
            for (size_t k = 0; k + 1 < w.pts.size(); k++)
                if (segSegDist(a, b, w.pts[k], w.pts[k + 1]) < 0.9f) return false;
        for (auto& o : F.items) {
            if (o.type == ItemType::GateDesk) continue;
            Vec2 c[4];
            o.corners(c);
            for (int k = 0; k < 4; k++) if (segSegDist(a, b, c[k], c[(k + 1) % 4]) < 0.6f) return false;
            if (pointInPoly(a, std::vector<Vec2>(c, c + 4))) return false;
        }
        return true;
    };
    auto fits = [&](const TermItem& it) {
        if (!itemProblem(t, F, it).empty()) return false;
        Vec2 c[4];
        it.corners(c);
        for (auto& p : c) if (!pointInPoly(p, floorPts(t, fi))) return false;
        for (int k = 0; k < 4; k++)
            for (auto& w : F.walls)
                for (size_t j = 0; j + 1 < w.pts.size(); j++)
                    if (segSegDist(c[k], c[(k + 1) % 4], w.pts[j], w.pts[j + 1]) < 0.5f) return false;
        for (auto& o : F.items) if (o.id != it.id && footprintsOverlap(it, o, 0.6f)) return false;
        return true;
    };
    float dw, dd;
    itemSize(ItemType::GateDesk, dw, dd);
    int placed = 0, lines = 0;
    // desks beside the door, one on each side in turn, every 6 m further out
    for (int slot = 0; slot < 8 && placed < want; slot++) {
        float off = (slot % 2 == 0 ? 1.0f : -1.0f) * (5.0f + 6.0f * (float)(slot / 2));
        TermItem dk;
        dk.id = ap.newId();
        dk.type = ItemType::GateDesk;
        dk.pos = g.pos + in * 4.5f + along * off;
        dk.rot = atan2f(in.y, in.x);
        dk.staff = 2;
        if (!fits(dk)) continue;
        dk.name = freeItemName(t, fi, ItemType::GateDesk);
        F.items.push_back(dk);
        placed++;
        // a line for each agent, straight into the hall: 12 m, shorter where something stands in the way
        for (float v : {-1.0f, 1.0f}) {
            Vec2 head = dk.at(dd * 0.5f + 0.5f, v);
            float len = 12;
            while (len >= 4 && !lineClear(head + in * 0.3f, head + in * len)) len -= 1;
            if (len < 4) continue;
            TermWall q;
            q.id = ap.newId();
            q.kind = WK_QUEUE;
            q.pts = {head, head + in * len};
            F.walls.push_back(q);
            lines++;
        }
    }
    // seats for the waiting passengers: a seating area (about 120 seats) per desk, further into
    // the hall beside the lines
    int seats = 0;
    // seating that is there already: the kit's own (named after the gate: B11-S1) and any other
    // within 20 m of the door (a seat row is about a sixth of an area)
    float have = 0;
    std::string tag = g.name + "-S";
    for (auto& o : F.items) {
        bool own = o.name.compare(0, tag.size(), tag) == 0;
        if (!own && dist(o.pos, g.pos) > 20) continue;
        if (o.type == ItemType::SeatBlock) have += 1;
        else if (o.type == ItemType::Seats || o.type == ItemType::Sofa) have += 0.16f;
    }
    int seatWant = want - (int)(have + 0.3f);
    for (int slot = 0; slot < 10 && seats < seatWant; slot++) {
        float off = (slot % 2 == 0 ? 1.0f : -1.0f) * (7.0f + 11.0f * (float)(slot / 2));
        TermItem sb;
        sb.id = ap.newId();
        sb.type = ItemType::SeatBlock;
        sb.pos = g.pos + in * 18.0f + along * off;
        sb.rot = atan2f(along.y, along.x);
        if (!fits(sb)) continue;
        for (int k = 1;; k++) {
            sb.name = tag + std::to_string(k);
            bool used = false;
            for (auto& o : F.items) if (o.name == sb.name) used = true;
            if (!used) break;
        }
        F.items.push_back(sb);
        seats++;
    }
    ap.resolve();
    if (desksOut) *desksOut = placed;
    char b[320];
    snprintf(b, sizeof b, "GATE KIT %s: %d gate desk(s) with two agents each, %d queue line(s), %d seating area(s)",
             g.name.c_str(), placed, lines, seats);
    std::string r = b;
    if (g.type == ItemType::BusGate) r += want > 1 ? ". The planner gives it the biggest aircraft on the remote stands first." : ". The planner gives it the smaller aircraft first.";
    else if (stands.empty()) r += " - sized for code C (no stand linked).";
    else r += std::string(" - sized for code ") + sized + " (stand " + stands + ").";
    if (placed < want) r += " " + std::to_string(want - placed) + " desk(s) found no free place beside the door: make room and run it again.";
    return r;
}

std::string gateKits(Airport& ap, PolyArea& t, int fi, int* gatesOut) {
    std::vector<int> ids;
    if (fi >= 0 && fi < (int)t.floors.size())
        for (auto& it : t.floors[fi].items) if (isGate(it.type)) ids.push_back(it.id);
    int desks = 0;
    std::string first;
    for (int id : ids) {
        int d = 0;
        std::string r = gateKit(ap, t, fi, id, &d);
        desks += d;
        if (first.empty() && r.find("found no free place") != std::string::npos) first = r;
    }
    if (gatesOut) *gatesOut = (int)ids.size();
    char b[160];
    snprintf(b, sizeof b, "GATE KITS: %d gate(s) on this floor got the standard desks, lines and seats (%d desks in all).", (int)ids.size(), desks);
    return b + (first.empty() ? std::string() : " " + first);
}

void shiftTerminalContents(PolyArea& term, Vec2 d) {
    for (auto& f : term.floors) {
        for (auto& p : f.outline) p += d;
        for (auto& z : f.zones) for (auto& p : z.pts) p += d;
        for (auto& w : f.walls) for (auto& p : w.pts) p += d;
        for (auto& it : f.items) it.pos += d;
    }
}

float standTerminalGap(const Stand& s, const PolyArea& term, int floor) {
    const std::vector<Vec2>& pts = floorPts(term, floor);
    Vec2 c[4];
    s.corners(c);
    std::vector<Vec2> sq(c, c + 4);
    float best = 1e9f;
    for (auto& p : sq) {
        if (pointInPoly(p, pts)) return 0;
        best = std::min(best, edgeDist(p, pts));
    }
    for (auto& p : pts) {
        if (pointInPoly(p, sq)) return 0;
        best = std::min(best, edgeDist(p, sq));
    }
    return best;
}

bool canDoubleBridge(const Stand& s) { return s.boarding == Boarding::Jetway && s.use == 0 && standCodeForSize(s.width, s.length) >= 'D'; }

const TermItem* Airport::findGate(int gateId, const PolyArea** term, int* floorIdx) const {
    if (gateId < 0) return nullptr;
    for (auto& t : terminals)
        for (size_t fi = 0; fi < t.floors.size(); fi++)
            for (auto& it : t.floors[fi].items)
                if (it.id == gateId && (it.type == ItemType::Gate || it.type == ItemType::BusGate)) {
                    if (term) *term = &t;
                    if (floorIdx) *floorIdx = (int)fi;
                    return &it;
                }
    return nullptr;
}

float Airport::standGap(const Stand& s) const {
    float best = 1e9f;
    for (auto& t : terminals)
        for (int fi = 0; fi < std::max(1, (int)t.floors.size()); fi++)
            if (t.pts.size() >= 3 && (fi == 0 || !t.floors[fi].outline.empty())) best = std::min(best, standTerminalGap(s, t, fi));
    return best;
}

// The zone a gate opens into (the floor just inside it).
static PaxZone gateZone(const PolyArea& t, int fi, const TermItem& g) {
    Vec2 q = g.pos, o = {std::cos(g.rot), std::sin(g.rot)};
    nearestWall(t, g.pos, q, o, fi);
    return zoneAt(t.floors[fi], q - o * 2.0f);
}

const TermItem* Airport::gateOfStand(const Stand& s, const PolyArea** term, int* floorIdx, bool arriving, int intl) const {
    const PolyArea* t1 = nullptr;
    int f1 = 0;
    if (const TermItem* g = findGate(s.gateId, &t1, &f1)) {
        // a bridge to two floors: which gate, by what the stand's bridge is set to (BridgeUse)
        const PolyArea* t2 = nullptr;
        int f2 = 0;
        const TermItem* g2 = findGate(s.gate2Id, &t2, &f2);
        bool second = false;
        if (g2 && s.bridgeUse == BU_DOM_INTL) {
            bool i2 = gateZone(*t2, f2, *g2) == PaxZone::Intl, i1 = gateZone(*t1, f1, *g) == PaxZone::Intl;
            second = intl == 1 ? (i2 && !i1) : (i1 && !i2);
        } else if (g2) {
            bool upper2 = f2 > f1;   // is the second gate the upper one?
            bool wantUpper = (s.bridgeUse == BU_DEP_DOWN) == arriving;
            second = upper2 == wantUpper;
        }
        if (second) { g = g2; t1 = t2; f1 = f2; }
        if (term) *term = t1;
        if (floorIdx) *floorIdx = f1;
        return g;
    }
    if (s.use == 1 || s.boarding == Boarding::Jetway) return nullptr;   // private aircraft: only a linked gate
    bool bus = s.boarding == Boarding::Bus;
    Vec2 front = s.pos + s.nose() * (s.length * 0.5f);
    const TermItem* best = nullptr;
    float bd = bus ? 1e18f : 250.0f;
    for (int any = 0; any < 2 && !best; any++)   // of the zone the flight needs, if there is one
    for (auto& t : terminals) {
        if (t.floors.empty()) continue;
        for (auto& it : t.floors[0].items) {
            if (it.type != ItemType::BusGate || (!any && intl >= 0 && (gateZone(t, 0, it) == PaxZone::Intl) != (intl == 1))) continue;
            float d = dist(it.pos, front);
            if (d < bd) {
                bd = d;
                best = &it;
                if (term) *term = &t;
                if (floorIdx) *floorIdx = 0;
            }
        }
    }
    return best;
}

PaxZone Airport::standZone(const Stand& s) const {
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* g = gateOfStand(s, &t, &fi);
    if (!g || !t) return PaxZone::Free;
    return gateZone(*t, fi, *g);
}

std::vector<Airport::GroundGate> Airport::groundGates(const Stand& s, int intl) const {
    std::vector<GroundGate> all, out;
    if (s.boarding == Boarding::Jetway || s.use == 1) return out;
    bool bus = s.boarding == Boarding::Bus;
    Vec2 front = s.front();
    const PolyArea* near = nullptr;
    float nd = 1e18f;
    for (auto& t : terminals) {
        if (t.floors.empty()) continue;
        for (auto& it : t.floors[0].items) {
            if (it.type != ItemType::BusGate) continue;
            GroundGate g{&t, &it, dist(it.pos, front), gateZone(t, 0, it) == PaxZone::Intl};
            if (intl >= 0 && g.intl != (intl == 1)) continue;
            if (g.d < nd) { nd = g.d; near = &t; }
            all.push_back(g);
        }
    }
    for (auto& g : all)
        if (bus || (g.term == near && g.d < 120) || (nd >= 120 && nd < 250 && g.d <= nd)) out.push_back(g);
    return out;
}

int Airport::standServes(const Stand& s) const {
    if (s.boarding != Boarding::Jetway && s.use == 0) {   // by the ground gates it may use
        int m = 0;
        for (auto& g : groundGates(s)) m |= g.intl ? 2 : 1;
        return m;
    }
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* g = gateOfStand(s, &t, &fi);
    if (!g || !t) return 0;
    int m = gateZone(*t, fi, *g) == PaxZone::Intl ? 2 : 1;
    if (s.gate2Id >= 0 && s.bridgeUse == BU_DOM_INTL && bridgeProblem(s).empty()) m = 3;
    return m;
}

std::string Airport::bridgeProblem(const Stand& s) const {
    if (s.gate2Id < 0 || s.bridgeUse != BU_DOM_INTL) return "";
    const PolyArea *t1 = nullptr, *t2 = nullptr;
    int f1 = 0, f2 = 0;
    const TermItem* g1 = findGate(s.gateId, &t1, &f1);
    const TermItem* g2 = findGate(s.gate2Id, &t2, &f2);
    if (!g1 || !g2) return "";
    bool i1 = gateZone(*t1, f1, *g1) == PaxZone::Intl, i2 = gateZone(*t2, f2, *g2) == PaxZone::Intl;
    if (i1 == i2)
        return std::string("DOMESTIC / INTERNATIONAL NEEDS ONE GATE IN AN INTERNATIONAL ZONE AND ONE OUTSIDE IT - BOTH ") + g1->name + " AND " + g2->name +
               (i1 ? " ARE INTERNATIONAL" : " ARE DOMESTIC");
    return "";
}

int Airport::standsOfGate(int gateId, std::string* names) const {
    int n = 0;
    for (auto& s : stands) {
        bool mine = s.boarding == Boarding::Jetway && (s.gateId == gateId || s.gate2Id == gateId);
        if (!mine && s.boarding != Boarding::Jetway && s.use == 0)
            for (auto& g : groundGates(s)) if (g.gate->id == gateId) mine = true;
        if (!mine) continue;
        if (names) *names += (n ? " " : "") + s.name;
        n++;
    }
    return n;
}

// ---------------------------------------------------------------- ATC tower

std::string towerSight(const Airport& ap, Vec2 eye, float eyeH, Vec2 target, int selfId) {
    float d = dist(eye, target);
    if (d > kTowerMaxRange) {
        char b[48];
        snprintf(b, sizeof b, "TOO FAR (%.1f KM)", d / 1000.0f);
        return b;
    }
    const float targetH = 2.0f;   // the controllers must see the runway surface, not just a tail fin
    // Where the line of sight first enters a building it is at its highest over it.
    auto blocks = [&](const PolyArea& b, float bh) {
        if (b.pts.size() < 3 || pointInPoly(eye, b.pts)) return false;   // standing on it: it hides nothing
        float s0 = 2.0f;
        if (pointInPoly(target, b.pts)) s0 = 1.0f;
        size_t n = b.pts.size();
        Vec2 e = target - eye;
        for (size_t i = 0; i < n; i++) {
            Vec2 p = b.pts[i], q = b.pts[(i + 1) % n], f = q - p;
            float den = cross(e, f);
            if (fabsf(den) < 1e-6f) continue;
            float s = cross(p - eye, f) / den, u = cross(p - eye, e) / den;
            if (s >= 0 && s <= 1 && u >= 0 && u <= 1) s0 = std::min(s0, s);
        }
        if (s0 > 1.0f) return false;
        return eyeH + (targetH - eyeH) * s0 < bh;
    };
    for (auto& t : ap.terminals) {
        if (blocks(t, t.height)) return "BEHIND " + t.name;
        for (auto& f : t.floors) {   // an upper floor that reaches out further
            if (f.outline.size() < 3) continue;
            PolyArea o;
            o.pts = f.outline;
            if (blocks(o, t.height)) return "BEHIND " + t.name;
        }
    }
    for (auto& t : ap.towers) if (t.id != selfId && blocks(t, 12.0f)) return "BEHIND " + t.name;
    return "";
}

std::vector<std::string> towerProblems(const Airport& ap) {
    std::vector<std::string> out;
    if (ap.runways.empty()) return out;
    if (ap.towers.empty()) { out.push_back("NO ATC TOWER: NOBODY CAN CLEAR THE AIRCRAFT"); return out; }
    for (auto& r : ap.runways) {
        size_t sl = r.name.find('/');
        std::string endName[2] = {sl == std::string::npos ? r.name : r.name.substr(0, sl),
                                  sl == std::string::npos ? r.name : r.name.substr(sl + 1)};
        Vec2 ends[2] = {r.a, r.b};
        for (int k = 0; k < 2; k++) {
            std::string why;
            bool seen = false;
            for (auto& t : ap.towers) {
                std::string w = towerSight(ap, polyCentroid(t.pts), t.height, ends[k], t.id);
                if (w.empty()) { seen = true; break; }
                if (why.empty()) why = w;
            }
            if (!seen) out.push_back("TOWER CANNOT SEE RUNWAY END " + endName[k] + ": " + why);
        }
    }
    return out;
}
