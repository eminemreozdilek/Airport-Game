// sim_clear.cpp - what aircraft and vehicles take up on the ground, and whether two of them are in
// each other's space. An aircraft is its fuselage, its wings and its tailplane; a vehicle is its body
// (a baggage train also its carts). Used by the operations (keeping clear) and by the tests.
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

bool boxesOverlap(const GroundBox& a, const GroundBox& b) {
    Vec2 axes[4] = {a.ax, perp(a.ax), b.ax, perp(b.ax)};
    Vec2 d = b.c - a.c;
    for (auto& n : axes) {
        float ra = a.hl * fabsf(dot(a.ax, n)) + a.hw * fabsf(dot(perp(a.ax), n));
        float rb = b.hl * fabsf(dot(b.ax, n)) + b.hw * fabsf(dot(perp(b.ax), n));
        if (fabsf(dot(d, n)) > ra + rb) return false;
    }
    return true;
}

void aircraftBoxes(const AircraftInfo* ac, Vec2 pos, float rot, std::vector<GroundBox>& out, float grow) {
    Vec2 ax = {cosf(rot), sinf(rot)};
    float L = ac->L;
    out.push_back({pos, ax, L * 0.5f + grow, ac->W * 0.5f + grow});                               // fuselage
    if (ac->kind == 'p' || ac->kind == 'g') {
        out.push_back({pos + ax * (0.03f * L), ax, 0.07f * L + grow, ac->span * 0.5f + grow});    // a straight wing
    } else {
        // a swept wing: the inner half starts further forward, the tips lie further back
        out.push_back({pos + ax * (0.05f * L), ax, 0.10f * L + grow, ac->span * 0.25f + grow});
        out.push_back({pos - ax * (0.055f * L), ax, 0.085f * L + grow, ac->span * 0.5f + grow});
    }
    out.push_back({pos - ax * (0.42f * L), ax, 0.06f * L + grow, 0.18f * ac->span + grow});        // tailplane
}

void vehicleBoxes(const SimVehicle& v, std::vector<GroundBox>& out, float grow) {
    float l = v.kind == V_BUS ? 12.5f : v.kind == V_FUEL ? 9.6f : v.kind == V_STAIRS ? 7.2f : v.kind == V_BAGS ? 3.2f : 5.0f;
    float w = v.kind == V_BUS ? 2.6f : v.kind == V_BAGS ? 1.6f : 2.4f;
    Vec2 ax = {cosf(v.rot), sinf(v.rot)};
    out.push_back({v.pos, ax, l * 0.5f + grow, w * 0.5f + grow});
    if (v.kind == V_BAGS)
        for (int c = 0; c < 3; c++) out.push_back({v.cart[c], {cosf(v.cartRot[c]), sinf(v.cartRot[c])}, 1.4f + grow, 0.8f + grow});
}

void Sim::overlaps(std::vector<GroundOverlap>& out, bool withVehicles) const {
    out.clear();
    struct Thing { int kind, idx; std::vector<GroundBox> b; Vec2 c; float r; };   // kind 0 aircraft, 1 vehicle
    std::vector<Thing> th;
    for (size_t i = 0; i < flights.size(); i++) {
        const Flight& f = flights[i];
        if (!onGround(f) || f.ph == Phase::Takeoff || !f.ac) continue;
        Thing t{0, (int)i, {}, f.pose.pos, std::max(f.ac->L, f.ac->span) * 0.75f};
        aircraftBoxes(f.ac, f.pose.pos, f.pose.rot, t.b, 0);
        th.push_back(t);
    }
    if (withVehicles)
        for (size_t i = 0; i < vehicles.size(); i++) {
            Thing t{1, (int)i, {}, vehicles[i].pos, 16};
            vehicleBoxes(vehicles[i], t.b, 0);
            th.push_back(t);
        }
    char b[300];
    for (size_t i = 0; i < th.size(); i++)
        for (size_t j = i + 1; j < th.size(); j++) {
            const Thing &A = th[i], &B = th[j];
            if (dist(A.c, B.c) > A.r + B.r) continue;
            if (A.kind == 1 && B.kind == 1) {   // a tug and the train it is towing never meet; two vehicles at work at one aircraft may be close
                const SimVehicle &va = vehicles[A.idx], &vb = vehicles[B.idx];
                if (va.flight >= 0 && va.flight == vb.flight && va.state == 2 && vb.state == 2) continue;
            }
            if (A.kind != B.kind) {   // a vehicle at work at its own aircraft is meant to be close to it
                const Flight& f = flights[A.kind == 0 ? A.idx : B.idx];
                const SimVehicle& v = vehicles[A.kind == 1 ? A.idx : B.idx];
                if (v.flight == f.id) continue;
            }
            bool hit = false;
            for (auto& x : A.b)
                for (auto& y : B.b) if (!hit && boxesOverlap(x, y)) hit = true;
            if (!hit) continue;
            auto desc = [&](const Thing& t) -> std::string {
                if (t.kind == 0) {
                    const Flight& f = flights[t.idx];
                    std::string s = f.call + " (" + phaseName(f.ph);
                    int si = standIndex(f.stand);
                    if (si >= 0 && (f.ph == Phase::Parked || f.ph == Phase::PushWait)) s += " " + ap->stands[si].name;
                    if (!f.wait.empty()) s += ": " + f.wait;
                    return s + TextFormat(") at %.0f,%.0f", f.pose.pos.x, f.pose.pos.y);
                }
                const SimVehicle& v = vehicles[t.idx];
                static const char* kn[] = {"STAIR TRUCK", "BUS", "FUEL TRUCK", "BAGGAGE TRAIN", "TUG"};
                snprintf(b, sizeof b, "%s #%d (%s)", kn[v.kind], t.idx, v.state == 0 ? "PARKED" : v.state == 1 ? "DRIVING TO A JOB" : v.state == 2 ? "AT WORK" : "DRIVING HOME");
                return b;
            };
            GroundOverlap o;
            o.a = A.idx; o.b = B.idx; o.vehA = A.kind == 1; o.vehB = B.kind == 1;
            o.at = (A.c + B.c) * 0.5f;
            o.text = desc(A) + " AND " + desc(B);
            out.push_back(o);
        }
}

std::string Sim::separationWarning() const {
    std::vector<GroundOverlap> ov;
    overlaps(ov, false);
    if (!ov.empty()) return "SEPARATION LOST: " + ov[0].text;
    if (offroad > 0)
        return "VEHICLES FIND NO WAY ON APRONS AND ROADS (" + std::to_string(offroad) + " TRIPS OVER THE GRASS, LAST FROM " + offroadWhy +
               "). DO THIS: JOIN THE VEHICLE PARKS AND THE APRONS WITH SERVICE ROADS";
    return "";
}
