// test_turns.cpp - aircraft turn on arcs while they taxi: the heading changes gradually, never faster
// than the turn radius of their code letter allows (with a little room for the chord the pose is
// taken from), and they still reach their stands and the runway. A turn round on the runway (a
// backtrack) is left out: there it turns as tight as it can, at walking pace.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <cmath>
#include <map>

using namespace kit;

TEST(taxi_turns_are_arcs_not_pivots) {
    Tut2 t = tutorial2();
    Sim sim;
    sim.attach(&t.ap, "");
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    sim.update(0.1f);
    int stands = 0, perDay = 0;
    for (auto& s : t.ap.stands) if (s.use == 0) stands++;
    for (size_t i = 0; i < sim.offers.size() && perDay < stands * 8; i++) {
        int c = 0;
        if (sim.offers[i].active || !sim.offerProblem((int)i, &c).empty() || c > 0) continue;
        sim.setOffer((int)i, true);
        perDay += sim.offers[i].perDay;
    }
    struct Last { Vec2 p; float rot; Phase ph; };
    std::map<int, Last> last;
    float worst = 0;          // the sharpest turn seen: radians per metre against the allowed
    std::string worstWhat;
    int samples = 0;
    for (int i = 0; i < 4 * 3600 * 10 / 60; i++) {   // four hours at 60x, 0.1 s frames
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            bool taxi = f.ph == Phase::TaxiIn || f.ph == Phase::TaxiOut;
            // not on a runway: a backtrack turns round on it at walking pace, as tight as it can
            for (auto& r : t.ap.runways) if (distPointSeg(f.pose.pos, r.a, r.b) < r.width * 0.5f + 10) taxi = false;
            auto it = last.find(f.id);
            if (taxi && it != last.end() && it->second.ph == f.ph) {
                float d = dist(f.pose.pos, it->second.p);
                if (d > 1.0f) {
                    float dr = fabsf(remainderf(f.pose.rot - it->second.rot, 2 * kPi));
                    // the radius it may turn on, a third tighter for the pose being taken over a chord
                    float allowed = 1.0f / (taxiTurnRadius(f.ac->code) * 0.6f);
                    float k = dr / d / allowed;
                    samples++;
                    if (k > worst) { worst = k; worstWhat = f.call + " " + f.ac->id + " " + phaseName(f.ph) + " " + TextFormat("%.1f deg over %.1f m", dr * 57.3f, d); }
                    if (k > 1.1f && getenv("TURNDBG")) {
                        printf("\n  %s s=%.1f of %.1f  from (%.1f,%.1f) to (%.1f,%.1f) path:", f.call.c_str(), f.s, f.cum.empty() ? 0.f : f.cum.back(), it->second.p.x, it->second.p.y, f.pose.pos.x, f.pose.pos.y);
                        for (size_t q = 0; q < f.path.size(); q++) if (fabsf(f.cum[q] - f.s) < 60) printf(" [%.0f %.1f,%.1f]", f.cum[q], f.path[q].x, f.path[q].y);
                    }
                }
            }
            if (!taxi || it == last.end() || dist(f.pose.pos, it->second.p) > 1.0f || it->second.ph != f.ph) last[f.id] = {f.pose.pos, f.pose.rot, f.ph};
        }
    }
    CHECK_MSG(samples > 200, TextFormat("only %d taxi samples", samples));
    CHECK_MSG(worst <= 1.0f, TextFormat("sharpest turn %.2f x what the radius allows: %s", worst, worstWhat.c_str()));
    CHECK_MSG(sim.handled >= 8, TextFormat("only %d flights handled", sim.handled));
    printf("\n        %d samples, sharpest turn %.2f of the allowed (%s), handled %d", samples, worst, worstWhat.c_str(), sim.handled);
}
