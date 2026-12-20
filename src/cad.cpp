// cad.cpp - the 2D design map (old CAD look: thin neon lines on black, DOS-blue chrome,
// side screen-menu, command line, crosshair cursor, grips on every corner).
#include "cad.h"
#include "economy.h"
#include "gfx.h"
#include "landside.h"
#include "navbar.h"
#include "sim.h"
#include "aircraft3d.h"
#include "ui.h"
#include "mobile.h"
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const float kPickPx = 8.0f;

static bool isAreaTool(Tool t) {
    return t == Tool::Taxiway || t == Tool::Apron || t == Tool::Terminal || t == Tool::FreeZone || t == Tool::VehiclePark || t == Tool::Tower;
}

static EntType toolEnt(Tool t) {
    switch (t) {
        case Tool::Runway: return EntType::Runway;
        case Tool::Taxiway: return EntType::Taxiway;
        case Tool::TaxiPath: return EntType::TaxiPath;
        case Tool::Apron: return EntType::Apron;
        case Tool::Stand: return EntType::Stand;
        case Tool::Terminal: return EntType::Terminal;
        case Tool::FreeZone: return EntType::FreeZone;
        case Tool::Road: return EntType::Road;
        case Tool::VehiclePark: return EntType::VehiclePark;
        case Tool::Tower: return EntType::Tower;
        default: return EntType::None;
    }
}

static gfx::Ico freeIcon(int kind) {
    static const gfx::Ico i[FK_KINDS] = {gfx::Ico::Walk, gfx::Ico::Car, gfx::Ico::Garage, gfx::Ico::Bus, gfx::Ico::Metro, gfx::Ico::Train, gfx::Ico::Taxi};
    return i[kind >= 0 && kind < FK_KINDS ? kind : 0];
}

static const char* toolName(Tool t) { return t == Tool::Select ? "SELECT" : typeName(toolEnt(t)); }
const char* joinName(int j) { return j == 1 ? "SQUARE" : j == 2 ? "MIDDLE" : j == 3 ? "45 DEG" : j == 4 ? "30 DEG" : "FREE"; }

static std::string num(float v, int dec = 1) {
    char b[32];
    snprintf(b, sizeof b, "%.*f", dec, v);
    return b;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void dashLine(Vector2 a, Vector2 b, float dash, float gap, Color c, float th) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float L = sqrtf(dx * dx + dy * dy);
    if (L < 1) return;
    if (L / (dash + gap) > 1500) { DrawLineEx(a, b, th, c); return; }
    dx /= L; dy /= L;
    for (float s = 0; s < L; s += dash + gap) {
        float e = fminf(L, s + dash);
        DrawLineEx({a.x + dx * s, a.y + dy * s}, {a.x + dx * e, a.y + dy * e}, th, c);
    }
}

static void centredText(const char* s, float cx, float cy, Color c) {
    txt(s, cx - txtW(s) * 0.5f, cy - 5.0f * U, c);
}

// ---------------------------------------------------------------- basics

void CadEditor::open(Airport* airport) {
    ap = airport;
    sel = {};
    pend.clear();
    undoStack.clear();
    redoStack.clear();
    cmdBuf.clear();
    editKey.clear();
    log.clear();
    tool = Tool::Select;
    if (termId >= 0) snapStep = snapOuter;
    termId = -1;
    tutStep = -1;
    tsel = {};
    jetGate = -1;
    dragging = false;
    carrying = false;
    sheet = SH_NONE;
    if (phone()) guideOn = false;   // (the checklist panel is for big screens; OPTIONS > GUIDE shows it)
    dirty = false;
    needFit = true;
    if (phone()) say("Drag the map with one finger, pinch to zoom. TOOLS = draw something, a tap on the map = change what is there. HELP explains.");
    else say("AIRPORT CAD ready.  F1 = help.  Pick a tool on the right or type a command (RUNWAY, TAXIWAY, APRON, STAND, TAXIPATH ...).");
}

void CadEditor::debugSelect(EntType t, int index) {
    sel = {};
    if (t == EntType::Runway && index < (int)ap->runways.size()) sel = {t, ap->runways[index].id};
    else if (t == EntType::Stand && index < (int)ap->stands.size()) sel = {t, ap->stands[index].id};
    else if (t == EntType::TaxiPath && index < (int)ap->paths.size()) sel = {t, ap->paths[index].id};
    else if (t != EntType::None && t != EntType::Runway && t != EntType::Stand && t != EntType::TaxiPath &&
             index < (int)ap->polys(t).size()) sel = {t, ap->polys(t)[index].id};
}

void CadEditor::debugView(Vec2 centre, float pxPerMetre) {
    cam = centre;
    zoom = pxPerMetre;
    needFit = false;
}

void CadEditor::layout() {
    float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
    float bar = navH(), top = bar + 16.0f * U, sideW = 190.0f * U, cmdH = 54.0f * U;   // under the bar that leads to the other screens
    topbar = {0, bar, W, top - bar};
    side = {W - sideW, top, sideW, H - top};
    cmdbar = {0, H - cmdH, W - sideW, cmdH};
    canvas = {0, top, W - sideW, H - top - cmdH};
}

Vector2 CadEditor::w2s(Vec2 w) const {
    return {canvas.x + canvas.width * 0.5f + (w.x - cam.x) * zoom, canvas.y + canvas.height * 0.5f - (w.y - cam.y) * zoom};
}

Vec2 CadEditor::s2w(Vector2 s) const {
    return {cam.x + (s.x - canvas.x - canvas.width * 0.5f) / zoom, cam.y - (s.y - canvas.y - canvas.height * 0.5f) / zoom};
}

void CadEditor::say(const char* fmt, ...) {
    char buf[256];
    va_list va;
    va_start(va, fmt);
    vsnprintf(buf, sizeof buf, fmt, va);
    va_end(va);
    log.push_back(buf);
    if (log.size() > 50) log.erase(log.begin());
    sayCount++;
    sayTime = GetTime();
}

void CadEditor::pushUndo() {
    undoStack.push_back(*ap);
    if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
    redoStack.clear();
    dirty = true;
}

void CadEditor::undo() {
    if (undoStack.empty()) { say("Nothing to undo."); return; }
    redoStack.push_back(*ap);
    *ap = undoStack.back();
    undoStack.pop_back();
    sel = {};
    tsel = {};
    jetGate = -1;
    pend.clear();
    dirty = true;
    say("Undo.");
}

void CadEditor::redo() {
    if (redoStack.empty()) { say("Nothing to redo."); return; }
    undoStack.push_back(*ap);
    *ap = redoStack.back();
    redoStack.pop_back();
    sel = {};
    tsel = {};
    jetGate = -1;
    pend.clear();
    dirty = true;
    say("Redo.");
}

void CadEditor::setTool(Tool t) {
    if (termId >= 0) snapStep = snapOuter;
    termId = -1;  // airport tools always leave the terminal-interior mode
    tsel = {};
    jetGate = -1;
    ttool = TTool::Select;
    if (t != Tool::Select) lastTool = t;
    tool = t;
    pend.clear();
    pendStart = Anchor{};
    if (t != Tool::Select) sel = {};
    dragging = false;
}

void CadEditor::zoomExtents() {
    Vec2 mn, mx;
    if (!ap->bounds(mn, mx)) {
        cam = {0, 0};
        zoom = canvas.width / 4000.0f;
        return;
    }
    cam = (mn + mx) * 0.5f;
    float w = fmaxf(mx.x - mn.x, 100.0f), h = fmaxf(mx.y - mn.y, 100.0f);
    zoom = fminf(canvas.width / (w * 1.15f), canvas.height / (h * 1.15f));
}

std::string CadEditor::newName(EntType t) const {
    if (t == EntType::Apron) {
        for (char c = 'A'; c <= 'Z'; c++) {
            std::string n(1, c);
            if (!ap->nameUsed(n)) return n;
        }
    }
    const char* prefix = t == EntType::FreeZone ? freeKind(freeType).prefix : t == EntType::Taxiway ? "TWY" : t == EntType::Terminal ? "T" : t == EntType::TaxiPath ? "TP"
                       : t == EntType::Apron ? "AP" : t == EntType::Stand ? "S" : t == EntType::Road ? "RD"
                       : t == EntType::VehiclePark ? "VP" : t == EntType::Tower ? "TWR" : "FZ";
    for (int i = 1;; i++) {
        std::string n = prefix + std::to_string(i);
        if (!ap->nameUsed(n)) return n;
    }
}

void CadEditor::say1(const std::string& s) { say("%s", s.c_str()); }

// A taxi path for every stand that has none: straight back to the path behind it.
void CadEditor::joinStands() {
    if (termId >= 0) leaveTerminal();
    pushUndo();
    std::vector<std::string> left;
    int n = linkStands(*ap, &left);
    if (!n) undoStack.pop_back();
    else dirty = true;
    std::string l;
    for (size_t i = 0; i < left.size() && i < 8; i++) l += (i ? ", " : "") + left[i];
    if (n) say("%d stand(s) joined to the taxi path behind them.%s%s  (Ctrl+Z takes it back)", n, left.empty() ? "" : " No path within 160 m behind: ", l.c_str());
    else if (!left.empty()) say("No stand joined: there is no taxi path within 160 m straight behind %s - draw one along the apron first.", l.c_str());
    else say("Every stand has a taxi path.");
}

// ---------------------------------------------------------------- snapping / picking

Snap CadEditor::snapPoint(Vec2 raw, bool pathMode, const Vec2* orthoBase, Sel ex) const {
    Snap s;
    s.p = raw;
    float tol = kPickPx * 1.5f * U / zoom;
    auto skip = [&](EntType t, int id) { return ex.type == t && ex.id == id; };

    // Direction constraint from the previous point: the extension / perpendicular of the
    // previous segment (tracking) or a global 90 / 45 degree angle lock.
    bool hasDir = false;
    Vec2 cdir;
    int ckind = 0;
    if (orthoBase) {
        Vec2 d = raw - *orthoBase;
        float L = len(d);
        if (L > 1e-3f) {
            if (trackOn)
                for (auto& td : trackDirs)
                    if (fabsf(dot(d, td)) / L > 0.9925f) { cdir = td; hasDir = true; ckind = 8; break; }
            if (!hasDir && angleStep > 0) {
                float st = rad((float)angleStep);
                float a = roundf(atan2f(d.y, d.x) / st) * st;
                cdir = {cosf(a), sinf(a)};
                hasDir = true;
                ckind = 7;
            }
        }
    }
    // Distance from the cursor to segment ab. With a direction constraint the candidate is
    // where the constrained line crosses ab, so the angle is kept while attaching.
    bool viaDir = false;
    auto onSeg = [&](Vec2 a, Vec2 b, float& t) -> float {
        viaDir = false;
        if (hasDir) {
            Vec2 e = b - a;
            float den = cross(e, cdir);
            if (fabsf(den) > 1e-4f * len(e)) {
                float tt = cross(*orthoBase - a, cdir) / den;
                if (tt >= 0 && tt <= 1) {
                    float d = dist(raw, a + e * tt);
                    if (d < tol * 2.0f) { t = tt; viaDir = true; return d * 0.5f; }
                }
            }
        }
        return distPointSeg(raw, a, b, &t);
    };

    if (pathMode) {
        // Anchor targets, strongest first: stand entrances, path nodes, runway heads, along a path, runway centreline.
        float best = tol;
        for (auto& st : ap->stands) {
            float d = dist(raw, st.entrance());
            if (d < best) { best = d; s.p = st.entrance(); s.kind = 4; s.anchor = {AnchorType::StandEntry, st.id, 0, 0}; }
        }
        if (s.kind) return s;
        for (auto& p : ap->paths) {
            if (skip(EntType::TaxiPath, p.id)) continue;
            int n = (int)p.pts.size();
            for (int i = 0; i < n; i++) {
                float d = dist(raw, p.pts[i]);
                if (d < best) {
                    best = d; s.p = p.pts[i]; s.kind = 5;
                    s.anchor = {AnchorType::PathJoin, p.id, std::min(i, n - 2), i == n - 1 ? 1.0f : 0.0f};
                }
            }
        }
        if (s.kind) return s;
        for (auto& r : ap->runways) {
            if (dist(raw, r.a) < best) { best = dist(raw, r.a); s.p = r.a; s.kind = 3; s.anchor = {AnchorType::RunwayCL, r.id, 0, 0.0f}; }
            if (dist(raw, r.b) < best) { best = dist(raw, r.b); s.p = r.b; s.kind = 3; s.anchor = {AnchorType::RunwayCL, r.id, 0, 1.0f}; }
        }
        if (s.kind) return s;
        const TaxiPath* onPath = nullptr;
        for (auto& p : ap->paths) {
            if (skip(EntType::TaxiPath, p.id)) continue;
            for (int i = 0; i + 1 < (int)p.pts.size(); i++) {
                float t = 0;
                float d = onSeg(p.pts[i], p.pts[i + 1], t);
                if (d < best) { best = d; s.p = lerp(p.pts[i], p.pts[i + 1], t); s.kind = 6; s.anchor = {AnchorType::PathJoin, p.id, i, t}; onPath = &p; }
            }
        }
        if (s.kind && onPath && orthoBase) {
            // Coming from point A: where a square, middle, 45 or 30 degree join would meet this
            // segment. With JOIN FREE the nearest one pulls the cursor; a set JOIN mode always takes its own.
            int i = s.anchor.seg;
            Vec2 a = onPath->pts[i], e = onPath->pts[i + 1] - a;
            float L = len(e);
            if (L > 8.0f) {
                Vec2 u = e / L, ab = *orthoBase - a;
                float foot = dot(ab, u), h = fabsf(cross(u, ab));
                float side = s.anchor.t * L >= foot ? 1.0f : -1.0f;   // the cursor's side of the foot
                Anchor ja[5];
                // A taxiway line is cut into sections at every junction: a join point is looked for
                // on any section lying on the same straight line, not only the one under the cursor.
                auto put = [&](int k, float along) {
                    Vec2 q = a + u * along;
                    for (auto& p : ap->paths) {
                        if (skip(EntType::TaxiPath, p.id)) continue;
                        for (int j = 0; j + 1 < (int)p.pts.size(); j++) {
                            Vec2 f = p.pts[j + 1] - p.pts[j];
                            float fl = len(f), t = 0;
                            if (fl < 1.0f || fabsf(cross(u, f / fl)) > 0.02f) continue;
                            if (distPointSeg(q, p.pts[j], p.pts[j + 1], &t) > 0.5f) continue;
                            if (t * fl < 3.0f) t = 0;           // that close to a junction: the junction itself
                            else if ((1 - t) * fl < 3.0f) t = 1;
                            s.jc[k] = lerp(p.pts[j], p.pts[j + 1], t);
                            s.jcOk[k] = true;
                            ja[k] = {AnchorType::PathJoin, p.id, j, t};
                            return;
                        }
                    }
                };
                if (h > 2.0f) put(1, foot);
                put(2, L * 0.5f);   // the middle of the section between the junctions either side
                if (h > 2.0f) { put(3, foot + side * h); put(4, foot + side * h * 1.7320508f); }
                int take = 0;
                if (joinMode > 0) take = s.jcOk[joinMode] ? joinMode : 0;
                else {
                    float bd = tol * 1.3f;
                    for (int k = 1; k <= 4; k++)
                        if (s.jcOk[k] && dist(raw, s.jc[k]) < bd) { bd = dist(raw, s.jc[k]); take = k; }
                }
                if (take) { s.join = take; s.p = s.jc[take]; s.anchor = ja[take]; }
            }
        }
        if (s.kind) return s;
        for (auto& r : ap->runways) {
            float t = 0;
            float d = onSeg(r.a, r.b, t);
            if (d < best) {
                float L = r.length();
                if (snapOn && !viaDir && L > 1) t = clampf(roundf(t * L / snapStep) * snapStep / L, 0, 1);
                best = d; s.p = lerp(r.a, r.b, t); s.kind = 3; s.anchor = {AnchorType::RunwayCL, r.id, 0, t};
            }
        }
        if (s.kind) return s;
    }

    if (osnapOn) {
        float best = kPickPx * U / zoom;
        auto cand = [&](Vec2 p) {
            float d = dist(raw, p);
            if (d < best) { best = d; s.p = p; s.kind = 2; }
        };
        for (auto& r : ap->runways) {
            if (skip(EntType::Runway, r.id)) continue;
            Vec2 c[4];
            r.corners(c);
            for (auto& p : c) cand(p);
            cand(r.a); cand(r.b);
        }
        for (auto t : {EntType::Taxiway, EntType::Apron, EntType::Terminal, EntType::FreeZone, EntType::VehiclePark, EntType::Tower})
            for (auto& a : ap->polys(t)) {
                if (skip(t, a.id)) continue;
                for (auto& p : a.pts) cand(p);
            }
        for (auto& p : ap->roads) {
            if (skip(EntType::Road, p.id)) continue;
            for (auto& q : p.pts) cand(q);
        }
        for (auto& st : ap->stands) {
            if (skip(EntType::Stand, st.id)) continue;
            Vec2 c[4];
            st.corners(c);
            for (auto& p : c) cand(p);
            cand(st.entrance());
        }
        for (auto& p : ap->paths) {
            if (skip(EntType::TaxiPath, p.id)) continue;
            for (auto& q : p.pts) cand(q);
        }
        for (auto& t : ap->terminals) for (auto& f : t.floors) if (!(ex.type == EntType::None && t.id == termId && tsel.kind == 4)) for (auto& p : f.outline) cand(p);
        if (const Floor* fl = curFloor()) {  // terminal-interior mode: zone and wall corners
            for (auto& z : fl->zones) {
                if (ex.type == EntType::None && ex.id == z.id) continue;
                for (auto& q : z.pts) cand(q);
            }
            for (auto& w : fl->walls) {
                if (ex.type == EntType::None && ex.id == w.id) continue;
                for (auto& q : w.pts) cand(q);
            }
        }
        if (s.kind) return s;
    }

    Vec2 p = raw;
    if (hasDir) {
        float sl = dot(raw - *orthoBase, cdir);
        if (snapOn) sl = roundf(sl / snapStep) * snapStep;
        p = *orthoBase + cdir * sl;
        s.kind = ckind;
    } else if (snapOn) {
        p.x = roundf(p.x / snapStep) * snapStep;
        p.y = roundf(p.y / snapStep) * snapStep;
        s.kind = 1;
    }
    s.p = p;
    return s;
}

Sel CadEditor::pick(Vec2 w) const {
    std::vector<Sel> all = pickAll(w);
    return all.empty() ? Sel{} : all[0];
}

// everything under the point, the one a click takes first at the front (touch: the nearest first)
std::vector<Sel> CadEditor::pickAll(Vec2 w) const {
    struct Hit { Sel s; float d; };
    std::vector<Hit> hits;
    float tol = std::max(kPickPx * U, mobileFinger() * 0.3f) / zoom;   // (touch: a fingertip's reach)
    auto lineDist = [&](const std::vector<Vec2>& pts) {
        float best = 1e30f;
        for (size_t i = 0; i + 1 < pts.size(); i++) best = std::min(best, distPointSeg(w, pts[i], pts[i + 1]));
        return best;
    };
    if (visible(EntType::Stand))
        for (auto& s : ap->stands) {
            Vec2 d = w - s.pos;
            float dx = std::max(0.0f, fabsf(dot(d, s.nose())) - s.length * 0.5f), dy = std::max(0.0f, fabsf(dot(d, s.side())) - s.width * 0.5f);
            if (dx <= tol && dy <= tol) hits.push_back({{EntType::Stand, s.id}, hypotf(dx, dy)});
        }
    if (visible(EntType::TaxiPath))
        for (auto& p : ap->paths)
            if (float d = lineDist(p.pts); d <= tol * 1.2f) hits.push_back({{EntType::TaxiPath, p.id}, d});
    if (visible(EntType::Runway))
        for (auto& r : ap->runways) {
            Vec2 d = r.dir();
            float u = dot(w - r.a, d), v = dot(w - r.a, perp(d));
            float du = std::max(0.0f, std::max(-u, u - r.length())), dv = std::max(0.0f, fabsf(v) - r.width * 0.5f);
            if (du <= tol && dv <= tol) hits.push_back({{EntType::Runway, r.id}, hypotf(du, dv)});
        }
    if (visible(EntType::Road))
        for (auto& p : ap->roads)
            if (float d = lineDist(p.pts); d <= tol * 1.2f) hits.push_back({{EntType::Road, p.id}, d});
    for (auto t : {EntType::Tower, EntType::VehiclePark, EntType::Terminal, EntType::Taxiway, EntType::Apron, EntType::FreeZone}) {
        if (!visible(t)) continue;
        for (auto& a : ap->polys(t)) {
            float d = 1e30f;
            size_t n = a.pts.size();
            for (size_t i = 0; i < n; i++) d = std::min(d, distPointSeg(w, a.pts[i], a.pts[(i + 1) % n]));
            if (pointInPoly(w, a.pts)) d = std::min(d, tol);   // inside: as near as its edge can be, behind what lies on it
            if (d <= tol) hits.push_back({{t, a.id}, d});
        }
    }
    if (mobileOn()) std::stable_sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) { return x.d < y.d; });
    std::vector<Sel> out;
    for (auto& h : hits) out.push_back(h.s);
    return out;
}

void CadEditor::buildGrips() {
    grips.clear();
    if (termId >= 0) { termBuildGrips(); return; }
    if (!sel.valid()) return;
    switch (sel.type) {
        case EntType::Runway: {
            const Runway* r = ap->findRunway(sel.id);
            if (!r) { sel = {}; break; }
            grips.push_back({r->a, G_VERTEX, 0});
            grips.push_back({r->b, G_VERTEX, 1});
            grips.push_back({(r->a + r->b) * 0.5f + perp(r->dir()) * (r->width * 0.5f), G_WIDTH, 0});
            break;
        }
        case EntType::Stand: {
            const Stand* s = ap->findStand(sel.id);
            if (!s) { sel = {}; break; }
            grips.push_back({s->pos + s->nose() * (s->length * 0.5f + 16.0f * U / zoom), G_ROTATE, 0});
            grips.push_back({s->pos - s->nose() * (s->length * 0.5f), G_LENGTH, 0});   // on the tail edge: the front stays put
            grips.push_back({s->pos + s->side() * (s->width * 0.5f), G_WIDTH, 0});
            grips.push_back({s->pos - s->side() * (s->width * 0.5f), G_WIDTH, 1});
            break;
        }
        case EntType::Road:
        case EntType::TaxiPath: {
            const TaxiPath* p = sel.type == EntType::Road ? ap->findRoad(sel.id) : ap->findPath(sel.id);
            if (!p) { sel = {}; break; }
            for (int i = 0; i < (int)p->pts.size(); i++) grips.push_back({p->pts[i], G_VERTEX, i});
            for (int i = 0; i + 1 < (int)p->pts.size(); i++) grips.push_back({(p->pts[i] + p->pts[i + 1]) * 0.5f, G_MID, i});
            break;
        }
        default: {
            const PolyArea* a = ap->findPoly(sel.type, sel.id);
            if (!a) { sel = {}; break; }
            int n = (int)a->pts.size();
            for (int i = 0; i < n; i++) grips.push_back({a->pts[i], G_VERTEX, i});
            for (int i = 0; i < n; i++) grips.push_back({(a->pts[i] + a->pts[(i + 1) % n]) * 0.5f, G_MID, i});
            break;
        }
    }
}

// touch: does a finger pressed at px grab something (a grip, or the selected object itself)?
bool CadEditor::touchDragAt(Vector2 px) const {
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    if (!selecting) return false;
    if (gripAt(px) >= 0) return true;
    Vec2 w = s2w(px);
    if (termId >= 0) { TSel t = termPick(w); return tsel.kind && t.kind == tsel.kind && t.id == tsel.id; }
    Sel s = pick(w);
    return sel.valid() && s.type == sel.type && s.id == sel.id;
}
static CadEditor* gTouchCad = nullptr;
static bool cadDragHere(Vector2 p) { return gTouchCad && gTouchCad->touchDragAt(p); }

int CadEditor::gripAt(Vector2 px) const {
    int best = -1;
    float bd = std::max(kPickPx * U, mobileFinger() * 0.5f);   // touch: a fingertip's reach
    for (int i = 0; i < (int)grips.size(); i++) {
        Vector2 g = w2s(grips[i].pos);
        float d = fmaxf(fabsf(g.x - px.x), fabsf(g.y - px.y));
        if (grips[i].kind != G_VERTEX) d += 0.5f;  // corners win ties
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

float CadEditor::standRotFromMouse(Vec2 centre, int excludeId) const {
    Vec2 d = mouseWorld - centre;
    if (len(d) < 0.5f) { rotWhy.clear(); return lastStandRot; }
    return snapStandRot(centre, atan2f(d.y, d.x), excludeId);
}

static float angDiff(float a, float b) {
    float d = fmodf(a - b, 2 * kPi);
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    return d;
}

float CadEditor::snapStandRot(Vec2 c, float a, int excludeId) const {
    rotWhy.clear();
    if (!snapOn) return a;
    struct Cand { float ang; std::string why; };
    std::vector<Cand> cs;
    // the nearest edge of a terminal, then of an apron: a stand square to it (nose in) or along it
    auto edgeOf = [&](EntType t, const char* nm) {
        float bd = 400;
        Vec2 be{0, 0};
        for (auto& p : ap->polys(t)) {
            size_t n = p.pts.size();
            for (size_t i = 0; i < n; i++) {
                float d = distPointSeg(c, p.pts[i], p.pts[(i + 1) % n]);
                if (d < bd) { bd = d; be = p.pts[(i + 1) % n] - p.pts[i]; }
            }
        }
        if (len(be) < 1) return;
        float e = atan2f(be.y, be.x);
        cs.push_back({e + kPi / 2, std::string("SQUARE TO ") + nm});
        cs.push_back({e - kPi / 2, std::string("SQUARE TO ") + nm});
        cs.push_back({e, std::string("ALONG ") + nm});
        cs.push_back({e + kPi, std::string("ALONG ") + nm});
    };
    edgeOf(EntType::Terminal, "TERMINAL");
    // the nearest other stand: the same heading (a row) or the opposite one (two rows nose to nose)
    const Stand* ns = nullptr;
    float nd = 300;
    for (auto& s : ap->stands) {
        if (s.id == excludeId) continue;
        float d = dist(s.pos, c);
        if (d > 0.5f && d < nd) { nd = d; ns = &s; }
    }
    if (ns) {
        cs.push_back({ns->rot, "SAME AS STAND " + ns->name});
        cs.push_back({ns->rot + kPi, "FACING STAND " + ns->name});
    }
    edgeOf(EntType::Apron, "APRON EDGE");
    const Cand* best = nullptr;
    float bd = rad(6);
    for (auto& k : cs) {   // the closest within 6 deg; on a tie the terminal comes first
        float d = fabsf(angDiff(a, k.ang));
        if (d < bd - 1e-4f) { bd = d; best = &k; }
    }
    if (best) {
        rotWhy = best->why;
        return a - angDiff(a, best->ang);
    }
    float st = rad((float)std::max(1, standAngle));
    rotWhy = TextFormat("%d DEG STEPS", standAngle);
    return roundf(a / st) * st;
}

Vec2 CadEditor::rowEnd(Vec2 a, Vec2 raw) const {
    Vec2 d = raw - a;
    float L = len(d);
    if (L < 0.5f) return raw;
    // the row runs square to the noses: snap the noses, turn back by 90 deg
    float r = snapStandRot(a, atan2f(d.y, d.x) + kPi / 2) - kPi / 2;
    if (snapOn) L = std::max(snapStep, roundf(L / snapStep) * snapStep);
    return a + Vec2{cosf(r), sinf(r)} * L;
}

bool CadEditor::standClash(const Stand& s, int ignoreId) const {
    for (auto& o : ap->stands)
        if (o.id != ignoreId && standsOverlap(s, o)) return true;
    Vec2 c[4];
    s.corners(c);
    return !underUpperFloor(*ap, std::vector<Vec2>(c, c + 4)).empty();
}

bool CadEditor::refuseUnder(const std::string& what, const std::string& floor) {
    if (floor.empty()) return false;
    say("NOT POSSIBLE: %s cannot lie under %s, which reaches out over the apron here. Only an apron and service roads can.", what.c_str(), floor.c_str());
    pend.clear();
    return true;
}

// A stand of a row or a copy goes only where its middle and its rear corners lie on an apron.
static bool standOnApron(const Airport& ap, const Stand& s) {
    Vec2 r = s.pos - s.nose() * (s.length * 0.5f - 1.0f), w = s.side() * (s.width * 0.5f - 1.0f);
    if (ap.apronAt(s.pos) < 0 || ap.apronAt(r + w) < 0 || ap.apronAt(r - w) < 0) return false;
    Vec2 k[4];   // and not on a vehicle park or a terminal
    s.corners(k);
    for (auto t : {EntType::VehiclePark, EntType::Terminal, EntType::Tower})
        for (auto& p : ap.polys(t)) {
            if (pointInPoly(s.pos, p.pts)) return false;
            for (auto& q : k) if (pointInPoly(q - (q - s.pos) * 0.05f, p.pts)) return false;
        }
    return true;
}

// STANDS+ [m]: every stand (or the selected one) m metres longer at its tail end, the front edge
// staying at the terminal - room in front of the noses. A stand that would leave its apron or run
// into another stand, a vehicle park or a building is left as it is.
void CadEditor::longerStands(float m, bool all) {
    m = clampf(m, 1, 30);
    std::vector<int> ids;
    if (!all && sel.type == EntType::Stand && ap->findStand(sel.id)) ids.push_back(sel.id);
    else for (auto& s : ap->stands) ids.push_back(s.id);
    if (ids.empty()) { say("STANDS+: there is no stand yet."); return; }
    pushUndo();
    int done = 0;
    std::string kept;
    for (int id : ids) {
        Stand* s = ap->findStand(id);
        if (!s) continue;
        Stand t = *s;
        t.pos -= t.nose() * (m * 0.5f);
        t.length += m;
        if (t.length > 120 || !standOnApron(*ap, t) || standClash(t, t.id)) { kept += (kept.empty() ? "" : " ") + s->name; continue; }
        *s = t;
        done++;
    }
    ap->resolve();
    if (kept.size() > 120) kept = kept.substr(0, 117) + "...";
    say("STANDS+%.0f: %d stand(s) %.0f m longer at the tail, the front kept at the terminal.%s%s UNDO takes it back.", m, done, m,
        kept.empty() ? "" : " No room behind: ", kept.c_str());
}

std::vector<Stand> CadEditor::rowStands(Vec2 a, Vec2 b, Vec2 sidePt, std::vector<bool>& ok) const {
    std::vector<Stand> out;
    ok.clear();
    Vec2 d = b - a;
    float L = len(d);
    if (L < 1) return out;
    Vec2 u = d * (1.0f / L), n = perp(u);
    if (dot(sidePt - a, n) < 0) n = n * -1.0f;
    float w, l;
    standSizeForCode(standCode, w, l);
    float pitch = w + rowGap;
    int cnt = L < w ? 1 : std::min(60, (int)floorf((L - w) / pitch + 1.001f));
    float off = (L - (w + (cnt - 1) * pitch)) * 0.5f;   // the row sits in the middle of the line
    for (int i = 0; i < cnt; i++) {
        Stand s;
        s.code = standCode;
        s.width = w;
        s.length = l;
        s.rot = atan2f(-n.y, -n.x);   // noses on the line, pointing at it
        s.pos = a + u * (off + w * 0.5f + i * pitch) + n * (l * 0.5f);
        s.apronId = ap->apronAt(s.pos);
        out.push_back(s);
        ok.push_back(standOnApron(*ap, s) && !standClash(s, -1));
    }
    return out;
}

void CadEditor::addStandNamed(Stand s) {
    int apron = ap->apronAt(s.pos);
    const PolyArea* a = apron >= 0 ? ap->findPoly(EntType::Apron, apron) : nullptr;
    for (int i = 1;; i++) {
        s.name = (a ? a->name : std::string("S")) + std::to_string(i);
        if (!ap->nameUsed(s.name)) break;
    }
    ap->stands.push_back(s);
}

void CadEditor::createRow(Vec2 a, Vec2 b, Vec2 sidePt) {
    std::vector<bool> ok;
    std::vector<Stand> rs = rowStands(a, b, sidePt, ok);
    int good = 0;
    for (bool k : ok) good += k;
    if (!good) { say("No stand of this row fits: each needs its middle and its rear on an apron, clear of stands, vehicle parks and terminals."); pend.clear(); return; }
    pushUndo();
    for (size_t i = 0; i < rs.size(); i++) {
        if (!ok[i]) continue;
        rs[i].id = ap->newId();
        addStandNamed(rs[i]);
    }
    ap->resolve();
    lastStandRot = rs[0].rot;
    float w = rs[0].width, l = rs[0].length;
    say("STAND ROW: %d stand(s) of code %c, %.0f x %.0f m, %.0f m apart, heading %.0f.%s", good, standCode, w, l, rowGap,
        rs[0].heading(), good < (int)rs.size() ? TextFormat("  %d left out (off the apron or in the way).", (int)rs.size() - good) : "");
    pend.clear();
}

int CadEditor::copyStand(int standId, int dir, bool fill) {
    const Stand* p = ap->findStand(standId);
    if (!p) return 0;
    Stand proto = *p;
    if (proto.boarding == Boarding::Jetway) {   // a bridge belongs to one stand: the copies board by stairs
        proto.boarding = Boarding::StairCar;
        proto.gateId = -1;
        proto.gate2Id = -1;
    }
    pushUndo();
    int added = 0;
    for (int sg : {dir, -dir}) {
        Stand cur = proto;
        for (int k = 0; k < (fill ? 60 : 1); k++) {
            Stand nx = cur;
            nx.pos = cur.pos + cur.side() * ((cur.width + rowGap) * (float)sg);
            if (!standOnApron(*ap, nx) || standClash(nx, -1)) break;
            nx.id = ap->newId();
            addStandNamed(nx);
            added++;
            cur = nx;
        }
        if (!fill) break;
    }
    if (!added) { undoStack.pop_back(); return 0; }
    ap->resolve();
    return added;
}

void CadEditor::setStandLength(Stand& s, float length) {
    Vec2 front = s.front();
    s.length = clampf(length, 10, 120);
    s.pos = front - s.nose() * (s.length * 0.5f);
    s.code = standCodeForSize(s.width, s.length);
}

void CadEditor::applyDrag(Vec2 w) {
    if (termId >= 0) { termApplyDrag(w); return; }
    *ap = dragBase;
    Vec2 d = w - dragStart;
    if (snapOn) { d.x = roundf(d.x / snapStep) * snapStep; d.y = roundf(d.y / snapStep) * snapStep; }
    int gi = dragGrip.index;

    switch (sel.type) {
        case EntType::Runway: {
            Runway* r = ap->findRunway(sel.id);
            if (!r) break;
            if (dragGrip.kind == G_VERTEX) {
                Vec2& head = gi == 0 ? r->a : r->b;
                Vec2 other = gi == 0 ? r->b : r->a;
                Vec2 p = snapPoint(w, false, &other, sel).p;
                if (dist(p, other) >= 20) head = p;
            } else if (dragGrip.kind == G_WIDTH) {
                float v = fabsf(dot(w - r->a, perp(r->dir())));
                r->width = clampf(roundf(v * 2), 10, 120);
            } else {
                r->a += d; r->b += d;
            }
            break;
        }
        case EntType::Stand: {
            Stand* s = ap->findStand(sel.id);
            if (!s) break;
            if (dragGrip.kind == G_ROTATE) s->rot = standRotFromMouse(s->pos, s->id);
            // sizes in round figures: 5 m steps with SNAP on, whole metres without
            float q = snapOn ? 5.0f : 1.0f;
            if (dragGrip.kind == G_WIDTH) { s->width = clampf(roundf(fabsf(dot(w - s->pos, s->side())) * 2 / q) * q, 10, 120); s->code = standCodeForSize(s->width, s->length); }
            else if (dragGrip.kind == G_LENGTH) setStandLength(*s, std::max(10.0f, roundf(dot(s->front() - w, s->nose()) / q) * q));
            else s->pos += d;
            break;
        }
        case EntType::Road: {  // service road: plain polyline, no anchors
            TaxiPath* p = ap->findRoad(sel.id);
            if (!p) break;
            int n = (int)p->pts.size();
            if (dragGrip.kind == G_MID) p->pts.insert(p->pts.begin() + gi + 1, snapPoint(w, false, nullptr, sel).p);
            else if (dragGrip.kind == G_VERTEX && gi >= 0 && gi < n) p->pts[gi] = snapPoint(w, false, nullptr, sel).p;
            else if (dragGrip.kind == G_MOVE) for (auto& q : p->pts) q += d;
            break;
        }
        case EntType::TaxiPath: {
            TaxiPath* p = ap->findPath(sel.id);
            if (!p) break;
            int n = (int)p->pts.size();
            if (dragGrip.kind == G_MID) {
                p->pts.insert(p->pts.begin() + gi + 1, snapPoint(w, false, nullptr, sel).p);
            } else if (dragGrip.kind == G_VERTEX && gi >= 0 && gi < n) {
                if (gi == 0 || gi == n - 1) {
                    Snap sn = snapPoint(w, true, nullptr, sel);
                    p->pts[gi] = sn.p;
                    (gi == 0 ? p->start : p->end) = sn.anchor;
                } else {
                    p->pts[gi] = snapPoint(w, false, nullptr, sel).p;
                }
            }
            break;
        }
        default: {
            PolyArea* a = ap->findPoly(sel.type, sel.id);
            if (!a) break;
            int n = (int)a->pts.size();
            if (dragGrip.kind == G_VERTEX && gi >= 0 && gi < n) a->pts[gi] = snapPoint(w, false, nullptr, sel).p;
            else if (dragGrip.kind == G_MID) a->pts.insert(a->pts.begin() + gi + 1, snapPoint(w, false, nullptr, sel).p);
            else if (dragGrip.kind == G_MOVE) {
                for (auto& q : a->pts) q += d;
                if (sel.type == EntType::Apron)
                    for (auto& s : ap->stands) if (s.apronId == a->id) s.pos += d;
                if (sel.type == EntType::Terminal) shiftTerminalContents(*a, d);
            }
            break;
        }
    }
    ap->normalizeJoins();  // a path end dropped onto the middle of another path splits it
    // not under an upper floor that reaches out over the apron (nor such a floor over a stand)
    bool own = false;
    for (auto& t : ap->terminals) for (auto& f : t.floors) if (!f.outline.empty()) own = true;
    if (!own) return;
    std::vector<std::string> bad = overhangProblems(*ap);
    if (bad.size() <= overhangProblems(dragBase).size()) return;
    *ap = dragBase;
    if (!dragRefused) { dragRefused = true; say("NOT POSSIBLE: %s", bad[0].c_str()); }
}

// ---------------------------------------------------------------- creating things

void CadEditor::createArea(std::vector<Vec2> pts) {
    EntType t = toolEnt(tool);
    if (pts.size() < 3 || fabsf(polyArea(pts)) < 1.0f) { say("Shape is too small - ignored."); pend.clear(); return; }
    if ((t == EntType::VehiclePark || t == EntType::Tower || t == EntType::Terminal) && refuseUnder(std::string("A ") + typeName(t), underUpperFloor(*ap, pts))) return;
    pushUndo();
    PolyArea a;
    a.id = ap->newId();
    a.name = newName(t);
    a.pts = std::move(pts);
    a.height = 15;
    if (t == EntType::VehiclePark) a.kind = vparkKind;
    if (t == EntType::FreeZone) a.kind = freeType;
    if (t == EntType::Tower) a.height = 45;
    float area = fabsf(polyArea(a.pts));
    ap->polys(t).push_back(a);
    ap->resolve();
    say("%s %s created: %d corners, %.0f m2.", typeName(t), a.name.c_str(), (int)a.pts.size(), area);
    if (t == EntType::VehiclePark) {
        if (isDepot(a.kind)) say("FUEL DEPOT: %d tank(s), holds %.0f t of jet fuel. Fuel trucks refill here; buy fuel in the CFO office (FUEL tab).", depotTanks(a.pts), depotTanks(a.pts) * kTankKg / 1000);
        else say("VEHICLE PARK: every kind of vehicle (buses, fuel trucks, tugs, stairs, baggage) parks here. KIND in the properties panel turns it into a FUEL DEPOT.");
    }
    if (t == EntType::FreeZone && a.kind != FK_PLAIN) {
        const LandPlan& pl = landPlan(*ap);
        for (auto& k : pl.places) if (k.id == a.id) {
            if (!k.problem.empty()) say("%s: %s.", freeKind(a.kind).name, k.problem.c_str());
            else if (landCars(a.kind)) say("%s: room for %d cars, %.0f m on foot to the nearest door. Cost %s.", freeKind(a.kind).name, k.lay->cars, k.nearest(), moneyText(landsidePrice(a)).c_str());
            else say("%s: %.0f people an hour each way, %.0f m on foot to the nearest door. Cost %s.", freeKind(a.kind).name, k.lay->perHour, k.nearest(), moneyText(landsidePrice(a)).c_str());
        }
    }
    if (t == EntType::Terminal) say("This is the outside boundary. Select it and click EDIT FLOORS / INTERIOR to design the inside.");
    if (t == EntType::Tower) {
        std::vector<std::string> pr = towerProblems(*ap);
        if (pr.empty()) say("ATC TOWER: the controllers see every runway end from %.0f m up. They clear every take-off, landing and runway crossing.", a.height);
        else say("ATC TOWER: %s  (EYE HEIGHT in the properties panel raises the cab).", pr[0].c_str());
    }
    pend.clear();
}

void CadEditor::createStand(Vec2 centre, float rot) {
    int apron = ap->apronAt(centre);
    if (apron < 0) { say("A stand (parking area) must be placed inside an apron."); pend.clear(); return; }
    Stand s;
    s.pos = centre;
    s.rot = rot;
    s.code = standCode;
    standSizeForCode(standCode, s.width, s.length);
    {
        Vec2 c[4];
        s.corners(c);
        if (refuseUnder("A STAND", underUpperFloor(*ap, std::vector<Vec2>(c, c + 4)))) return;
    }
    pushUndo();
    s.id = ap->newId();
    if (standClash(s, -1)) say("Note: this stand overlaps another stand (shown in red). Move or resize one of them.");
    addStandNamed(s);
    s = ap->stands.back();
    ap->resolve();
    lastStandRot = rot;
    say("STAND %s created: code %c, %.0f x %.0f m, heading %.0f. Entrance is at the tail edge.", s.name.c_str(), s.code,
        s.width, s.length, s.heading());
    pend.clear();
}

void CadEditor::finishPath(const Anchor& endAnchor) {
    if (pend.size() < 2) { say("A taxi path needs at least 2 points."); pend.clear(); return; }
    if (refuseUnder("A TAXI PATH", underUpperFloor(*ap, pend, pathWidth))) { pendStart = Anchor{}; return; }
    pushUndo();
    float m2 = 0;
    int laid = paveUnderPath(*ap, pend, pathWidth, &m2);   // where it runs over grass it gets its taxiway
    TaxiPath p;
    p.id = ap->newId();
    p.name = newName(EntType::TaxiPath);
    p.pts = pend;
    p.width = pathWidth;
    p.start = pendStart;
    p.end = endAnchor;
    size_t before = ap->paths.size();
    ap->paths.push_back(p);
    ap->normalizeJoins();  // joining the middle of an existing path splits that path at the junction
    if (const TaxiPath* np = ap->findPath(p.id))
        say("TAXIPATH %s created: %.0f m, width %.0f m.  START: %s   END: %s", np->name.c_str(), np->length(), np->width,
            ap->endDesc(*np, true).c_str(), ap->endDesc(*np, false).c_str());
    if (laid) say("TAXIWAY laid under it where there was no pavement: %d piece(s), %.0f m2.", laid, m2);
    if (ap->paths.size() > before + 1) say("Existing path split at the junction (%d new section(s)).", (int)(ap->paths.size() - before - 1));
    pend.clear();
    pendStart = Anchor{};
}

void CadEditor::pavePaths(int pathId) {
    std::vector<int> ids;
    for (auto& p : ap->paths) if ((pathId < 0 || p.id == pathId) && pathOnGrass(*ap, p.pts, p.width)) ids.push_back(p.id);
    if (ids.empty()) { say(pathId < 0 ? "PAVE: every taxi path lies on pavement already." : "PAVE: this taxi path lies on pavement already."); return; }
    pushUndo();
    int n = 0;
    float m2 = 0;
    for (int id : ids) {
        const TaxiPath p = *ap->findPath(id);
        float a = 0;
        n += paveUnderPath(*ap, p.pts, p.width, &a);
        m2 += a;
    }
    ap->resolve();
    say("PAVE: %d taxiway piece(s), %.0f m2, laid under %d taxi path(s). UNDO takes them back.", n, m2, (int)ids.size());
}

void CadEditor::onCanvasClick(const Snap& s) {
    switch (tool) {
        case Tool::Runway: {
            if (pend.empty()) { pend.push_back(s.p); break; }
            if (dist(pend[0], s.p) < 20) { say("Runway is too short (min 20 m)."); break; }
            if (refuseUnder("A RUNWAY", underUpperFloor(*ap, {pend[0], s.p}, rwyWidth))) break;
            pushUndo();
            Runway r;
            r.id = ap->newId();
            r.a = pend[0];
            r.b = s.p;
            r.width = rwyWidth;
            ap->runways.push_back(r);
            ap->resolve();
            const Runway* nr = ap->findRunway(r.id);
            say("RUNWAY %s created: %.0f x %.0f m, heading %.1f.", nr->name.c_str(), nr->length(), nr->width, nr->heading());
            pend.clear();
            break;
        }
        case Tool::Road:
            if (pend.empty() || dist(pend.back(), s.p) > 0.5f) pend.push_back(s.p);
            break;
        case Tool::Taxiway:
        case Tool::Apron:
        case Tool::Terminal:
        case Tool::VehiclePark:
        case Tool::Tower:
        case Tool::FreeZone: {
            if (rectMode) {
                if (pend.size() < 2) {
                    if (pend.size() == 1 && dist(pend[0], s.p) < 1) break;
                    pend.push_back(s.p);
                } else {
                    Vec2 a = pend[0], b = pend[1];
                    Vec2 n = perp(normalize(b - a));
                    float d = dot(s.p - a, n);
                    createArea({a, b, b + n * d, a + n * d});
                }
            } else {
                if (pend.size() >= 3 && dist(pend[0], s.p) * zoom < kPickPx * U) createArea(pend);
                else if (pend.empty() || dist(pend.back(), s.p) > 0.5f) pend.push_back(s.p);
            }
            break;
        }
        case Tool::Stand: {
            if (standRow) {   // a row: the line the noses stand on (2 points), then the side the stands go
                if (pend.empty()) pend.push_back(s.p);
                else if (pend.size() == 1) {
                    Vec2 e = rowEnd(pend[0], mouseWorld);
                    if (dist(e, pend[0]) >= 5) pend.push_back(e);
                } else createRow(pend[0], pend[1], mouseWorld);
                break;
            }
            if (pend.empty()) {
                if (ap->apronAt(s.p) < 0) { say("A stand (parking area) must be placed inside an apron."); break; }
                pend.push_back(s.p);
            } else {
                createStand(pend[0], standRotFromMouse(pend[0]));
            }
            break;
        }
        case Tool::TaxiPath: {
            if (pend.empty()) {
                pend.push_back(s.p);
                pendStart = s.anchor;
                say("Start: %s", ap->anchorDesc(s.anchor).c_str());
            } else {
                if (dist(pend.back(), s.p) < 0.5f) break;
                pend.push_back(s.p);
                if (s.anchor.type != AnchorType::Free) finishPath(s.anchor);  // reached a node: the path is complete
            }
            break;
        }
        default: break;
    }
}

void CadEditor::onEnter() {
    if (termId >= 0) { termEnter(); return; }
    if (isAreaTool(tool) && !rectMode && pend.size() >= 3) { createArea(pend); return; }
    if (tool == Tool::TaxiPath && pend.size() >= 2) { finishPath(Anchor{}); return; }
    if (tool == Tool::Road && pend.size() >= 2) {
        pushUndo();
        TaxiPath r;
        r.id = ap->newId();
        r.name = newName(EntType::Road);
        r.pts = pend;
        r.width = roadWidth;
        ap->roads.push_back(r);
        say("SERVICE ROAD %s created: %.0f m, width %.0f m.", r.name.c_str(), r.length(), r.width);
        pend.clear();
        return;
    }
    if (!pend.empty()) { pend.clear(); say("*Cancel*"); return; }
    if (tool == Tool::Select && lastTool != Tool::Select) { setTool(lastTool); say("%s", toolName(tool)); }
}

void CadEditor::onCancel() {
    if (!cmdBuf.empty()) { cmdBuf.clear(); return; }
    if (termId >= 0) { termCancel(); return; }
    if (!pend.empty()) { pend.clear(); say("*Cancel*"); return; }
    if (tool != Tool::Select) { setTool(Tool::Select); return; }
    sel = {};
}

void CadEditor::onNumber(float v) {
    if (tool == Tool::Runway) { rwyWidth = clampf(v, 10, 120); say("Runway width = %.0f m", rwyWidth); }
    else if (tool == Tool::TaxiPath) {
        pathWidth = clampf(v, 5, 80);
        char c = codeForTaxiWidth(pathWidth);
        if (c) say("Taxi path width = %.4g m: the wheels of code %c aircraft and smaller", pathWidth, c);
        else say("Taxi path width = %.4g m: too narrow even for code A (%.4g m)", pathWidth, taxiWidthNeed('A'));
    }
    else if (tool == Tool::Road) { roadWidth = clampf(v, 3, 30); say("Service road width = %.0f m", roadWidth); }
    else if (tool == Tool::Stand && standRow) { rowGap = clampf(v, 0, 60); say("Gap between the stands of a row = %.0f m", rowGap); }
    else if (tool == Tool::Stand && pend.size() == 1) createStand(pend[0], rad(90.0f - v));
    else if (isAreaTool(tool) && rectMode && pend.size() == 2) {
        Vec2 a = pend[0], b = pend[1];
        Vec2 n = perp(normalize(b - a));
        float sgn = dot(mouseWorld - a, n) >= 0 ? 1.0f : -1.0f;
        createArea({a, b, b + n * (v * sgn), a + n * (v * sgn)});
    } else say("A number is not expected here.");
}

void CadEditor::deleteSelection() {
    if (termId >= 0) { termDelete(); return; }
    if (!sel.valid()) { say("Nothing selected."); return; }
    if (hotGrip >= 0 && hotGrip < (int)grips.size() && grips[hotGrip].kind == G_VERTEX) {
        int i = grips[hotGrip].index;
        if (sel.type == EntType::Road) {
            TaxiPath* p = ap->findRoad(sel.id);
            if (p && p->pts.size() > 2) {
                pushUndo();
                p->pts.erase(p->pts.begin() + i);
                say("Vertex removed.");
                return;
            }
        } else if (sel.type == EntType::TaxiPath) {
            TaxiPath* p = ap->findPath(sel.id);
            if (p && p->pts.size() > 2) {
                pushUndo();
                if (i == 0) p->start = Anchor{};
                if (i == (int)p->pts.size() - 1) p->end = Anchor{};
                p->pts.erase(p->pts.begin() + i);
                ap->resolve();
                say("Vertex removed.");
                return;
            }
        } else if (sel.type != EntType::Runway && sel.type != EntType::Stand) {
            PolyArea* a = ap->findPoly(sel.type, sel.id);
            if (a && a->pts.size() > 3) {
                pushUndo();
                a->pts.erase(a->pts.begin() + i);
                ap->resolve();
                say("Corner removed.");
                return;
            }
        }
    }
    pushUndo();
    say("%s erased.", typeName(sel.type));
    ap->erase(sel.type, sel.id);
    sel = {};
}

void CadEditor::execCommand(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    if (s.empty()) return;
    say("> %s", s.c_str());

    // coordinate input:  x,y   or   @dx,dy (relative to the last point)
    if (s.find(',') != std::string::npos) {
        bool rel = s[0] == '@';
        float x, y;
        if (sscanf(s.c_str() + (rel ? 1 : 0), "%f,%f", &x, &y) != 2) { say("Bad coordinate. Use x,y or @dx,dy"); return; }
        Snap sn;
        sn.p = {x, y};
        if (rel && !pend.empty()) sn.p = pend.back() + sn.p;
        if (termId >= 0) {
            if (ttool == TTool::Select) say("No point expected. Pick a terminal tool first.");
            else termClick(sn);
            return;
        }
        if (tool == Tool::Select) { say("No point expected. Start a draw command first."); return; }
        if (tool == Tool::TaxiPath) {
            Snap a = snapPoint(sn.p, true, nullptr, {});
            if (a.anchor.type != AnchorType::Free) sn = a;
        }
        onCanvasClick(sn);
        return;
    }

    std::string cmd = s, arg;
    size_t sp = s.find(' ');
    if (sp != std::string::npos) { cmd = s.substr(0, sp); arg = s.substr(sp + 1); }
    if (termId >= 0 && termCommand(cmd, arg)) return;

    char* end = nullptr;
    float v = strtof(s.c_str(), &end);
    if (end && *end == 0) { onNumber(v); return; }
    auto is = [&](std::initializer_list<const char*> names) {
        for (auto n : names) if (cmd == n) return true;
        return false;
    };

    if (is({"SELECT", "S"})) setTool(Tool::Select);
    else if (is({"RUNWAY", "RW"})) setTool(Tool::Runway);
    else if (is({"TAXIWAY", "TW"})) setTool(Tool::Taxiway);
    else if (is({"TAXIPATH", "TP"})) setTool(Tool::TaxiPath);
    else if (is({"APRON", "AP"})) setTool(Tool::Apron);
    else if (is({"PAVE", "PAVEPATHS"})) pavePaths(tool == Tool::Select && sel.type == EntType::TaxiPath ? sel.id : -1);
    else if (is({"STAND", "ST"})) { setTool(Tool::Stand); standRow = false; }
    else if (is({"ROW", "STANDROW", "SR"})) {
        setTool(Tool::Stand);
        standRow = true;
        say("STAND ROW: click where the noses line up (start, end), then the side the aircraft park on. Code %c, %.0f m apart (type a number = gap).", standCode, rowGap);
    }
    else if (is({"STANDANGLE", "SA"})) {
        int a = atoi(arg.c_str());
        if (a >= 1 && a <= 90) { standAngle = a; say("Stand headings snap in %d deg steps (and to terminal edges / nearby stands).", a); }
        else say("Usage: STANDANGLE <1..90>   (now %d deg)", standAngle);
    }
    else if (is({"TERMINAL", "TE"})) setTool(Tool::Terminal);
    else if (is({"FREEZONE", "FZ"})) pickFreeKind(FK_PLAIN);
    else if (is({"CARPARK", "CP"})) pickFreeKind(FK_CARPARK);
    else if (is({"GARAGE", "GA"})) pickFreeKind(FK_GARAGE);
    else if (is({"BUSSTATION", "BUSSTOP", "BUS"})) pickFreeKind(FK_BUS);
    else if (is({"METRO", "SUBWAY"})) pickFreeKind(FK_METRO);
    else if (is({"TRAIN", "RAIL", "RAILWAY"})) pickFreeKind(FK_TRAIN);
    else if (is({"TAXI", "TAXIRANK"})) pickFreeKind(FK_TAXI);
    else if (is({"TOWER", "TWR", "ATC"})) {
        setTool(Tool::Tower);
        say("ATC TOWER: draw its base (about 30 x 30 m). The controllers sit %s up in the cab and must see every runway end, within %.1f km and over the buildings.",
            "45 m", kTowerMaxRange / 1000.0f);
    }
    else if (is({"ROAD", "RD"})) setTool(Tool::Road);
    else if (is({"VPARK", "VP", "PARKING"})) {
        setTool(Tool::VehiclePark);
        char c = arg.empty() ? 0 : arg[0];
        vparkKind = c == 'D' ? VP_DEPOT : VP_GSE;
        say("Drawing a %s  (VPARK = vehicle park for every kind of vehicle, VPARK D or DEPOT = fuel depot).", vparkName(vparkKind));
    }
    else if (is({"DEPOT", "FUELDEPOT"})) {
        setTool(Tool::VehiclePark);
        vparkKind = VP_DEPOT;
        say("Drawing a FUEL DEPOT: about 450 m2 per tank of 400 t (up to 6 tanks). Fuel trucks fill up here.");
    }
    else if (is({"GUIDE"})) guideOn = !guideOn;
    else if (is({"HINTS", "HINT", "RULES"})) { hintsOn = !hintsOn; if (phone() && hintsOn) sheet = SH_HINTS; }
    else if (is({"TUTORIAL", "TUT"})) {
        if (tutStep >= 0) { tutStep = -1; say("Tutorial closed."); }
        else startTutorial();
    }
    else if (is({"DIR", "DIRECTION", "ONEWAY"})) {
        TaxiPath* p = sel.type == EntType::TaxiPath ? ap->findPath(sel.id) : nullptr;
        if (!p) say("Select a taxi path first, then DIR [B = both ways, F = start->end, R = end->start].");
        else {
            char c = arg.empty() ? 0 : arg[0];
            pushUndo();
            p->dir = c == 'B' ? 0 : c == 'F' ? 1 : c == 'R' ? 2 : (p->dir + 1) % 3;
            say("TAXIPATH %s: %s.", p->name.c_str(), p->dir == 0 ? "both ways allowed" : p->dir == 1 ? "one-way, start -> end" : "one-way, end -> start");
        }
    }
    else if (is({"RECT", "R"})) { rectMode = true; pend.clear(); say("Shape mode: 3-point rectangle."); }
    else if (is({"POLY", "POLYGON", "P"})) { rectMode = false; pend.clear(); say("Shape mode: polygon."); }
    else if (is({"CLOSE", "C"})) onEnter();
    else if (is({"UNDO", "U"})) undo();
    else if (is({"REDO"})) redo();
    else if (is({"ERASE", "E", "DELETE", "DEL"})) deleteSelection();
    else if (is({"GRID"})) gridOn = !gridOn;
    else if (is({"ORTHO"})) { angleStep = angleStep == 90 ? 0 : 90; say("Angle lock: %s", angleStep ? "90 deg" : "off"); }
    else if (is({"ANGLE", "POLAR"})) {
        int a = atoi(arg.c_str());
        if (arg.empty()) angleStep = angleStep == 0 ? 90 : angleStep == 90 ? 45 : 0;
        else if (a == 0 || a == 45 || a == 90) angleStep = a;
        else { say("Usage: ANGLE <0|45|90>"); return; }
        say("Angle lock: %s", angleStep == 0 ? "off" : angleStep == 45 ? "0 / 45 / 90 deg" : "0 / 90 deg");
    }
    else if (is({"TRACK", "EXTEND"})) { trackOn = !trackOn; say("Extension tracking %s", trackOn ? "on" : "off"); }
    else if (is({"JOIN"})) {
        char c = arg.empty() ? 0 : arg[0];
        joinMode = c == 'F' ? 0 : c == 'S' || c == 'P' ? 1 : c == 'M' ? 2 : c == '4' ? 3 : c == '3' ? 4 : (joinMode + 1) % 5;
        say("Taxi path join (meeting the middle of another path from your last point): %s%s", joinName(joinMode),
            joinMode == 0 ? " - square, middle, 45 and 30 deg points pull the cursor" : "");
    }
    else if (is({"FLOORS", "TERMEDIT", "INTERIOR"})) {
        if (sel.type == EntType::Terminal) enterTerminal(sel.id);
        else if (ap->terminals.size() == 1) enterTerminal(ap->terminals[0].id);
        else say("Select a terminal first.");
    }
    else if (is({"LINKFLOORS", "JOINFLOORS", "LF"})) linkFloors();
    else if (is({"AUTOGATES", "AUTOLINK", "GATENAMES", "AG"})) autoLinkGates();
    else if (is({"STANDS+", "LONGERSTANDS", "STANDSLONGER"})) longerStands(arg.empty() ? 10.0f : (float)atof(arg.c_str()));
    else if (is({"OSNAP"})) osnapOn = !osnapOn;
    else if (is({"SNAP"})) {
        if (!arg.empty() && atof(arg.c_str()) > 0) { snapStep = clampf((float)atof(arg.c_str()), 0.1f, 500); snapOn = true; say("Snap step = %.1f m", snapStep); }
        else snapOn = !snapOn;
    } else if (is({"WIDTH", "W"})) {
        float w = (float)atof(arg.c_str());
        if (w <= 0) say("Usage: WIDTH <metres>");
        else if (tool == Tool::Runway || tool == Tool::TaxiPath) onNumber(w);
        else if (sel.type == EntType::Runway) { pushUndo(); ap->findRunway(sel.id)->width = clampf(w, 10, 120); }
        else if (sel.type == EntType::TaxiPath) { pushUndo(); ap->findPath(sel.id)->width = clampf(w, 5, 80); }
        else say("Select a runway or taxi path first.");
    } else if (is({"CODE"})) {
        char c = arg.empty() ? 0 : (char)toupper(arg[0]);
        TaxiPath* sp = tool == Tool::Select && sel.type == EntType::TaxiPath ? ap->findPath(sel.id) : nullptr;
        if (c < 'A' || c > 'F') say("Usage: CODE <A..F>  (a stand's size, or a taxi path's width)");
        else if (tool == Tool::TaxiPath) { pathWidth = taxiWidthNeed(c); say("Taxi path width = %.4g m: code %c", pathWidth, c); }
        else if (sp) { pushUndo(); sp->width = taxiWidthNeed(c); ap->resolve(); dirty = true; say("TAXIPATH %s: %.4g m wide, code %c", sp->name.c_str(), sp->width, c); }
        else { standCode = c; say("Stand code = %c", c); }
    } else if (is({"ZOOM", "Z", "ZE"})) zoomExtents();
    else if (is({"SAVE"})) result = Result::Save;
    else if (is({"LOAD", "OPEN"})) result = Result::Load;
    else if (is({"LINKSTANDS", "JOINSTANDS", "AUTOPATH"})) joinStands();
    else if (is({"DOUBLEJET", "DOUBLEBRIDGE", "DOUBLEJETWAY"})) {   // every bridge of a big stand gets its second tunnel
        int n = 0, big = 0;
        double price = 0;
        for (auto& s : ap->stands) if (canDoubleBridge(s)) { big++; n += s.bridges != 2; }
        if (!big) say("DOUBLEJET: no stand of code D, E or F has a jetway.");
        else if (!n) say("DOUBLEJET: all %d big jetway stands have a double bridge already.", big);
        else {
            pushUndo();
            for (auto& s : ap->stands) {
                if (!canDoubleBridge(s) || s.bridges == 2) continue;
                double was = bridgePrice(s);
                s.bridges = 2;
                price += bridgePrice(s) - was;
            }
            ap->resolve();
            dirty = true;
            say("DOUBLEJET: %d stand(s) have a double bridge now, for %s in all. UNDO takes it back.", n, moneyText(price).c_str());
        }
    }
    else if (is({"OPERATIONS", "COO"})) result = Result::Operations;
    else if (is({"FINANCE", "CFO"})) result = Result::Finance;
    else if (is({"STAFF", "HR"})) result = Result::Staff;
    else if (is({"NEW"})) { pushUndo(); std::string n = ap->name; *ap = Airport(); ap->name = n; sel = {}; pend.clear(); say("Drawing cleared (UNDO restores it)."); }
    else if (is({"3D", "VIEW3D", "VIEW"})) result = Result::View3D;
    else if (is({"GA", "GASTAND", "PRIVATE"})) {
        Stand* st = sel.type == EntType::Stand ? ap->findStand(sel.id) : nullptr;
        if (!st) say("GA: select a stand first - it becomes a general-aviation stand (GA again: back to airline flights).");
        else {
            pushUndo();
            st->use = st->use ? 0 : 1;
            ap->resolve();
            dirty = true;
            say("Stand %s: %s", st->name.c_str(), st->use ? "GENERAL AVIATION (private aircraft)" : "AIRLINE flights");
        }
    }
    else if (is({"MENU", "QUIT", "EXIT"})) result = Result::Menu;
    else if (is({"HELP", "?"})) helpOn = true;
    else say("Unknown command \"%s\".  F1 = help.", cmd.c_str());
}

std::string CadEditor::promptText() const {
    if (termId >= 0) return termPrompt();
    switch (tool) {
        case Tool::Runway:
            return pend.empty() ? TextFormat("RUNWAY  Specify first head point or type width <%.0f>:", rwyWidth)
                                : "RUNWAY  Specify second head point:";
        case Tool::Road:
            return pend.empty() ? TextFormat("SERVICE ROAD  First point or type width <%.0f>:", roadWidth)
                                : "SERVICE ROAD  Next point  [Enter / right-click = finish]:";
        case Tool::Taxiway:
        case Tool::Apron:
        case Tool::Terminal:
        case Tool::VehiclePark:
        case Tool::Tower:
        case Tool::FreeZone: {
            const char* n = tool == Tool::FreeZone ? freeKind(freeType).name : toolName(tool);
            if (rectMode) {
                if (pend.empty()) return TextFormat("%s (RECT)  First corner  [type POLY for polygon]:", n);
                if (pend.size() == 1) return TextFormat("%s (RECT)  Second corner (sets edge direction):", n);
                return TextFormat("%s (RECT)  Third point or type width:", n);
            }
            if (pend.size() < 3) return TextFormat("%s (POLY)  Specify corner %d  [type RECT for rectangle]:", n, (int)pend.size() + 1);
            return TextFormat("%s (POLY)  Next corner  [Enter / right-click = close, Backspace = remove last]:", n);
        }
        case Tool::Stand:
            if (standRow) {
                if (pend.empty()) return TextFormat("STAND ROW  First end of the line the noses stand on  [code %c, gap <%.0f> m]:", standCode, rowGap);
                if (pend.size() == 1) return "STAND ROW  Other end of the nose line:";
                return "STAND ROW  Click the side the aircraft park on  [type a number = gap m]:";
            }
            return pend.empty() ? TextFormat("STAND  Specify centre inside an apron  [CODE <%c>]:", standCode)
                                : "STAND  Specify nose direction or type heading (deg):";
        case Tool::TaxiPath:
            if (pend.empty()) {
                char c = codeForTaxiWidth(pathWidth);
                return TextFormat("TAXIPATH  Start point - snap to runway centreline, stand entrance or a path  [width <%.4g m = code %c>, CODE A-F]:", pathWidth, c ? c : '-');
            }
            return "TAXIPATH  Next point  [snap to an anchor = finish, Enter = end open]:";
        default: return "Command:";
    }
}

// ---------------------------------------------------------------- input

void CadEditor::handleKeyboard() {
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool editing = !editKey.empty();
    bool spaceEnter = false;
    int ch;
    while ((ch = GetCharPressed()) > 0) {
        if (ctrl || helpOn || ch < 32 || ch > 126) continue;
        if (editing) { if (editBuf.size() < 24) editBuf += (char)ch; }
        else if (ch == ' ' && cmdBuf.empty()) spaceEnter = true;
        // R turns the terminal object being placed or selected (Shift = fine steps); otherwise it is a letter
        else if ((ch == 'r' || ch == 'R') && cmdBuf.empty() && termId >= 0 &&
                 termRotate(IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? rad(15) : kPi * 0.5f)) {}
        else if (cmdBuf.size() < 60) cmdBuf += (char)toupper(ch);
    }
    if (IsKeyPressed(KEY_F1)) helpOn = !helpOn;
    if (helpOn) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER)) helpOn = false;
        return;
    }
    if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) {
        if (editing) { if (!editBuf.empty()) editBuf.pop_back(); }
        else if (!cmdBuf.empty()) cmdBuf.pop_back();
        else if (!pend.empty()) { pend.pop_back(); say("Last point removed."); }
    }
    bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
    if (editing) {
        if (enter || IsKeyPressed(KEY_TAB)) editCommit = true;
        if (IsKeyPressed(KEY_ESCAPE)) editKey.clear();
        return;
    }
    if (enter || spaceEnter) {
        if (!cmdBuf.empty()) { std::string c = cmdBuf; cmdBuf.clear(); execCommand(c); }
        else onEnter();
    }
    if (IsKeyPressed(KEY_ESCAPE) && !escTaken) {
        // phones: Back with nothing left to cancel goes back to the menu
        if (phone() && termId < 0 && tool == Tool::Select && !sel.valid() && pend.empty() && cmdBuf.empty()) result = Result::Menu;
        else onCancel();
    }
    if (IsKeyPressed(KEY_DELETE)) deleteSelection();
    if (IsKeyPressed(KEY_F3)) { osnapOn = !osnapOn; say("Osnap %s", osnapOn ? "on" : "off"); }
    if (IsKeyPressed(KEY_F7)) { gridOn = !gridOn; say("Grid %s", gridOn ? "on" : "off"); }
    if (IsKeyPressed(KEY_F8)) {
        angleStep = angleStep == 0 ? 90 : angleStep == 90 ? 45 : 0;
        say("Angle lock: %s", angleStep == 0 ? "off" : angleStep == 45 ? "0 / 45 / 90 deg" : "0 / 90 deg");
    }
    if (IsKeyPressed(KEY_F2)) guideOn = !guideOn;
    if (IsKeyPressed(KEY_F10)) { hintsOn = !hintsOn; say("Hints %s", hintsOn ? "on: the rules of the tool in hand, top left" : "off (F10 shows them)"); }
    if (tutStep >= 0 && IsKeyPressed(KEY_F5)) tutShown = -1;   // re-arm the tool / view of this step
    if (tutStep >= 0 && IsKeyPressed(KEY_F6)) tutStep++;       // skip the step
    if (IsKeyPressed(KEY_F4)) { trackOn = !trackOn; say("Extension tracking %s", trackOn ? "on" : "off"); }
    if (IsKeyPressed(KEY_F9)) { snapOn = !snapOn; say("Snap %s", snapOn ? "on" : "off"); }
    if (IsKeyPressed(KEY_TAB)) result = Result::View3D;
    if (ctrl) {
        if (IsKeyPressed(KEY_Z)) undo();
        if (IsKeyPressed(KEY_Y)) redo();
        if (IsKeyPressed(KEY_S)) result = Result::Save;
    }
    float sp = 500.0f * U * GetFrameTime() / zoom;
    if (IsKeyDown(KEY_LEFT)) cam.x -= sp;
    if (IsKeyDown(KEY_RIGHT)) cam.x += sp;
    if (IsKeyDown(KEY_UP)) cam.y += sp;
    if (IsKeyDown(KEY_DOWN)) cam.y -= sp;
}

void CadEditor::beginSelectPress() {
    Vector2 m = GetMousePosition();
    buildGrips();
    int g = gripAt(m);
    if (g < 0) {
        sel = pick(mouseWorld);
        buildGrips();
        g = gripAt(m);
        if (!sel.valid()) { touchPan = mobileOn(); return; }
    }
    dragBase = *ap;
    dragStart = mouseWorld;
    dragStartPx = m;
    dragMoved = false;
    dragRefused = false;
    dragging = true;
    if (g >= 0) dragGrip = grips[g];
    else dragGrip = {mouseWorld, G_MOVE, -1};
}

void CadEditor::handleCanvasMouse() {
    Vector2 m = GetMousePosition();
    if (helpOn) { lastMouse = m; return; }

    float wheel = GetMouseWheelMove();
    if (mouseInCanvas && wheel != 0) {
        Vec2 before = s2w(m);
        zoom = clampf(zoom * powf(1.18f, wheel), 0.01f, 60.0f);
        Vec2 after = s2w(m);
        cam += before - after;
    }

    // Pan: middle-drag or right-drag. A right-click without dragging acts as Enter.
    if (mouseInCanvas && IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE)) panning = true;
    if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) panning = false;
    if (mouseInCanvas && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { rDown = true; rMoved = false; rStart = m; }
    if (rDown) {
        if (fabsf(m.x - rStart.x) + fabsf(m.y - rStart.y) > 5.0f * U) rMoved = true;
        if (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            rDown = false;
            if (!rMoved) onEnter();
        }
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) touchPan = false;
    if (panning || (rDown && rMoved) || touchPan) {
        cam.x -= (m.x - lastMouse.x) / zoom;
        cam.y += (m.y - lastMouse.y) / zoom;
    }
    lastMouse = m;
    mouseWorld = s2w(m);
    if (dbgMouse) mouseWorld = dbgMouseAt;   // screenshots: the cursor stands still here
    updateSnap();

    bool inTerm = termId >= 0;
    if (mouseInCanvas && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        editKey.clear();
        if (inTerm) {
            if (ttool == TTool::Select) termSelectPress();
            else termClick(curSnap);
        } else if (tool == Tool::Select) beginSelectPress();
        else onCanvasClick(curSnap);
    }
    if (dragging) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            if (!dragMoved && fabsf(m.x - dragStartPx.x) + fabsf(m.y - dragStartPx.y) > 4.0f * U) dragMoved = true;
            if (dragMoved) applyDrag(mouseWorld);
        } else {
            if (dragMoved) {
                undoStack.push_back(dragBase);
                if (undoStack.size() > 100) undoStack.erase(undoStack.begin());
                redoStack.clear();
                dirty = true;
            }
            dragging = false;
        }
    }
    buildGrips();
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    hotGrip = (selecting && mouseInCanvas) ? gripAt(m) : -1;
}

void CadEditor::updateSnap() {
    bool inTerm = termId >= 0;
    bool zoneTool = inTerm && (ttool == TTool::Secured || ttool == TTool::Intl || ttool == TTool::Plan);
    bool area3rd = ((!inTerm && isAreaTool(tool)) || zoneTool) && rectMode && pend.size() == 2;
    bool noBase = pend.empty() || area3rd || (!inTerm && tool == Tool::Stand) || (inTerm && ttool == TTool::Jetway);
    const Vec2* base = noBase ? nullptr : &pend.back();

    // Directions the next segment can lock onto: the previous segment and its perpendicular,
    // or - for the first segment of a taxi path - the axis of whatever it starts from.
    trackDirs.clear();
    if (pend.size() >= 2) {
        Vec2 d = normalize(pend.back() - pend[pend.size() - 2]);
        trackDirs = {d, perp(d)};
    } else if (!inTerm && tool == Tool::TaxiPath && pend.size() == 1) {
        if (pendStart.type == AnchorType::StandEntry) {
            if (const Stand* st = ap->findStand(pendStart.ref)) trackDirs = {st->nose()};
        } else if (pendStart.type == AnchorType::RunwayCL) {
            if (const Runway* r = ap->findRunway(pendStart.ref)) trackDirs = {perp(r->dir()), r->dir()};
        } else if (pendStart.type == AnchorType::PathJoin) {
            const TaxiPath* p = ap->findPath(pendStart.ref);
            if (p && p->pts.size() >= 2) {
                int sg = std::max(0, std::min(pendStart.seg, (int)p->pts.size() - 2));
                Vec2 d = normalize(p->pts[sg + 1] - p->pts[sg]);
                trackDirs = {d, perp(d)};
            }
        }
    }
    curSnap = snapPoint(mouseWorld, !inTerm && tool == Tool::TaxiPath, base, {});
}

// ---------------------------------------------------------------- drawing: map

void CadEditor::drawGrid() {
    Vector2 o = w2s({0, 0});
    if (gridOn) {
        static const float steps[] = {1, 5, 10, 50, 100, 500, 1000, 5000};
        float g = 5000;
        for (float s : steps) if (s * zoom >= 14.0f * U) { g = s; break; }
        Vec2 w0 = s2w({canvas.x, canvas.y + canvas.height}), w1 = s2w({canvas.x + canvas.width, canvas.y});
        int ix0 = (int)floorf(w0.x / g), ix1 = (int)ceilf(w1.x / g);
        int iy0 = (int)floorf(w0.y / g), iy1 = (int)ceilf(w1.y / g);
        if ((long long)(ix1 - ix0) * (iy1 - iy0) < 60000) {
            Color minor = {0, 95, 85, 255}, major = {0, 170, 150, 255};
            for (int ix = ix0; ix <= ix1; ix++)
                for (int iy = iy0; iy <= iy1; iy++) {
                    Vector2 p = w2s({ix * g, iy * g});
                    if (ix % 5 == 0 && iy % 5 == 0) {
                        DrawRectangle((int)p.x - 2 * U, (int)p.y, 5 * U, U, major);
                        DrawRectangle((int)p.x, (int)p.y - 2 * U, U, 5 * U, major);
                    } else {
                        DrawRectangle((int)p.x, (int)p.y, U, U, minor);
                    }
                }
        }
    }
    // world axes
    Color ax = {70, 70, 70, 255};
    DrawLineEx({canvas.x, o.y}, {canvas.x + canvas.width, o.y}, (float)U, ax);
    DrawLineEx({o.x, canvas.y}, {o.x, canvas.y + canvas.height}, (float)U, ax);
}

void CadEditor::drawRunwayShape(Vec2 a, Vec2 b, float width, Color c, bool selected, const char* name) {
    Vec2 d = normalize(b - a), n = perp(d) * (width * 0.5f);
    Vector2 c0 = w2s(a + n), c1 = w2s(b + n), c2 = w2s(b - n), c3 = w2s(a - n);
    Color f = Fade(c, selected ? 0.20f : 0.07f);
    DrawTriangle(c0, c1, c2, f);
    DrawTriangle(c0, c2, c3, f);
    float w = selected ? 1.8f : 1.0f;
    neonLine(c0, c1, c, w); neonLine(c1, c2, c, w); neonLine(c2, c3, c, w); neonLine(c3, c0, c, w);
    Vector2 pa = w2s(a), pb = w2s(b);
    dashLine(pa, pb, 16.0f * U, 6.0f * U, Fade(c, 0.75f), (float)U);
    // head points
    for (Vector2 h : {pa, pb}) {
        DrawCircleLines((int)h.x, (int)h.y, 4.0f * U, WHITE);
        DrawLineEx({h.x - 6.0f * U, h.y}, {h.x + 6.0f * U, h.y}, (float)U, WHITE);
        DrawLineEx({h.x, h.y - 6.0f * U}, {h.x, h.y + 6.0f * U}, (float)U, WHITE);
    }
    if (!name) return;
    Vector2 sd = {d.x, -d.y};  // screen-space direction a->b
    std::string nm = name, n1 = nm, n2;
    size_t slash = nm.find('/');
    if (slash != std::string::npos) { n1 = nm.substr(0, slash); n2 = nm.substr(slash + 1); }
    centredText(n1.c_str(), pa.x - sd.x * 18.0f * U, pa.y - sd.y * 18.0f * U, c);
    centredText(n2.c_str(), pb.x + sd.x * 18.0f * U, pb.y + sd.y * 18.0f * U, c);
    float L = dist(a, b);
    if (L * zoom > 220.0f * U) {
        Vector2 mid = {(pa.x + pb.x) * 0.5f, (pa.y + pb.y) * 0.5f};
        Vector2 sn = {-sd.y, sd.x};
        if (sn.y > 0) { sn.x = -sn.x; sn.y = -sn.y; }  // put the label on the upper side
        float off = width * 0.5f * zoom + 10.0f * U;
        centredText(TextFormat("RWY %s   %.0f x %.0f m", name, L, width), mid.x + sn.x * off, mid.y + sn.y * off, c);
    }
}

void CadEditor::drawPoly(const PolyArea& p, EntType t) {
    int n = (int)p.pts.size();
    if (n < 2) return;
    bool selected = isSel(t, p.id);
    Color c = typeColor(t);
    std::vector<Vector2> sp(n);
    for (int i = 0; i < n; i++) sp[i] = w2s(p.pts[i]);
    Color f = Fade(c, selected ? 0.20f : 0.07f);
    std::vector<int> tris = triangulate(p.pts);
    for (size_t k = 0; k + 2 < tris.size(); k += 3) DrawTriangle(sp[tris[k]], sp[tris[k + 1]], sp[tris[k + 2]], f);
    for (int i = 0; i < n; i++) neonLine(sp[i], sp[(i + 1) % n], c, selected ? 1.8f : 1.0f);
    if (t == EntType::VehiclePark && !isDepot(p.kind)) {   // the bays, and where the vehicles drive in and out
        const ParkLayout& l = parkLayout(*ap, p);
        for (auto& e : l.exits) DrawLineEx(w2s(e.first), w2s(e.second), 3.0f * U, Fade(cOk, 0.85f));
        if (kBayWidth * zoom > 2.5f * U)
            for (auto& b : l.bays) {
                Vec2 nn = Vec2{cosf(b.rot), sinf(b.rot)} * (b.depth * 0.5f), ss = perp(normalize(nn)) * (kBayWidth * 0.5f);
                Color lc = Fade(c, 0.45f);
                DrawLineV(w2s(b.pos - nn - ss), w2s(b.pos + nn - ss), lc);
                DrawLineV(w2s(b.pos - nn + ss), w2s(b.pos + nn + ss), lc);
                DrawLineV(w2s(b.pos - nn - ss), w2s(b.pos - nn + ss), lc);
            }
    }
    if (t == EntType::FreeZone && p.kind != FK_PLAIN) {   // what is on it, and the way on foot to the doors
        const LandLayout& l = landLayout(p);
        auto outline = [&](Vec2 c, float rot, float len, float wid, Color lc) {
            Vec2 a = Vec2{cosf(rot), sinf(rot)} * (len * 0.5f), s = perp(normalize(a)) * (wid * 0.5f);
            Vector2 q[4] = {w2s(c - a - s), w2s(c + a - s), w2s(c + a + s), w2s(c - a + s)};
            for (int i = 0; i < 4; i++) DrawLineV(q[i], q[(i + 1) % 4], lc);
        };
        Color lc = Fade(c, 0.5f);
        const bool car = landCars(p.kind);
        if (2.5f * zoom > 2.5f * U) for (auto& b : l.bays) outline(b.pos, b.rot, car ? 5.0f : p.kind == FK_BUS ? 12.0f : 4.6f, car ? 2.5f : p.kind == FK_BUS ? 2.6f : 2.0f, lc);
        for (auto& k : l.tracks) outline(k.pos, k.rot, l.L - 2, 3.0f, Fade(c, 0.8f));
        if (selected && !dragging)
            for (auto& k : landPlan(*ap).places)
                if (k.id == p.id)
                    for (auto& w : k.ways)
                        for (size_t i = 0; i + 1 < w.pts.size(); i++) dashLine(w2s(w.pts[i]), w2s(w.pts[i + 1]), 5.0f * U, 4.0f * U, Fade(cOk, 0.8f), (float)U);
    }
    // corners are always highlighted so they are easy to grab
    float h = 2.5f * U;
    for (int i = 0; i < n; i++) DrawRectangleLinesEx({sp[i].x - h, sp[i].y - h, 2 * h, 2 * h}, (float)U, c);

    float minx = sp[0].x, maxx = sp[0].x;
    for (auto& q : sp) { minx = fminf(minx, q.x); maxx = fmaxf(maxx, q.x); }
    if (maxx - minx > 40.0f * U) {
        Vector2 cc = w2s(polyCentroid(p.pts));
        const char* label = t == EntType::Apron ? TextFormat("APRON %s", p.name.c_str())
                          : t == EntType::VehiclePark ? TextFormat("P  %s", vparkName(p.kind))
                          : t == EntType::Tower ? TextFormat("TWR %s  %.0f m", p.name.c_str(), p.height) : p.name.c_str();
        if (t == EntType::FreeZone && p.kind != FK_PLAIN) {   // its sign, like the ones on the road
            float s = 13.0f * U;
            DrawRectangleRounded({cc.x - s, cc.y - s, 2 * s, 2 * s}, 0.25f, 6, p.kind == FK_TAXI ? Color{236, 178, 30, 255} : Color{30, 96, 200, 255});
            gfx::icon(freeIcon(p.kind), cc.x - 9.0f * U, cc.y - 9.0f * U, 18, p.kind == FK_TAXI ? BLACK : WHITE);
            const LandLayout& l = landLayout(p);
            centredText(!l.ok ? "TOO SMALL" : landCars(p.kind) ? TextFormat("%d CARS", l.cars) : TextFormat("%.0f / HOUR", l.perHour), cc.x, cc.y + s + 3.0f * U, l.ok ? c : cWarn);
        } else if (t == EntType::Apron) centredText(label, cc.x, cc.y - 26.0f * U * fminf(1.0f, zoom), Fade(c, 0.9f));
        else centredText(label, cc.x, cc.y, c);
    }
}

// The biggest airliner in service today (most seats) that fits a stand of this size; fit / all = how
// many types fit, of how many. tooBig = the smallest one that does not fit (the next step up).
static const AircraftInfo* biggestFit(float w, float l, int* fit = nullptr, int* all = nullptr, const AircraftInfo** tooBig = nullptr) {
    const AircraftInfo* big = nullptr;
    const AircraftInfo* next = nullptr;
    int nf = 0, na = 0;
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* a = aircraftType(i);
        if (a->base[0] || a->kind == 'g' || !aircraftInService(a, 2026)) continue;
        na++;
        if (!aircraftFitsStand(a, w, l)) {
            if (!next || a->seats < next->seats) next = a;
            continue;
        }
        nf++;
        if (!big || a->seats > big->seats) big = a;
    }
    if (fit) *fit = nf;
    if (all) *all = na;
    if (tooBig) *tooBig = next;
    return big;
}

void CadEditor::drawStandShape(const Stand& s, Color c, bool selected, bool label) {
    Vec2 k[4];
    s.corners(k);
    Vector2 p[4];
    for (int i = 0; i < 4; i++) p[i] = w2s(k[i]);
    Color f = Fade(c, selected ? 0.22f : 0.06f);
    DrawTriangle(p[0], p[1], p[2], f);
    DrawTriangle(p[0], p[2], p[3], f);
    for (int i = 0; i < 4; i++) neonLine(p[i], p[(i + 1) % 4], c, selected ? 1.8f : 1.0f);

    float px = s.width * zoom;
    const AircraftInfo* big = px > 14.0f * U ? biggestFit(s.width, s.length) : nullptr;
    if (px > 14.0f * U) {
        // the biggest airliner that fits, to scale, parked with its nose at the stop line (nothing
        // fits: a ghost the size of the stand, in the warning colour)
        static const float o[][2] = {{0.50f, 0}, {0.44f, 0.045f}, {0.14f, 0.05f}, {-0.06f, 0.50f}, {-0.14f, 0.50f},
                                     {-0.04f, 0.05f}, {-0.36f, 0.04f}, {-0.46f, 0.19f}, {-0.50f, 0.19f}, {-0.47f, 0}};
        const int N = 10;
        float L = big ? big->L : s.length * 0.9f, S = big ? big->gspan : s.width * 0.9f;
        Vec2 mid = big ? s.parkPos(L) : s.pos;
        Vector2 q[2 * N];
        for (int i = 0; i < N; i++) {
            Vec2 a = mid + s.nose() * (o[i][0] * L) + s.side() * (o[i][1] * S);
            Vec2 b = mid + s.nose() * (o[i][0] * L) - s.side() * (o[i][1] * S);
            q[i] = w2s(a);
            q[2 * N - 1 - i] = w2s(b);
        }
        Color gc = big ? Fade(c, selected ? 0.75f : 0.42f) : Fade(cWarn, 0.6f);
        for (int i = 0; i < 2 * N; i++) DrawLineEx(q[i], q[(i + 1) % (2 * N)], (float)U, gc);
        // lead-in line and stop bar
        Vector2 e = w2s(s.entrance()), st = w2s(s.stopPoint());
        DrawLineEx(e, st, (float)U, Fade(cPath, 0.8f));
        Vec2 bar = s.side() * (s.width * 0.12f);
        DrawLineEx(w2s(s.stopPoint() + bar), w2s(s.stopPoint() - bar), (float)U, Fade(cPath, 0.8f));
    }
    // entrance marker: a triangle on the tail edge pointing into the stand
    {
        float m = fmaxf(3.0f * U / zoom, fminf(s.width * 0.10f, 12.0f * U / zoom));
        Vec2 e = s.entrance();
        Vector2 t0 = w2s(e + s.nose() * (m * 1.4f)), t1 = w2s(e + s.side() * m), t2 = w2s(e - s.side() * m);
        DrawTriangle(t0, t1, t2, c);
        DrawTriangle(t0, t2, t1, c);
    }
    if (label && px > 22.0f * U) {
        Vector2 cc = w2s(s.pos);
        centredText(s.name.c_str(), cc.x, cc.y, WHITE);
        if (px > 48.0f * U) centredText(big ? TextFormat("%c  %s", s.code, big->id) : TextFormat("%c  TOO SMALL", s.code), cc.x, cc.y + 12.0f * U, big ? Fade(c, 0.95f) : cWarn);
    }
    if (selected) {   // the size, as dimension lines beside the rear edge and the left edge
        float off = 7.0f * U / zoom;
        Vec2 n = s.nose(), sd = s.side();
        Vec2 r0 = s.pos - n * (s.length * 0.5f + off) + sd * (s.width * 0.5f), r1 = r0 - sd * s.width;
        Vec2 l0 = s.pos + sd * (s.width * 0.5f + off) - n * (s.length * 0.5f), l1 = l0 + n * s.length;
        Color dc = cDosYel;
        auto dim = [&](Vec2 a, Vec2 b, const char* t) {
            Vector2 A = w2s(a), B = w2s(b);
            DrawLineEx(A, B, (float)U, dc);
            Vec2 u = normalize(b - a) * (4.0f * U / zoom), v = perp(u);
            DrawLineEx(w2s(a + v), w2s(a - v), (float)U, dc);
            DrawLineEx(w2s(b + v), w2s(b - v), (float)U, dc);
            Vector2 m = w2s(a + (b - a) * 0.28f);   // off the middle, where the grip sits
            float tw = txtW(t);
            DrawRectangleRec({m.x - tw * 0.5f - 2.0f * U, m.y - 6.0f * U, tw + 4.0f * U, 12.0f * U}, Color{0, 0, 0, 200});
            txt(t, m.x - tw * 0.5f, m.y - 5.5f * U, dc);
        };
        dim(r0, r1, TextFormat("W %.0f m", s.width));
        dim(l0, l1, TextFormat("L %.0f m", s.length));
    }
}

void CadEditor::drawPathShape(const std::vector<Vec2>& pts, float width, Color c, bool selected, int dir) {
    int n = (int)pts.size();
    if (n < 2) return;
    std::vector<Vector2> sp(n);
    for (int i = 0; i < n; i++) sp[i] = w2s(pts[i]);
    float band = width * zoom;
    if (band >= 3) {
        // allowable width, drawn as the two edge lines of each segment
        Color ec = Fade(c, selected ? 0.55f : 0.28f);
        for (int i = 0; i + 1 < n; i++) {
            Vec2 nn = perp(normalize(pts[i + 1] - pts[i])) * (width * 0.5f);
            dashLine(w2s(pts[i] + nn), w2s(pts[i + 1] + nn), 6.0f * U, 4.0f * U, ec, (float)U);
            dashLine(w2s(pts[i] - nn), w2s(pts[i + 1] - nn), 6.0f * U, 4.0f * U, ec, (float)U);
        }
    }
    // arrow head with its tip at q, pointing along (dx, dy)
    auto chevron = [&](Vector2 q, float dx, float dy, float a, float th) {
        DrawLineEx(q, {q.x - 2 * dx * a - dy * a, q.y - 2 * dy * a + dx * a}, th, c);
        DrawLineEx(q, {q.x - 2 * dx * a + dy * a, q.y - 2 * dy * a - dx * a}, th, c);
    };
    for (int i = 0; i + 1 < n; i++) {
        neonLine(sp[i], sp[i + 1], c, selected ? 1.8f : 1.0f);
        float dx = sp[i + 1].x - sp[i].x, dy = sp[i + 1].y - sp[i].y;
        float L = sqrtf(dx * dx + dy * dy);
        if (dir == 3 || L < 40.0f * U) continue;
        dx /= L; dy /= L;
        if (dir == 0) {  // both ways: one small pair  <  >  in the middle
            Vector2 m = {(sp[i].x + sp[i + 1].x) * 0.5f, (sp[i].y + sp[i + 1].y) * 0.5f};
            float a = 3.5f * U;
            chevron({m.x + dx * 3 * a, m.y + dy * 3 * a}, dx, dy, a, (float)U);
            chevron({m.x - dx * 3 * a, m.y - dy * 3 * a}, -dx, -dy, a, (float)U);
        } else {         // one way: bold arrows all along the segment
            float sg = dir == 1 ? 1.0f : -1.0f;
            int cnt = std::max(1, (int)(L / (70.0f * U)));
            for (int k = 0; k < cnt; k++) {
                float u = (k + 0.5f) / cnt * L;
                chevron({sp[i].x + dx * u, sp[i].y + dy * u}, dx * sg, dy * sg, 5.0f * U, 2.0f * U);
            }
        }
    }
    for (int i = 1; i + 1 < n; i++) DrawRectangleLinesEx({sp[i].x - 2.0f * U, sp[i].y - 2.0f * U, 4.0f * U, 4.0f * U}, (float)U, c);
}

void CadEditor::drawEntities() {
    for (auto t : {EntType::FreeZone, EntType::Apron, EntType::Taxiway, EntType::VehiclePark, EntType::Terminal, EntType::Tower}) {
        if (!visible(t)) continue;
        for (auto& p : ap->polys(t)) drawPoly(p, t);
    }
    if (visible(EntType::Terminal))
        for (auto& t : ap->terminals)   // upper floors that reach out further than the ground floor: no stands or paths there
            for (size_t fi = 1; fi < t.floors.size(); fi++) {
                const std::vector<Vec2>& o = t.floors[fi].outline;
                if (!hasOverhang(t, (int)fi)) continue;
                Vec2 mn = o[0];
                for (size_t i = 0; i < o.size(); i++) {
                    dashLine(w2s(o[i]), w2s(o[(i + 1) % o.size()]), 6.0f * U, 4.0f * U, Fade(typeColor(EntType::Terminal), 0.8f), (float)U);
                    if (o[i].y < mn.y) mn = o[i];
                }
                if (zoom > 0.5f) { Vector2 lp = w2s(mn); txt(TextFormat("F%d ABOVE", (int)fi), lp.x + 5.0f * U, lp.y + 4.0f * U, Fade(typeColor(EntType::Terminal), 0.9f)); }
            }
    if (visible(EntType::Tower))
        for (auto& t : ap->towers) {   // the cab on top; selected: what the controllers see of each runway end
            Vec2 c = polyCentroid(t.pts);
            Vector2 cs = w2s(c);
            Color tc = typeColor(EntType::Tower);
            float r = fmaxf(4.0f * U, 7.0f * zoom);
            DrawCircleLines((int)cs.x, (int)cs.y, r, tc);
            DrawCircleLines((int)cs.x, (int)cs.y, r * 0.55f, tc);
            if (!isSel(EntType::Tower, t.id)) continue;
            for (auto& rw : ap->runways)
                for (Vec2 e : {rw.a, rw.b}) {
                    std::string why = towerSight(*ap, c, t.height, e, t.id);
                    Color lc = why.empty() ? cOk : cWarn;
                    dashLine(cs, w2s(e), 6.0f * U, 4.0f * U, Fade(lc, 0.8f), (float)U);
                    if (!why.empty()) { Vector2 es = w2s(e); txt(why.c_str(), es.x + 6.0f * U, es.y + 6.0f * U, cWarn); }
                }
        }
    if (visible(EntType::Road))
        for (auto& r : ap->roads) {
            bool selected = isSel(EntType::Road, r.id);
            drawPathShape(r.pts, r.width, typeColor(EntType::Road), selected);
            if (r.pts.size() >= 2 && (selected || zoom > 1.2f)) {
                size_t k = (r.pts.size() - 1) / 2;
                Vector2 m = w2s((r.pts[k] + r.pts[k + 1]) * 0.5f);
                txt(TextFormat("ROAD %s  w%.0f", r.name.c_str(), r.width), m.x + 8.0f * U, m.y + 6.0f * U, typeColor(EntType::Road));
            }
        }
    if (visible(EntType::Runway))
        for (auto& r : ap->runways) drawRunwayShape(r.a, r.b, r.width, cRunway, isSel(EntType::Runway, r.id), r.name.c_str());

    if (visible(EntType::TaxiPath))
        for (auto& p : ap->paths) {
            bool selected = isSel(EntType::TaxiPath, p.id);
            drawPathShape(p.pts, p.width, cPath, selected, p.dir);
            if (p.pts.size() < 2) continue;
            // Clearly marked beginning (square, S) and end (circle, E). Green = attached, red = open.
            auto endMark = [&](Vec2 wp, const Anchor&, bool isStart) {
                Vector2 q = w2s(wp);
                Color mc = ap->endAttached(p, isStart) ? cOk : cWarn;
                float h = 4.0f * U;
                if (isStart) DrawRectangleLinesEx({q.x - h, q.y - h, 2 * h, 2 * h}, 1.5f * U, mc);
                else { DrawCircleLines((int)q.x, (int)q.y, h + U, mc); DrawCircleV(q, 2.0f * U, mc); }
                if (selected) {
                    std::string d = std::string(isStart ? "START: " : "END: ") + ap->endDesc(p, isStart);
                    txt(d.c_str(), q.x + 8.0f * U, q.y + (isStart ? 5.0f : -15.0f) * U, mc);
                } else if (zoom > 1.6f) {
                    txt(isStart ? "S" : "E", q.x + 6.0f * U, q.y - 12.0f * U, mc);
                }
            };
            endMark(p.pts.front(), p.start, true);
            endMark(p.pts.back(), p.end, false);
            if (selected || zoom > 2.2f) {
                size_t k = (p.pts.size() - 1) / 2;
                Vector2 m = w2s((p.pts[k] + p.pts[k + 1]) * 0.5f);
                txt(TextFormat("%s  w%.0f%s", p.name.c_str(), p.width, p.dir ? "  ONE-WAY" : ""), m.x + 8.0f * U, m.y + 6.0f * U, cPath);
            }
        }

    if (visible(EntType::Stand))
        for (auto& s : ap->stands) {
            bool noApron = s.apronId < 0, clash = standClash(s, s.id);
            drawStandShape(s, noApron || clash ? cWarn : cStand, isSel(EntType::Stand, s.id), true);
            if (noApron || clash) {
                Vector2 q = w2s(s.pos);
                Vec2 sc[4];
                s.corners(sc);
                std::string fl = noApron ? "" : underUpperFloor(*ap, std::vector<Vec2>(sc, sc + 4));
                centredText(noApron ? "NO APRON" : fl.empty() ? "OVERLAPS A STAND" : ("UNDER " + fl).c_str(), q.x, q.y + 24.0f * U, cWarn);
            }
        }
    drawJetways();
}

// Jetways: a fixed corridor from the gate out to the rotunda, then the telescopic corridor to the
// front-left door of the aircraft on the stand.
void CadEditor::drawJetways() {
    if (!visible(EntType::Terminal) && termId < 0) return;
    for (auto& s : ap->stands) {
        if (s.boarding != Boarding::Jetway) continue;
        const PolyArea* t = nullptr;
        int gfi = 0;
        const TermItem* g = ap->findGate(s.gateId, &t, &gfi);
        if (!g || !t) continue;
        if (termId >= 0) {   // inside a terminal: only the bridges of the floor being edited
            int f2 = -1;
            const PolyArea* t2 = nullptr;
            ap->findGate(s.gate2Id, &t2, &f2);
            int fi = std::max(0, std::min(floorIdx, (int)t->floors.size() - 1));
            if (t->id != termId || (gfi != fi && f2 != fi)) continue;
        }
        bool tooFar = standTerminalGap(s, *t, gfi) > kJetwayMaxGap + 0.01f;
        Color c = tooFar ? cWarn : WHITE;
        Vec2 gp = g->pos, out = normalize(s.pos - g->pos);
        nearestWall(*t, g->pos, gp, out, gfi);
        float sg = jetSide(s, g->pos);   // the bridge docks on the side its gate is on
        Vec2 door = s.pos + s.nose() * (s.length * 0.24f) + s.side() * (sg * (s.width * 0.05f + 1.8f)), rotunda, cab;
        jetwayLayout(gp, out, door, s.side() * sg, rotunda, cab);
        auto corridor = [&](Vec2 a, Vec2 b, float hw) {
            if (dist(a, b) < 0.1f) return;
            Vec2 n = perp(normalize(b - a)) * hw;
            neonLine(w2s(a + n), w2s(b + n), c);
            neonLine(w2s(a - n), w2s(b - n), c);
        };
        corridor(gp, rotunda, 1.5f);       // fixed corridor into the stand area
        corridor(rotunda, cab, 1.3f);      // telescopic corridor to the aircraft
        if (s.bridges == 2) {              // a double bridge: the second one, to the second door
            JetGeom two = jetGeom(*ap, s, nullptr, true);
            corridor(two.rotunda, two.cab, 1.3f);
            DrawCircleLines((int)w2s(two.rotunda).x, (int)w2s(two.rotunda).y, fmaxf(2.4f * zoom, 2.0f * U), c);
        }
        Vector2 rs = w2s(rotunda), cs2 = w2s(cab);
        DrawCircleV(rs, 2.4f * zoom, BLACK);
        DrawCircleLines((int)rs.x, (int)rs.y, fmaxf(2.4f * zoom, 2.0f * U), c);
        Vec2 cn = perp(s.side()) * 1.8f;
        DrawLineEx(w2s(cab + cn), w2s(cab - cn), 2.0f * U, c);   // the cab against the fuselage
        DrawCircleLines((int)cs2.x, (int)cs2.y, 3.0f * U, c);
        if (zoom > 1.0f) {
            Vector2 m = w2s((rotunda + cab) * 0.5f);
            txt(tooFar ? "JETWAY: STAND TOO FAR" : s.bridges == 2 ? (s.gate2Id >= 0 ? "DOUBLE JETWAY, 2 FLOORS" : "DOUBLE JETWAY") : s.gate2Id >= 0 ? "JETWAY, 2 FLOORS" : "JETWAY", m.x + 6.0f * U, m.y - 12.0f * U, c);
        }
    }
}

void CadEditor::drawPending() {
    if (tool == Tool::Select) return;
    Vec2 cur = curSnap.p;
    Vector2 cs = w2s(cur);
    Color c = typeColor(toolEnt(tool));
    std::string readout;

    if (tool == Tool::Runway && pend.size() == 1) {
        if (dist(pend[0], cur) > 1) {
            drawRunwayShape(pend[0], cur, rwyWidth, c, false, nullptr);
            readout = TextFormat("L %.0f m   HDG %.1f   W %.0f m", dist(pend[0], cur), headingOf(cur - pend[0]), rwyWidth);
        }
    } else if (isAreaTool(tool)) {
        if (rectMode) {
            if (pend.size() == 1) {
                neonLine(w2s(pend[0]), cs, c);
                readout = TextFormat("L %.1f m   HDG %.1f", dist(pend[0], cur), headingOf(cur - pend[0]));
            } else if (pend.size() == 2) {
                Vec2 a = pend[0], b = pend[1];
                Vec2 n = perp(normalize(b - a));
                float d = dot(cur - a, n);
                Vector2 q[4] = {w2s(a), w2s(b), w2s(b + n * d), w2s(a + n * d)};
                for (int i = 0; i < 4; i++) neonLine(q[i], q[(i + 1) % 4], c);
                readout = TextFormat("%.1f x %.1f m", dist(a, b), fabsf(d));
            }
        } else if (!pend.empty()) {
            for (size_t i = 0; i + 1 < pend.size(); i++) neonLine(w2s(pend[i]), w2s(pend[i + 1]), c);
            neonLine(w2s(pend.back()), cs, c);
            if (pend.size() >= 2) dashLine(cs, w2s(pend[0]), 5.0f * U, 5.0f * U, Fade(c, 0.6f), (float)U);
            readout = TextFormat("L %.1f m   HDG %.1f", dist(pend.back(), cur), headingOf(cur - pend.back()));
        }
        for (auto& p : pend) {
            Vector2 q = w2s(p);
            DrawRectangleLinesEx({q.x - 3.0f * U, q.y - 3.0f * U, 6.0f * U, 6.0f * U}, (float)U, WHITE);
        }
    } else if (tool == Tool::Stand && standRow) {
        if (pend.empty()) {
            readout = TextFormat("ROW OF CODE %c STANDS: CLICK THE FIRST END OF THE NOSE LINE", standCode);
        } else {
            Vec2 b = pend.size() >= 2 ? pend[1] : rowEnd(pend[0], mouseWorld);
            std::string why = pend.size() < 2 ? rotWhy : "";
            Vec2 sidePt = pend.size() >= 2 ? mouseWorld : b + perp(normalize(b - pend[0])) * -1.0f;
            if (pend.size() < 2) {   // until the side is clicked: the side away from the nearest terminal
                Vec2 n = perp(normalize(b - pend[0])), mid = (pend[0] + b) * 0.5f;
                float best = 1e9f;
                for (auto& t : ap->terminals) {
                    size_t k = t.pts.size();
                    for (size_t i = 0; i < k; i++) {
                        float d = distPointSeg(mid, t.pts[i], t.pts[(i + 1) % k]);
                        if (d < best) { best = d; sidePt = dot(polyCentroid(t.pts) - mid, n) > 0 ? mid - n : mid + n; }
                    }
                }
            }
            std::vector<bool> ok;
            std::vector<Stand> rs = rowStands(pend[0], b, sidePt, ok);
            int good = 0;
            for (size_t i = 0; i < rs.size(); i++) {
                drawStandShape(rs[i], ok[i] ? c : cWarn, false, false);
                good += ok[i];
            }
            neonLine(w2s(pend[0]), w2s(b), cDosYel, 1.6f);
            readout = TextFormat("%d STAND(S)  CODE %c  %.0f x %.0f m  GAP %.0f m   LINE %.0f m  HDG %.0f%s%s", good, standCode,
                                 rs.empty() ? 0.0f : rs[0].width, rs.empty() ? 0.0f : rs[0].length, rowGap, dist(pend[0], b),
                                 rs.empty() ? 0.0f : rs[0].heading(), why.empty() ? "" : "   ", why.c_str());
            if (good < (int)rs.size()) readout += TextFormat("   %d RED = OFF THE APRON / IN THE WAY", (int)rs.size() - good);
        }
    } else if (tool == Tool::Stand) {
        Stand s;
        s.code = standCode;
        standSizeForCode(standCode, s.width, s.length);
        if (pend.empty()) {
            s.pos = cur;
            s.rot = lastStandRot;
            bool ok = ap->apronAt(cur) >= 0;
            drawStandShape(s, ok && !standClash(s, -1) ? c : cWarn, false, false);
            readout = ok ? TextFormat("CODE %c  %.0f x %.0f m", standCode, s.width, s.length) : "outside apron";
        } else {
            s.pos = pend[0];
            s.rot = standRotFromMouse(pend[0]);
            drawStandShape(s, standClash(s, -1) ? cWarn : c, false, false);
            dashLine(w2s(s.pos), w2s(mouseWorld), 4.0f * U, 4.0f * U, Fade(c, 0.6f), (float)U);
            readout = TextFormat("HDG %.0f   %s", s.heading(), rotWhy.c_str());
        }
    } else if (tool == Tool::Road && !pend.empty()) {
        std::vector<Vec2> pts = pend;
        pts.push_back(cur);
        drawPathShape(pts, roadWidth, c, false);
        readout = TextFormat("L %.1f m   HDG %.1f   W %.0f m", dist(pend.back(), cur), headingOf(cur - pend.back()), roadWidth);
    } else if (tool == Tool::TaxiPath && !pend.empty()) {
        std::vector<Vec2> pts = pend;
        pts.push_back(cur);
        drawPathShape(pts, pathWidth, c, false);
        Vector2 q = w2s(pend[0]);
        Color mc = pendStart.type == AnchorType::Free ? cWarn : cOk;
        DrawRectangleLinesEx({q.x - 4.0f * U, q.y - 4.0f * U, 8.0f * U, 8.0f * U}, 1.5f * U, mc);
        readout = TextFormat("L %.1f m   HDG %.1f", dist(pend.back(), cur), headingOf(cur - pend.back()));
    }

    drawSnapMarker(readout);
}

// Osnap glyph at the snapped point, the tracking line and the live dimension readout.
void CadEditor::drawSnapMarker(const std::string& readout) {
    Vector2 cs = w2s(curSnap.p);
    if (mouseInCanvas) {
        float h = 6.0f * U;
        const char* label = nullptr;
        Color sc = cDosYel;
        switch (curSnap.kind) {
            case 2: DrawRectangleLinesEx({cs.x - h, cs.y - h, 2 * h, 2 * h}, 1.5f * U, sc); label = "ENDPOINT"; break;
            case 3:
                DrawLineEx({cs.x - h, cs.y - h}, {cs.x + h, cs.y + h}, 1.5f * U, sc);
                DrawLineEx({cs.x - h, cs.y + h}, {cs.x + h, cs.y - h}, 1.5f * U, sc);
                DrawRectangleLinesEx({cs.x - h, cs.y - h, 2 * h, 2 * h}, (float)U, sc);
                label = "RUNWAY CL"; break;
            case 4:
                DrawTriangleLines({cs.x, cs.y - h * 1.2f}, {cs.x - h, cs.y + h * 0.8f}, {cs.x + h, cs.y + h * 0.8f}, sc);
                DrawCircleLines((int)cs.x, (int)cs.y, h * 1.5f, sc);
                label = "STAND ENTRY"; break;
            case 5: DrawCircleLines((int)cs.x, (int)cs.y, h, sc); DrawCircleLines((int)cs.x, (int)cs.y, h * 0.5f, sc); label = "PATH NODE"; break;
            case 6: {
                // the join choices on this segment: small ticks, the one taken bright
                static const char* shortName[5] = {"", "SQUARE", "MIDDLE", "45", "30"};
                for (int k = 1; k <= 4; k++) {
                    if (!curSnap.jcOk[k]) continue;
                    Vector2 q = w2s(curSnap.jc[k]);
                    bool on = curSnap.join == k;
                    Color kc = on ? cOk : Fade(cDosYel, 0.55f);
                    DrawRectangleLinesEx({q.x - 3.0f * U, q.y - 3.0f * U, 6.0f * U, 6.0f * U}, (float)U, kc);
                    if (!on) txt(shortName[k], q.x - txtW(shortName[k]) * 0.5f, q.y - 13.0f * U, kc);
                }
                if (curSnap.join == 1 && !pend.empty()) {   // the right-angle mark
                    Vector2 a = w2s(pend.back());
                    float dx = a.x - cs.x, dy = a.y - cs.y, L = sqrtf(dx * dx + dy * dy);
                    const TaxiPath* tp = ap->findPath(curSnap.anchor.ref);
                    if (L > 1 && tp && curSnap.anchor.seg + 1 < (int)tp->pts.size()) {
                        Vector2 p0 = w2s(tp->pts[curSnap.anchor.seg]), p1 = w2s(tp->pts[curSnap.anchor.seg + 1]);
                        float ex = p1.x - p0.x, ey = p1.y - p0.y, eL = sqrtf(ex * ex + ey * ey);
                        if (eL > 1) {
                            float m = 9.0f * U;
                            Vector2 u1 = {dx / L * m, dy / L * m}, u2 = {ex / eL * m, ey / eL * m};
                            DrawLineEx({cs.x + u1.x, cs.y + u1.y}, {cs.x + u1.x + u2.x, cs.y + u1.y + u2.y}, (float)U, cOk);
                            DrawLineEx({cs.x + u2.x, cs.y + u2.y}, {cs.x + u1.x + u2.x, cs.y + u1.y + u2.y}, (float)U, cOk);
                        }
                    }
                }
                DrawCircleLines((int)cs.x, (int)cs.y, h, curSnap.join ? cOk : sc);
                if (curSnap.join) sc = cOk;
                label = "ON PATH";
                break;
            }
            case 8:
                if (!pend.empty()) {  // tracking line through the previous point
                    Vector2 b = w2s(pend.back());
                    float dx = cs.x - b.x, dy = cs.y - b.y;
                    float L = sqrtf(dx * dx + dy * dy);
                    if (L > 1) {
                        dx /= L; dy /= L;
                        float ext = canvas.width + canvas.height;
                        dashLine({b.x - dx * ext, b.y - dy * ext}, {b.x + dx * ext, b.y + dy * ext}, 2.0f * U, 5.0f * U, Fade(cOk, 0.7f), (float)U);
                    }
                }
                DrawLineEx({cs.x - h, cs.y}, {cs.x + h, cs.y}, 1.5f * U, cOk);
                DrawLineEx({cs.x, cs.y - h}, {cs.x, cs.y + h}, 1.5f * U, cOk);
                label = "EXTENSION / PERPENDICULAR";
                sc = cOk;
                break;
            default: break;
        }
        if (label) {
            std::string l = label;
            if (curSnap.anchor.type != AnchorType::Free) l = ap->anchorDesc(curSnap.anchor);
            if (curSnap.join) l += std::string(" - ") + joinName(curSnap.join);
            else if (curSnap.kind == 6 && joinMode > 0 && termId < 0 && tool == Tool::TaxiPath && !pend.empty())
                l = std::string("NO ") + joinName(joinMode) + " POINT ON THIS LINE - " + l;
            txt(l.c_str(), cs.x + 12.0f * U, cs.y + 10.0f * U, sc);
        }
        if (!readout.empty()) {   // kept inside the map, on a dark band so it reads over the drawing
            float tw = txtW(readout.c_str());
            float x = fminf(cs.x + 12.0f * U, canvas.x + canvas.width - tw - 6.0f * U);
            x = fmaxf(x, canvas.x + 4.0f * U);
            DrawRectangleRec({x - 2.0f * U, cs.y - 21.0f * U, tw + 4.0f * U, 12.0f * U}, Color{0, 0, 0, 170});
            txt(readout.c_str(), x, cs.y - 20.0f * U, WHITE);
        }
    }
}

void CadEditor::drawGrips() {
    if (termId >= 0) { if (ttool != TTool::Select || !tsel.kind) return; }
    else if (tool != Tool::Select || !sel.valid()) return;
    for (int i = 0; i < (int)grips.size(); i++) {
        const Grip& g = grips[i];
        Vector2 p = w2s(g.pos);
        bool hot = i == hotGrip || (dragging && dragMoved && dragGrip.kind == g.kind && dragGrip.index == g.index);
        Color fill = hot ? Color{255, 40, 40, 255} : Color{0, 90, 255, 255};
        float big = phone() ? std::max(1.0f, mobileMM(1.6f) / (4.0f * U)) : 1.0f;   // touch: handles a finger can find
        float h = 4.0f * U * big;
        switch (g.kind) {
            case G_VERTEX:
                DrawRectangleRec({p.x - h, p.y - h, 2 * h, 2 * h}, fill);
                DrawRectangleLinesEx({p.x - h, p.y - h, 2 * h, 2 * h}, (float)U, WHITE);
                break;
            case G_MID: {
                float m = 3.0f * U * big;
                DrawRectangleLinesEx({p.x - m, p.y - m, 2 * m, 2 * m}, (float)U, hot ? fill : cOk);
                DrawLineEx({p.x - m + U, p.y}, {p.x + m - U, p.y}, (float)U, hot ? fill : cOk);
                DrawLineEx({p.x, p.y - m + U}, {p.x, p.y + m - U}, (float)U, hot ? fill : cOk);
                break;
            }
            case G_ROTATE:
                DrawCircleV(p, h, fill);
                DrawCircleLines((int)p.x, (int)p.y, h + U, WHITE);
                break;
            default: {  // width / length: a diamond with a double arrow along the way it drags
                const Stand* st = termId < 0 && sel.type == EntType::Stand ? ap->findStand(sel.id) : nullptr;
                float r = st ? h * 2.0f : h * 1.35f;
                DrawPoly(p, 4, r, 0, fill);
                DrawPolyLines(p, 4, r, 0, WHITE);
                if (st) {
                    Vec2 ax = g.kind == G_WIDTH ? st->side() : st->nose();
                    Vector2 a = w2s(g.pos + ax * (r * 1.0f / zoom)), b = w2s(g.pos - ax * (r * 1.0f / zoom));
                    float dx = a.x - b.x, dy = a.y - b.y, L = sqrtf(dx * dx + dy * dy);
                    if (L > 1) {
                        dx /= L; dy /= L;
                        DrawLineEx(a, b, 1.5f * U, WHITE);
                        float k = 3.0f * U;
                        for (Vector2 e : {a, b}) {
                            float sg = (e.x == a.x && e.y == a.y) ? 1.0f : -1.0f;
                            DrawLineEx(e, {e.x - sg * dx * k - dy * k, e.y - sg * dy * k + dx * k}, 1.5f * U, WHITE);
                            DrawLineEx(e, {e.x - sg * dx * k + dy * k, e.y - sg * dy * k - dx * k}, 1.5f * U, WHITE);
                        }
                    }
                }
                break;
            }
        }
    }
    bool standSel = termId < 0 && sel.type == EntType::Stand;
    if (hotGrip >= 0 && hotGrip < (int)grips.size() && !dragging) {
        static const char* tip[] = {"drag: move corner   Del: remove", "drag: add corner", "move", "drag: width", "drag: length", "drag: rotate"};
        static const char* standTip[] = {"", "", "move", "drag: width (wingspan room)", "drag: length (the front stays)", "drag: turn (snaps to the terminal / stands)"};
        Vector2 p = w2s(grips[hotGrip].pos);
        txt(standSel ? standTip[grips[hotGrip].kind] : tip[grips[hotGrip].kind], p.x + 12.0f * U, p.y + 8.0f * U, cDosYel);
    }
    if (standSel && dragging && dragMoved) {   // live size / heading while a stand grip is dragged
        if (const Stand* st = ap->findStand(sel.id)) {
            const AircraftInfo* nx = nullptr;
            const AircraftInfo* big = biggestFit(st->width, st->length, nullptr, nullptr, &nx);
            std::string t = dragGrip.kind == G_ROTATE ? TextFormat("HDG %.0f   %s", st->heading(), rotWhy.c_str())
                          : TextFormat("%.0f x %.0f m   CODE %c   FITS %s", st->width, st->length, st->code, big ? big->id : "NOTHING");
            if (dragGrip.kind == G_WIDTH || dragGrip.kind == G_LENGTH)
                if (nx) t += TextFormat("   NEXT: %s NEEDS %.0f x %.0f", nx->id, standWidthNeed(nx), standLengthNeed(nx));
            Vector2 m = phone() ? w2s(cam) : GetMousePosition();
            float tw = txtW(t.c_str());
            DrawRectangleRec({m.x + 14.0f * U, m.y - 22.0f * U, tw + 6.0f * U, 13.0f * U}, Color{0, 0, 0, 210});
            txt(t.c_str(), m.x + 17.0f * U, m.y - 21.0f * U, cDosYel);
        }
    }
}

void CadEditor::drawOverlays() {
    float x0 = canvas.x, y0 = canvas.y, x1 = canvas.x + canvas.width, y1 = canvas.y + canvas.height;

    // UCS icon (bottom-left)
    {
        float ox = x0 + 18.0f * U, oy = y1 - 18.0f * U, L = 34.0f * U;
        Color c = WHITE;
        DrawLineEx({ox, oy}, {ox + L, oy}, (float)U, c);
        DrawLineEx({ox, oy}, {ox, oy - L}, (float)U, c);
        DrawTriangle({ox + L + 6.0f * U, oy}, {ox + L, oy - 3.0f * U}, {ox + L, oy + 3.0f * U}, c);
        DrawTriangle({ox, oy - L - 6.0f * U}, {ox - 3.0f * U, oy - L}, {ox + 3.0f * U, oy - L}, c);
        DrawRectangleLinesEx({ox - 3.0f * U, oy - 3.0f * U, 6.0f * U, 6.0f * U}, (float)U, c);
        txt("X", ox + L + 9.0f * U, oy - 5.0f * U, c);
        txt("Y", ox - 3.0f * U, oy - L - 18.0f * U, c);
    }
    // scale bar (bottom-right)
    {
        float target = 170.0f * U / zoom;
        float p10 = powf(10.0f, floorf(log10f(target)));
        float m = target / p10 >= 5 ? 5 * p10 : target / p10 >= 2 ? 2 * p10 : p10;
        float len = m * zoom;
        float bx = x1 - 24.0f * U - len, by = y1 - 16.0f * U;
        Color c = cDosYel;
        DrawLineEx({bx, by}, {bx + len, by}, (float)U, c);
        for (int i = 0; i <= 4; i++) {
            float tx = bx + len * i / 4.0f;
            float th = (i % 2 == 0 ? 6.0f : 3.0f) * U;
            DrawLineEx({tx, by}, {tx, by - th}, (float)U, c);
        }
        txt("0", bx - 2.0f * U, by - 18.0f * U, c);
        const char* mid = TextFormat("%g", m / 2);
        txt(mid, bx + len / 2 - txtW(mid) / 2.0f, by - 18.0f * U, c);
        const char* full = TextFormat("%g M", m);
        txt(full, bx + len - txtW(full) / 2.0f, by - 18.0f * U, c);
    }
    // north arrow (top-right)
    {
        float cx = x1 - 26.0f * U, cy = y0 + 40.0f * U;
        Color c = cOk;
        DrawLineEx({cx, cy + 16.0f * U}, {cx, cy - 16.0f * U}, (float)U, c);
        DrawLineEx({cx, cy - 16.0f * U}, {cx - 5.0f * U, cy - 6.0f * U}, (float)U, c);
        DrawLineEx({cx, cy - 16.0f * U}, {cx + 5.0f * U, cy - 6.0f * U}, (float)U, c);
        DrawCircleLines((int)cx, (int)cy, 5.0f * U, c);
        txt("N", cx - 3.0f * U, cy - 30.0f * U, c);
    }
    if (ap->empty() && pend.empty()) {
        const char* a = "EMPTY DRAWING";
        const char* b = "Start with RUNWAY (two head points), then APRON, STAND and TAXIPATH.   F1 = help";
        txt(a, (x0 + x1) / 2 - txtW(a, 2) / 2.0f, (y0 + y1) / 2 - 30.0f * U, Fade(cRunway, 0.8f), 2);
        txt(b, (x0 + x1) / 2 - txtW(b) / 2.0f, (y0 + y1) / 2 + 2.0f * U, cDosGray);
    }
}

void CadEditor::drawCrosshair() {
    if (!mouseInCanvas) return;
    Vector2 m = GetMousePosition();
    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    Vector2 c = selecting ? m : w2s(curSnap.p);
    Color col = Fade(WHITE, 0.75f);
    float gap = 5.0f * U;
    DrawLineEx({canvas.x, c.y}, {c.x - gap, c.y}, (float)U, col);
    DrawLineEx({c.x + gap, c.y}, {canvas.x + canvas.width, c.y}, (float)U, col);
    DrawLineEx({c.x, canvas.y}, {c.x, c.y - gap}, (float)U, col);
    DrawLineEx({c.x, c.y + gap}, {c.x, canvas.y + canvas.height}, (float)U, col);
    DrawRectangleLinesEx({c.x - gap, c.y - gap, 2 * gap, 2 * gap}, (float)U, WHITE);
}

// ---------------------------------------------------------------- drawing: chrome

void CadEditor::drawTopBar() {
    DrawRectangleRec(topbar, cDosBlue);
    float y = topbar.y + 3.0f * U;
    EntType te = tool == Tool::Select ? sel.type : toolEnt(tool);
    const char* layer = te == EntType::None ? "0" : zoneName(zoneOf(te));
    if (termId >= 0) layer = "TERMINAL INTERIOR";
    float x = 6.0f * U;
    const char* l = TextFormat("Layer %s", layer);
    txt(l, x, y, WHITE);
    x += fmaxf((float)txtW(l) + 14.0f * U, 150.0f * U);
    auto flag = [&](const char* name, bool on) {
        txt(name, x, y, on ? WHITE : Color{90, 90, 200, 255});
        x += txtW(name) + 10.0f * U;
    };
    flag(angleStep == 45 ? "Angle45" : "Angle90", angleStep != 0);
    flag("Track", trackOn);
    flag("Snap", snapOn);
    flag("Osnap", osnapOn);
    flag("Grid", gridOn);

    bool selecting = termId >= 0 ? ttool == TTool::Select : tool == Tool::Select;
    Vec2 p = selecting ? mouseWorld : curSnap.p;
    const char* co = TextFormat("%.2f, %.2f", p.x, p.y);
    txt(co, topbar.width * 0.5f - txtW(co) * 0.5f, y, WHITE);

    const char* nm = TextFormat("%s%s   1px = %.2f m", ap->name.c_str(), dirty ? " *" : "", 1.0f / zoom);
    float nx = side.x - txtW(nm) - 10.0f * U;
    txt(nm, nx, y, cDosCyan);
    if (sim && termId < 0) {   // the cash, and what the changes will cost when the 3D view opens
        double un = sim->unpaidBuild(*ap);
        std::string m = sim->sandbox ? std::string("SANDBOX") : "CASH " + moneyText(sim->money);
        if (un > 0.5) m += "  BUILD -" + moneyText(un);
        else if (un < -0.5) m += "  SALVAGE +" + moneyText(-un * kSalvage);
        Color mc = !sim->buildProblem(*ap).empty() ? cWarn : un > 0.5 ? cDosYel : cOk;
        txt(m.c_str(), nx - txtW(m.c_str()) - 18.0f * U, y, mc);
    }
    txt("AIRPORT CAD", side.x + 8.0f * U, y, cDosYel);
}

bool CadEditor::field(const char* label, std::string& val, const char* key) {
    if (phone()) return phoneField(label, val, key);
    float x = side.x + 6.0f * U, h = 11.0f * U;
    float vx = side.x + side.width * 0.46f;
    Rectangle vr = {vx, propY, side.x + side.width - 5.0f * U - vx, h - 1.0f * U};
    txt(label, x, propY + 0.5f * U, cDosCyan);
    bool committed = false;
    if (key) {
        if (editKey == key) {
            DrawRectangleRec(vr, BLACK);
            DrawRectangleLinesEx(vr, (float)U, cDosYel);
            bool blink = fmod(GetTime(), 1.0) < 0.5;
            txt((editBuf + (blink ? "_" : "")).c_str(), vx + 3.0f * U, propY + 0.5f * U, cDosYel);
            if (editCommit) { val = editBuf; committed = true; editKey.clear(); editCommit = false; }
        } else {
            DrawRectangleRec(vr, Color{0, 0, 90, 255});
            txt(val.c_str(), vx + 3.0f * U, propY + 0.5f * U, WHITE);
            if (!helpOn && CheckCollisionPointRec(GetMousePosition(), vr) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                editKey = key;
                editBuf = val;
            }
        }
    } else {
        txt(val.c_str(), vx + 3.0f * U, propY + 0.5f * U, cDosGray);
    }
    propY += h;
    return committed;
}

void CadEditor::infoLine(const char* text, Color c) {
    if (phone()) { phoneInfoLine(text, c); return; }
    txt(text, side.x + 6.0f * U, propY + 0.5f * U, c);
    propY += 11.0f * U;
}

bool CadEditor::propButton(const char* label) {
    if (phone()) return phonePropButton(label);
    Rectangle r = {side.x + 6.0f * U, propY + 2.0f * U, side.width - 12.0f * U, 13.0f * U};
    uiNote(label, r);
    bool hov = !helpOn && CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRec(r, hov ? cDosCyan : Color{0, 0, 90, 255});
    DrawRectangleLinesEx(r, (float)U, cDosCyan);
    txt(label, r.x + (r.width - txtW(label)) * 0.5f, r.y + 1.5f * U, hov ? BLACK : cDosYel);
    propY += 18.0f * U;
    return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

int CadEditor::propButtons(const std::vector<std::string>& labels, int active) {
    if (phone()) return phonePropButtons(labels, active);
    int n = (int)labels.size(), clicked = -1;
    float x0 = side.x + 6.0f * U, w = (side.width - 12.0f * U - (n - 1) * 3.0f * U) / std::max(1, n);
    for (int i = 0; i < n; i++) {
        Rectangle r = {x0 + i * (w + 3.0f * U), propY + 2.0f * U, w, 13.0f * U};
        uiNote(labels[i].c_str(), r);
        bool hov = !helpOn && CheckCollisionPointRec(GetMousePosition(), r);
        bool on = i == active;
        DrawRectangleRec(r, on ? cDosYel : hov ? cDosCyan : Color{0, 0, 90, 255});
        DrawRectangleLinesEx(r, (float)U, cDosCyan);
        txt(labels[i].c_str(), r.x + (r.width - txtW(labels[i].c_str())) * 0.5f, r.y + 1.5f * U, on || hov ? BLACK : cDosYel);
        if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) clicked = i;
    }
    propY += 18.0f * U;
    return clicked;
}

// What a taxi path's width means in size codes: the wheels it takes, and (for a drawn path) whether
// the stands whose aircraft taxi on it need more. pathId < 0: a path not drawn yet.
void CadEditor::pathCodeLines(float width, int pathId) {
    char code = codeForTaxiWidth(width);
    if (!code) {
        infoLine(TextFormat("TOO NARROW: CODE A NEEDS %.4g m", taxiWidthNeed('A')), cWarn);
        return;
    }
    infoLine(TextFormat("WHEELS: CODE %c AND SMALLER", code), cOk);
    infoLine(TextFormat("(WINGSPAN UP TO %.0f m)", codeMaxSpan(code)), cDosGray);
    char need = 0;
    if (pathId >= 0) need = pathTrafficCode(*ap, pathId);
    else for (auto& s : ap->stands) need = std::max(need, s.code);
    if (!need) {
        infoLine(pathId >= 0 ? "NO STAND'S WAY RUNS OVER IT" : "NO STANDS YET", cDosGray);
        return;
    }
    infoLine(TextFormat(pathId >= 0 ? "ITS STANDS: UP TO CODE %c" : "BIGGEST STAND: CODE %c", need), cDosCyan);
    if (code < need) infoLine(TextFormat("TOO NARROW: CLICK %c (%.4g m)", need, taxiWidthNeed(need)), cWarn);
    else if (pathId >= 0 && taxiWidthNeed(code) > taxiWidthNeed(need)) infoLine(TextFormat("CODE %c WOULD BE ENOUGH", need), cDosGray);
}

// One row of the side screen-menu. Returns true when clicked.
bool CadEditor::sideItem(float& y, const char* label, bool active, Color tc) {
    if (phone()) return phoneSideItem(y, label, active, tc);
    float rowH = 11.0f * U;
    Rectangle r = {side.x + 2.0f * U, y, side.width - 4.0f * U, rowH};
    uiNote(label, r);
    bool hov = !helpOn && CheckCollisionPointRec(GetMousePosition(), r);
    if (active) { DrawRectangleRec(r, cDosCyan); tc = BLACK; }
    else if (hov) DrawRectangleRec(r, Color{40, 40, 230, 255});
    txt(label, r.x + 5.0f * U, y + 0.5f * U, tc);
    y += rowH;
    return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// Drawing aids and file commands shared by the airport menu and the terminal menu.
void CadEditor::drawSettingsItems(float& y) {
    y += 4.0f * U;
    if (sideItem(y, TextFormat("SHAPE: %s", rectMode ? "RECTANGLE" : "POLYGON"), false, cDosYel)) { rectMode = !rectMode; pend.clear(); }
    if (sideItem(y, TextFormat("ANGLE: %s", angleStep == 0 ? "FREE" : angleStep == 45 ? "0/45/90" : "0/90"), false, WHITE))
        angleStep = angleStep == 0 ? 90 : angleStep == 90 ? 45 : 0;
    if (sideItem(y, TextFormat("TRACK: %s", trackOn ? "ON" : "OFF"), false, WHITE)) trackOn = !trackOn;
    if (termId < 0 && sideItem(y, TextFormat("JOIN:  %s", joinName(joinMode)), false, WHITE)) joinMode = (joinMode + 1) % 5;
    if (sideItem(y, TextFormat("SNAP:  %s  %gm", snapOn ? "ON" : "OFF", snapStep), false, WHITE)) snapOn = !snapOn;
    if (sideItem(y, TextFormat("OSNAP: %s", osnapOn ? "ON" : "OFF"), false, WHITE)) osnapOn = !osnapOn;
    if (sideItem(y, TextFormat("GRID:  %s", gridOn ? "ON" : "OFF"), false, WHITE)) gridOn = !gridOn;
    y += 4.0f * U;
    if (sideItem(y, "ZOOM EXTENTS", false, WHITE)) zoomExtents();
    if (sideItem(y, "UNDO", false, WHITE)) undo();
    if (sideItem(y, "REDO", false, WHITE)) redo();
    if (sideItem(y, "ERASE", false, WHITE)) deleteSelection();
    y += 4.0f * U;
    if (sideItem(y, "SAVE:", false, WHITE)) result = Result::Save;
    if (sideItem(y, "3D VIEW", false, cDosYel)) result = Result::View3D;
    if (sideItem(y, TextFormat("GUIDE: %s", guideOn ? "ON" : "OFF"), false, cOk)) guideOn = !guideOn;
    if (sideItem(y, TextFormat("HINTS: %s", hintsOn ? "ON" : "OFF"), false, cOk)) hintsOn = !hintsOn;
    if (sideItem(y, "HELP", false, WHITE)) helpOn = true;
}

void CadEditor::drawProps() {
    std::string v;
    auto changed = [&]() { ap->resolve(); dirty = true; };
    auto fval = [&](const std::string& s) { return (float)atof(s.c_str()); };

    DrawLineEx({side.x, propY}, {side.x + side.width, propY}, (float)U, cDosCyan);
    propY += 4.0f * U;

    if (tool == Tool::Stand) {   // what the next stand (or row) will be
        infoLine(standRow ? "NEW STAND ROW" : "NEW STAND", cDosYel);
        if (int k = propButtons({"ONE STAND", "A ROW"}, standRow ? 1 : 0); k >= 0 && (k == 1) != standRow) { standRow = k == 1; pend.clear(); }
        infoLine("SIZE OF CODE (CLICK):", cDosCyan);
        if (int k = propButtons({"A", "B", "C", "D", "E", "F"}, standCode - 'A'); k >= 0) standCode = (char)('A' + k);
        float w, l;
        standSizeForCode(standCode, w, l);
        v = TextFormat("%.0f x %.0f m", w, l);
        field("SIZE", v, nullptr);
        int fit = 0, all = 0;
        const AircraftInfo* big = biggestFit(w, l, &fit, &all);
        v = big ? TextFormat("%s (%d SEATS)", big->id, big->seats) : "NOTHING !";
        field("FITS UP TO", v, nullptr);
        infoLine(TextFormat("%d OF %d AIRLINER TYPES FIT", fit, all), cDosGray);
        if (standRow) {
            v = num(rowGap);
            if (field("GAP m", v, "t.gap")) rowGap = clampf(fval(v), 0, 60);
        }
        infoLine(TextFormat("HEADING SNAP: %d DEG STEPS", standAngle), cDosCyan);
        static const int steps[] = {5, 10, 15, 30, 45, 90};
        int on = -1;
        for (int i = 0; i < 6; i++) if (steps[i] == standAngle) on = i;
        if (int k = propButtons({"5", "10", "15", "30", "45", "90"}, on); k >= 0) { standAngle = steps[k]; snapOn = true; }
        infoLine("ALSO SNAPS TO THE TERMINAL,", cDosGray);
        infoLine("APRON EDGES, NEAR STANDS", cDosGray);
        infoLine("RESIZE: SELECT A STAND,", cDosGray);
        infoLine("DRAG ITS ARROWS", cDosGray);
    } else if (tool == Tool::TaxiPath && termId < 0) {   // what the next taxi path will be
        infoLine("NEW TAXI PATH", cDosYel);
        infoLine("WIDTH FOR CODE (CLICK):", cDosCyan);
        char cur = codeForTaxiWidth(pathWidth);
        if (int k = propButtons({"A", "B", "C", "D", "E + F"}, cur ? std::min(4, cur - 'A') : -1); k >= 0) {   // (E and F need the same width)
            if (k == 4) k = 5;
            pathWidth = taxiWidthNeed((char)('A' + k));
            say("Taxi path width = %.4g m: the wheels of code %c aircraft and smaller.", pathWidth, 'A' + k);
        }
        v = num(pathWidth);
        if (field("WIDTH m", v, "t.pw") && fval(v) > 0) pathWidth = clampf(fval(v), 5, 80);
        pathCodeLines(pathWidth, -1);
        infoLine("WIDEN A PATH: SELECT IT,", cDosGray);
        infoLine("CLICK A CODE THERE", cDosGray);
    } else if (sel.type == EntType::Runway && ap->findRunway(sel.id)) {
        Runway* r = ap->findRunway(sel.id);
        infoLine(TextFormat("RUNWAY %s", r->name.c_str()), cDosYel);
        v = num(r->length());
        if (field("LENGTH m", v, "r.len") && fval(v) >= 20) { pushUndo(); r->b = r->a + r->dir() * fval(v); changed(); }
        v = num(r->width);
        if (field("WIDTH m", v, "r.wid") && fval(v) > 0) { pushUndo(); r->width = clampf(fval(v), 10, 120); changed(); }
        v = num(r->heading());
        if (field("HEADING", v, "r.hdg")) { pushUndo(); r->b = r->a + dirOfHeading(fval(v)) * r->length(); changed(); }
        v = num(r->a.x);
        if (field("HEAD A  X", v, "r.ax")) { pushUndo(); r->a.x = fval(v); changed(); }
        v = num(r->a.y);
        if (field("HEAD A  Y", v, "r.ay")) { pushUndo(); r->a.y = fval(v); changed(); }
        v = num(r->b.x);
        if (field("HEAD B  X", v, "r.bx")) { pushUndo(); r->b.x = fval(v); changed(); }
        v = num(r->b.y);
        if (field("HEAD B  Y", v, "r.by")) { pushUndo(); r->b.y = fval(v); changed(); }
    } else if (sel.type == EntType::Stand && ap->findStand(sel.id)) {
        Stand* s = ap->findStand(sel.id);
        infoLine(TextFormat("STAND %s", s->name.c_str()), cDosYel);
        v = s->name;
        if (field("NAME", v, "s.name") && !v.empty()) { pushUndo(); s->name = v; changed(); }
        // the size: a code letter sets the standard size, or width and length are typed (or dragged:
        // the grips on the side and the tail edge). The front edge - the stop line at the terminal -
        // stays where it is, so a jetway keeps reaching the stand; the code follows the size.
        auto toCode = [&](char c) {
            pushUndo();
            float w, l;
            standSizeForCode(c, w, l);
            s->width = w;
            setStandLength(*s, l);
            s->code = c;
            changed();
            say("Stand %s: standard size for code %c, %.0f x %.0f m. The front edge (stop line) stays where it was.", s->name.c_str(), c, w, l);
        };
        v = std::string(1, s->code);
        if (field("CODE A-F", v, "s.code") && !v.empty()) {
            char c = (char)toupper(v[0]);
            if (c >= 'A' && c <= 'F') toCode(c);
        }
        infoLine("SIZE OF CODE (CLICK):", cDosCyan);
        if (int k = propButtons({"A", "B", "C", "D", "E", "F"}, s->code - 'A'); k >= 0) toCode((char)('A' + k));
        v = num(s->width);
        if (field("WIDTH m", v, "s.wid") && fval(v) > 0) { pushUndo(); s->width = clampf(fval(v), 10, 120); s->code = standCodeForSize(s->width, s->length); changed(); }
        // the buttons go to the next round figure (5 m steps): 42 -> 45 -> 50, 47 -> 45 -> 40
        auto step5 = [](float x, bool up) { return up ? (floorf(x / 5 + 0.001f) + 1) * 5 : (ceilf(x / 5 - 0.001f) - 1) * 5; };
        if (int k = propButtons({"WIDTH -5", "WIDTH +5"}); k >= 0) {
            pushUndo();
            s->width = clampf(step5(s->width, k == 1), 10, 120);
            s->code = standCodeForSize(s->width, s->length);
            changed();
        }
        v = num(s->length);
        if (field("LENGTH m", v, "s.len") && fval(v) > 0) { pushUndo(); setStandLength(*s, fval(v)); changed(); }
        if (int k = propButtons({"LENGTH -5", "LENGTH +5"}); k >= 0) { pushUndo(); setStandLength(*s, clampf(step5(s->length, k == 1), 10, 120)); changed(); }
        {   // the nose room: how far short of the front edge the biggest type that fits stops
            int fit = 0, all = 0;
            const AircraftInfo* big = biggestFit(s->width, s->length, &fit, &all, nullptr);
            if (big) {
                float room = std::min(standNoseRoom(big->L), std::max(1.0f, s->length - big->L));
                infoLine(TextFormat("NOSE ROOM FOR THE %s: %.0f M (%.0f WANTED)", big->id, room, standNoseRoom(big->L)), room + 0.01f >= standNoseRoom(big->L) ? cDosGray : cDosYel);
            }
        }
        if (propButton("ALL STANDS +10 M LONGER")) { longerStands(10, true); return; }
        {   // the biggest airliner of today that fits, how many types fit, and what the next size up needs
            int fit = 0, all = 0;
            const AircraftInfo* nx = nullptr;
            const AircraftInfo* big = biggestFit(s->width, s->length, &fit, &all, &nx);
            v = big ? TextFormat("%s (%d SEATS)", big->id, big->seats) : "NOTHING !";
            field("FITS UP TO", v, nullptr);
            infoLine(TextFormat("%d OF %d AIRLINER TYPES FIT", fit, all), fit ? cDosGray : cWarn);
            if (nx) infoLine(TextFormat("BIGGER: %s NEEDS %.0f x %.0f", nx->id, standWidthNeed(nx), standLengthNeed(nx)), cDosGray);
            if (standClash(*s, s->id)) infoLine("OVERLAPS ANOTHER STAND !", cWarn);
        }
        v = num(s->heading());
        if (field("HEADING", v, "s.hdg")) { pushUndo(); s->rot = rad(90.0f - fval(v)); changed(); }
        {   // turning: by the snap step, or square to the nearest terminal edge, nose in
            std::string m = TextFormat("-%d", standAngle), p = TextFormat("+%d", standAngle);
            int k = propButtons({"TURN " + m, "TURN " + p});
            if (k == 0 || k == 1) { pushUndo(); s->rot += rad((float)standAngle) * (k == 0 ? 1.0f : -1.0f); changed(); }
            if (propButton("FACE THE TERMINAL")) k = 2;
            if (k == 2) {
                float bd = 1e9f;
                Vec2 q{}, e{1, 0};
                for (auto& t : ap->terminals) {
                    size_t n = t.pts.size();
                    for (size_t i = 0; i < n; i++) {
                        float tt = 0, d = distPointSeg(s->pos, t.pts[i], t.pts[(i + 1) % n], &tt);
                        if (d < bd) { bd = d; e = t.pts[(i + 1) % n] - t.pts[i]; q = t.pts[i] + e * tt; }
                    }
                }
                if (bd > 1e8f) say("There is no terminal to face.");
                else {
                    Vec2 nrm = normalize(perp(e));
                    if (dot(q - s->pos, nrm) < 0) nrm = nrm * -1.0f;
                    pushUndo();
                    s->rot = atan2f(nrm.y, nrm.x);
                    changed();
                    say("Stand %s now faces the terminal, nose in (heading %.0f).", s->name.c_str(), s->heading());
                }
            }
        }
        infoLine(TextFormat("COPY BESIDE IT (GAP %.0f m):", rowGap), cDosCyan);
        if (int k = propButtons({"+1 LEFT", "+1 RIGHT", "FILL ROW"}); k >= 0) {
            int sid = s->id;
            std::string nm = s->name;
            int n = copyStand(sid, k == 1 ? -1 : 1, k == 2);
            if (!n) say("No room for a copy of %s there: it needs apron under it, clear of other stands.", nm.c_str());
            else say("%d cop%s of stand %s added (same size, heading and boarding%s). LEFT / RIGHT as seen from the cockpit.", n, n == 1 ? "y" : "ies",
                     nm.c_str(), k == 2 ? ", along the row to the ends of the apron" : "");
            return;   // the stand list changed under s
        }
        v = num(s->pos.x);
        if (field("CENTRE X", v, "s.x")) { pushUndo(); s->pos.x = fval(v); changed(); }
        v = num(s->pos.y);
        if (field("CENTRE Y", v, "s.y")) { pushUndo(); s->pos.y = fval(v); changed(); }
        const PolyArea* a = ap->findPoly(EntType::Apron, s->apronId);
        v = a ? a->name : "NONE !";
        field("APRON", v, nullptr);
        v = "1 AIRCRAFT";
        field("CAPACITY", v, nullptr);
        // how passengers board: a bridge to a jetway gate, or a ground gate - on foot when the stand
        // lies at the terminal, by apron bus when it is a remote stand
        float gap = ap->standGap(*s);
        bool nearT = gap <= kJetwayMaxGap + 0.01f;
        v = gap > 1e8f ? "-" : num(gap);
        field("TO TERMINAL m", v, nullptr);
        v = boardingName(s->boarding);
        if (field("BOARDING", v, "s.board") && !v.empty()) {
            char c = (char)toupper(v[0]);
            if (c == 'J') say("Jetways are built in the terminal editor: select the terminal, EDIT FLOORS, JETWAY, click a jetway gate (floor 1 or 2), then this stand.");
            else if ((c == 'W' || c == 'S') && !nearT && s->use == 0)
                say("Stand %s is %.0f m from the terminal: passengers walk only from a stand within %.0f m of it. This is a remote stand - they go by apron bus.",
                    s->name.c_str(), gap, kJetwayMaxGap);
            else if (c == 'W' || c == 'S' || c == 'B') {
                pushUndo();
                s->boarding = c == 'W' ? Boarding::Walk : c == 'B' ? Boarding::Bus : Boarding::StairCar;
                s->gateId = s->gate2Id = -1;   // no bridge any more
                changed();
                if (ap->busGateCount() == 0) say("Add a GROUND GATE on the ground floor of a terminal: that is where these passengers go in and out.");
            }
            else say("Boarding: type W (walk, own stairs), S (walk, stair truck), B (apron bus). A jetway is built by linking a jetway gate.");
        }
        v = s->use == 1 ? "-" : standClassName(s->cls());
        field("CLASS", v, nullptr);
        if (s->use == 0 && s->boarding != Boarding::Jetway && ap->busGateCount() == 0) infoLine("NO GROUND GATE IN ANY TERMINAL", cWarn);
        if (s->boarding == Boarding::Jetway || s->use == 1) {
            const TermItem* g = ap->gateOfStand(*s);
            v = g ? g->name : s->use == 1 ? "-" : "NONE !";
            if (g && s->gate2Id >= 0) {
                const TermItem* g2 = s->bridgeUse == BU_DOM_INTL ? ap->gateOfStand(*s, nullptr, nullptr, false, 1) : ap->gateOfStand(*s, nullptr, nullptr, true);
                if (g2 && g2 != g) v += " + " + g2->name;
            }
            field("GATE", v, nullptr);
        } else {   // no gate of its own: whichever ground gate is free
            int nd = (int)ap->groundGates(*s, 0).size(), ni = (int)ap->groundGates(*s, 1).size();
            v = nd + ni ? TextFormat("ANY OF %d GROUND", nd + ni) : "NONE !";
            field("GATE", v, nullptr);
            if (nd + ni) infoLine(nd && ni ? TextFormat("%d DOMESTIC, %d INTERNATIONAL", nd, ni) : ni ? "INTERNATIONAL FLIGHTS ONLY" : "DOMESTIC FLIGHTS ONLY", cDosGray);
        }
        if (canDoubleBridge(*s)) {   // a big stand: a second tunnel to the second door
            infoLine("PASSENGER BRIDGE (CLICK):", cDosGray);
            Stand one = *s, two = *s;
            one.bridges = 1;
            two.bridges = 2;
            std::string price = moneyText(bridgePrice(two) - bridgePrice(one));
            if (int k = propButtons({"SINGLE", TextFormat("DOUBLE  +%s", price.c_str())}, s->bridges == 2 ? 1 : 0); k >= 0 && k + 1 != s->bridges) {
                pushUndo();
                s->bridges = k + 1;
                changed();
                if (k) say("Stand %s: DOUBLE BRIDGE - wide-body aircraft board and leave through two doors at once, and their airlines pay a quarter more for the stand. DOUBLEJET doubles every bridge of a code D, E or F stand.", s->name.c_str());
                else say("Stand %s: a single bridge again.", s->name.c_str());
            }
        }
        if (s->boarding == Boarding::Jetway && s->gate2Id >= 0) {
            // a bridge to jetway gates on two floors: what each is for
            const PolyArea* ta = nullptr;
            int fd = 0, fa = 0;
            if (s->bridgeUse == BU_DOM_INTL) {
                const TermItem* gd = ap->gateOfStand(*s, &ta, &fd, false, 0);
                const TermItem* gi = ap->gateOfStand(*s, &ta, &fa, false, 1);
                v = gd ? gd->name + " F" + std::to_string(fd) : "-";
                field("DOMESTIC", v, nullptr);
                v = gi ? gi->name + " F" + std::to_string(fa) : "-";
                field("INTERNATIONAL", v, nullptr);
            } else {
                const TermItem* gd = ap->gateOfStand(*s, &ta, &fd, false);
                const TermItem* ga = ap->gateOfStand(*s, &ta, &fa, true);
                v = gd ? gd->name + " F" + std::to_string(fd) : "-";
                field("DEPARTURES", v, nullptr);
                v = ga ? ga->name + " F" + std::to_string(fa) : "-";
                field("ARRIVALS", v, nullptr);
            }
            if (propButton(s->bridgeUse == BU_DOM_INTL ? "BRIDGE: DOMESTIC / INTL" : "BRIDGE: ARRIVALS / DEPARTURES")) {
                pushUndo();
                s->bridgeUse = s->bridgeUse == BU_DOM_INTL ? BU_DEP_UP : BU_DOM_INTL;
                changed();
                say("Stand %s: the bridge's two gates are now for %s.", s->name.c_str(), bridgeUseName(s->bridgeUse));
            }
            if (s->bridgeUse != BU_DOM_INTL && propButton("SWAP: DEPARTURES <> ARRIVALS")) {
                pushUndo();
                s->bridgeUse = s->bridgeUse == BU_DEP_UP ? BU_DEP_DOWN : BU_DEP_UP;
                changed();
                say("Stand %s: %s.", s->name.c_str(), bridgeUseName(s->bridgeUse));
            }
            std::string bp = ap->bridgeProblem(*s);
            if (!bp.empty()) infoLine("NOT ONE GATE OF EACH ZONE !", cWarn);
            else if (s->bridgeUse == BU_DOM_INTL) infoLine("TAKES DOMESTIC AND INTL FLIGHTS", cOk);
        }
        infoLine(s->boarding == Boarding::Jetway ? "JETWAY: DEAREST STAND FOR AN AIRLINE" : s->boarding == Boarding::Bus
                 ? "REMOTE: CHEAPEST STAND, APRON BUS" : "CONTACT: AT THE TERMINAL, ON FOOT", cDosGray);
        infoLine("W=WALK S=STAIRS B=BUS", cDosGray);
        // who parks here: airline flights from contracts, or general aviation (private / business aircraft)
        v = s->use == 1 ? "GENERAL AVIATION" : "AIRLINE";
        if (field("USE", v, "s.use") && !v.empty()) {
            char c = (char)toupper(v[0]);
            if (c == 'G' || c == 'A') { pushUndo(); s->use = c == 'G' ? 1 : 0; changed(); }
            else say("Stand use: type A (airline flights) or G (general aviation parking).");
        }
        if (int k = propButtons({"AIRLINE", "GENERAL AVIATION"}, s->use); k >= 0 && k != s->use) {
            pushUndo();
            s->use = k;
            changed();
            say(k ? "Stand %s: GENERAL AVIATION - private aircraft park here (King Air to business jets, the bigger the stand the bigger the jet); they pay landing, parking by the hour and handling."
                  : "Stand %s: AIRLINE flights (contracts).", s->name.c_str());
        }
        infoLine(s->use ? "PRIVATE AIRCRAFT: FEES IN FINANCE" : "AIRLINE CONTRACTS (OPERATIONS)", cDosGray);
    } else if (sel.type == EntType::Road && ap->findRoad(sel.id)) {
        TaxiPath* p = ap->findRoad(sel.id);
        infoLine(TextFormat("SERVICE ROAD %s", p->name.c_str()), cDosYel);
        v = p->name;
        if (field("NAME", v, "rd.name") && !v.empty()) { pushUndo(); p->name = v; changed(); }
        v = num(p->width);
        if (field("WIDTH m", v, "rd.wid") && fval(v) > 0) { pushUndo(); p->width = clampf(fval(v), 3, 30); changed(); }
        v = num(p->length());
        field("LENGTH m", v, nullptr);
        infoLine("FOR BUSES, FUEL TRUCKS, GSE", cDosGray);
    } else if (sel.type == EntType::TaxiPath && ap->findPath(sel.id)) {
        TaxiPath* p = ap->findPath(sel.id);
        infoLine(TextFormat("TAXIPATH %s", p->name.c_str()), cDosYel);
        v = p->name;
        if (field("NAME", v, "p.name") && !v.empty()) { pushUndo(); p->name = v; changed(); }
        infoLine("WIDTH FOR CODE (CLICK):", cDosCyan);
        char cur = codeForTaxiWidth(p->width);
        if (int k = propButtons({"A", "B", "C", "D", "E + F"}, cur ? std::min(4, cur - 'A') : -1); k >= 0) {
            if (k == 4) k = 5;
            pushUndo();
            p->width = taxiWidthNeed((char)('A' + k));
            changed();
            say("TAXIPATH %s: %.4g m wide, for the wheels of code %c aircraft and smaller.", p->name.c_str(), p->width, 'A' + k);
        }
        v = num(p->width);
        if (field("WIDTH m", v, "p.wid") && fval(v) > 0) { pushUndo(); p->width = clampf(fval(v), 5, 80); changed(); }
        pathCodeLines(p->width, p->id);
        v = num(p->length());
        field("LENGTH m", v, nullptr);
        v = std::to_string(p->pts.size());
        field("POINTS", v, nullptr);
        v = p->dir == 0 ? "BOTH WAYS" : p->dir == 1 ? "START -> END" : "END -> START";
        field("DIRECTION", v, nullptr);
        if (pathOnGrass(*ap, p->pts, p->width)) {
            infoLine("PART OF IT RUNS OVER GRASS", cWarn);
            if (propButton("LAY A TAXIWAY UNDER IT")) { pavePaths(p->id); return; }
        }
        if (propButton("CHANGE DIRECTION")) {
            pushUndo();
            p->dir = (p->dir + 1) % 3;
            changed();
            say("TAXIPATH %s: %s.", p->name.c_str(), p->dir == 0 ? "both ways allowed" : p->dir == 1 ? "one-way, start -> end" : "one-way, end -> start");
        }
        bool okS = ap->endAttached(*p, true), okE = ap->endAttached(*p, false);
        infoLine("START:", cDosCyan);
        infoLine(TextFormat("  %s", ap->endDesc(*p, true).c_str()), okS ? cOk : cWarn);
        infoLine("END:", cDosCyan);
        infoLine(TextFormat("  %s", ap->endDesc(*p, false).c_str()), okE ? cOk : cWarn);
        bool ok = okS && okE;
        infoLine(ok ? "STATUS: CONNECTED" : "STATUS: OPEN END", ok ? cOk : cWarn);
    } else if (sel.valid() && ap->findPoly(sel.type, sel.id)) {
        PolyArea* a = ap->findPoly(sel.type, sel.id);
        infoLine(TextFormat("%s %s", typeName(sel.type), a->name.c_str()), cDosYel);
        v = a->name;
        if (field("NAME", v, "a.name") && !v.empty()) { pushUndo(); a->name = v; changed(); }
        v = std::to_string(a->pts.size());
        field("CORNERS", v, nullptr);
        v = num(fabsf(polyArea(a->pts)), 0);
        field("AREA m2", v, nullptr);
        if (sel.type == EntType::Terminal) {
            if (a->floors.empty()) {
                v = num(a->height);
                if (field("HEIGHT m", v, "a.h") && fval(v) > 0) { pushUndo(); a->height = clampf(fval(v), 3, 120); changed(); }
            } else {
                v = num(a->height);
                field("HEIGHT m", v, nullptr);
            }
            v = std::to_string(a->floors.size());
            field("FLOORS", v, nullptr);
            infoLine("OUTSIDE BOUNDARY = THIS SHAPE", cDosGray);
            int tid = a->id;
            if (propButton("EDIT FLOORS / INTERIOR >")) { enterTerminal(tid); return; }
        }
        if (sel.type == EntType::VehiclePark) {
            infoLine("KIND (CLICK):", cDosGray);
            if (int k = propButtons({"VEHICLE PARK", "FUEL DEPOT"}, isDepot(a->kind) ? 1 : 0); k >= 0 && (k == 1) != isDepot(a->kind)) {
                pushUndo();
                a->kind = k == 1 ? VP_DEPOT : VP_GSE;
                vparkKind = a->kind;
                changed();
            }
            if (isDepot(a->kind)) {
                int tk = depotTanks(a->pts);
                v = std::to_string(tk);
                field("TANKS", v, nullptr);
                v = TextFormat("%.0f T", tk * kTankKg / 1000);
                field("HOLDS", v, nullptr);
                infoLine("FUEL TRUCKS REFILL HERE", cDosGray);
            } else {
                const ParkLayout& pl = parkLayout(*ap, *a);
                v = std::to_string(pl.bays.size());
                field("BAYS", v, nullptr);
                v = std::to_string(pl.exits.size());
                field("EXIT SIDES", v, nullptr);
                if (pl.exits.empty()) infoLine("NO APRON OR ROAD TOUCHES IT !", cWarn);
                else infoLine("GREEN = VEHICLES LEAVE HERE", cOk);
                infoLine("ALL KINDS OF VEHICLE PARK HERE", cDosGray);
            }
        }
        if (sel.type == EntType::FreeZone) {
            infoLine("WHAT IT IS (CLICK):", cDosGray);
            int k = -1;
            if (freeKindTiles(propY, a->kind, &k) && k != a->kind) {
                pushUndo();
                a->kind = freeType = k;
                if (k == FK_GARAGE && a->height < 6) a->height = 15;
                changed();
            }
            infoLine(freeKind(a->kind).name, cDosYel);
            if (a->kind == FK_GARAGE) {
                infoLine("LEVELS:", cDosGray);
                int lv = garageLevels(*a);
                if (int d = propButtons({"-", std::to_string(lv), "+"}, 1); d == 0 || d == 2) {
                    int n = std::max(2, std::min(kGarageMax, lv + d - 1));
                    if (n != lv) { pushUndo(); a->height = n * kGarageLevel; changed(); }
                }
            }
            if (a->kind != FK_PLAIN && !dragging) {
                const LandLayout& l = landLayout(*a);
                if (landCars(a->kind)) { v = std::to_string(l.cars); field("CARS", v, nullptr); }
                else if (l.ok) { v = num(l.perHour, 0); field("PEOPLE / HOUR", v, nullptr); }
                for (auto& q : landPlan(*ap).places) {
                    if (q.id != a->id) continue;
                    if (!q.problem.empty()) infoLine(q.lay->ok ? "NO WAY TO A DOOR - SEE HINTS" : "TOO SMALL - SEE HINTS", cWarn);
                    else { v = num(q.nearest(), 0) + " m"; field("WALK TO DOOR", v, nullptr); }
                }
                if (sim) {
                    LandUse u = sim->landUse(a->id);
                    if (landCars(a->kind)) { v = std::to_string((int)u.cars); field("PARKED NOW", v, nullptr); }
                    v = std::to_string(u.people + u.peopleY);
                    field("USED BY (2 DAYS)", v, nullptr);
                }
            }
        }
        if (sel.type == EntType::Tower) {
            v = num(a->height, 0);
            if (field("EYE HEIGHT m", v, "a.th") && fval(v) > 0) { pushUndo(); a->height = clampf(fval(v), 15, 150); changed(); }
            int seen = 0, ends = 0;
            Vec2 c = polyCentroid(a->pts);
            for (auto& rw : ap->runways)
                for (Vec2 e : {rw.a, rw.b}) { ends++; seen += towerSight(*ap, c, a->height, e, a->id).empty(); }
            infoLine(TextFormat("SEES %d OF %d RUNWAY ENDS", seen, ends), seen == ends ? cOk : cWarn);
            infoLine("GREEN = IN SIGHT, RED = HIDDEN", cDosGray);
            infoLine("RUNWAY USE: OPERATIONS > RUNWAYS", cDosGray);
        }
        if (sel.type == EntType::Apron) {
            int n = 0;
            for (auto& s : ap->stands) if (s.apronId == a->id) n++;
            v = std::to_string(n);
            field("STANDS", v, nullptr);
        }
    } else {
        infoLine("DRAWING", cDosYel);
        v = ap->name;
        if (field("AIRPORT", v, "d.name") && !v.empty()) { ap->name = v; dirty = true; }
        v = num(snapStep);
        if (field("SNAP STEP m", v, "d.snap") && fval(v) > 0) snapStep = clampf(fval(v), 0.1f, 500);
        v = num(rwyWidth);
        if (field("RWY WIDTH m", v, "d.rw") && fval(v) > 0) rwyWidth = clampf(fval(v), 10, 120);
        v = num(pathWidth);
        if (field("PATH WIDTH m", v, "d.pw") && fval(v) > 0) pathWidth = clampf(fval(v), 5, 80);
        v = std::string(1, standCode);
        if (field("STAND CODE", v, "d.code") && !v.empty()) {
            char c = (char)toupper(v[0]);
            if (c >= 'A' && c <= 'F') standCode = c;
        }
        int open = 0;
        for (auto& p : ap->paths) if (!ap->endAttached(p, true) || !ap->endAttached(p, false)) open++;
        v = std::to_string(ap->runways.size());
        field("RUNWAYS", v, nullptr);
        v = std::to_string(ap->stands.size());
        field("STANDS", v, nullptr);
        v = std::to_string(ap->paths.size());
        field("TAXI PATHS", v, nullptr);
        if (open) infoLine(TextFormat("%d PATH(S) WITH OPEN END", open), cWarn);
    }
    // money: what the selected thing cost, or - nothing selected - the cash and the bill of the changes
    if (tool == Tool::Select && sel.type != EntType::None) {
        double pr = entityPrice(*ap, sel.type, sel.id);
        if (pr > 0) infoLine(TextFormat("PRICE: %s", moneyText(pr).c_str()), cDosGray);
    } else if (tool == Tool::Select && sim) {
        infoLine("MONEY", cDosYel);
        v = sim->sandbox ? std::string("SANDBOX") : moneyText(sim->money);
        field("CASH", v, nullptr);
        double value = airportCost(*ap).total(), un = sim->unpaidBuild(*ap);
        v = moneyText(value);
        field("BUILT FOR", v, nullptr);
        if (fabs(un) > 0.5) {
            v = un > 0 ? moneyText(un) : "+" + moneyText(-un * kSalvage);
            field(un > 0 ? "CHANGES COST" : "SALVAGE", v, nullptr);
            std::string bp = sim->buildProblem(*ap);
            infoLine(bp.empty() ? "PAID WHEN THE 3D VIEW OPENS" : "NOT ENOUGH MONEY!", bp.empty() ? cDosGray : cWarn);
        }
    }
    if (editCommit) { editCommit = false; editKey.clear(); }  // field vanished before it could commit
}

void CadEditor::pickFreeKind(int kind) {
    setTool(Tool::FreeZone);
    freeType = kind;
    const FreeKindDef& k = freeKind(kind);
    if (kind == FK_PLAIN) say("FREE ZONE: plain ground in front of the terminal. Car parks and stations: the pictures below it.");
    else say("%s: draw its place near an entrance, about %.0f x %.0f m. %s.", k.name, k.l0, k.w0, k.help);
}

// Six pictures in two rows: car park, garage, taxis; bus, metro, railway.
bool CadEditor::freeKindTiles(float& y, int active, int* picked) {
    static const int order[6] = {FK_CARPARK, FK_GARAGE, FK_TAXI, FK_BUS, FK_METRO, FK_TRAIN};
    const bool ph = phone();
    const float g = ph ? tui::pad() : 3.0f * U, x0 = ph ? side.x : side.x + 6.0f * U, W = ph ? side.width : side.width - 12.0f * U;
    const float w = (W - 2 * g) / 3, h = ph ? tui::unit() * 1.3f : 26.0f * U, ic = (ph ? h * 0.5f : 15.0f * U);
    bool hit = false;
    y += 2.0f * U;
    for (int i = 0; i < 6; i++) {
        int k = order[i];
        Rectangle r = {x0 + (i % 3) * (w + g), y + (i / 3) * (h + g), w, h};
        bool on = active == k, hov = false;
        const Color sign = k == FK_TAXI ? Color{236, 178, 30, 255} : Color{70, 140, 255, 255};
        if (ph) {
            if (tui::button(r, "", on ? tui::On : tui::Normal)) { hit = true; *picked = k; }
        } else {
            uiNote(freeKind(k).name, r);
            hov = !helpOn && CheckCollisionPointRec(GetMousePosition(), r);
            DrawRectangleRec(r, on ? cDosYel : hov ? cDosCyan : Color{0, 0, 90, 255});
            DrawRectangleLinesEx(r, (float)U, cDosCyan);
            if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { hit = true; *picked = k; }
        }
        gfx::icon(freeIcon(k), r.x + (w - ic) * 0.5f, r.y + 2.0f * U, ic / U, on || hov ? BLACK : sign);
        static const char* const nm[6] = {"CARS", "GARAGE", "TAXI", "BUS", "METRO", "TRAIN"};
        if (ph) tui::textCentred(nm[i], {r.x, r.y + h * 0.58f, w, h * 0.4f}, tui::smallPx(), on ? BLACK : WHITE);
        else txt(nm[i], r.x + (w - txtW(nm[i])) * 0.5f, r.y + h - 10.0f * U, on || hov ? BLACK : WHITE);
    }
    y += 2 * (h + g) + 2.0f * U;
    return hit;
}

void CadEditor::drawSide() {
    DrawRectangleRec(side, cDosBlue);
    DrawLineEx({side.x, side.y}, {side.x, side.y + side.height}, (float)U, cDosCyan);
    if (termId >= 0) { drawTermSide(); return; }
    Vector2 m = GetMousePosition();
    float y = side.y + 4.0f * U;
    float rowH = 11.0f * U;

    auto item = [&](const char* label, bool active, Color tc = WHITE) -> bool {
        Rectangle r = {side.x + 2.0f * U, y, side.width - 4.0f * U, rowH};
        uiNote(label, r);
        bool hov = !helpOn && CheckCollisionPointRec(m, r);
        if (active) { DrawRectangleRec(r, cDosCyan); tc = BLACK; }
        else if (hov) DrawRectangleRec(r, Color{40, 40, 230, 255});
        txt(label, r.x + 5.0f * U, y + 0.5f * U, tc);
        y += rowH;
        return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    };
    auto gapRow = [&]() { y += 4.0f * U; };
    auto zoneHeader = [&](Zone z) {
        gapRow();
        bool& vis = layerVis[(int)z];
        if (item(TextFormat("[%c] %s", vis ? 'X' : ' ', zoneName(z)), false, zoneColor(z))) vis = !vis;
    };
    auto toolItem = [&](const char* label, Tool t) {
        if (item(label, tool == t)) { setTool(t); say("%s", toolName(t)); }
    };

    toolItem("SELECT / EDIT", Tool::Select);
    zoneHeader(Zone::Runway);
    toolItem("  RUNWAY:", Tool::Runway);
    toolItem("  TAXIWAY:", Tool::Taxiway);
    toolItem("  TAXIPATH:", Tool::TaxiPath);
    zoneHeader(Zone::Apron);
    toolItem("  APRON:", Tool::Apron);
    if (item("  STAND:", tool == Tool::Stand && !standRow)) { setTool(Tool::Stand); standRow = false; say("%s", toolName(Tool::Stand)); }
    if (item("  STAND ROW:", tool == Tool::Stand && standRow)) {
        setTool(Tool::Stand);
        standRow = true;
        say("STAND ROW: click where the noses line up (start, end), then the side the aircraft park on.");
    }
    toolItem("  SERVICE ROAD:", Tool::Road);
    toolItem("  VEHICLE PARK:", Tool::VehiclePark);
    zoneHeader(Zone::Terminal);
    toolItem("  TERMINAL:", Tool::Terminal);
    zoneHeader(Zone::Free);
    if (item("  FREEZONE:", tool == Tool::FreeZone && freeType == FK_PLAIN)) pickFreeKind(FK_PLAIN);
    {
        int k = -1;   // car parks, stations: their pictures
        if (freeKindTiles(y, tool == Tool::FreeZone ? freeType : -1, &k)) pickFreeKind(k);
    }
    toolItem("  ATC TOWER:", Tool::Tower);
    drawSettingsItems(y);
    if (item("LOAD:", false)) result = Result::Load;
    if (item("MAIN MENU", false)) result = Result::Menu;

    propY = y + 6.0f * U;
    drawProps();
}

void CadEditor::drawCmd() {
    DrawRectangleRec(cmdbar, BLACK);
    DrawLineEx({cmdbar.x, cmdbar.y}, {cmdbar.x + cmdbar.width, cmdbar.y}, (float)U, cDosCyan);
    float lh = 12.0f * U;
    float y = cmdbar.y + 4.0f * U;
    int n = (int)log.size();
    BeginScissorMode((int)cmdbar.x, (int)cmdbar.y, (int)cmdbar.width, (int)cmdbar.height);
    for (int i = 0; i < 3; i++) {
        int k = n - 3 + i;
        if (k >= 0) txt(log[k].c_str(), 6.0f * U, y, cDosGray);
        y += lh;
    }
    bool blink = fmod(GetTime(), 1.0) < 0.5;
    std::string line = promptText() + " " + cmdBuf + (blink && editKey.empty() ? "_" : "");
    txt(line.c_str(), 6.0f * U, y, WHITE);
    EndScissorMode();
}

void CadEditor::drawHelp() {
    static const char* lines[] = {
        "AIRPORT CAD - HELP",
        "",
        "MOUSE",
        "  Left click          pick point / select / drag grips",
        "  Right click         Enter (finish polygon or path)",
        "  Right or middle drag   pan            Wheel   zoom",
        "",
        "DRAWING",
        "  RUNWAY (RW)     two head points. Type a number to set the width.",
        "  TAXIWAY (TW) / APRON (AP) / TERMINAL (TE) / FREEZONE (FZ)",
        "                  RECT = 3-point rectangle (any angle), POLY = free polygon.",
        "  STAND (ST)      parking area for 1 aircraft: click centre inside an apron,",
        "                  then nose direction. CODE A..F sets the size. The heading snaps",
        "                  square to the terminal, to nearby stands, or in 15 deg steps.",
        "  STAND ROW (ROW) click both ends of the line the noses stand on, then the side:",
        "                  as many stands as fit. A number = the gap between them (m).",
        "                  A selected stand: +1 LEFT / +1 RIGHT / FILL ROW copies it.",
        "  TAXIPATH (TP)   polyline. Ends snap to a runway centreline, a stand entrance",
        "                  or another path. Square = START, circle = END, green = attached.",
        "                  Joining the middle of a path splits it into two sections.",
        "                  Meeting the middle of a path from your last point: JOIN picks",
        "                  FREE (square / middle / 45 / 30 deg points pull) or one of them.",
        "  Coordinates can be typed:  120,45   or relative  @50,0",
        "  ANGLE (F8) locks segments to 0/90 or 0/45/90 deg. TRACK (F4) snaps to the",
        "  extension or perpendicular of the previous segment (green dotted line).",
        "",
        "TERMINAL",
        "  Draw the outside boundary with TERMINAL, select it, EDIT FLOORS / INTERIOR.",
        "  SECURED and INTL zones name the areas; WALLS are what keeps people out.",
        "  Security, passport desks and doors go INTO a wall and make the opening.",
        "  ROOM: click inside a space closed by walls (with a door) = office, WC, shop...",
        "  A bridge linked to jetway gates on two floors: select the stand to set what",
        "  each gate is for - ARRIVALS / DEPARTURES (swap) or DOMESTIC / INTERNATIONAL.",
        "  QUEUE LINE: draw from where the first person waits back to where people join.",
        "  JETWAY GATE (floor 1-2) + JETWAY tool = bridge to a stand within 10 m.",
        "  GROUND GATE (floor 0): belongs to no stand. A flight on a stand without a bridge",
        "  gets the one that is free; gates with 2 - 3 desks get the big aircraft.",
        "  DOUBLE BRIDGE: select a code D, E or F stand with a jetway (or DOUBLEJET).",
        "  R = turn the object being placed or selected by 90 deg, Shift+R by 15 deg.",
        "  STAIRS / ESCALATOR / LIFT: one end on each floor at the same spot - placing",
        "  one adds its other end on the next floor. LINKFLOORS adds any missing ends.",
        "  GATEKIT (a gate selected) / GATEKITS (every gate of the floor): the standard",
        "  gate - desks by its biggest stand (code C 1, D-E 2, F 3; two agents each), a",
        "  queue line per agent, seats. AUTOGATES links the gates and names them.",
        "  WALKWAY: a moving walkway - select it to set LENGTH and ONE WAY / BOTH WAYS.",
        "  People step on at an end and walk on it half again as fast.",
        "  CONNECTOR: airside connector to another terminal (a satellite): one in each,",
        "  same kind of zone. Under 300 m a walk tunnel, further a people-mover train.",
        "  A satellite needs no entrance: check-in and security are in the main one.",
        "  Editing a terminal or the airfield while the airport runs keeps the aircraft,",
        "  vehicles and passengers: they go on from the nearest place that still works.",
        "",
        "EDITING (SELECT tool)",
        "  Click an object, then drag its blue grips. Green + grips add a corner.",
        "  Drag the body to move. Del on a corner removes it, Del otherwise erases.",
        "  Exact values: click a field in the PROPERTIES panel, type, Enter.",
        "",
        "GROUND SERVICE",
        "  SERVICE ROAD (RD) polyline for buses, fuel trucks and GSE; VEHICLE PARK (VP)",
        "  polygon for every kind of vehicle; KIND = FUEL DEPOT (or DEPOT) makes it",
        "  the fuel farm. Stand BOARDING: W S B J. The vehicles leave a park on every",
        "  side where it touches an apron or a service road.",
        "  Vehicles drive on aprons, in their parks and on service roads only.",
        "  STAND SIZE: select it, drag the arrow grips (sides = width, rear = length) or",
        "  click a CODE / WIDTH +5 / LENGTH +5 (5 m steps). The front edge stays. The outline in the",
        "  stand is the biggest airliner that fits, to scale; the panel says the next one.",
        "  F2 shows the DESIGN GUIDE checklist. TUTORIAL starts the click-by-click lesson.",
        "  F10 (HINTS): the rules of the tool in hand or the selected thing, worked out live, top left.",
        "  Taxi path direction: select a path, CHANGE DIRECTION (both / one-way).",
        "  Terminal objects: pick from the OBJECTS palette, click to place,",
        "  R, right-click or Space turns 90 deg. 3D view: C = cutaway, click an aircraft",
        "  or a passenger to see what it waits for; O B H = the offices COO, CFO, HR.",
        "",
        "KEYS",
        "  F3 osnap  F4 track  F7 grid  F8 angle  F9 snap  Tab 3D view  Esc cancel/back",
        "  Ctrl+Z undo   Ctrl+Y redo   Ctrl+S save   Backspace remove last point",
        "",
        "COMMANDS   SNAP <m>  WIDTH <m>  CODE <A-F>  ROW  STANDANGLE <deg>  ZOOM  UNDO  ERASE  SAVE",
        "           LOAD  NEW  3D  MENU",
        "           LINKFLOORS (joins the floors)   TUTORIAL / TUTORIAL 2 (the big airport)",
        "",
        "Press F1 or Esc to close",
    };
    int n = (int)(sizeof lines / sizeof lines[0]);
    float lh = 12.0f * U;
    float w = 520.0f * U, h = n * lh + 20.0f * U;
    for (int i = 0; i < n; i++) w = std::max(w, (float)txtW(lines[i]) + 28.0f * U);   // as wide as the longest line
    float x = canvas.x + (canvas.width - w) * 0.5f, y = canvas.y + (canvas.height - h) * 0.5f;
    if (y < topbar.height) y = topbar.height;
    DrawRectangleRec({x, y, w, h}, cDosBlue);
    DrawRectangleLinesEx({x, y, w, h}, (float)U, cDosCyan);
    DrawRectangleLinesEx({x + 3.0f * U, y + 3.0f * U, w - 6.0f * U, h - 6.0f * U}, (float)U, cDosCyan);
    for (int i = 0; i < n; i++) {
        bool head = lines[i][0] != ' ' && lines[i][0] != 0;
        txt(lines[i], x + 14.0f * U, y + 10.0f * U + i * lh, i == 0 ? cDosYel : head ? cDosCyan : WHITE);
    }
}

// ---------------------------------------------------------------- frame

CadEditor::Result CadEditor::frame() {
    if (phone()) return phoneFrame();   // phones and tablets: a screen of their own (cad_touch.cpp)
    result = Result::Stay;
    layout();
    if (needFit) { zoomExtents(); needFit = false; }
    if (termId >= 0 && !term()) leaveTerminal();  // e.g. the terminal was undone away
    Vector2 m = GetMousePosition();
    // floating panels: the OBJECTS palette (terminal interior) and the tutorial
    palRect = {canvas.x + 4.0f * U + mobileLeft(), canvas.y + 46.0f * U, 176.0f * U, (IC_COUNT + 12) * 11.0f * U + 12.0f * U};
    gTouchCad = this;
    uiCanvas(canvas, true, cadDragHere);   // touch: taps on the map are not pulled to buttons; a drag pans it
                                           // unless it starts on the selected thing or one of its grips
    tutRect = {canvas.x + 4.0f * U + mobileLeft(), canvas.y + canvas.height - 180.0f * U, 290.0f * U, 176.0f * U};
    mouseInCanvas = CheckCollisionPointRec(m, canvas) && !helpOn;
    if (termId >= 0 && CheckCollisionPointRec(m, palRect)) mouseInCanvas = false;
    if (tutStep >= 0 && CheckCollisionPointRec(m, tutRect)) mouseInCanvas = false;
    if (CheckCollisionPointRec(m, hintRect)) mouseInCanvas = false;   // (where the HINTS panel was last frame)
    if (CheckCollisionPointRec(m, linkBtn)) mouseInCanvas = false;
    if (dbgMouse) { m = w2s(dbgMouseAt); mouseInCanvas = true; }   // screenshots: the cursor stands still here
    mouseWorld = s2w(m);

    handleKeyboard();
    handleCanvasMouse();
    tutUpdate();

    if (mouseInCanvas) HideCursor(); else ShowCursor();

    ClearBackground(BLACK);
    BeginScissorMode((int)canvas.x, (int)canvas.y, (int)canvas.width, (int)canvas.height);
    drawGrid();
    drawEntities();
    if (termId >= 0) drawTerminalMode();
    else { drawWingCorridor(); drawPending(); }
    drawGrips();
    drawOverlays();
    linkBtn = {};
    if (tutStep >= 0) drawTutorialMarks();
    else if (guideOn) drawGuide();
    drawHints();
    drawCrosshair();
    EndScissorMode();
    if (!helpOn) {
        if (termId >= 0) drawPalette();
        if (tutStep >= 0) drawTutorial();
    }

    drawCmd();
    drawSide();
    drawTopBar();
    if (helpOn) drawHelp();
    switch (navBar(navSim, ap, Nav::Design, dirty, !helpOn)) {
        case Nav::Menu: result = Result::Menu; break;
        case Nav::View3D: result = Result::View3D; break;
        case Nav::Operations: result = Result::Operations; break;
        case Nav::Finance: result = Result::Finance; break;
        case Nav::Staff: result = Result::Staff; break;
        case Nav::Save: result = Result::Save; break;
        case Nav::Load: result = Result::Load; break;
        default: break;
    }

    // the operations pay for what was built: not more than the cash and what the bank still lends
    if ((result == Result::View3D || result == Result::Operations || result == Result::Finance || result == Result::Staff) && sim && tutStep < 0) {
        std::string bp = sim->buildProblem(*ap);
        if (!bp.empty()) { say("%s", bp.c_str()); result = Result::Stay; }
    }
    if (result != Result::Stay) ShowCursor();
    return result;
}
