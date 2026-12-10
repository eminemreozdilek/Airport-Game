#include "airport.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

Zone zoneOf(EntType t) {
    switch (t) {
        case EntType::Apron:
        case EntType::Road:
        case EntType::VehiclePark:
        case EntType::Stand: return Zone::Apron;
        case EntType::Terminal: return Zone::Terminal;
        case EntType::FreeZone: return Zone::Free;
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

void standSizeForCode(char code, float& w, float& l) {
    switch (code) {
        case 'A': w = 20; l = 18; break;
        case 'B': w = 30; l = 28; break;
        case 'D': w = 60; l = 64; break;   // a 767-400 is 61 m long
        case 'E': w = 72; l = 80; break;   // a 777-9 is 77 m long
        case 'F': w = 88; l = 82; break;
        default: w = 42; l = 48; break;    // C: an A321 is 44.5 m long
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
           freezones.empty() && stands.empty() && paths.empty() && roads.empty() && vparks.empty();
}

std::vector<PolyArea>& Airport::polys(EntType t) {
    switch (t) {
        case EntType::Taxiway: return taxiways;
        case EntType::Apron: return aprons;
        case EntType::Terminal: return terminals;
        case EntType::VehiclePark: return vparks;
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
    // Two kinds of gate: a gate on the ground floor is a ground gate (bus or walk), a jetway gate
    // belongs upstairs. Old files had walk-out gates downstairs: they become ground gates.
    for (auto& t : terminals) {
        if (t.floors.empty()) continue;
        float h = 0;
        for (auto& f : t.floors) h += f.height;
        t.height = h;
        for (auto& it : t.floors[0].items) if (it.type == ItemType::Gate) it.type = ItemType::BusGate;
        for (auto& f : t.floors) for (auto& it : f.items) it.use = 0;
    }
    for (auto& s : stands) {
        s.apronId = apronAt(s.pos);
        const PolyArea* gt = nullptr;
        int gf = 0;
        const TermItem* g = findGate(s.gateId, &gt, &gf);
        bool near = standGap(s) <= kJetwayMaxGap + 0.01f;
        if (!g) {                                     // its gate was removed
            if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar;
            s.gateId = -1;
        } else if (g->type == ItemType::Gate) {       // a jetway gate: a bridge or nothing
            if (gf < 1 || gf > kJetwayMaxFloor || !near) { s.gateId = -1; if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar; }
            else s.boarding = Boarding::Jetway;
        } else if (s.boarding == Boarding::Jetway) s.boarding = Boarding::StairCar;
        // on foot only where the stand lies right at the terminal; otherwise the apron bus
        if (s.use == 0 && !near && (s.boarding == Boarding::Walk || s.boarding == Boarding::StairCar)) s.boarding = Boarding::Bus;
        // the second floor of a bridge: another jetway gate, on another floor of the same terminal
        // ... or of a remote / walk-out stand: a second ground gate, one domestic and one international
        if (s.gate2Id >= 0) {
            const PolyArea* t2 = nullptr;
            int f2 = 0;
            const TermItem* g2 = findGate(s.gate2Id, &t2, &f2);
            const TermItem* g1 = findGate(s.gateId, &gt, &gf);
            bool jet = s.boarding == Boarding::Jetway && g2 && g2->type == ItemType::Gate && t2 == gt && f2 != gf && f2 >= 1 && f2 <= kJetwayMaxFloor;
            bool ground = s.boarding != Boarding::Jetway && g2 && g2->type == ItemType::BusGate && (!g1 || g1->type == ItemType::BusGate);
            if (!g1 && ground) { s.gateId = s.gate2Id; s.gate2Id = -1; }   // the first gate went: the second one is its gate now
            else if ((!jet && !ground) || s.gate2Id == s.gateId) s.gate2Id = -1;
            else if (ground) s.bridgeUse = BU_DOM_INTL;
        }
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
    for (auto t : {EntType::Taxiway, EntType::Apron, EntType::Terminal, EntType::FreeZone, EntType::VehiclePark})
        for (auto& a : polys(t)) for (auto& p : a.pts) add(p);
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
    f << "AIRPORTCAD 1\n";
    f << "NAME " << san(name) << "\n";
    f << "NEXTID " << nextId << "\n";
    for (auto& r : runways)
        f << "RUNWAY " << r.id << ' ' << r.a.x << ' ' << r.a.y << ' ' << r.b.x << ' ' << r.b.y << ' ' << r.width << "\n";
    auto wp = [&](const char* tag, const std::vector<PolyArea>& v) {
        for (auto& p : v) {
            f << tag << ' ' << p.id << ' ' << san(p.name) << ' ' << p.height << ' ' << p.pts.size();
            for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
            f << "\n";
        }
    };
    wp("TAXIWAY", taxiways);
    wp("APRON", aprons);
    wp("TERMINAL", terminals);
    wp("FREEZONE", freezones);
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
            for (auto& z : fl.zones) {
                f << "TZONE " << t.id << ' ' << fi << ' ' << z.id << ' ' << (int)z.type << ' ' << z.pts.size();
                for (auto& q : z.pts) f << ' ' << q.x << ' ' << q.y;
                f << "\n";
            }
            for (auto& w : fl.walls) {
                f << "TWALL " << t.id << ' ' << fi << ' ' << w.id << ' ' << w.pts.size();
                for (auto& q : w.pts) f << ' ' << q.x << ' ' << q.y;
                f << ' ' << w.kind << "\n";
            }
            for (auto& it : fl.items)
                f << "TITEM " << t.id << ' ' << fi << ' ' << it.id << ' ' << (int)it.type << ' ' << san(it.name) << ' '
                  << it.pos.x << ' ' << it.pos.y << ' ' << deg(it.rot) << ' ' << it.staff << ' ' << it.airline << "\n";
        }
    }
    for (auto& s : stands)
        f << "STAND " << s.id << ' ' << san(s.name) << ' ' << s.pos.x << ' ' << s.pos.y << ' ' << s.width << ' '
          << s.length << ' ' << deg(s.rot) << ' ' << s.code << ' ' << (int)s.boarding << ' ' << s.gateId << ' ' << s.use << ' ' << s.gate2Id << ' '
          << s.bridgeUse << "\n";
    for (auto& p : paths) {
        f << "TAXIPATH " << p.id << ' ' << san(p.name) << ' ' << p.width << ' '
          << (int)p.start.type << ' ' << p.start.ref << ' ' << p.start.seg << ' ' << p.start.t << ' '
          << (int)p.end.type << ' ' << p.end.ref << ' ' << p.end.seg << ' ' << p.end.t << ' ' << p.pts.size();
        for (auto& q : p.pts) f << ' ' << q.x << ' ' << q.y;
        f << ' ' << p.dir << "\n";
    }
    return (bool)f;
}

bool Airport::load(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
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
        } else if (tag == "TAXIWAY" || tag == "APRON" || tag == "TERMINAL" || tag == "FREEZONE") {
            PolyArea p;
            size_t n = 0;
            if (!(in >> p.id >> p.name >> p.height >> n) || n > 100000) continue;
            p.pts.resize(n);
            bool ok = true;
            for (auto& q : p.pts) if (!(in >> q.x >> q.y)) ok = false;
            if (!ok || n < 3) continue;
            EntType t = tag == "TAXIWAY" ? EntType::Taxiway : tag == "APRON" ? EntType::Apron
                      : tag == "TERMINAL" ? EntType::Terminal : EntType::FreeZone;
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
    for (auto t : {EntType::Taxiway, EntType::Apron, EntType::Terminal, EntType::FreeZone, EntType::VehiclePark})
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
        standSizeForCode('C', s.width, s.length);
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
        standSizeForCode('C', s.width, s.length);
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
        standSizeForCode('C', s.width, s.length);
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
        standSizeForCode('B', s.width, s.length);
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
    {"BAGGAGE SORTING", "SORT", 20, 12, IC_BAGGAGE, 'r', 120, 125, 135},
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

void TermItem::corners(Vec2 out[4]) const {
    float w, d;
    itemSize(type, w, d);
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
    char best = 'A';
    for (char c = 'A'; c <= 'F'; c++) {
        float w, l;
        standSizeForCode(c, w, l);
        if (w <= width + 0.01f) best = c;   // the code letter goes by wingspan, so by the width
    }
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

bool nearestWall(const PolyArea& term, Vec2 p, Vec2& onWall, Vec2& outward) {
    size_t n = term.pts.size();
    if (n < 3) return false;
    bool ccw = polyArea(term.pts) > 0;
    float best = 1e18f;
    for (size_t i = 0; i < n; i++) {
        Vec2 a = term.pts[i], b = term.pts[(i + 1) % n];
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
    for (auto& p : z.pts) if (!insideOrOn(p, term.pts)) return "OUTSIDE TERMINAL";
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

std::string itemProblem(const PolyArea& term, const Floor& f, const TermItem& it) {
    // doors and gates are part of the outer wall; their zone is the one just inside it
    Vec2 probe = it.pos;
    if (itemOnWall(it.type)) {
        Vec2 q, o;
        if (!nearestWall(term, it.pos, q, o) || dist(q, it.pos) > 1.0f) return "MUST BE IN THE OUTER WALL";
        probe = q - o * 2.0f;
    } else if (!insideOrOn(it.pos, term.pts)) return "OUTSIDE TERMINAL";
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
            if (edgeDist(it.pos, term.pts) > 10.0f) return "PLACE NEAR THE OUTER WALL (APRON SIDE)";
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
        if (f < 0) continue;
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
        if (!nearestWall(t, at, q, wallOut) || dist(q, at) > 30.0f) {
            snprintf(b, sizeof b, "%s goes into the outer wall: click near the red terminal outline.", itemName(type));
            return refuse(b);
        }
        ipos = q;
        irot = std::atan2(wallOut.y, wallOut.x);
    } else if (!insideOrOn(at, t.pts)) {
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
            if (!pointInPoly(dp, t.pts)) continue;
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
    if (!g || !st || !isGate(g->type)) return "Click a gate on this floor first (jetway gate upstairs, ground gate downstairs).";
    std::string gname = g->name, sname = st->name;
    bool jet = g->type == ItemType::Gate;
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
    float gap = standTerminalGap(*st, t);
    if (jet) {
        if (fi < 1 || fi > kJetwayMaxFloor) {
            snprintf(b, sizeof b, "Gate %s is on floor %d: a jetway works from floor 1 or 2 only.", gname.c_str(), fi);
            return b;
        }
        if (gap > kJetwayMaxGap) {
            snprintf(b, sizeof b, "Stand %s is %.1f m from the terminal - a jetway reaches at most %.0f m. Link it to a GROUND GATE (apron bus) or move the stand.",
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
    } else {
        bool walk = gap <= kJetwayMaxGap;
        // a second ground gate in the other zone: domestic flights use one, international ones the other
        const PolyArea* t1 = nullptr;
        int f1 = 0;
        const TermItem* g1 = st->boarding != Boarding::Jetway && st->gate2Id < 0 ? ap.findGate(st->gateId, &t1, &f1) : nullptr;
        bool i2 = gateZone(t, fi, *g) == PaxZone::Intl;
        bool i1 = g1 && t1 && gateZone(*t1, f1, *g1) == PaxZone::Intl;
        if (g1 && g1->type == ItemType::BusGate && i1 != i2) {
            st->gate2Id = gid;
            st->bridgeUse = BU_DOM_INTL;
            snprintf(b, sizeof b, "Stand %s now has two ground gates: domestic flights board at %s, international ones at %s.",
                     sname.c_str(), i1 ? gname.c_str() : g1->name.c_str(), i1 ? g1->name.c_str() : gname.c_str());
        } else {
            st->gate2Id = -1;
            if (!walk) st->boarding = Boarding::Bus;
            else if (st->boarding == Boarding::Bus || st->boarding == Boarding::Jetway) st->boarding = Boarding::StairCar;
            st->gateId = gid;
            if (walk) snprintf(b, sizeof b, "Stand %s -> ground gate %s: the stand lies at the terminal, passengers walk out to the aircraft. A ground gate in the %s zone can be linked too.",
                               sname.c_str(), gname.c_str(), i2 ? "domestic" : "international");
            else snprintf(b, sizeof b, "Stand %s -> ground gate %s: remote stand, %.0f m from the terminal - passengers go by apron bus. Link a ground gate in the %s zone too and it serves both.",
                          sname.c_str(), gname.c_str(), gap, i2 ? "domestic" : "international");
        }
    }
    ap.resolve();
    if (changed) *changed = true;
    return b;
}

void shiftTerminalContents(PolyArea& term, Vec2 d) {
    for (auto& f : term.floors) {
        for (auto& z : f.zones) for (auto& p : z.pts) p += d;
        for (auto& w : f.walls) for (auto& p : w.pts) p += d;
        for (auto& it : f.items) it.pos += d;
    }
}

float standTerminalGap(const Stand& s, const PolyArea& term) {
    Vec2 c[4];
    s.corners(c);
    std::vector<Vec2> sq(c, c + 4);
    float best = 1e9f;
    for (auto& p : sq) {
        if (pointInPoly(p, term.pts)) return 0;
        best = std::min(best, edgeDist(p, term.pts));
    }
    for (auto& p : term.pts) {
        if (pointInPoly(p, sq)) return 0;
        best = std::min(best, edgeDist(p, sq));
    }
    return best;
}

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
    for (auto& t : terminals) if (t.pts.size() >= 3) best = std::min(best, standTerminalGap(s, t));
    return best;
}

// The zone a gate opens into (the floor just inside it).
static PaxZone gateZone(const PolyArea& t, int fi, const TermItem& g) {
    Vec2 q = g.pos, o = {std::cos(g.rot), std::sin(g.rot)};
    nearestWall(t, g.pos, q, o);
    return zoneAt(t.floors[fi], q - o * 2.0f);
}

const TermItem* Airport::gateOfStand(const Stand& s, const PolyArea** term, int* floorIdx, bool arriving, int intl) const {
    const PolyArea* t1 = nullptr;
    int f1 = 0;
    if (const TermItem* g = findGate(s.gateId, &t1, &f1)) {
        // a bridge to two floors: which gate, by what the stand's bridge is set to (BridgeUse)
        const PolyArea* t2 = nullptr;
        int f2 = 0;
        const TermItem* g2 = s.boarding == Boarding::Jetway || s.bridgeUse == BU_DOM_INTL ? findGate(s.gate2Id, &t2, &f2) : nullptr;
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
    for (auto& t : terminals) {
        if (t.floors.empty()) continue;
        for (auto& it : t.floors[0].items) {
            if (it.type != ItemType::BusGate) continue;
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

int Airport::standServes(const Stand& s) const {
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
        const TermItem* g = gateOfStand(s);
        if ((!g || g->id != gateId) && !((s.boarding == Boarding::Jetway || s.gate2Id >= 0) && (s.gateId == gateId || s.gate2Id == gateId))) continue;
        if (names) *names += (n ? " " : "") + s.name;
        n++;
    }
    return n;
}
