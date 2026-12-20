// termnav.cpp - the walking grid of a terminal: see termnav.h.
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <queue>

namespace {

const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
const unsigned short kFar = 65535;
const float kReach = 9.0f;   // a queue line serves the desks within this distance of its head

Vec2 dv(float r) { return {cosf(r), sinf(r)}; }

bool canStep(const NavFloor& f, int x, int y, int k) {
    int nx = x + DX[k], ny = y + DY[k];
    if (!f.in(nx, ny) || !f.walk(ny * f.w + nx)) return false;
    if (k >= 4) return f.walk(y * f.w + nx) && f.walk(ny * f.w + x);   // no squeezing between two corners
    return true;
}

template <class Fn> void eachNearSeg(NavFloor& f, Vec2 a, Vec2 b, float r, Fn fn) {
    int x0 = std::max(0, (int)floorf((std::min(a.x, b.x) - r - f.org.x) / kNavCell));
    int x1 = std::min(f.w - 1, (int)floorf((std::max(a.x, b.x) + r - f.org.x) / kNavCell));
    int y0 = std::max(0, (int)floorf((std::min(a.y, b.y) - r - f.org.y) / kNavCell));
    int y1 = std::min(f.h - 1, (int)floorf((std::max(a.y, b.y) + r - f.org.y) / kNavCell));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int c = y * f.w + x;
            if (distPointSeg(f.centre(c), a, b) <= r) fn(c);
        }
}

// Every cell whose centre lies in the rectangle: centre c, forward fw, half sizes hu (along fw) and hv.
template <class Fn> void eachInRect(NavFloor& f, Vec2 c, Vec2 fw, float hu, float hv, Fn fn) {
    Vec2 sd = perp(fw);
    float R = sqrtf(hu * hu + hv * hv);
    int x0 = std::max(0, (int)floorf((c.x - R - f.org.x) / kNavCell)), x1 = std::min(f.w - 1, (int)floorf((c.x + R - f.org.x) / kNavCell));
    int y0 = std::max(0, (int)floorf((c.y - R - f.org.y) / kNavCell)), y1 = std::min(f.h - 1, (int)floorf((c.y + R - f.org.y) / kNavCell));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int k = y * f.w + x;
            Vec2 d = f.centre(k) - c;
            if (fabsf(dot(d, fw)) <= hu && fabsf(dot(d, sd)) <= hv) fn(k);
        }
}

unsigned mix(unsigned h, float v) {
    unsigned u;
    memcpy(&u, &v, 4);
    return h ^ (u + 0x9e3779b9u + (h << 6) + (h >> 2));
}

}  // namespace

// ---------------------------------------------------------------- tables

const char* svcName(int k) {
    static const char* n[] = {"CHECK-IN", "SELF CHECK-IN", "BAG DROP", "TICKET DESK", "GATE DESK", "SECURITY", "PASSPORT", "E-GATE", "CUSTOMS"};
    return k >= 0 && k < SV_KINDS ? n[k] : "?";
}
float svcTime(int k) {
    static const float t[] = {28, 34, 18, 60, 5, 9, 12, 6, 2};
    return k >= 0 && k < SV_KINDS ? t[k] : 10.0f;
}
float svcExtra(int k) {
    static const float t[] = {50, 30, 20, 60, 18, 35, 40, 15, 30};
    return k >= 0 && k < SV_KINDS ? t[k] : 20.0f;
}
bool svcPortal(int k) { return k >= SV_SECURITY; }

void seatSpots(const TermItem& it, std::vector<Vec2>& pos, std::vector<float>& rot) {
    float w, d;
    itemSize(it, w, d);
    if (it.type == ItemType::Table) {
        for (int q = 0; q < 4; q++) {
            float a = q * kPi * 0.5f;
            pos.push_back(it.at(cosf(a) * 0.85f, sinf(a) * 0.85f));
            rot.push_back(it.rot + a + kPi);
        }
        return;
    }
    if (itemShape(it.type) != 's') return;
    int rows = std::max(1, (int)(d / 2.0f));
    float pitch = d / rows;
    int ns = std::max(1, (int)(w / 0.6f));
    bool dbl = pitch >= 1.5f;
    for (int r = 0; r < rows; r++) {
        float u0 = -d * 0.5f + (r + 0.5f) * pitch;
        for (int q = 0; q < ns; q++) {
            float v = -w * 0.5f + (q + 0.5f) * w / ns;
            for (int side = 0; side < (dbl ? 2 : 1); side++) {
                float sg = side == 0 ? 1.0f : -1.0f;
                pos.push_back(it.at(dbl ? u0 + sg * 0.36f : u0 + 0.05f, v));
                rot.push_back(it.rot + (sg > 0 ? 0.0f : kPi));
            }
        }
    }
}

Vec2 NavQueue::at(float s) const {
    if (pts.empty()) return {0, 0};
    if (pts.size() == 1 || s <= 0) return pts[0];
    float L = cum.back();
    if (s >= L) {   // longer than the line was drawn: on along the rows behind it
        s -= L;
        if (over.size() < 2 || s <= 0) return pts.back();
        if (s >= overCum.back()) return over.back();
        size_t i = 1;
        while (i + 1 < over.size() && overCum[i] < s) i++;
        float seg = overCum[i] - overCum[i - 1];
        return lerp(over[i - 1], over[i], seg > 1e-4f ? (s - overCum[i - 1]) / seg : 0.0f);
    }
    size_t i = 1;
    while (i + 1 < pts.size() && cum[i] < s) i++;
    float seg = cum[i] - cum[i - 1];
    return lerp(pts[i - 1], pts[i], seg > 1e-4f ? (s - cum[i - 1]) / seg : 0.0f);
}

int NavFloor::cellAt(Vec2 p) const {
    int x = (int)floorf((p.x - org.x) / kNavCell), y = (int)floorf((p.y - org.y) / kNavCell);
    return in(x, y) ? y * w + x : -1;
}

// ---------------------------------------------------------------- building

void TermNav::build(const PolyArea& t) {
    floors.clear(); services.clear(); queues.clear(); links.clear(); portals.clear(); seats.clear();
    gates.clear(); doors.clear(); belts.clear(); conns.clear(); rooms.clear(); issues.clear();
    fields.clear(); fieldIx.clear(); pp.clear(); stamp.clear(); gCost.clear(); parent.clear();
    secLeaks = 0;
    termId = t.id;
    version++;
    if (t.pts.size() < 3 || t.floors.empty()) return;
    int n = (int)t.floors.size();
    floors.resize(n);
    float base = 0;
    for (int fi = 0; fi < n; fi++) {
        floors[fi].base = base;
        floors[fi].title = floorTitle(t, fi);
        base += t.floors[fi].height;
        raster(t, fi);
    }
    for (int fi = 0; fi < n; fi++) addServices(t, fi);
    for (int fi = 0; fi < n; fi++) buildQueues(t, fi);
    int rb = 0;
    for (int fi = 0; fi < n; fi++) {
        label(fi);
        floors[fi].regBase = rb;
        rb += floors[fi].regions;
    }
    // what each region is: its floor, and the passenger zones it covers (a sliver along a zone border does not count)
    regFloor.assign(rb, 0);
    regZones.assign(rb, 0);
    {
        struct Cnt { int z[3] = {0, 0, 0}; };
        std::vector<Cnt> cnt(rb);
        for (int fi = 0; fi < n; fi++) {
            const NavFloor& fl = floors[fi];
            for (size_t c = 0; c < fl.region.size(); c++) {
                if (fl.region[c] < 0) continue;
                int r = fl.regBase + fl.region[c];
                regFloor[r] = fi;
                cnt[r].z[std::min(2, (int)fl.zone[c])]++;
            }
        }
        for (int r = 0; r < rb; r++) {
            int top = 0;
            for (int z = 1; z < 3; z++) if (cnt[r].z[z] > cnt[r].z[top]) top = z;
            for (int z = 0; z < 3; z++)
                if (z == top || cnt[r].z[z] >= 6) regZones[r] |= (unsigned char)(1 << z);
        }
    }
    for (auto& s : services) s.exit = freeNear(s.floor, s.exit, 4);
    for (auto& q : queues) q.join = freeNear(q.floor, q.join, 4);
    for (int fi = 0; fi < n; fi++) growQueues(fi);
    for (int fi = 0; fi < n; fi++) buildRooms(t, fi);
    buildPortals();
    stamp.resize(n); gCost.resize(n); parent.resize(n);
    check(t);
}

void TermNav::raster(const PolyArea& t, int fi) {
    NavFloor& fl = floors[fi];
    const Floor& F = t.floors[fi];
    const std::vector<Vec2>& op = floorPts(t, fi);   // the outline of this floor
    Vec2 mn = op[0], mx = mn;
    for (auto& p : op) { mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); }
    fl.org = {floorf(mn.x) - 2, floorf(mn.y) - 2};
    fl.w = (int)ceilf((mx.x - fl.org.x) / kNavCell) + 2;
    fl.h = (int)ceilf((mx.y - fl.org.y) / kNavCell) + 2;
    int N = fl.w * fl.h;
    fl.flag.assign(N, NF_WALL);
    fl.zone.assign(N, 0);
    fl.region.assign(N, -1);
    fl.room.assign(N, -1);
    // the inside of the outline, row by row
    std::vector<float> xs;
    size_t np = op.size();
    for (int j = 0; j < fl.h; j++) {
        float yc = fl.org.y + (j + 0.5f) * kNavCell;
        xs.clear();
        for (size_t i = 0; i < np; i++) {
            Vec2 a = op[i], b = op[(i + 1) % np];
            if ((a.y > yc) != (b.y > yc)) xs.push_back(a.x + (yc - a.y) * (b.x - a.x) / (b.y - a.y));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            int i0 = std::max(0, (int)ceilf((xs[k] - fl.org.x) / kNavCell - 0.5f));
            int i1 = std::min(fl.w - 1, (int)floorf((xs[k + 1] - fl.org.x) / kNavCell - 0.5f));
            for (int i = i0; i <= i1; i++) fl.flag[j * fl.w + i] = 0;
        }
    }
    std::vector<unsigned char> inside(N);
    for (int c = 0; c < N; c++) inside[c] = fl.flag[c] == 0;
    // the outer wall, with the doors and gates that stand in it
    for (size_t i = 0; i < np; i++)
        eachNearSeg(fl, op[i], op[(i + 1) % np], 0.6f, [&](int c) { fl.flag[c] |= NF_WALL; });
    for (auto& it : F.items) {
        if (!itemOnWall(it.type)) continue;
        Vec2 q, o;
        if (!nearestWall(t, it.pos, q, o, fi)) continue;
        float w, d;
        itemSize(it, w, d);
        float ow = it.type == ItemType::Entrance ? w - 2.0f : it.type == ItemType::BusGate ? w * 0.7f : 2.4f;
        eachInRect(fl, q - o * 0.9f, o, 1.5f, ow * 0.5f, [&](int c) { if (inside[c]) fl.flag[c] &= ~NF_WALL; });
    }
    std::vector<unsigned char> outer = fl.flag;
    // interior walls and conveyors
    for (auto& w : F.walls)
        for (size_t i = 0; i + 1 < w.pts.size(); i++) {
            if (w.kind == WK_WALL) eachNearSeg(fl, w.pts[i], w.pts[i + 1], 0.6f, [&](int c) { fl.flag[c] |= NF_WALL; });
            else if (w.kind == WK_CONVEYOR) eachNearSeg(fl, w.pts[i], w.pts[i + 1], 0.8f, [&](int c) { fl.flag[c] |= NF_SOLID; });
        }
    // doors and checkpoints open the wall they stand in; a checkpoint is passed only through its lane
    for (auto& it : F.items) {
        if (!itemOpening(it.type)) continue;
        float w, d;
        itemSize(it, w, d);
        bool door = it.type == ItemType::Door;
        eachInRect(fl, it.pos, dv(it.rot), std::max(d * 0.5f, 0.6f) + 0.75f, w * 0.5f - 0.05f, [&](int c) {
            if (outer[c] & NF_WALL) return;
            fl.flag[c] &= ~NF_WALL;
            fl.flag[c] |= NF_DOOR;
            if (!door) fl.flag[c] |= NF_SOLID;
        });
    }
    // furniture
    for (auto& it : F.items) {
        if (itemOnWall(it.type) || itemOpening(it.type) || it.type == ItemType::KidsArea) continue;
        float w, d;
        itemSize(it, w, d);
        eachInRect(fl, it.pos, dv(it.rot), d * 0.5f + 0.1f, w * 0.5f + 0.1f, [&](int c) { fl.flag[c] |= NF_SOLID; });
    }
    for (int c = 0; c < N; c++)
        if (inside[c]) fl.zone[c] = (unsigned char)zoneAt(F, fl.centre(c));
}

void TermNav::addServices(const PolyArea& t, int fi) {
    const Floor& F = t.floors[fi];
    // gates, doors to the kerb, belts, seats and the ways between floors
    for (auto& it : F.items) {
        float w, d;
        itemSize(it, w, d);
        if (itemOnWall(it.type)) {
            Vec2 q = it.pos, o = dv(it.rot);
            nearestWall(t, it.pos, q, o, fi);
            if (it.type == ItemType::Entrance) {
                NavDoor e;
                e.item = it.id; e.floor = fi; e.pos = q; e.out = o;
                e.inside = freeNear(fi, q - o * 1.8f, 4);
                e.kerb = q + o * 14.0f;
                doors.push_back(e);
            } else {
                NavGate g;
                g.item = it.id; g.floor = fi; g.bus = it.type == ItemType::BusGate; g.arrOnly = it.use == 1; g.pos = q; g.out = o; g.name = it.name;
                g.inside = freeNear(fi, q - o * 1.8f, 4);
                g.lounge = freeNear(fi, q - o * 7.0f, 6);
                g.zone = zoneAt(F, q - o * 2.0f);
                gates.push_back(g);
            }
            continue;
        }
        if (it.type == ItemType::Baggage) {
            NavBelt b;
            b.item = it.id; b.floor = fi; b.pos = it.pos; b.rot = it.rot;
            for (float sg : {1.0f, -1.0f})
                for (float v = -w * 0.5f + 1.2f; v <= w * 0.5f - 1.19f; v += 0.85f) {
                    b.slots.push_back(it.at(sg * (d * 0.5f + 0.75f), v));
                    b.slotRot.push_back(it.rot + (sg > 0 ? kPi : 0.0f));
                }
            belts.push_back(b);
        }
        {
            std::vector<Vec2> sp;
            std::vector<float> sr;
            seatSpots(it, sp, sr);
            for (size_t k = 0; k < sp.size(); k++) seats.push_back({fi, sp[k], sr[k], it.id});
        }
        if (isFloorLink(it.type) && fi + 1 < (int)t.floors.size()) {
            // the end on the floor above (the same rule as the editor's: airport.h, floor links)
            if (floorLinkPartner(t, fi, it, fi + 1) >= 0) {
                NavLink L;
                L.item = it.id;
                L.name = it.name;
                L.floorA = fi; L.floorB = fi + 1;
                if (it.type == ItemType::Elevator) {
                    L.kind = 1;
                    L.a = freeNear(fi, it.at(d * 0.5f + 0.9f, 0), 4);
                    L.b = freeNear(fi + 1, it.at(d * 0.5f + 0.9f, 0), 4);
                    L.time = 18;
                } else {
                    L.a = freeNear(fi, it.at(-d * 0.5f - 0.9f, 0), 4);
                    L.b = freeNear(fi + 1, it.at(d * 0.5f + 0.9f, 0), 4);
                    float rise = t.floors[fi].height;
                    L.time = sqrtf((d + 1.8f) * (d + 1.8f) + rise * rise) / (it.type == ItemType::Escalator ? 0.9f : 0.75f);
                }
                links.push_back(L);
            }
        }
        if (it.type == ItemType::ExitDoor) {
            NavLink L;
            L.item = it.id; L.kind = 2; L.floorA = L.floorB = fi; L.oneWay = true; L.time = 3;
            L.name = it.name;
            L.a = freeNear(fi, it.at(-1.9f, 0), 4);
            L.b = freeNear(fi, it.at(1.9f, 0), 4);
            links.push_back(L);
        }
        if (it.type == ItemType::MovingWalk) {
            // a belt is stepped on at one end and off at the other: one way each. Two belts: the one
            // going the way it faces on its right-hand side, the other one back.
            int belts = it.staff == 2 ? 2 : 1;
            for (int k = 0; k < belts; k++) {
                float sg = k == 0 ? 1.0f : -1.0f, v = belts == 1 ? 0.0f : -0.75f * sg;
                NavLink L;
                L.item = it.id; L.kind = 3; L.floorA = L.floorB = fi; L.oneWay = true;
                L.name = it.name;
                L.a = freeNear(fi, it.at(-sg * (d * 0.5f + 0.9f), v), 4);
                L.b = freeNear(fi, it.at(sg * (d * 0.5f + 0.9f), v), 4);
                // seconds for someone who walks 1.3 m/s, walking on: the passengers' own pace scales it
                L.time = (d + 1.8f) / (1.3f + kWalkwaySpeed);
                links.push_back(L);
            }
        }
        if (it.type == ItemType::Connector) {   // stepped into from the side it faces
            NavConn c;
            c.item = it.id; c.floor = fi; c.pos = it.pos; c.name = it.name;
            c.at = freeNear(fi, it.at(d * 0.5f + 1.2f, 0), 4);
            c.zone = zoneAt(F, c.at);
            conns.push_back(c);
        }
    }
    // the places where one passenger at a time is served
    auto nearGate = [&](Vec2 p) -> const NavGate* {
        const NavGate* best = nullptr;
        float bd = 25.0f;
        for (auto& g : gates) if (g.floor == fi && dist(g.pos, p) < bd) { bd = dist(g.pos, p); best = &g; }
        return best;
    };
    for (auto& it : F.items) {
        float w, d;
        itemSize(it, w, d);
        Vec2 f = dv(it.rot);
        NavService s;
        s.item = it.id; s.floor = fi; s.face = it.rot + kPi; s.back = f;
        auto desk = [&](int kind, float v, float exitV, bool staffed) {
            s.kind = kind;
            s.entry = s.stand = it.at(d * 0.5f + 0.5f, v);
            s.exit = it.at(d * 0.5f + 1.5f, exitV);
            s.nstaff = staffed ? 1 : 0;
            s.staff[0] = it.at(-d * 0.2f, v);
            s.staffRot[0] = it.rot;
            s.staffRole = NS_AGENT;
            services.push_back(s);
        };
        // it stands across the outer wall: people would have to wait outside. Nobody is served there
        // (the editor says so: itemProblem).
        if (!itemOnWall(it.type) && itemSticksOut(t, fi, it)) continue;
        switch (it.type) {
            case ItemType::CheckIn:
                s.airline = it.airline;
                s.kind = SV_CHECKIN;
                s.entry = s.stand = it.at(d * 0.5f + 0.5f, -0.2f);
                s.exit = it.at(d * 0.5f + 1.5f, 1.4f);
                s.nstaff = 1;
                s.staff[0] = it.at(-0.15f, -0.2f);
                s.staffRot[0] = it.rot;
                services.push_back(s);
                break;
            case ItemType::Kiosk:
                desk(SV_KIOSK, -0.75f, -0.75f, false);
                desk(SV_KIOSK, 0.75f, 0.75f, false);
                break;
            case ItemType::BagDrop: desk(SV_BAGDROP, 0, 0.9f, false); break;
            case ItemType::TicketDesk: {
                int na = std::max(1, (int)(w / 3.0f));
                for (int i = 0; i < na; i++) { float v = -w * 0.5f + (i + 0.5f) * w / na; desk(SV_TICKET, v, v, true); }
                break;
            }
            case ItemType::GateDesk: {
                const NavGate* g = nearGate(it.pos);
                int na = it.staff == 2 ? 2 : 1;
                for (int i = 0; i < na; i++) {
                    float v = na == 1 ? 0.0f : (i == 0 ? -1.0f : 1.0f);
                    s.gate = g ? g->item : -1;
                    desk(SV_GATEDESK, v, v, true);
                    if (g) services.back().exit = g->inside;
                }
                break;
            }
            case ItemType::Security:
                s.kind = SV_SECURITY; s.portal = true; s.face = it.rot; s.back = f * -1.0f;
                s.entry = it.at(-d * 0.5f - 0.6f, 0.9f);
                s.stand = it.at(-1.0f, 0.9f);
                s.via[0] = it.at(1.6f, 0.9f); s.nvia = 1;
                s.exit = it.at(d * 0.5f + 0.9f, 0.9f);
                s.aside = it.at(d * 0.5f - 0.9f, 1.95f);
                s.nstaff = 2; s.staffRole = NS_SECURITY;
                s.staff[0] = it.at(0.3f, 1.9f); s.staffRot[0] = it.rot - kPi * 0.5f;
                s.staff[1] = it.at(0.2f, -2.05f); s.staffRot[1] = it.rot + kPi * 0.5f;
                services.push_back(s);
                break;
            case ItemType::Passport:
            case ItemType::Customs:
                s.kind = it.type == ItemType::Passport ? SV_PASSPORT : SV_CUSTOMS;
                s.portal = true; s.face = it.rot - kPi * 0.5f; s.back = f * -1.0f;
                s.entry = it.at(-d * 0.5f - 0.6f, 1.0f);
                s.stand = it.at(0, 1.0f);
                s.exit = it.at(d * 0.5f + 0.9f, 1.0f);
                s.aside = it.at(d * 0.5f - 0.5f, 0.2f);
                s.nstaff = 1; s.staffRole = NS_POLICE;
                s.staff[0] = it.at(0, -0.75f); s.staffRot[0] = it.rot + kPi * 0.5f;
                services.push_back(s);
                break;
            case ItemType::EGate:
                for (float v : {-1.0f, 0.0f, 1.0f}) {
                    s.kind = SV_EGATE; s.portal = true; s.face = it.rot; s.back = f * -1.0f;
                    s.entry = it.at(-d * 0.5f - 0.6f, v);
                    s.stand = it.at(-0.2f, v);
                    s.exit = it.at(d * 0.5f + 0.9f, v);
                    s.nstaff = 0;
                    services.push_back(s);
                }
                break;
            default: break;
        }
    }
    // a gate without a desk: the boarding passes are scanned at the door
    for (auto& g : gates) {
        if (g.floor != fi) continue;
        bool has = false;
        for (auto& s : services) if (s.floor == fi && s.kind == SV_GATEDESK && s.gate == g.item) has = true;
        if (has) continue;
        NavService s;
        s.item = g.item; s.floor = fi; s.kind = SV_GATEDESK; s.gate = g.item;
        s.entry = s.stand = g.pos - g.out * 3.2f;
        s.exit = g.inside;
        s.face = atan2f(g.out.y, g.out.x);
        s.back = g.out * -1.0f;
        services.push_back(s);
    }
}

void TermNav::buildQueues(const PolyArea& t, int fi) {
    const Floor& F = t.floors[fi];
    NavFloor& fl = floors[fi];
    struct UQ { const TermWall* w; int kind; int queue; };
    std::vector<UQ> uq;
    for (auto& w : F.walls) {
        if (w.kind != WK_QUEUE || w.pts.size() < 2) continue;
        int kind = -1;
        float bd = kReach;
        for (auto& s : services)
            if (s.floor == fi && dist(s.entry, w.pts[0]) < bd) { bd = dist(s.entry, w.pts[0]); kind = s.kind; }
        // it was drawn for another kind of desk, and one of those is still there: it stays theirs
        if (w.svc >= 0 && kind != w.svc)
            for (auto& s : services)
                if (s.floor == fi && s.kind == w.svc && dist(s.entry, w.pts[0]) < kReach) { kind = w.svc; break; }
        if (kind < 0)
            issues.push_back({fi, w.pts[0], "QUEUE LINE REACHES NO DESK: ITS HEAD (THE DOT) IS NOT IN FRONT OF A DESK. DO THIS: DRAG THE HEAD WITHIN 9 M OF WHERE A DESK OR CHECKPOINT SERVES, OR SELECT IT AND CLICK SWAP HEAD AND TAIL",
                              NI_QUEUE, w.id});
        uq.push_back({&w, kind, -1});
    }
    for (size_t si = 0; si < services.size(); si++) {
        NavService& s = services[si];
        if (s.floor != fi) continue;
        int best = -1;
        float bd = kReach;
        for (size_t k = 0; k < uq.size(); k++)
            if (uq[k].kind == s.kind && dist(s.entry, uq[k].w->pts[0]) < bd) { bd = dist(s.entry, uq[k].w->pts[0]); best = (int)k; }
        if (best >= 0) {
            if (uq[best].queue < 0) {
                NavQueue q;
                q.floor = fi; q.kind = s.kind; q.wall = uq[best].w->id; q.pts = uq[best].w->pts;
                uq[best].queue = (int)queues.size();
                queues.push_back(q);
            }
            s.queue = uq[best].queue;
            queues[s.queue].services.push_back((int)si);
            continue;
        }
        // no line was drawn for it: one forms straight out from the object; all its positions share
        // it - except at a gate desk with two agents, where each agent gets a line of its own
        bool ownLine = s.kind == SV_GATEDESK;
        for (size_t k = 0; k < queues.size() && !ownLine; k++)
            if (queues[k].floor == fi && queues[k].wall < 0 && services[queues[k].services[0]].item == s.item) s.queue = (int)k;
        if (s.queue < 0) {
            NavQueue q;
            q.floor = fi; q.kind = s.kind;
            Vec2 head{0, 0};
            int n = 0;
            if (ownLine) { head = s.entry; n = 1; }
            else for (auto& o : services) if (o.floor == fi && o.item == s.item) { head += o.entry; n++; }
            head = head / (float)std::max(1, n);
            if (!s.portal) head += s.back * 0.9f;
            q.pts = {head, head + s.back * 8.0f};
            s.queue = (int)queues.size();
            queues.push_back(q);
        }
        queues[s.queue].services.push_back((int)si);
    }
    // a drawn line is fenced off with belts: nobody walks across it
    for (auto& q : queues) {
        if (q.floor != fi || q.wall < 0) continue;
        Vec2 tail = q.pts.back(), dirT = normalize(tail - q.pts[q.pts.size() - 2]);
        for (size_t i = 0; i + 1 < q.pts.size(); i++) eachNearSeg(fl, q.pts[i], q.pts[i + 1], 0.7f, [&](int c) { fl.flag[c] |= NF_LANE; });
        eachNearSeg(fl, tail, tail + dirT * 0.9f, 1.3f, [&](int c) { fl.flag[c] &= ~NF_LANE; });
    }
    for (auto& q : queues) {
        if (q.floor != fi) continue;
        if (q.wall < 0) {   // an automatic line ends before the first wall, desk or drawn line it would run into
            Vec2 head = q.pts[0], d = normalize(q.pts[1] - q.pts[0]);
            float run = 0, want = dist(q.pts[0], q.pts[1]);
            for (float u = 0.5f; u <= want + 0.01f; u += 0.5f) {
                int c = fl.cellAt(head + d * u);
                bool ok = c >= 0 && !(fl.flag[c] & (NF_WALL | NF_LANE)) && (u < 1.6f || (fl.walk(c) && !(fl.flag[c] & NF_DOOR)));
                if (!ok) break;
                run = u;
            }
            q.pts[1] = head + d * std::max(0.6f, run);
        }
        q.cum.assign(q.pts.size(), 0);
        for (size_t i = 1; i < q.pts.size(); i++) q.cum[i] = q.cum[i - 1] + dist(q.pts[i - 1], q.pts[i]);
        Vec2 tail = q.pts.back(), dirT = normalize(tail - q.pts[q.pts.size() - 2]);
        q.join = tail + dirT * 0.9f;
    }
}

// People who find no room in a line as it was drawn stand behind it: straight on as far as the floor
// goes, then in rows back and forth beside that. Every line gets its way worked out here, row by row
// in turn, so that the lines of neighbouring lanes do not run into one another.
void TermNav::growQueues(int fi) {
    NavFloor& fl = floors[fi];
    const float kStep = 0.5f, kRow = 1.3f, kMax = 220.0f;   // a row every 1.3 m; 220 m = 275 people
    int N = fl.w * fl.h;
    std::vector<int> used(N, -1);        // the line (and its row) that has the cell: queue * 1000 + row
    std::vector<char> keep(N, 0);        // what is kept free by the rows that come back: desks, doors, gates, stairs
    auto keepFree = [&](Vec2 p, float r) { eachNearSeg(fl, p, p, r, [&](int c) { keep[c] = 1; }); };
    for (auto& s : services) if (s.floor == fi) { keepFree(s.stand, 2.5f); keepFree(s.exit, 2.0f); }
    for (auto& g : gates) if (g.floor == fi) keepFree(g.inside, 3.0f);
    for (auto& d : doors) if (d.floor == fi) keepFree(d.inside, 3.0f);
    for (auto& L : links) { if (L.floorA == fi) keepFree(L.a, 2.0f); if (L.floorB == fi) keepFree(L.b, 2.0f); }
    struct Grow { int q, reg, row = 0; Vec2 p, d; float side = 0, len = 0; bool done = false, shortRow = false; };
    std::vector<Grow> gs;
    for (size_t qi = 0; qi < queues.size(); qi++) {
        NavQueue& q = queues[qi];
        if (q.floor != fi || q.pts.size() < 2) continue;
        for (size_t i = 0; i + 1 < q.pts.size(); i++)
            eachNearSeg(fl, q.pts[i], q.pts[i + 1], 0.5f, [&](int c) { if (used[c] < 0) used[c] = (int)qi * 1000; });
        Grow g;
        g.q = (int)qi;
        g.reg = regionAt(fi, q.join);
        g.p = q.pts.back();
        g.d = normalize(q.pts.back() - q.pts[q.pts.size() - 2]);
        q.over = {g.p};
        if (g.reg < 0) g.done = true;
        else if (regionAt(fi, g.p) != g.reg) {   // (the tail itself stands in something: on from where they join)
            q.over.push_back(q.join);
            g.len = dist(g.p, q.join);
            g.p = q.join;
        }
        gs.push_back(g);
    }
    auto clear = [&](const Grow& g, Vec2 p, bool back) {
        int c = fl.cellAt(p);
        if (c < 0 || fl.region[c] < 0 || fl.regBase + fl.region[c] != g.reg || (fl.flag[c] & NF_DOOR)) return false;
        if (back && keep[c]) return false;
        if (used[c] < 0) return true;
        return used[c] / 1000 == g.q && used[c] % 1000 >= g.row - 1;   // its own last row, at the turn
    };
    auto take = [&](const Grow& g, Vec2 p) { int c = fl.cellAt(p); if (c >= 0 && used[c] < 0) used[c] = g.q * 1000 + std::min(999, g.row); };
    for (bool any = true; any;) {
        any = false;
        for (auto& g : gs) {
            if (g.done) continue;
            any = true;
            NavQueue& q = queues[g.q];
            // one row
            Vec2 from = g.p;
            float run = 0;
            while (g.len + run < kMax && clear(g, from + g.d * (run + kStep), g.row > 0)) { run += kStep; take(g, from + g.d * run); }
            if (run > 0) { g.p = from + g.d * run; q.over.push_back(g.p); g.len += run; }
            bool isShort = run < 2.0f;
            if (g.len >= kMax || (isShort && g.shortRow)) { g.done = true; continue; }
            g.shortRow = isShort;
            // ... and the turn into the next one, to the side with more room (then always the same side)
            Vec2 sd = perp(g.d);
            auto roomTo = [&](float sg) { float u = 0; while (u < 12 && clear(g, g.p + sd * (sg * (u + kStep)), true)) u += kStep; return u; };
            // (the direction turns round with every row, so the same side of the hall is the other sign)
            float sg = g.side;
            if (sg == 0) { float l = roomTo(1), r = roomTo(-1); sg = l >= r ? 1.0f : -1.0f; }
            g.row++;
            if (roomTo(sg) + 0.01f < kRow) { g.done = true; continue; }
            g.p = g.p + sd * (sg * kRow);
            take(g, g.p);
            q.over.push_back(g.p);
            g.len += kRow;
            g.d = g.d * -1.0f;
            g.side = -sg;
        }
    }
    for (auto& g : gs) {
        NavQueue& q = queues[g.q];
        q.overCum.assign(q.over.size(), 0);
        for (size_t i = 1; i < q.over.size(); i++) q.overCum[i] = q.overCum[i - 1] + dist(q.over[i - 1], q.over[i]);
    }
}

void TermNav::label(int fi) {
    NavFloor& fl = floors[fi];
    int N = fl.w * fl.h;
    fl.regions = 0;
    std::vector<int> stack;
    for (int c0 = 0; c0 < N; c0++) {
        if (!fl.walk(c0) || fl.region[c0] >= 0) continue;
        short id = (short)fl.regions++;
        fl.region[c0] = id;
        stack.push_back(c0);
        while (!stack.empty()) {
            int c = stack.back();
            stack.pop_back();
            int x = c % fl.w, y = c / fl.w;
            for (int k = 0; k < 8; k++) {
                if (!canStep(fl, x, y, k)) continue;
                int nc = (y + DY[k]) * fl.w + x + DX[k];
                if (fl.region[nc] >= 0) continue;
                fl.region[nc] = id;
                stack.push_back(nc);
            }
        }
    }
}

void TermNav::furniture(int ri, std::vector<NavThing>& out) const {
    out.clear();
    if (ri < 0 || ri >= (int)rooms.size()) return;
    const NavRoom& r = rooms[ri];
    if (!r.closed || r.cells.empty()) return;
    const NavFloor& fl = floors[r.floor];
    auto inRoom = [&](int x, int y) { return fl.in(x, y) && fl.room[y * fl.w + x] == (short)ri; };
    int x0 = 1 << 30, y0 = 1 << 30;
    for (int c : r.cells) { x0 = std::min(x0, c % fl.w); y0 = std::min(y0, c / fl.w); }
    float farD = -1;
    size_t far = 0;
    for (int c : r.cells) {
        int x = c % fl.w, y = c / fl.w;
        if ((x - x0) % 3 != 1 || (y - y0) % 3 != 1) continue;
        bool clear = true;
        for (int dy = -1; dy <= 1 && clear; dy++)
            for (int dx = -1; dx <= 1; dx++) if (!inRoom(x + dx, y + dy)) { clear = false; break; }
        Vec2 m = fl.centre(c);
        if (!clear || dist(m, r.door) < 3.0f) continue;
        int kind = 3;
        switch (r.type) {
            case TZoneType::Cafe: case TZoneType::Restaurant: case TZoneType::Lounge: case TZoneType::StaffRoom: kind = 0; break;
            case TZoneType::Shop: case TZoneType::DutyFree: kind = 1; break;
            case TZoneType::WC: kind = 2; break;
            case TZoneType::Storage: kind = 4; break;
            default: break;
        }
        unsigned h = (unsigned)(r.zone * 131 + c);
        h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
        if (dist(m, r.door) > farD) { farD = dist(m, r.door); far = out.size(); }
        out.push_back({m, kind, h});
    }
    // shops, cafes and the like get a counter with someone behind it, at the back of the room
    if (roomRent(r.type) > 0 && !out.empty()) out[far].kind = 5;
}

void TermNav::buildRooms(const PolyArea& t, int fi) {
    const Floor& F = t.floors[fi];
    NavFloor& fl = floors[fi];
    int inside = 0;
    for (auto v : fl.flag) if (!(v & NF_WALL)) inside++;
    int cap = std::min(5000, (int)(inside * 0.6f));
    for (auto& z : F.zones) {
        if (!isRoom(z.type) || z.pts.empty()) continue;
        NavRoom r;
        r.zone = z.id; r.floor = fi; r.type = z.type; r.seed = r.centre = z.pts[0];
        int idx = (int)rooms.size();
        int c0 = fl.cellAt(r.seed);
        if (c0 < 0 || (fl.flag[c0] & (NF_WALL | NF_DOOR))) r.problem = "ITS POINT IS ON A WALL: MOVE IT INTO THE ROOM";
        else if (fl.room[c0] >= 0) r.problem = "THIS ROOM ALREADY HAS A USE";
        else {
            std::vector<int> cells = {c0}, stack = {c0};
            fl.room[c0] = (short)idx;
            bool open = false;
            while (!stack.empty() && !open) {
                int c = stack.back();
                stack.pop_back();
                int x = c % fl.w, y = c / fl.w;
                for (int k = 0; k < 4; k++) {
                    int nx = x + DX[k], ny = y + DY[k];
                    if (!fl.in(nx, ny)) continue;
                    int nc = ny * fl.w + nx;
                    if ((fl.flag[nc] & (NF_WALL | NF_DOOR)) || fl.room[nc] == idx) continue;
                    if (fl.room[nc] >= 0) continue;
                    fl.room[nc] = (short)idx;
                    cells.push_back(nc);
                    stack.push_back(nc);
                    if ((int)cells.size() > cap) { open = true; break; }
                }
            }
            for (auto& g : gates) if (g.floor == fi && fl.room[std::max(0, fl.cellAt(g.inside))] == idx) open = true;
            for (auto& e : doors) if (e.floor == fi && fl.room[std::max(0, fl.cellAt(e.inside))] == idx) open = true;
            if (open) {
                for (int c : cells) fl.room[c] = -1;
                r.problem = "NOT A CLOSED ROOM: WALLS MUST GO ALL THE WAY ROUND, WITH A DOOR IN THEM";
            } else {
                r.closed = true;
                r.cells = cells;
                r.area = (float)cells.size() * kNavCell * kNavCell;
                Vec2 c{0, 0};
                for (int k : cells) c += fl.centre(k);
                r.centre = c / (float)cells.size();
            }
        }
        rooms.push_back(r);
    }
    // the doors of each room
    for (auto& it : F.items) {
        if (it.type != ItemType::Door) continue;
        for (float sg : {1.0f, -1.0f}) {
            int c = fl.cellAt(it.at(sg * 1.6f, 0));
            if (c < 0 || fl.room[c] < 0) continue;
            NavRoom& r = rooms[fl.room[c]];
            if (r.doors++ == 0) { r.door = it.pos; r.doorRot = it.rot + (sg > 0 ? kPi : 0.0f); }
        }
    }
    for (auto& r : rooms)
        if (r.floor == fi && r.closed && r.doors == 0) r.problem = "NO DOOR: PUT A DOOR INTO ONE OF ITS WALLS";
}

void TermNav::buildPortals() {
    for (size_t qi = 0; qi < queues.size(); qi++) {
        const NavQueue& q = queues[qi];
        if (!svcPortal(q.kind) || q.services.empty()) continue;
        NavPortal p;
        p.queue = (int)qi;
        p.floorIn = p.floorOut = q.floor;
        p.in = q.join;
        p.out = services[q.services[0]].exit;
        p.cost = q.length() + svcTime(q.kind) * 1.35f + 5.0f;
        portals.push_back(p);
    }
    for (size_t li = 0; li < links.size(); li++) {
        const NavLink& L = links[li];
        NavPortal p;
        p.link = (int)li;
        p.floorIn = L.floorA; p.floorOut = L.floorB; p.in = L.a; p.out = L.b;
        p.cost = L.time * 1.35f;
        portals.push_back(p);
        if (!L.oneWay) {
            p.rev = true;
            p.floorIn = L.floorB; p.floorOut = L.floorA; p.in = L.b; p.out = L.a;
            portals.push_back(p);
        }
    }
    for (auto& p : portals) {
        p.regIn = regionAt(p.floorIn, p.in);
        p.regOut = regionAt(p.floorOut, p.out);
    }
    pp.assign(portals.size() * portals.size(), -1.0f);
}

// ---------------------------------------------------------------- checks

namespace {
const char* zoneWord(int z) { return z >= 2 ? "INTERNATIONAL" : z == 1 ? "SECURED" : "FREE"; }
int maxZone(int bits) { return bits & 4 ? 2 : bits & 2 ? 1 : 0; }
int minZone(int bits) { return bits & 1 ? 0 : bits & 2 ? 1 : 2; }
}  // namespace

void TermNav::check(const PolyArea& t) {
    // the order the problems are listed in: what joins the floors, leaks, gates, then the lines and rooms
    std::vector<NavIssue> later = std::move(issues);   // queue lines (from buildQueues)
    issues.clear();
    for (auto& r : rooms)
        if (!r.problem.empty()) later.push_back({r.floor, r.seed, std::string(roomName(r.type)) + ": " + r.problem, NI_ROOM, r.zone});
    char b[520];

    // ---- stairs, escalators and lifts that join no other floor
    orphans.clear();
    for (size_t fi = 0; fi < t.floors.size(); fi++)
        for (auto& it : t.floors[fi].items) {
            if (!floorLinkOrphan(t, (int)fi, it)) continue;
            NavOrphan o;
            o.floor = (int)fi; o.item = it.id; o.pos = it.pos; o.name = it.name; o.type = it.type; o.target = floorLinkTarget(t, (int)fi);
            orphans.push_back(o);
            std::string to = floorTitle(t, o.target);
            snprintf(b, sizeof b, "%s (%s) JOINS NO OTHER FLOOR: ITS OTHER END MUST STAND ON %s AT THE SAME SPOT (WITHIN %.0f M). "
                     "DO THIS: SELECT IT AND CLICK  ADD OTHER END ON F%d  - OR TYPE  LINKFLOORS  FOR ALL OF THEM",
                     it.name.c_str(), itemName(it.type), to.c_str(), kFloorLinkReach, o.target);
            issues.push_back({(int)fi, it.pos, b, NI_FLOORLINK, it.id});
        }

    if (doors.empty()) {
        // a satellite has no entrance: its passengers come and go by the airside connector
        if (conns.empty())
            issues.push_back({0, polyCentroid(t.pts),
                              "NO ENTRANCE DOOR: PASSENGERS CANNOT GET IN OR OUT. DO THIS: PUT AN ENTRANCE DOOR INTO THE OUTER WALL, WHERE IT OPENS INTO THE FREE ZONE"
                              " - OR, FOR A SATELLITE, AN AIRSIDE CONNECTOR HERE AND ONE IN THE MAIN TERMINAL",
                              NI_NODOOR});
        for (auto& is : later) issues.push_back(is);
        return;
    }
    // Walk in from the entrances without passing a checkpoint. If that reaches the secured zone,
    // there is a hole in the walls (or a stair that joins two kinds of zone). The same again through
    // security, for the border.
    std::multimap<long long, std::pair<long long, int>> hop;   // cell -> (cell, link; -1 = a checkpoint)
    auto key = [](int fl, int c) { return ((long long)fl << 32) | (unsigned)c; };
    auto addHop = [&](int fa, Vec2 a, int fb, Vec2 bb, int li) {
        int ca = floors[fa].cellAt(a), cb = floors[fb].cellAt(bb);
        if (ca >= 0 && cb >= 0) hop.insert({key(fa, ca), {key(fb, cb), li}});
    };
    for (size_t li = 0; li < links.size(); li++) {
        const NavLink& L = links[li];
        addHop(L.floorA, L.a, L.floorB, L.b, (int)li);
        if (!L.oneWay) addHop(L.floorB, L.b, L.floorA, L.a, (int)li);
    }
    auto zoneOf = [&](int f, Vec2 p) {
        int c = floors[f].cellAt(p);
        return c >= 0 ? (int)floors[f].zone[c] : 0;
    };
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1)
            for (auto& q : queues)
                if (q.kind == SV_SECURITY || q.kind == SV_CUSTOMS)
                    for (int si : q.services) addHop(q.floor, q.join, q.floor, services[si].exit, -1);
        std::vector<std::vector<unsigned char>> seen(floors.size());
        std::vector<std::vector<short>> via(floors.size());   // the stair or lift last taken to get there
        for (size_t f = 0; f < floors.size(); f++) { seen[f].assign(floors[f].flag.size(), 0); via[f].assign(floors[f].flag.size(), -1); }
        std::deque<long long> open;
        for (auto& e : doors) {
            int c = floors[e.floor].cellAt(e.inside);
            if (c >= 0 && floors[e.floor].walk(c) && !seen[e.floor][c]) { seen[e.floor][c] = 1; open.push_back(key(e.floor, c)); }
        }
        unsigned char bad = phase == 0 ? 1 : 2;
        bool found = false;
        while (!open.empty() && !found) {
            long long k = open.front();
            open.pop_front();
            int f = (int)(k >> 32), c = (int)(k & 0xffffffff);
            const NavFloor& fl = floors[f];
            int x = c % fl.w, y = c / fl.w;
            if (fl.zone[c] >= bad) {
                bool deep = true;   // well inside the zone, not just a cell on its border
                for (int q = 0; q < 4 && deep; q++) {
                    int nx = x + DX[q] * 2, ny = y + DY[q] * 2;
                    if (fl.in(nx, ny) && !(fl.flag[ny * fl.w + nx] & NF_WALL) && fl.zone[ny * fl.w + nx] < bad) deep = false;
                }
                if (deep) {
                    Vec2 at = fl.centre(c);
                    int atF = f;
                    std::string msg;
                    int li = via[f][c];
                    if (li >= 0 && links[li].kind != 2) {
                        const NavLink& L = links[li];
                        int za = zoneOf(L.floorA, L.a), zb = zoneOf(L.floorB, L.b);
                        if (za != zb) {   // the stair itself joins two kinds of zone
                            bool upIn = zb > za;
                            snprintf(b, sizeof b, "%s LEAK: %s JOINS THE %s ZONE OF %s TO THE %s ZONE OF %s - PEOPLE GET IN WITHOUT A CHECK. "
                                     "DO THIS: MOVE IT (BOTH ENDS MOVE TOGETHER) SO BOTH ENDS STAND IN THE SAME KIND OF ZONE, OR PUT THE %s BEFORE IT",
                                     phase == 0 ? "SECURITY" : "BORDER", L.name.c_str(), zoneWord(upIn ? za : zb), floors[upIn ? L.floorA : L.floorB].title.c_str(),
                                     zoneWord(upIn ? zb : za), floors[upIn ? L.floorB : L.floorA].title.c_str(), phase == 0 ? "SECURITY LANE" : "PASSPORT BOOTH");
                            msg = b;
                            at = upIn ? L.b : L.a;
                            atF = upIn ? L.floorB : L.floorA;
                        }
                    }
                    if (msg.empty()) {
                        snprintf(b, sizeof b, phase == 0
                                 ? "SECURITY LEAK ON %s: PEOPLE WALK INTO THE SECURED ZONE HERE WITHOUT A CHECK. DO THIS: CLOSE THE GAP WITH A WALL - A SECURITY LANE IN THE WALL IS THE ONLY WAY IN"
                                 : "BORDER LEAK ON %s: PEOPLE WALK INTO THE INTERNATIONAL ZONE HERE WITHOUT PASSPORT CONTROL. DO THIS: CLOSE THE GAP WITH A WALL - PASSPORT BOOTHS AND E-GATES IN THE WALL ARE THE ONLY WAY IN",
                                 fl.title.c_str());
                        msg = b;
                    }
                    issues.push_back({atF, at, msg, NI_LEAK});
                    secLeaks++;
                    found = true;
                    break;
                }
            }
            for (int q = 0; q < 8; q++) {
                if (!canStep(fl, x, y, q)) continue;
                int nc = (y + DY[q]) * fl.w + x + DX[q];
                if (seen[f][nc]) continue;
                seen[f][nc] = 1;
                via[f][nc] = via[f][c];
                open.push_back(key(f, nc));
            }
            auto range = hop.equal_range(k);
            for (auto it = range.first; it != range.second; ++it) {
                int nf = (int)(it->second.first >> 32), nc = (int)(it->second.first & 0xffffffff);
                if (!floors[nf].walk(nc) || seen[nf][nc]) continue;
                seen[nf][nc] = 1;
                via[nf][nc] = (short)it->second.second;
                open.push_back(it->second.first);
            }
        }
    }
    // every gate: can departing passengers get there, can arriving ones get out (past a belt)?
    // When not, the reason and what to build come from whyNot().
    std::vector<int> doorRegs, beltRegs, beltOutRegs;
    for (auto& e : doors) {
        int r = regionAt(e.floor, e.inside);
        if (r >= 0) doorRegs.push_back(r);
    }
    for (auto& bl : belts) {
        int rb = bl.slots.empty() ? -1 : regionAt(bl.floor, freeNear(bl.floor, bl.slots[0], 4));
        if (rb < 0) continue;
        beltRegs.push_back(rb);
        for (int re : doorRegs) if (reach(rb, re)) { beltOutRegs.push_back(rb); break; }
    }
    std::map<int, std::string> inWhy, outWhy, beltWhy;
    for (auto& g : gates) {
        int rg = regionAt(g.floor, g.inside);
        const char* nm = g.name.c_str();
        if (rg < 0) {
            snprintf(b, sizeof b, "GATE %s IS BLOCKED: THE FLOOR JUST INSIDE IT IS FURNITURE OR A WALL. DO THIS: MOVE WHAT STANDS IN FRONT OF THE GATE", nm);
            issues.push_back({g.floor, g.inside, b, NI_GATE_IN, g.item});
            continue;
        }
        bool in = false, out = false, belt = belts.empty();
        for (int re : doorRegs) {
            if (reach(re, rg)) in = true;
            if (reach(rg, re)) out = true;
        }
        for (int rb : beltOutRegs) if (reach(rg, rb)) belt = true;
        if (!in && !g.arrOnly) {
            if (!inWhy.count(rg)) inWhy[rg] = whyNot(doorRegs, {rg});
            const std::string& w = inWhy[rg];
            snprintf(b, sizeof b, "GATE %s CANNOT BE REACHED FROM AN ENTRANCE: %s", nm, w.empty() ? "WALLS WITHOUT A CHECKPOINT OR DOOR?" : w.c_str());
            issues.push_back({g.floor, g.inside, b, NI_GATE_IN, g.item});
        }
        if (!out) {
            if (!outWhy.count(rg)) outWhy[rg] = whyNot({rg}, doorRegs);
            const std::string& w = outWhy[rg];
            snprintf(b, sizeof b, "ARRIVALS AT GATE %s CANNOT GET OUT: %s", nm, w.empty() ? "A ONE-WAY EXIT FROM THE SECURED ZONE IS MISSING" : w.c_str());
            issues.push_back({g.floor, g.inside, b, NI_GATE_OUT, g.item});
        } else if (!belt) {
            if (!beltWhy.count(rg)) {
                std::string w = whyNot({rg}, beltRegs);   // no belt is reached at all ...
                if (w.empty()) {                         // ... or none from which the way goes on out
                    std::vector<int> reached;
                    for (int rb : beltRegs) if (reach(rg, rb)) reached.push_back(rb);
                    w = whyNot(reached, doorRegs);
                }
                beltWhy[rg] = w;
            }
            const std::string& w = beltWhy[rg];
            snprintf(b, sizeof b, "ARRIVALS AT GATE %s CANNOT REACH A BAGGAGE BELT ON THEIR WAY OUT: %s", nm,
                     w.empty() ? "PUT A BAGGAGE CLAIM BELT IN THE SECURED ZONE, BETWEEN THE GATES AND A ONE-WAY EXIT" : w.c_str());
            issues.push_back({g.floor, g.inside, b, NI_GATE_BELT, g.item});
        }
    }
    for (auto& is : later) issues.push_back(is);
}

// ---------------------------------------------------------------- why there is no way

void TermNav::closure(std::vector<char>& set, bool backward) const {
    std::vector<int> open;
    for (int r = 0; r < (int)set.size(); r++) if (set[r]) open.push_back(r);
    while (!open.empty()) {
        int r = open.back();
        open.pop_back();
        for (auto& p : portals) {
            int from = backward ? p.regOut : p.regIn, to = backward ? p.regIn : p.regOut;
            if (from != r || to < 0 || to >= (int)set.size() || set[to]) continue;
            set[to] = 1;
            open.push_back(to);
        }
    }
}

std::string TermNav::whyNot(const std::vector<int>& from, const std::vector<int>& to, Vec2* at, int* atFloor) const {
    if (atFloor) *atFloor = -1;
    int R = regionCount(), nf = (int)floors.size();
    std::vector<char> fw(R, 0), bw(R, 0);
    int sFloor = -1, tFloor = -1;
    for (int r : from) if (r >= 0 && r < R) { fw[r] = 1; if (sFloor < 0) sFloor = regFloor[r]; }
    for (int r : to) if (r >= 0 && r < R) { bw[r] = 1; if (tFloor < 0) tFloor = regFloor[r]; }
    if (sFloor < 0) return "THEY STAND WHERE NOBODY CAN WALK - OFTEN AT THE END OF A LINE SO LONG THAT IT RUNS OUT OF THE BUILDING. DO THIS: MORE DESKS OR LANES FOR THAT LINE, OR MOVE THE FURNITURE THAT STANDS THERE";
    if (tFloor < 0) return "THE PLACE TO GO IS INSIDE FURNITURE OR A WALL. DO THIS: MOVE WHAT STANDS THERE";
    closure(fw, false);
    closure(bw, true);
    for (int r = 0; r < R; r++) if (fw[r] && bw[r]) return "";
    std::vector<int> zf(nf, 0), zb(nf, 0);   // the zones reached on each floor / from where the target is reached
    for (int r = 0; r < R; r++) {
        if (fw[r]) zf[regFloor[r]] |= regZones[r];
        if (bw[r]) zb[regFloor[r]] |= regZones[r];
    }
    char b[520];
    // A floor where both sides are: the missing piece is a checkpoint, an exit or a door on that floor.
    int f = -1;
    for (int k : {tFloor, sFloor}) if (f < 0 && zf[k] && zb[k]) f = k;
    for (int k = 0; k < nf && f < 0; k++) if (zf[k] && zb[k]) f = k;
    if (f >= 0) {
        int a, c, dir;   // a = the kind of zone they are in, c = the one they must get into
        if (maxZone(zb[f]) > maxZone(zf[f])) {
            dir = 1; a = maxZone(zf[f]); c = 2;
            for (int z = a + 1; z <= 2; z++) if (zb[f] & (1 << z)) { c = z; break; }
        } else if (minZone(zb[f]) < minZone(zf[f])) {
            dir = -1; a = minZone(zf[f]); c = 0;
            for (int z = a - 1; z >= 0; z--) if (zb[f] & (1 << z)) { c = z; break; }
        } else {
            dir = 0; a = c = maxZone(zf[f] & zb[f]);
        }
        // the closest spot where the two sides are only a wall apart
        const NavFloor& fl = floors[f];
        Vec2 spot;
        int best = 1 << 30;
        for (int y = 0; y < fl.h; y++)
            for (int x = 0; x < fl.w; x++) {
                int ci = y * fl.w + x;
                if (fl.region[ci] < 0 || fl.zone[ci] != a || !fw[fl.regBase + fl.region[ci]]) continue;
                for (int dy = -4; dy <= 4; dy++)
                    for (int dx = -4; dx <= 4; dx++) {
                        int nx = x + dx, ny = y + dy, d2 = dx * dx + dy * dy;
                        if (d2 >= best || !fl.in(nx, ny)) continue;
                        int ni = ny * fl.w + nx;
                        if (fl.region[ni] < 0 || fl.zone[ni] != c) continue;
                        int rn = fl.regBase + fl.region[ni];
                        if (!bw[rn] || fw[rn]) continue;
                        best = d2;
                        spot = (fl.centre(ci) + fl.centre(ni)) * 0.5f;
                    }
            }
        bool found = best < (1 << 30);
        char near[48] = "";
        if (found) snprintf(near, sizeof near, " NEAR %.0f,%.0f", spot.x, spot.y);
        const char* F = fl.title.c_str();
        if (dir > 0 && a == 0 && c == 1)
            snprintf(b, sizeof b, "ON %s NO SECURITY LANE LEADS FROM THE FREE ZONE INTO THE SECURED ZONE. DO THIS: PUT A SECURITY LANE INTO THE WALL BETWEEN THEM%s (IT TURNS ITS FRONT TO THE SECURED SIDE)", F, near);
        else if (dir > 0 && a == 1)
            snprintf(b, sizeof b, "ON %s NOTHING LEADS FROM THE SECURED ZONE INTO THE INTERNATIONAL ZONE. DO THIS: PUT A PASSPORT BOOTH OR AN E-GATE INTO THE WALL BETWEEN THEM%s, ITS FRONT INTO THE INTERNATIONAL ZONE (R TURNS IT)", F, near);
        else if (dir > 0)
            snprintf(b, sizeof b, "ON %s THE INTERNATIONAL ZONE IS ONLY NEXT TO THE FREE ZONE. DO THIS: DRAW IT INSIDE THE SECURED ZONE, SO PEOPLE PASS A SECURITY LANE FIRST AND THEN A PASSPORT BOOTH", F);
        else if (dir < 0 && a == 1)
            snprintf(b, sizeof b, "ON %s NO ONE-WAY EXIT LEADS FROM THE SECURED ZONE BACK TO THE FREE ZONE. DO THIS: PUT A ONE-WAY EXIT INTO THE WALL BETWEEN THEM%s (ITS ARROW POINTS OUT)", F, near);
        else if (dir < 0 && c == 1)
            snprintf(b, sizeof b, "ON %s NOTHING LEADS OUT OF THE INTERNATIONAL ZONE. DO THIS: PUT A PASSPORT BOOTH INTO ITS WALL%s, ITS FRONT OUT OF THE INTERNATIONAL ZONE (R TURNS IT)", F, near);
        else if (dir < 0)
            snprintf(b, sizeof b, "ON %s NOTHING LEADS FROM THE INTERNATIONAL ZONE TO THE FREE ZONE. DO THIS: A PASSPORT BOOTH OUT OF THE INTERNATIONAL ZONE INTO THE SECURED ZONE, THEN A ONE-WAY EXIT OUT OF THAT%s", F, near);
        else
            snprintf(b, sizeof b, "ON %s TWO PARTS OF THE %s ZONE ARE CLOSED OFF FROM EACH OTHER. DO THIS: PUT A DOOR INTO THE WALL BETWEEN THEM%s", F, zoneWord(a), near);
        if (found) {
            if (at) *at = spot;
            if (atFloor) *atFloor = f;
        }
        return b;
    }
    // No floor has both sides: the floors are not joined where these passengers are.
    int ff = -1, fb = -1;
    for (int k = 0; k < nf; k++) if (zf[k] && (ff < 0 || abs(k - tFloor) < abs(ff - tFloor))) ff = k;
    for (int k = 0; k < nf; k++) if (zb[k] && (fb < 0 || abs(k - ff) < abs(fb - ff))) fb = k;
    int fn = ff + (fb > ff ? 1 : -1);   // the next floor towards them
    if (ff < 0 || fb < 0 || fn < 0 || fn >= nf) return "THERE IS NO WAY THERE";
    std::vector<const NavOrphan*> cand;
    for (auto& o : orphans) if (o.floor == ff || o.floor == fn) cand.push_back(&o);
    const char* A = floors[ff].title.c_str();
    const char* B = floors[fn].title.c_str();
    if (!cand.empty()) {
        const NavOrphan& o = *cand[0];
        char more[64] = "";
        if (cand.size() > 1) snprintf(more, sizeof more, " AND %d MORE STAIRS / ESCALATORS / LIFTS", (int)cand.size() - 1);
        snprintf(b, sizeof b, "%s IS NOT JOINED TO %s: %s ON %s%s %s NO OTHER END ON THE NEXT FLOOR. DO THIS: SELECT %s AND CLICK  ADD OTHER END  - OR TYPE  LINKFLOORS  FOR ALL OF THEM",
                 B, A, o.name.c_str(), floors[o.floor].title.c_str(), more, cand.size() > 1 ? "HAVE" : "HAS", o.name.c_str());
        if (at) *at = o.pos;
        if (atFloor) *atFloor = o.floor;
        return b;
    }
    int both = fn == fb ? (zf[ff] & zb[fb]) : 0;
    int z = both ? maxZone(both) : maxZone(zf[ff]);
    snprintf(b, sizeof b, "NOTHING JOINS %s AND %s WHERE THESE PASSENGERS ARE. DO THIS: PLACE AN ESCALATOR, STAIRS OR A LIFT IN THE %s ZONE OF %s - ITS OTHER END ON %s IS ADDED BY ITSELF. BOTH ENDS MUST STAND IN THE SAME KIND OF ZONE",
             A, B, zoneWord(z), A, B);
    return b;
}

std::string TermNav::whyNoRoute(int floor, Vec2 from, int f) const {
    if (f < 0 || f >= (int)fields.size()) return "IT HAS NOWHERE TO GO";
    int r0 = regionAt(floor, freeNear(floor, from, 4));
    int tF = fields[f].floor, tC = fields[f].cell;
    int rT = tC >= 0 && floors[tF].region[tC] >= 0 ? floors[tF].regBase + floors[tF].region[tC] : -1;
    std::string s = whyNot({r0}, {rT});
    return s.empty() ? "THE WAY IS THERE BUT BLOCKED RIGHT NOW: FURNITURE TOO CLOSE TO A DOOR, LANE OR STAIRS?" : s;
}

// ---------------------------------------------------------------- queries

const NavGate* TermNav::gate(int itemId) const {
    for (auto& g : gates) if (g.item == itemId) return &g;
    return nullptr;
}

const NavRoom* TermNav::roomAt(int floor, Vec2 p) const {
    if (floor < 0 || floor >= (int)floors.size()) return nullptr;
    int c = floors[floor].cellAt(p);
    if (c < 0 || floors[floor].room[c] < 0) return nullptr;
    return &rooms[floors[floor].room[c]];
}

int TermNav::regionAt(int floor, Vec2 p) const {
    if (floor < 0 || floor >= (int)floors.size()) return -1;
    const NavFloor& fl = floors[floor];
    int c = fl.cellAt(p);
    if (c < 0 || fl.region[c] < 0) return -1;
    return fl.regBase + fl.region[c];
}

Vec2 TermNav::freeNear(int floor, Vec2 p, float maxR) const {
    if (floor < 0 || floor >= (int)floors.size()) return p;
    const NavFloor& fl = floors[floor];
    int c = fl.cellAt(p);
    if (c >= 0 && fl.walk(c)) return p;
    int cx = (int)floorf((p.x - fl.org.x) / kNavCell), cy = (int)floorf((p.y - fl.org.y) / kNavCell);
    int R = (int)ceilf(maxR / kNavCell);
    float bd = 1e18f;
    Vec2 best = p;
    for (int r = 1; r <= R && bd > 1e17f; r++)
        for (int y = cy - r; y <= cy + r; y++)
            for (int x = cx - r; x <= cx + r; x++) {
                if (std::max(abs(x - cx), abs(y - cy)) != r || !fl.in(x, y) || !fl.walk(y * fl.w + x)) continue;
                Vec2 q = fl.centre(y * fl.w + x);
                float dd = dist(q, p);
                if (dd < bd) { bd = dd; best = q; }
            }
    return best;
}

bool TermNav::los(int floor, Vec2 a, Vec2 b) const {
    const NavFloor& fl = floors[floor];
    int n = std::max(1, (int)ceilf(dist(a, b) / 0.45f));
    for (int i = 0; i <= n; i++)
        if (!fl.walk(fl.cellAt(lerp(a, b, (float)i / n)))) return false;
    return true;
}

bool TermNav::reach(int from, int to) const {
    if (from < 0 || to < 0) return false;
    if (from == to) return true;
    std::vector<int> seen = {from}, open = {from};
    while (!open.empty()) {
        int r = open.back();
        open.pop_back();
        for (auto& p : portals) {
            if (p.regIn != r || p.regOut < 0) continue;
            if (p.regOut == to) return true;
            if (std::find(seen.begin(), seen.end(), p.regOut) != seen.end()) continue;
            seen.push_back(p.regOut);
            open.push_back(p.regOut);
        }
    }
    return false;
}

// ---------------------------------------------------------------- distance fields

int TermNav::field(int floor, Vec2 target) const {
    const NavFloor& fl = floors[floor];
    Vec2 tg = freeNear(floor, target, 6);
    int c0 = fl.cellAt(tg);
    long long key = ((long long)floor << 32) | (unsigned)(c0 + 1);
    auto it = fieldIx.find(key);
    if (it != fieldIx.end()) return it->second;
    Field F;
    F.floor = floor; F.cell = c0; F.target = tg;
    F.d.assign(fl.flag.size(), kFar);
    F.fromPortal.assign(portals.size(), -1.0f);
    if (c0 >= 0 && fl.walk(c0)) {
        // costs are 10 (straight) and 14 (diagonal): sixteen buckets are enough to keep them in order
        std::vector<int> bucket[16];
        F.d[c0] = 0;
        bucket[0].push_back(c0);
        int pending = 1;
        for (unsigned cur = 0; pending > 0 && cur < kFar - 20u; cur++) {
            std::vector<int>& b = bucket[cur & 15];
            while (!b.empty()) {
                int c = b.back();
                b.pop_back();
                pending--;
                if (F.d[c] != cur) continue;
                int x = c % fl.w, y = c / fl.w;
                for (int k = 0; k < 8; k++) {
                    if (!canStep(fl, x, y, k)) continue;
                    int nc = (y + DY[k]) * fl.w + x + DX[k];
                    unsigned nd = cur + (k < 4 ? 10 : 14);
                    if (nd < F.d[nc]) {
                        F.d[nc] = (unsigned short)nd;
                        bucket[nd & 15].push_back(nc);
                        pending++;
                    }
                }
            }
        }
    }
    fields.push_back(std::move(F));
    fieldIx[key] = (int)fields.size() - 1;
    return (int)fields.size() - 1;
}

float TermNav::fieldDist(int f, Vec2 p) const {
    const Field& F = fields[f];
    const NavFloor& fl = floors[F.floor];
    int c = fl.cellAt(p);
    if (c < 0 || !fl.walk(c)) c = fl.cellAt(freeNear(F.floor, p, 3));
    if (c < 0 || F.d[c] == kFar) return 1e9f;
    return F.d[c] * 0.1f * kNavCell;
}

bool TermNav::fieldStep(int f, Vec2 p, Vec2& wp) const {
    const Field& F = fields[f];
    const NavFloor& fl = floors[F.floor];
    int c = fl.cellAt(p);
    if (c < 0 || !fl.walk(c)) c = fl.cellAt(freeNear(F.floor, p, 4));
    if (c < 0 || F.d[c] == kFar) return false;
    if (F.d[c] == 0) { wp = F.target; return true; }
    Vec2 best = fl.centre(c);
    int cur = c;
    for (int k = 0; k < 14; k++) {
        int x = cur % fl.w, y = cur / fl.w, nx = -1;
        unsigned short bd = F.d[cur];
        for (int q = 0; q < 8; q++) {
            if (!canStep(fl, x, y, q)) continue;
            int nc = (y + DY[q]) * fl.w + x + DX[q];
            if (F.d[nc] < bd) { bd = F.d[nc]; nx = nc; }
        }
        if (nx < 0) break;
        cur = nx;
        Vec2 q = F.d[cur] == 0 ? F.target : fl.centre(cur);
        if (k > 0 && !los(F.floor, p, q)) break;
        best = q;
        if (F.d[cur] == 0) break;
    }
    wp = best;
    return true;
}

int TermNav::portalField(int p) const {
    NavPortal& P = const_cast<NavPortal&>(portals[p]);
    if (P.field < 0) P.field = field(P.floorIn, P.in);
    return P.field;
}

float TermNav::portalToPortal(int i, int j) const {
    float& v = pp[i * portals.size() + j];
    if (v < 0) v = portals[i].floorOut == portals[j].floorIn ? fieldDist(portalField(j), portals[i].out) : 1e9f;
    return v;
}

float TermNav::fieldFromPortal(int f, int p) const {
    Field& F = fields[f];
    if (F.fromPortal.size() != portals.size()) F.fromPortal.assign(portals.size(), -1.0f);
    if (F.fromPortal[p] < 0) F.fromPortal[p] = portals[p].floorOut == F.floor ? fieldDist(f, portals[p].out) : 1e9f;
    return F.fromPortal[p];
}

float TermNav::route(int floor, Vec2 from, int tf, const std::vector<float>& pen, int& first) const {
    first = -1;
    if (tf < 0 || tf >= (int)fields.size()) return 1e9f;
    int P = (int)portals.size();
    int tFloor = fields[tf].floor, tCell = fields[tf].cell;
    int rT = tCell >= 0 && floors[tFloor].region[tCell] >= 0 ? floors[tFloor].regBase + floors[tFloor].region[tCell] : -1;
    int r0 = regionAt(floor, freeNear(floor, from, 4));
    float best = 1e9f;
    if (r0 < 0 || rT < 0) return best;
    if (r0 == rT) best = fieldDist(tf, from);
    if (P == 0) return best;
    std::vector<float> d(P, 1e9f);
    std::vector<int> via(P, -1);
    std::vector<char> done(P, 0);
    auto penOf = [&](int p) { return portals[p].cost + (p < (int)pen.size() ? pen[p] : 0.0f); };
    for (int p = 0; p < P; p++) {
        if (portals[p].regIn != r0) continue;
        float w = fieldDist(portalField(p), from);
        if (w < 1e8f) { d[p] = w + penOf(p); via[p] = p; }
    }
    for (;;) {
        int u = -1;
        for (int p = 0; p < P; p++) if (!done[p] && d[p] < 1e8f && (u < 0 || d[p] < d[u])) u = p;
        if (u < 0 || d[u] >= best) break;
        done[u] = 1;
        if (portals[u].regOut == rT) {
            float w = fieldFromPortal(tf, u);
            if (d[u] + w < best) { best = d[u] + w; first = via[u]; }
        }
        for (int v = 0; v < P; v++) {
            if (done[v] || portals[u].regOut < 0 || portals[v].regIn != portals[u].regOut) continue;
            float w = portalToPortal(u, v);
            if (w > 1e8f) continue;
            float nd = d[u] + w + penOf(v);
            if (nd < d[v]) { d[v] = nd; via[v] = via[u]; }
        }
    }
    return best;
}

bool TermNav::path(int floor, Vec2 a, Vec2 b, std::vector<Vec2>& out, int maxExpand) const {
    out.clear();
    const NavFloor& fl = floors[floor];
    int N = (int)fl.flag.size();
    Vec2 fa = freeNear(floor, a, 4), fb = freeNear(floor, b, 4);
    int ca = fl.cellAt(fa), cb = fl.cellAt(fb);
    if (ca < 0 || cb < 0 || !fl.walk(ca) || !fl.walk(cb) || fl.region[ca] != fl.region[cb]) return false;
    if (los(floor, fa, fb)) { out = {a, b}; return true; }
    std::vector<unsigned>& st = stamp[floor];
    std::vector<float>& g = gCost[floor];
    std::vector<int>& par = parent[floor];
    if ((int)st.size() != N) { st.assign(N, 0); g.assign(N, 0); par.assign(N, -1); }
    gen++;
    typedef std::pair<float, int> QE;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> open;
    int bx = cb % fl.w, by = cb / fl.w;
    auto hOf = [&](int c) {
        int dx = abs(c % fl.w - bx), dy = abs(c / fl.w - by);
        return (float)(std::max(dx, dy) + 0.41f * std::min(dx, dy));
    };
    st[ca] = gen; g[ca] = 0; par[ca] = -1;
    open.push({hOf(ca), ca});
    bool found = false;
    for (int n = 0; n < maxExpand && !open.empty(); n++) {
        QE e = open.top();
        open.pop();
        int c = e.second;
        if (c == cb) { found = true; break; }
        if (e.first > g[c] + hOf(c) + 0.01f) continue;
        int x = c % fl.w, y = c / fl.w;
        for (int k = 0; k < 8; k++) {
            if (!canStep(fl, x, y, k)) continue;
            int nc = (y + DY[k]) * fl.w + x + DX[k];
            float ng = g[c] + (k < 4 ? 1.0f : 1.41f);
            if (st[nc] == gen && g[nc] <= ng) continue;
            st[nc] = gen; g[nc] = ng; par[nc] = c;
            open.push({ng + hOf(nc), nc});
        }
    }
    if (!found) return false;
    std::vector<Vec2> raw;
    for (int c = cb; c >= 0; c = par[c]) raw.push_back(fl.centre(c));
    std::reverse(raw.begin(), raw.end());
    raw.front() = fa;
    raw.back() = fb;
    // pull the string tight
    out.push_back(a);
    size_t i = 0;
    while (i + 1 < raw.size()) {
        size_t j = raw.size() - 1;
        while (j > i + 1 && !los(floor, raw[i], raw[j])) j--;
        out.push_back(raw[j]);
        i = j;
    }
    out.back() = b;
    return true;
}

// ---------------------------------------------------------------- cache

unsigned termHash(const PolyArea& t) {
    unsigned h = 23;
    for (auto& p : t.pts) { h = mix(h, p.x); h = mix(h, p.y); }
    for (auto& f : t.floors) {
        h = mix(h, f.height);
        for (auto& p : f.outline) { h = mix(h, p.x); h = mix(h, p.y); }
        for (auto& z : f.zones) { h = mix(h, (float)z.type); for (auto& p : z.pts) { h = mix(h, p.x); h = mix(h, p.y); } }
        for (auto& w : f.walls) { h = mix(h, (float)w.kind + 7 + 20 * (float)(w.svc + 1)); for (auto& p : w.pts) { h = mix(h, p.x); h = mix(h, p.y); } }
        for (auto& it : f.items) {
            h = mix(h, (float)it.type); h = mix(h, it.pos.x); h = mix(h, it.pos.y); h = mix(h, it.rot);
            h = mix(h, (float)(it.staff * 16 + it.airline + it.use * 64));
            h = mix(h, it.len);
        }
    }
    return h;
}

TermNav& navFor(const PolyArea& t, bool peek) {
    struct E { int id; unsigned hash; std::unique_ptr<TermNav> nav; };
    static std::vector<E> cache;
    unsigned h = termHash(t);
    for (auto& e : cache)
        if (e.id == t.id) {
            if (e.hash != h && !peek) { e.nav->build(t); e.hash = h; }
            return *e.nav;
        }
    cache.push_back({t.id, h, std::unique_ptr<TermNav>(new TermNav())});
    cache.back().nav->build(t);
    return *cache.back().nav;
}

void bindQueueLines(PolyArea& t) {
    bool any = false;
    for (auto& f : t.floors) for (auto& w : f.walls) if (w.kind == WK_QUEUE) any = true;
    if (!any) return;
    for (auto& q : navFor(t).queues) {
        if (q.wall < 0 || q.floor < 0 || q.floor >= (int)t.floors.size()) continue;
        for (auto& w : t.floors[q.floor].walls) if (w.id == q.wall) w.svc = q.kind;
    }
}
