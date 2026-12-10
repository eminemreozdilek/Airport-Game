// termnav.cpp - the walking grid of a terminal: see termnav.h.
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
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

bool isLift(ItemType t) { return t == ItemType::Stairs || t == ItemType::Escalator || t == ItemType::Elevator; }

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
    itemSize(it.type, w, d);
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
    if (s >= L) return pts.back() + normalize(pts.back() - pts[pts.size() - 2]) * (s - L);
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
    gates.clear(); doors.clear(); belts.clear(); rooms.clear(); issues.clear();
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
    for (auto& s : services) s.exit = freeNear(s.floor, s.exit, 4);
    for (auto& q : queues) q.join = freeNear(q.floor, q.join, 4);
    for (int fi = 0; fi < n; fi++) buildRooms(t, fi);
    buildPortals();
    stamp.resize(n); gCost.resize(n); parent.resize(n);
    check(t);
}

void TermNav::raster(const PolyArea& t, int fi) {
    NavFloor& fl = floors[fi];
    const Floor& F = t.floors[fi];
    Vec2 mn = t.pts[0], mx = mn;
    for (auto& p : t.pts) { mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); }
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
    size_t np = t.pts.size();
    for (int j = 0; j < fl.h; j++) {
        float yc = fl.org.y + (j + 0.5f) * kNavCell;
        xs.clear();
        for (size_t i = 0; i < np; i++) {
            Vec2 a = t.pts[i], b = t.pts[(i + 1) % np];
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
        eachNearSeg(fl, t.pts[i], t.pts[(i + 1) % np], 0.6f, [&](int c) { fl.flag[c] |= NF_WALL; });
    for (auto& it : F.items) {
        if (!itemOnWall(it.type)) continue;
        Vec2 q, o;
        if (!nearestWall(t, it.pos, q, o)) continue;
        float w, d;
        itemSize(it.type, w, d);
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
        itemSize(it.type, w, d);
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
        itemSize(it.type, w, d);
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
        itemSize(it.type, w, d);
        if (itemOnWall(it.type)) {
            Vec2 q = it.pos, o = dv(it.rot);
            nearestWall(t, it.pos, q, o);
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
        if (isLift(it.type) && fi + 1 < (int)t.floors.size()) {
            const TermItem* up = nullptr;
            float bd = 10.0f;
            for (auto& o : t.floors[fi + 1].items)
                if (isLift(o.type) && dist(o.pos, it.pos) < bd) { bd = dist(o.pos, it.pos); up = &o; }
            if (up) {
                NavLink L;
                L.item = it.id;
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
            L.a = freeNear(fi, it.at(-1.9f, 0), 4);
            L.b = freeNear(fi, it.at(1.9f, 0), 4);
            links.push_back(L);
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
        itemSize(it.type, w, d);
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
        if (kind < 0) issues.push_back({fi, w.pts[0], "QUEUE LINE REACHES NO DESK: START IT RIGHT IN FRONT OF A DESK OR CHECKPOINT"});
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
        // no line was drawn for it: one forms straight out from the object; all its positions share it
        for (size_t k = 0; k < queues.size(); k++)
            if (queues[k].floor == fi && queues[k].wall < 0 && services[queues[k].services[0]].item == s.item) s.queue = (int)k;
        if (s.queue < 0) {
            NavQueue q;
            q.floor = fi; q.kind = s.kind;
            Vec2 head{0, 0};
            int n = 0;
            for (auto& o : services) if (o.floor == fi && o.item == s.item) { head += o.entry; n++; }
            head = head / (float)std::max(1, n);
            if (!s.portal) head += s.back * 0.9f;
            q.pts = {head, head + s.back * 8.0f};
            s.queue = (int)queues.size();
            queues.push_back(q);
        }
        queues[s.queue].services.push_back((int)si);
    }
    for (auto& q : queues) {
        if (q.floor != fi) continue;
        q.cum.assign(q.pts.size(), 0);
        for (size_t i = 1; i < q.pts.size(); i++) q.cum[i] = q.cum[i - 1] + dist(q.pts[i - 1], q.pts[i]);
        Vec2 tail = q.pts.back(), dirT = normalize(tail - q.pts[q.pts.size() - 2]);
        q.join = tail + dirT * 0.9f;
        if (q.wall < 0) continue;
        // a drawn line is fenced off with belts: nobody walks across it
        for (size_t i = 0; i + 1 < q.pts.size(); i++) eachNearSeg(fl, q.pts[i], q.pts[i + 1], 0.7f, [&](int c) { fl.flag[c] |= NF_LANE; });
        eachNearSeg(fl, tail, q.join, 1.3f, [&](int c) { fl.flag[c] &= ~NF_LANE; });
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

void TermNav::check(const PolyArea& t) {
    for (auto& r : rooms)
        if (!r.problem.empty()) issues.push_back({r.floor, r.seed, std::string(roomName(r.type)) + ": " + r.problem});
    if (doors.empty()) {
        issues.push_back({0, polyCentroid(t.pts), "NO ENTRANCE DOOR: PASSENGERS CANNOT GET IN OR OUT"});
        return;
    }
    // Walk in from the entrances without passing a checkpoint. If that reaches the secured zone,
    // there is a hole in the walls. The same again through security, for the border.
    std::multimap<long long, long long> hop;
    auto key = [](int fl, int c) { return ((long long)fl << 32) | (unsigned)c; };
    auto addHop = [&](int fa, Vec2 a, int fb, Vec2 b) {
        int ca = floors[fa].cellAt(a), cb = floors[fb].cellAt(b);
        if (ca >= 0 && cb >= 0) hop.insert({key(fa, ca), key(fb, cb)});
    };
    for (auto& L : links) {
        addHop(L.floorA, L.a, L.floorB, L.b);
        if (!L.oneWay) addHop(L.floorB, L.b, L.floorA, L.a);
    }
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1)
            for (auto& q : queues)
                if (q.kind == SV_SECURITY || q.kind == SV_CUSTOMS)
                    for (int si : q.services) addHop(q.floor, q.join, q.floor, services[si].exit);
        std::vector<std::vector<unsigned char>> seen(floors.size());
        for (size_t f = 0; f < floors.size(); f++) seen[f].assign(floors[f].flag.size(), 0);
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
                    issues.push_back({f, fl.centre(c), phase == 0
                        ? "SECURITY LEAK: PEOPLE WALK INTO THE SECURED ZONE HERE WITHOUT A CHECK - CLOSE IT WITH WALLS"
                        : "BORDER LEAK: PEOPLE WALK INTO THE INTERNATIONAL ZONE HERE WITHOUT PASSPORT CONTROL"});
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
                open.push_back(key(f, nc));
            }
            auto range = hop.equal_range(k);
            for (auto it = range.first; it != range.second; ++it) {
                int nf = (int)(it->second >> 32), nc = (int)(it->second & 0xffffffff);
                if (!floors[nf].walk(nc) || seen[nf][nc]) continue;
                seen[nf][nc] = 1;
                open.push_back(it->second);
            }
        }
    }
    // every gate: can departing passengers get there, can arriving ones get out (past a belt)?
    char b[200];
    for (auto& g : gates) {
        int rg = regionAt(g.floor, g.inside);
        bool in = false, out = false, belt = belts.empty();
        for (auto& e : doors) {
            int re = regionAt(e.floor, e.inside);
            if (reach(re, rg)) in = true;
            if (reach(rg, re)) out = true;
        }
        for (auto& bl : belts) {
            int rb = bl.slots.empty() ? -1 : regionAt(bl.floor, freeNear(bl.floor, bl.slots[0], 4));
            if (rb < 0 || !reach(rg, rb)) continue;
            for (auto& e : doors) if (reach(rb, regionAt(e.floor, e.inside))) belt = true;
        }
        const char* nm = g.name.c_str();
        if (!in && !g.arrOnly) { snprintf(b, sizeof b, "GATE %s CANNOT BE REACHED FROM AN ENTRANCE (WALLS WITHOUT A CHECKPOINT OR DOOR?)", nm); issues.push_back({g.floor, g.inside, b}); }
        if (!out) { snprintf(b, sizeof b, "ARRIVALS AT GATE %s CANNOT GET OUT: A ONE-WAY EXIT FROM THE SECURED ZONE IS MISSING", nm); issues.push_back({g.floor, g.inside, b}); }
        else if (!belt) { snprintf(b, sizeof b, "ARRIVALS AT GATE %s CANNOT REACH A BAGGAGE BELT AND THEN AN EXIT", nm); issues.push_back({g.floor, g.inside, b}); }
    }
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
        for (auto& z : f.zones) { h = mix(h, (float)z.type); for (auto& p : z.pts) { h = mix(h, p.x); h = mix(h, p.y); } }
        for (auto& w : f.walls) { h = mix(h, (float)w.kind + 7); for (auto& p : w.pts) { h = mix(h, p.x); h = mix(h, p.y); } }
        for (auto& it : f.items) {
            h = mix(h, (float)it.type); h = mix(h, it.pos.x); h = mix(h, it.pos.y); h = mix(h, it.rot);
            h = mix(h, (float)(it.staff * 16 + it.airline + it.use * 64));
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
