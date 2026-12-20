// demo.cpp - plays TUTORIAL 2 by itself (see demo.h).
#include "demo.h"
#include "cad.h"
#include "rlgl.h"
#include "sim.h"
#include "termnav.h"
#include "ui.h"
#include "view3d.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
// raylib's automation event types (rcore.c: AutomationEventType); begin() checks that they work
enum { EV_KEY_UP = 1, EV_KEY_DOWN = 2, EV_MOUSE_UP = 5, EV_MOUSE_DOWN = 6, EV_MOUSE_POS = 7 };

void play(unsigned type, int a, int b = 0) {
    AutomationEvent e{};
    e.type = type;
    e.params[0] = a;
    e.params[1] = b;
    PlayAutomationEvent(e);
}

const char* keyName(int k) {
    switch (k) {
        case KEY_ENTER: return "ENTER";
        case KEY_TAB: return "TAB";
        case KEY_ESCAPE: return "ESC";
        case KEY_F6: return "F6  SKIP";
        case KEY_O: return "O";
        case KEY_C: return "C";
        default: return "KEY";
    }
}

float ease(float t) { return t < 0.5f ? 2 * t * t : 1 - powf(-2 * t + 2, 2) / 2; }
}  // namespace

bool DemoPlayer::begin(Mode m, const std::string& file) {
    // the input events must reach the game: put the mouse somewhere and read it back
    play(EV_MOUSE_POS, 123, 77);
    Vector2 p = GetMousePosition();
    if ((int)lroundf(p.x) != 123 || (int)lroundf(p.y) != 77) {
        report = "the raylib input events do not reach the game (mouse at " + std::to_string((int)p.x) + "," + std::to_string((int)p.y) + ")";
        mode = Off;
        return false;
    }
    mode = m;
    report.clear();
    outFile = file;
    pos = {GetScreenWidth() * 0.6f, GetScreenHeight() * 0.5f};
    return true;
}

int DemoPlayer::moveFrames(float d) const {
    if (mode == Test) return 1;
    return std::max(8, std::min(22, (int)(8 + d / 70.0f)));
}

void DemoPlayer::fail(const std::string& why) {
    failed = true;
    report += "FAIL: " + why + "\n";
    printf("DEMO FAIL: %s\n", why.c_str());
    fflush(stdout);
}

void DemoPlayer::planStep(const TutStep& s, bool cad, int progress) {
    (void)cad;
    ops.clear();
    opi = 0;
    opFrames = 0;
    stepTitle = s.title;
    ops.push_back({OP_WAIT, readPause(), ""});
    auto push = [&](int kind, int arg = 0, const std::string& label = "") { ops.push_back({kind, arg, label}); };
    if (!s.demo.empty()) {
        for (auto& a : s.demo) switch (a.kind) {
            case TA_UI: push(OP_MOVE_UI, 0, a.label); push(OP_PRESS); break;
            case TA_MARK: push(OP_MOVE_MARK, a.arg); push(OP_PRESS); break;
            case TA_KEY: push(OP_KEY, a.arg, a.label.empty() ? keyName(a.arg) : a.label); break;
            case TA_CTRL_KEY: push(OP_CTRL_KEY, a.arg, a.label); break;
            case TA_WAIT: push(OP_WAIT, a.arg); break;
            case TA_CAPTION: push(OP_CAPTION, 0, a.label); break;
            case TA_SIGN: push(OP_SIGN); break;
            case TA_FASTFWD: push(OP_FASTFWD, a.arg, a.label); break;
            default: break;
        }
        return;
    }
    for (auto& u : s.ui) if (!u.empty()) { push(OP_MOVE_UI, 0, u); push(OP_PRESS); }
    for (int i = progress; i < (int)s.marks.size(); i++) { push(OP_MOVE_MARK, i); push(OP_PRESS); }
    if (s.keyAfter) push(OP_KEY, s.keyAfter, keyName(s.keyAfter));
}

bool DemoPlayer::resolve(const Op& op, CadEditor& cad, Vector2& out) {
    if (op.kind == OP_MOVE_UI) {
        Rectangle r;
        if (!uiFind(op.label.c_str(), &r)) return false;
        out = {r.x + std::min(r.width * 0.5f, 60.0f * U), r.y + r.height * 0.5f};
        return true;
    }
    if (op.kind == OP_MOVE_MARK) {
        if (cad.tutStep < 0) return false;
        std::vector<TutStep> st = cad.tutSteps();
        if (cad.tutStep >= (int)st.size() || op.arg >= (int)st[cad.tutStep].marks.size()) return false;
        out = cad.w2s(st[cad.tutStep].marks[op.arg]);
        return true;
    }
    return false;
}

void DemoPlayer::runOps(CadEditor& cad, View3D& v3, Sim& sim, Airport& ap, bool in3d) {
    (void)ap;
    while (opi < ops.size()) {
        Op& op = ops[opi];
        auto next = [&]() { opi++; opFrames = 0; };
        switch (op.kind) {
            case OP_MOVE_UI:
            case OP_MOVE_MARK: {
                Vector2 target;
                if (!resolve(op, cad, target)) {   // not on the screen yet: wait for it a little
                    if (++waitFrames > (mode == Test ? 60 : 90)) {
                        fail("step \"" + stepTitle + "\": cannot find " + (op.kind == OP_MOVE_UI ? "\"" + op.label + "\"" : "mark " + std::to_string(op.arg + 1)));
                        opi = ops.size();
                        waitFrames = 0;
                    }
                    return;
                }
                waitFrames = 0;
                if (opFrames == 0) from = pos;
                int dur = moveFrames(sqrtf((target.x - from.x) * (target.x - from.x) + (target.y - from.y) * (target.y - from.y)));
                opFrames++;
                float t = std::min(1.0f, (float)opFrames / dur);
                pos = {from.x + (target.x - from.x) * ease(t), from.y + (target.y - from.y) * ease(t)};
                if (opFrames >= dur) { pos = target; next(); }
                return;
            }
            case OP_PRESS:
                if (opFrames == 0 && (down || upFrames < 1)) return;   // the last click must be over first, or this one is lost
                if (opFrames == 0) {
                    if (getenv("AERODROME_DEMO_LOG")) {
                        Vector2 m = GetMousePosition();
                        printf("  press at %.0f,%.0f (game sees %.0f,%.0f) step \"%s\" down=%d prevOp=%s\n", pos.x, pos.y, m.x, m.y, stepTitle.c_str(),
                               IsMouseButtonDown(MOUSE_BUTTON_LEFT), opi > 0 ? ops[opi - 1].label.c_str() : "");
                    }
                    play(EV_MOUSE_DOWN, MOUSE_BUTTON_LEFT);
                    down = true;
                    releaseIn = 2;
                    ripple = 0;
                    ripplePos = pos;
                }
                if (++opFrames >= afterClick() + 2) next();
                return;
            case OP_KEY:
            case OP_CTRL_KEY:
                if (opFrames == 0 && (keyUpIn >= 0 || keyUpFrames < 1)) return;
                if (opFrames == 0) {
                    if (op.kind == OP_CTRL_KEY) { play(EV_KEY_DOWN, KEY_LEFT_CONTROL); ctrlHeld = 1; }
                    play(EV_KEY_DOWN, op.arg);
                    keyHeld = op.arg;
                    keyUpIn = 1;
                    keyBadge = op.label;
                    keyBadgeFrames = 50;
                }
                if (++opFrames >= afterClick() + 3) next();
                return;
            case OP_WAIT:
                if (++opFrames >= (mode == Test ? std::max(1, op.arg / 4) : op.arg)) next();
                return;
            case OP_CAPTION:
                if (opFrames == 0) { keyBadge = op.label; keyBadgeFrames = 70; }
                if (++opFrames >= (mode == Test ? 1 : 40)) next();
                return;
            case OP_SIGN: {
                // contracts until every airline stand has flights: an AVAILABLE line, without a problem
                // and without slots that find no stand, clicked like the player would
                int stands = 0;
                for (auto& s : ap.stands) if (s.use == 0) stands++;
                if (v3.standsInUse() >= stands) { next(); continue; }
                if (++signRounds > 30) { fail("could not fill every stand with contracts"); next(); continue; }
                int pick = -1;   // one whose card is on the screen now
                for (size_t i = 0; i < sim.offers.size() && pick < 0; i++) {
                    if (sim.offers[i].active) continue;
                    int conf = 0;
                    if (sim.offerProblem((int)i, &conf).empty() && conf == 0 && uiFind(TextFormat("OFFER %d", (int)i), nullptr)) pick = (int)i;
                }
                if (pick < 0 && ++waitFrames < 20) { signRounds--; return; }   // (the cards are sorted anew after every signature)
                waitFrames = 0;
                if (pick < 0) { fail("no contract left that fills the last stands"); next(); continue; }
                char lab[32];
                snprintf(lab, sizeof lab, "OFFER %d", pick);
                ops.insert(ops.begin() + opi, {{OP_MOVE_UI, 0, lab}, {OP_PRESS, 0, ""}, {OP_WAIT, 14, ""}});
                continue;
            }
            case OP_FASTFWD:   // the clock jumps ahead (to show the airport busy), as fast as the operations run
                if (opFrames == 0) { keyBadge = op.label; keyBadgeFrames = 80; }
                if (++opFrames == 2) {
                    int sp = sim.speedIdx;
                    sim.speedIdx = 4;
                    double target = floor(sim.now / 86400.0) * 86400.0 + op.arg * 60.0;
                    for (int i = 0; i < 20000 && sim.now < target; i++) sim.update(0.1f);
                    sim.speedIdx = sp;
                }
                if (opFrames >= (mode == Test ? 2 : 50)) next();
                return;
            default: next(); break;
        }
    }
    (void)in3d;
}

void DemoPlayer::beforeFrame(int state, CadEditor& cad, View3D& v3, Sim& sim, Airport& ap) {
    if (mode == Off || done) return;
    // what was pressed in the frames before goes up again
    if (!down) upFrames++;
    if (keyUpIn < 0) keyUpFrames++;
    if (releaseIn >= 0 && --releaseIn < 0) { play(EV_MOUSE_UP, MOUSE_BUTTON_LEFT); down = false; upFrames = 0; }
    if (keyUpIn >= 0 && --keyUpIn < 0) {
        play(EV_KEY_UP, keyHeld);
        if (ctrlHeld) { play(EV_KEY_UP, KEY_LEFT_CONTROL); ctrlHeld = 0; }
        keyUpFrames = 0;
    }
    if (ripple >= 0 && ++ripple > 16) ripple = -1;
    if (keyBadgeFrames > 0) keyBadgeFrames--;
    phaseFrames++;
    switch (phase) {
        case 0:   // the title, over the main menu
            if (phaseFrames > (mode == Test ? 2 : 80)) {
                phase = 1;
                phaseFrames = 0;
                ops = {{OP_MOVE_UI, 0, "TUTORIAL 2: FULL AIRPORT"}, {OP_PRESS, 0, ""}};
                opi = 0;
                opFrames = 0;
                stepTitle = "MAIN MENU: TUTORIAL 2";
            }
            break;
        case 1:   // the main menu
            if (state == 1) { phase = 2; stepSeen = -1; phaseFrames = 0; break; }
            runOps(cad, v3, sim, ap, false);
            if (phaseFrames > 300) { fail("the main menu did not open the tutorial"); phase = 4; }
            break;
        case 2: {   // the design map: TUTORIAL 2 step by step
            if (state == 2) { phase = 3; stepSeen = -1; phaseFrames = 0; ops.clear(); break; }
            if (cad.tutStep < 0) { fail("the tutorial ended on the design map"); phase = 4; break; }
            std::vector<TutStep> st = cad.tutSteps();
            if (cad.tutStep >= (int)st.size()) break;
            if (cad.tutStep != stepSeen) {
                stepSeen = cad.tutStep;
                stepNo = stepSeen + 1;
                stepCount = (int)st.size() + 6;
                const TutStep& s = st[stepSeen];
                planStep(s, true, s.progress ? s.progress() : 0);
                stepFrames = 0;
                idleFrames = 0;
            }
            stepFrames++;
            runOps(cad, v3, sim, ap, false);
            if (opi >= ops.size()) {
                // every click is made; the step should be done by now
                if (++idleFrames > (mode == Test ? 40 : 70)) {
                    fail("step " + std::to_string(stepNo) + " \"" + stepTitle + "\" did not complete");
                    idleFrames = 0;
                    ops = {{OP_KEY, KEY_F6, keyName(KEY_F6)}};
                    opi = 0;
                    opFrames = 0;
                }
            }
            break;
        }
        case 3: {   // the 3D view: contracts, then watching
            if (state != 2) { fail("left the 3D view"); phase = 4; break; }
            if (!v3.tutorialOn()) { phase = 4; phaseFrames = 0; break; }
            std::vector<TutStep> st = v3.tutSteps();
            int k = v3.tut;
            if (k != stepSeen) {
                stepSeen = k;
                stepNo = stepCount - 6 + k + 1;
                planStep(st[k], false, 0);
                stepFrames = 0;
                idleFrames = 0;
            }
            stepFrames++;
            runOps(cad, v3, sim, ap, true);
            if (opi >= ops.size()) {
                if (k + 1 >= (int)st.size()) { phase = 4; phaseFrames = 0; break; }   // the last step: only to look at
                if (++idleFrames > (mode == Test ? 40 : 80)) {
                    fail("3D step \"" + stepTitle + "\" did not complete");
                    idleFrames = 0;
                    v3.tut++;
                }
            }
            break;
        }
        case 4:   // the end
            if (phaseFrames == 1 && mode == Test) {
                check(v3, sim, ap);
                // then over the real screens: save, open the list, load - and the airport is as it was
                sim.paused = true;
                savedNow = sim.now;
                savedHandled = sim.handled;
                ops = {{OP_MOVE_UI, 0, "SAVE GAME"}, {OP_PRESS, 0, ""}, {OP_WAIT, 12, ""}, {OP_MOVE_UI, 0, "LOAD GAME"}, {OP_PRESS, 0, ""}, {OP_WAIT, 12, ""},
                       {OP_MOVE_UI, 0, "LOAD Full airport"}, {OP_PRESS, 0, ""}, {OP_WAIT, 40, ""}};
                opi = 0;
                opFrames = 0;
                stepTitle = "SAVE AND LOAD";
                phase = 5;
                phaseFrames = 0;
                break;
            }
            if (phaseFrames > (mode == Test ? 1 : 90)) done = true;
            stepTitle = failed ? "SOMETHING WENT WRONG" : "A FULL AIRPORT";
            break;
        case 5: {   // (the scripted test only)
            runOps(cad, v3, sim, ap, true);
            if (opi < ops.size() && phaseFrames < 900) break;
            bool ok = state == 2 && !sim.paused && sim.handled == savedHandled && fabs(sim.now - savedNow) < 120 && ap.stands.size() == 8 && sim.opened;
            report += std::string(ok ? "  ok    " : "  FAIL  ") + "saved and loaded over the menus: " + sim.clockText() + ", " + std::to_string(sim.handled) + " flights handled, " + std::to_string(sim.flights.size()) + " flights\n";
            if (!ok) failed = true;
            done = true;
            break;
        }
    }
    inject();
}

void DemoPlayer::inject() { play(EV_MOUSE_POS, (int)lroundf(pos.x), (int)lroundf(pos.y)); }

// The end of the scripted test: is the airport what the tutorial promised, and does it work?
void DemoPlayer::check(View3D& v3, Sim& sim, Airport& ap) {
    char b[256];
    auto expect = [&](bool ok, const char* what) {
        report += std::string(ok ? "  ok    " : "  FAIL  ") + what + "\n";
        if (!ok) failed = true;
    };
    report += "TUTORIAL 2 played click by click - the airport it built:\n";
    int jet = 0, bus = 0, stands = 0;
    for (auto& s : ap.stands) {
        if (s.use == 0) stands++;
        if (s.boarding == Boarding::Jetway) jet++;
        if (s.boarding == Boarding::Bus) bus++;
    }
    expect(ap.runways.size() == 2, "2 runways");
    expect(stands == 8 && jet == 4 && bus == 4, "8 stands: 4 with a jetway, 4 remote (bus)");
    expect(ap.terminals.size() == 1 && ap.terminals[0].floors.size() == 3, "a terminal with 3 floors");
    int dual = 0;
    for (auto& s : ap.stands) if (ap.standServes(s) == 3) dual++;
    expect(dual == 1, "a bridge to two floors: domestic and international flights on one stand");
    std::string reach = vehicleReachProblem(ap);
    expect(reach.empty(), reach.empty() ? "vehicles reach every stand on aprons and roads" : reach.c_str());
    if (!ap.terminals.empty()) {
        TermNav& nav = navFor(ap.terminals[0]);
        snprintf(b, sizeof b, "no design problem in the terminal (%d)", (int)nav.issues.size());
        expect(nav.issues.empty(), b);
        for (auto& is : nav.issues) report += "         F" + std::to_string(is.floor) + ": " + is.text + "\n";
    }
    snprintf(b, sizeof b, "every stand used: %d of %d", v3.standsInUse(), stands);
    expect(v3.standsInUse() == stands && stands > 0, b);
    // four hours of operations, as fast as it goes; aircraft and vehicles checked for overlaps on the way
    sim.speedIdx = 4;
    sim.paused = false;
    int aa = 0, vv = 0, samples = 0;
    std::vector<GroundOverlap> ov;
    for (int i = 0; i < 2400; i++) {
        sim.update(0.1f);
        if (i % 5) continue;
        sim.overlaps(ov);
        samples++;
        for (auto& o : ov) { if (!o.vehA && !o.vehB) aa++; if (o.vehA && o.vehB) vv++; }
    }
    snprintf(b, sizeof b, "on the ground: aircraft overlaps %d, vehicle overlaps %d of %d x %d checks", aa, vv, samples, (int)sim.vehicles.size());
    expect(aa == 0 && vv * 200 < samples * (int)sim.vehicles.size(), b);
    snprintf(b, sizeof b, "4 hours later: %d flights handled, %d trapped, %d unscreened, %d border breaches, %d left behind", sim.handled, sim.trapped,
             sim.secBreaches, sim.borderBreaches, sim.missedPax);
    expect(sim.handled > 0 && sim.trapped == 0 && sim.secBreaches == 0 && sim.borderBreaches == 0, b);
    report += failed ? "AUTOPLAY TEST FAILED\n" : "AUTOPLAY TEST PASSED\n";
}

void DemoPlayer::afterFrame(int state) {
    (void)state;
    if (mode == Off) return;
    if (mode == Test) return;   // nobody is watching: no pointer, no captions
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    if (phase == 0 || (phase == 4 && done)) {
        // the title card
        DrawRectangle(0, 0, (int)W, (int)H, Fade(BLACK, 0.55f));
        const char* t1 = "AERODROME  -  HOW TO PLAY";
        const char* t2 = "TUTORIAL 2: A FULL AIRPORT, CLICK BY CLICK";
        const char* t3 = "2 RUNWAYS   4 JETWAY STANDS   A 3-FLOOR TERMINAL   4 REMOTE STANDS   FLIGHTS ON EVERY STAND";
        txt(t1, W * 0.5f - txtW(t1, 4) * 0.5f, H * 0.36f, cDosYel, 4);
        txt(t2, W * 0.5f - txtW(t2, 2) * 0.5f, H * 0.36f + 56.0f * U, cDosCyan, 2);
        txt(t3, W * 0.5f - txtW(t3) * 0.5f, H * 0.36f + 86.0f * U, WHITE);
    }
    // the step being shown, at the bottom of the screen above the command line
    if (phase >= 1) {
        const char* cap = phase == 4 ? TextFormat("%s", stepTitle.c_str())
                                     : TextFormat("STEP %d / %d   %s", std::max(1, stepNo), std::max(1, stepCount), stepTitle.c_str());
        float cw = (float)txtW(cap, 2) + 24.0f * U, ch = 26.0f * U;
        float cx = (W - 190.0f * U) * 0.5f - cw * 0.5f, cy = H - 54.0f * U - ch - 10.0f * U;
        if (state == 2 || phase == 1) cx = W * 0.5f - cw * 0.5f;
        DrawRectangleRec({cx, cy, cw, ch}, Fade(BLACK, 0.78f));
        DrawRectangleLinesEx({cx, cy, cw, ch}, (float)U, cDosYel);
        txt(cap, cx + 12.0f * U, cy + 3.0f * U, cDosYel, 2);
        if (keyBadgeFrames > 0 && !keyBadge.empty()) {   // the key that was pressed
            float kw = (float)txtW(keyBadge.c_str(), 2) + 26.0f * U;
            Rectangle kr = {cx + cw * 0.5f - kw * 0.5f, cy - 40.0f * U, kw, 30.0f * U};
            DrawRectangleRounded(kr, 0.25f, 6, Fade(WHITE, 0.92f));
            DrawRectangleRoundedLinesEx(kr, 0.25f, 6, 2.0f * U, BLACK);
            txt(keyBadge.c_str(), kr.x + 13.0f * U, kr.y + 5.0f * U, BLACK, 2);
        }
    }
    // the click ring and the mouse pointer
    if (ripple >= 0) {
        float r = (6.0f + ripple * 2.2f) * U;
        DrawRing(ripplePos, r - 2.0f * U, r, 0, 360, 32, Fade(cDosYel, 1.0f - ripple / 17.0f));
    }
    if (phase >= 1 && phase <= 3) {
        float k = 1.15f * U;
        Vector2 p = pos;
        Vector2 a = p, b = {p.x, p.y + 19 * k}, c = {p.x + 5 * k, p.y + 14.5f * k}, d = {p.x + 13.5f * k, p.y + 13.5f * k};
        Color fill = down ? cDosYel : WHITE;
        DrawTriangle(a, b, c, fill);
        DrawTriangle(a, c, d, fill);
        DrawLineEx(a, b, 1.5f * U, BLACK);
        DrawLineEx(b, c, 1.5f * U, BLACK);
        DrawLineEx(c, d, 1.5f * U, BLACK);
        DrawLineEx(d, a, 1.5f * U, BLACK);
        Vector2 t0 = {p.x + 6 * k, p.y + 14 * k}, t1 = {p.x + 9.5f * k, p.y + 21 * k};
        DrawLineEx(t0, t1, 3.2f * k, BLACK);
        DrawLineEx(t0, t1, 1.6f * k, fill);
    }
    if (mode != Video) return;
    // the frame into the video: raw RGBA into ffmpeg
    Image img = grabScreen();
    if (!pipe && frames == 0) {
        frameW = img.width;
        frameH = img.height;
        char cmd[1024];
        snprintf(cmd, sizeof cmd,
                 "ffmpeg -y -loglevel error -f rawvideo -pixel_format rgba -video_size %dx%d -framerate 30 -i - "
                 "-vf \"scale='min(1600,iw)':-2\" -c:v libx264 -preset medium -crf 21 -pix_fmt yuv420p -movflags +faststart \"%s\"",
                 frameW, frameH, outFile.c_str());
#ifdef _WIN32
        pipe = _popen(cmd, "wb");
#else
        pipe = popen(cmd, "w");
#endif
        if (!pipe) fail("cannot start ffmpeg (is it on the PATH?)");
    }
    if (pipe && img.width == frameW && img.height == frameH) fwrite(img.data, 1, (size_t)frameW * frameH * 4, pipe);
    UnloadImage(img);
    frames++;
    if (done && pipe) {
#ifdef _WIN32
        _pclose(pipe);
#else
        pclose(pipe);
#endif
        pipe = nullptr;
        report += "video: " + std::to_string(frames) + " frames, " + std::to_string(frames / 30) + " s\n";
    }
}
