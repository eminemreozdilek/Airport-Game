#!/usr/bin/env python3
"""Writes src/aircraft_data.cpp from the aircraft tables of the Airliner project.

    python tools_dev/gen_aircraft.py [path to the Airliner folder]     (default C:/workspace/Airliner)

It reads src/data.js (types, sizes, engines, model lines, options) and src/shapes.js (outline details
and noses) and resolves the outline parameters of every type the way plane3d.js's params() does.
The result is a plain C++ table, so the game builds without that project and without Python.
"""
import ast
import math
import os
import re
import sys
import unicodedata

root = sys.argv[1] if len(sys.argv) > 1 else r"C:/workspace/Airliner"
here = os.path.dirname(os.path.abspath(__file__))
out_path = os.path.join(here, "..", "src", "aircraft_data.cpp")
data = open(os.path.join(root, "src", "data.js"), encoding="utf-8").read()
shapes_js = open(os.path.join(root, "src", "shapes.js"), encoding="utf-8").read()


def quote_keys(s):
    return re.sub(r"([{,\[]\s*)([A-Za-z_]\w*)\s*:", r'\1"\2":', s)


def block(text, start, open_ch="{", close_ch="}"):
    """The balanced {...} that follows `start` in text."""
    i = text.index(start)
    i = text.index(open_ch, i)
    depth, j, in_str = 0, i, None
    while True:
        c = text[j]
        if in_str:
            if c == in_str:
                in_str = None
        elif c in "'\"":
            in_str = c
        elif c == open_ch:
            depth += 1
        elif c == close_ch:
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
        j += 1


def strip_comments(s):
    return re.sub(r"//[^\n]*", "", s)


# ---------------------------------------------------------------- data.js
AC, SH, EN = {}, {}, {}
for m in re.finditer(r"^\s*([A-Z][A-Z0-9]*):(\[[^\]\n]*\]),?\s*$", strip_comments(data), re.M):
    try:
        row = ast.literal_eval(m.group(2))
    except Exception:
        continue
    if len(row) == 12 and isinstance(row[0], str) and isinstance(row[11], str):
        AC[m.group(1)] = list(row)
for m in re.finditer(r"([A-Z][A-Z0-9]*):\[([\d.]+),([\d.]+),([\d.]+),'([a-zA-Z0-9]+)'\]", data):
    SH[m.group(1)] = [float(m.group(2)), float(m.group(3)), float(m.group(4)), m.group(5)]
for start in ("DATA.engines =", "var EN ="):
    for m in re.finditer(r"([A-Z][A-Z0-9]*):(\d)", block(data, start)):
        EN[m.group(1)] = int(m.group(2))

# the corrections data.js makes after its tables
AC["B722"][2] = 1972
AC["B732"][0] = "737-200 Advanced"; AC["B732"][2] = 1971
AC["A300"][2] = 1975
AC["A321"][2] = 1997
AC["L1011"][0] = "L-1011-1 TriStar"
AC["AT42"][0] = "ATR 42-300"; AC["AT42"][3] = 1996
AC["AT72"][0] = "ATR 72-200"; AC["AT72"][3] = 1998
AC["DC8"][1] = "Douglas"; AC["DC863"][3] = 1972
SH["B737"] = [33.6, 34.3, 3.76, "w2"]; SH["B738"] = [39.5, 34.3, 3.76, "w2"]

LINES = ast.literal_eval(strip_comments(block(data, "DATA.lines =")))
line_of = {}
for name, ids in LINES.items():
    for i in ids.split():
        line_of[i] = name

OPTIONS = ast.literal_eval(quote_keys(strip_comments(block(data, "DATA.options ="))))
VO = {}
for base, lst in OPTIONS.items():
    B, sh = AC[base], SH[base]
    for o in lst:
        chain, nd = [o], o.get("need")
        while nd:
            q = next((x for x in lst if x["k"] == nd), None)
            if not q:
                break
            chain.insert(0, q)
            nd = q.get("need")
        vid = base + "_" + "".join(x["k"] for x in chain)
        a, span, lay = list(B), sh[1], sh[3]
        for x in chain:
            a[4] += x.get("seats", 0)
            a[5] = round(a[5] * x.get("range", 1) / 50) * 50
            a[7] += x.get("rwy", 0)
            a[8] = round((a[8] + x["price"]) * 100) / 100
            a[9] = round(a[9] * x.get("burn", 1) * 1000) / 1000
            if x.get("span"):
                span = x["span"]
            if x.get("W") and "W" not in lay:
                lay += "W"
        a[0] = o.get("rename") or B[0] + " (" + o["tag"] + ")"
        a[2] = max(B[2], o["from"])
        AC[vid] = a
        SH[vid] = [sh[0], span, sh[2], lay]
        if base in EN:
            EN[vid] = EN[base]
        prev = base + "_" + "".join(x["k"] for x in chain[:-1]) if len(chain) > 1 else base
        VO[vid] = {"base": base, "opts": [x["k"] for x in chain], "std": o.get("std", 0), "prev": prev}
        line_of[vid] = line_of.get(base, "")
for k, v in VO.items():
    if v["std"]:
        AC[v["prev"]][3] = v["std"] - 1

# ---------------------------------------------------------------- shapes.js
X = {}


def put(ids, a, b=None):
    for i in ids.split(","):
        o = X.setdefault(i, {})
        o.update(a)
        if b:
            o.update(b)


def nose(ids, o):
    for i in ids.split(","):
        X.setdefault(i, {})["ns"] = o


body = shapes_js[shapes_js.index("var X = {};") + len("var X = {};"):shapes_js.index("var VO =")]
body = strip_comments(body)
body = re.sub(r"function put\(ids, a, b\) \{.*?\n  \}", "", body, flags=re.S)
body = re.sub(r"function nose\(ids, o\) \{[^\n]*\n", "", body)
body = re.sub(r"\bvar (\w+) = ", r"\1 = ", body)
body = quote_keys(body)
env = {"put": put, "nose": nose}
for stmt in body.split(";\n"):
    stmt = stmt.strip().rstrip(";")
    if stmt:
        exec(stmt, env)

WL = {"A319": ["s", 2.4], "A320": ["s", 2.4], "A321": ["s", 2.4], "E175": ["c", 2.15], "B733": ["b", 2.1], "B735": ["b", 2.1],
      "B763": ["b", 3.4]}
for vid, v in VO.items():
    o = dict(X.get(v["base"], {}))
    for c in v["opts"]:
        if c == "W":
            w = WL.get(v["base"], ["b", 2.5])
            o["wl"], o["wh"] = w
        elif c == "S":
            o["wl"] = "y"
        elif c == "R":
            if v["base"].startswith("DC8"):
                o.update(et="f", ed=1.95, el=4.4, ex=.78, eg=.05)
            else:
                o.update(et="m", ed=1.5, el=5.6)
        elif c == "U":
            o["hump"] = [.3, .4]
    X[vid] = o

# general aviation types of the airport game (not in the Airliner project)
GA = {
    "BE20": (["King Air 200", "Beechcraft", 1974, 0, 9, 2800, 500, 800, 6, .35, 1, "g"], [13.4, 16.6, 1.5, "p2T"],
             {"S": 28.2, "sw": 0, "tr": .45, "dih": 6, "xw": .36, "et": "tp", "ed": .7, "pd": 2.4, "pb": 4, "gc": .9, "gm": "n", "gw": 2, "nf": 2.2}),
    "C25B": (["Citation CJ3", "Cessna", 2004, 0, 8, 3300, 770, 1000, 8, .5, 1, "g"], [15.6, 15.9, 1.6, "r2T"],
             {"S": 27.3, "sw": 2, "tr": .4, "dih": 4, "xw": .5, "et": "m", "ed": .85, "el": 2.6, "gc": .7, "gw": 1, "nf": 2.4}),
}
for k, (a, s, x) in GA.items():
    AC[k], SH[k], X[k] = a, s, x


def params(tid):
    sh = SH.get(tid, [38, 34, 3.8, "w2"])
    ac = AC.get(tid)
    Xo = X.get(tid, {})
    lay = sh[3]
    high = lay[0] == "h"
    core = lay[1:] if high else lay
    kind = core[0]
    n = int(core[1]) if len(core) > 1 and core[1].isdigit() else 2
    yr = ac[2] if ac else 1990
    W = sh[2]
    wide = W > 4.6
    prop = kind == "p"
    T = core.find("T") > 0
    rear = kind == "r"
    delta = kind == "d"
    et = ("pr" if yr < 1953 else "tp") if prop else "c" if kind == "c" else ("m" if yr >= 1980 else "j") if rear else "f" if yr >= 1969 else "j"
    p = dict(
        L=sh[0], span=sh[1], W=W, kind=kind, n=n, high=high, yr=yr, T=T, prop=prop, wide=wide,
        h=1.18 if core.find("D") > 0 else 1, nf=1.45 if prop else 4.6 if delta else 1.35 if wide else 1.6,
        tf=3 if prop else 5 if delta else 2.6 if rear else 2.5 if wide else 2.8,
        tu=.55 if rear else .7 if prop else .5 if delta else .82, nd=.15 if prop else .3, tip=.34 if rear and n == 3 else .1,
        wz=.22 if wide else .27, hump=[.22, .32] if core.find("H") > 0 else None, g=[.25, .72, .34, .8], nt=.78,
        wb=.1 if prop else 0 if delta else .13, gp=2, mask=0,
        sw=(0 if high else 3) if prop else 33 if yr < 1975 else 26, tr=.45 if prop else .24,
        dih=(1 if prop else -3) if high else 6 if prop else 3 if rear else 5.5,
        kink=(.37 if n >= 4 else .34) if kind in "wt" else .27 if rear else 0, ke=.55 if rear else 1,
        xw=.41 if prop else (.56 if n == 3 else .54) if rear else .46 if kind == "t" else .45 if n >= 4 else .44,
        wl="b" if core.find("W") > 0 else "", wh=max(1.1, .068 * sh[1]),
        sv=.17 if T else .16 if prop else .16 if n >= 4 else .135 if wide else .2,
        st=.22 if T else .2 if prop else .23 if wide else .26, ht=1 if T else 0, hd=7 if not T and not prop else 0, df=0, fins=1,
        arv=1.05 if T else 1.5 if prop else 1.7, lv=.75 if T else .42 if prop else .3, swv=40 if T else 26 if prop else 41,
        et=et, ed=0, el=0, ey=None, ex=0, eg=0, rx=.755, cs="b" if kind == "t" else "s", pd=min(4.2, sh[1] * .135), pb=4,
        gc=(.85 if high else 1.5) if prop else 3 if delta else 1.05 if rear else 2.1 if wide else 1.5, gw=4 if wide else 2,
        gm="n" if prop else "w", gt=0, gb=0, gcn=0, td=0, pods=0, fixed=0,
        fair=0 if delta else 1 if high else 0 if prop else .6 if yr < 1965 else 1,
        S=0, cl=None, eb=0, ns=None, era=None,
    )
    known = set(p)
    for k, v in Xo.items():
        if k not in known:
            raise SystemExit("shapes.js has a field this script does not know: %s (%s)" % (k, tid))
        p[k] = v
    et = p["et"]
    if not p["S"]:
        p["S"] = p["span"] * p["span"] / (11 if prop else 1.83 if delta else 7.2 if yr < 1975 else 8.5 if yr < 2000 else 9.5)
    if not p["ed"]:
        p["ed"] = 1.4 if et == "pr" else .95 if et == "tp" else 1.35 if et == "j" else 1.1 if et == "c" else 1.6 if rear else .3 * W + 1
    if not p["el"] and not prop:
        p["el"] = 4 * p["ed"] if et == "j" else 2 * p["ed"] if et == "f" else 3.1 * p["ed"] if rear else 2.1 * p["ed"]
    if not p["ex"]:
        p["ex"] = .72 if et == "j" else .7 if et == "f" else .66
    if not p["eg"] and "eg" not in Xo:
        p["eg"] = .3 if et == "j" else .08 if et == "f" else .1
    p["modern"] = (p["era"] == "m") if p["era"] else yr >= 1982
    return p


# ---------------------------------------------------------------- C++
def f(v):
    if v is None:
        return "NA"
    if isinstance(v, bool):
        return "1" if v else "0"
    s = ("%.4f" % float(v)).rstrip("0").rstrip(".")
    if s in ("", "-0"):
        s = "0"
    return s + ("f" if "." in s else ".f")


def ch(c):
    return "'%s'" % c if c else "0"


def cstr(s):
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode("ascii")   # the game's font has no accents
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def code_letter(span):
    return "A" if span < 15 else "B" if span < 24 else "C" if span < 36 else "D" if span < 52 else "E" if span < 65 else "F"


# on the ground the 777-9 folds its wingtips: it then needs a code E stand and taxiway, not F
GROUND_SPAN = {"B779": 64.8}

order = sorted(AC, key=lambda k: (AC[k][11] == "g", SH[k][1] * SH[k][0], k))
shape_rows, info_rows = [], []
for tid in order:
    a, sh, p = AC[tid], SH[tid], params(tid)
    ns = p["ns"] or {}
    ck = ns.get("ck", {})
    top = ns.get("top", [None] * 5)
    rad = ns.get("rad", [None, None])
    ey = list(p["ey"] or [])
    if len(ey) > 3:
        raise SystemExit("more than three engine positions: " + tid)
    hump = p["hump"] or [-1, -1]
    shape_rows.append("    {" + ", ".join([
        ch(p["kind"]), str(p["n"]), f(p["high"]), f(p["T"]), f(p["prop"]), f(p["wide"]), f(p["modern"]), str(p["yr"]),
        f(p["S"]), f(p["h"]), f(p["nf"]), f(p["tf"]), f(p["tu"]), f(p["nd"]), f(p["tip"]), f(p["wz"]), f(hump[0]), f(hump[1]),
        "{" + ", ".join(f(v) for v in p["g"]) + "}", f(p["nt"]), f(p["wb"]), str(p["gp"]), str(p["mask"]), str(p["eb"]),
        f(p["sw"]), f(p["tr"]), f(p["dih"]), f(p["kink"]), f(p["ke"]), f(p["xw"]), ch(p["wl"]), f(p["wh"]),
        f(p["sv"]), f(p["st"]), f(p["ht"]), f(p["hd"]), f(p["df"]), str(p["fins"]), f(p["arv"]), f(p["lv"]), f(p["swv"]),
        cstr(p["et"]), f(p["ed"]), f(p["el"]), str(len(ey)), "{" + ", ".join(f(v) for v in (ey + [0, 0, 0])[:3]) + "}",
        f(p["ex"]), f(p["eg"]), f(p["rx"]), ch(p["cs"]), f(p["cl"]), f(p["pd"]), str(p["pb"]),
        f(p["gc"]), str(p["gw"]), ch(p["gm"]), f(p["gt"]), str(p["gb"]), str(p["gcn"]), str(p["td"]), str(p["pods"]), str(p["fixed"]), f(p["fair"]),
        "1" if p["ns"] else "0", f(ns.get("tip")), "{" + ", ".join(f(v) for v in top) + "}", f(ns.get("bot")), f(ns.get("plan")),
        "{" + ", ".join(f(v) for v in rad) + "}", f(ns.get("brow")), f(ns.get("chin")), f(ns.get("wq")), f(ns.get("ng")), f(ns.get("d1")), f(ns.get("xr")),
        ch(ck.get("s", "")), f(ck.get("zs")), f(ck.get("zt")), f(ck.get("x2")), f(ck.get("ha")), f(ck.get("nh")), f(ck.get("nw")),
        f(ck.get("sl")), f(ck.get("sp")), f(ck.get("pw")), str(ck.get("n", 0)), str(ck.get("gn", 0)),
    ]) + "},   // " + tid)
    gspan = GROUND_SPAN.get(tid, sh[1])
    rwy = a[7]
    vapp = max(36.0, min(84.0, 20.0 + math.sqrt(rwy)))
    base = VO[tid]["base"] if tid in VO else ""
    info_rows.append("    {" + ", ".join([
        cstr(tid), f(sh[0]), f(sh[1]), f(sh[2]), cstr(sh[3]), "'%s'" % code_letter(gspan), str(a[4]), f(rwy), f(round(vapp, 1)),
        cstr(a[0]), cstr(a[1]), str(a[2]), str(a[3]), str(a[5]), str(a[6]), f(a[8]), f(a[9]), str(a[10]), "'%s'" % a[11],
        str(EN.get(tid, 2)), f(gspan), cstr(line_of.get(tid, "")), cstr(base), "&kShapes[%d]" % (len(info_rows))]) + "},")

with open(out_path, "w", encoding="utf-8", newline="\n") as o:
    o.write("// aircraft_data.cpp - GENERATED by tools_dev/gen_aircraft.py from the Airliner project's data.js and\n")
    o.write("// shapes.js. Do not edit by hand: change the script or the source tables and run it again.\n")
    o.write("// %d types: every airliner of that project (with its options as types of their own) and two\n" % len(order))
    o.write("// general-aviation aircraft. Sorted by size.\n")
    o.write('#include "aircraft3d.h"\n#include <cmath>\n\nnamespace {\nconst float NA = NAN;   // not given: the builder works it out\n\n')
    o.write("const AcShape kShapes[] = {\n" + "\n".join(shape_rows) + "\n};\n\n")
    o.write("const AircraftInfo kTypes[] = {\n" + "\n".join(info_rows) + "\n};\n}  // namespace\n\n")
    o.write("int aircraftTypeCount() { return (int)(sizeof kTypes / sizeof kTypes[0]); }\n")
    o.write("const AircraftInfo* aircraftType(int i) { return i >= 0 && i < aircraftTypeCount() ? &kTypes[i] : nullptr; }\n")

print("%d types, %d with outline details, %d with a nose of their own -> %s" % (
    len(order), sum(1 for t in order if t in X), sum(1 for t in order if X.get(t, {}).get("ns")), os.path.normpath(out_path)))
missing = [t for t in AC if t not in SH]
if missing:
    print("NO SHAPE:", missing)
