# Build timeline/data.js from the demo collection: events by date, their stages, series (player pairs) and maps.
# Usage: build.py [collection root, default ~/Quake/Live/Demos]
import collections, json, os, re, sys

root = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else "~/Quake/Live/Demos")
records = [json.loads(l) for l in open(f"{root}/manifest.jsonl", encoding="utf-8")]
duels = [json.loads(l)["stored"] for l in open(f"{root}/classify.jsonl", encoding="utf-8") if '"status": "ok"' in l]
sha = {r["stored"]: r["sha256"] for r in records if r.get("stored")}
copies = collections.defaultdict(list)  # stored path -> every record of that file (itself and its duplicates)
for r in records:
    if r.get("stored") or r.get("duplicate_of"): copies[r.get("stored") or r["duplicate_of"]].append(r)

def date_of(path, year):  # filename timestamp, else quakelive.ru date, else trance "[dd.mm.yyyy]" folder
    found = [m.group(1, 2, 3) for m in [re.search(r"(20\d\d)[_.-](\d\d)[_.-](\d\d)", path.rsplit("/", 1)[-1])] if m]
    for r in copies[path]:
        m = re.search(r"(\d\d)\.(\d\d)\.(20\d\d)", r["meta"].get("date") or r["meta"].get("source_path") or "")
        if m: found.append(m.group(3, 2, 1))
    return next(("-".join(d) for d in found if d[0] == year), None)

MATCH_DIR = re.compile(r" vs |-vs-|\(ESR \d+\)|^map ?\d|^\d{4,}-|\[zip files\]|^demos$", re.I)
def stage_of(dirs):  # folders between event and file, up to the first one naming a match, map or upload
    keep = []
    for d in dirs:
        if MATCH_DIR.search(d): break
        keep.append(re.sub(r"^\d+\s*-?\s*(?=\D)", "", d))  # "1- Ro16" -> "Ro16"
    return " / ".join(keep) or "Unknown stage"

def layout(stage):  # (kind, side, rank): bracket columns sort by side then rank
    s = stage.lower()
    if re.search(r"warm|practice|unsorted|archive|pack|unknown|broadcaster|duplicate|^day|/ day", s): kind = "other"
    elif re.search(r"group|playday|qualif|stage \d", s): kind = "groups"
    else: kind = "bracket"
    n = re.search(r"round (\d+)", s)
    rank = next((r for k, r in [("grand", 9), ("third", 7), ("3rd", 7), ("semi", 6), ("quarter", 5), ("final", 8),
                                ("16", 3), ("32", 2)] if k in s), 3 + int(n[1]) / 10 if n else 4)
    return kind, int(bool(re.search(r"\blb\b|loser", s))), rank

events = collections.defaultdict(lambda: {"dates": [], "stages": collections.defaultdict(lambda: collections.defaultdict(dict))})
for path in duels:
    s = json.load(open(f"{root}/.stats/{sha[path]}.json", encoding="utf-8"))
    year, event, *dirs = path.split("/")[:-1]
    fought = sorted(s["players"], key=lambda p: -p["frags"] - p["deaths"])[:2]  # 2008 servers list idle players too
    players = sorted(fought, key=lambda p: p["name"].lower())
    if len(players) < 2: continue
    names = [p["name"] for p in players]
    ev = events[(year, event)]
    ev["dates"].append(date_of(path, year))
    game = ev["stages"][stage_of(dirs)][tuple(names)].setdefault((s["demo"]["map"], *(p["frags"] - p["suicides"] for p in players)), [])
    pov = next((p["name"] for p in s["players"] if p["client"] == s["demo"]["pov"]), "spectator")
    game.append({"path": path, "pov": pov, "proto": s["demo"]["protocol"], "dur": round(s["demo"]["duration"]),
                 "src": sorted({r["source"] for r in copies[path]})})

def series(names, games):
    gs = [{"map": m, "f": [a, b], "dur": max(d["dur"] for d in demos), "demos": demos} for (m, a, b), demos in games.items()]
    gs.sort(key=lambda g: min(d["path"] for d in g["demos"]))
    wins = [sum(g["f"][i] > g["f"][1 - i] and g["dur"] >= 120 for g in gs) for i in (0, 1)]
    return {"p": list(names), "w": wins, "games": gs}

def bracket_order(stages):  # order each column by where its winners play next, so the columns read as a tree
    cols = sorted((s for s in stages if s["kind"] == "bracket"), key=lambda s: (s["side"], s["rank"]), reverse=True)
    for nxt, col in zip(cols, cols[1:]):
        if nxt["side"] != col["side"]: continue
        where = lambda s: next((i for i, n in enumerate(nxt["series"]) if s["p"][s["w"][1] > s["w"][0]] in n["p"]), 99)
        col["series"].sort(key=where)

out = []
for (year, event), ev in sorted(events.items(), key=lambda e: (e[0][0], min(filter(None, e[1]["dates"]), default="~"))):
    stages = [{"name": st, **dict(zip(("kind", "side", "rank"), layout(st))),
               "series": [series(n, g) for n, g in sorted(pairs.items())]} for st, pairs in ev["stages"].items()]
    bracket_order(stages)
    dates = sorted(filter(None, ev["dates"]))
    out.append({"year": int(year), "name": event, "start": dates[0] if dates else None, "end": dates[-1] if dates else None,
                "demos": len(ev["dates"]), "stages": sorted(stages, key=lambda s: (s["kind"], s["side"], s["rank"], s["name"]))})
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "data.js"), "w", encoding="utf-8") as f:
    f.write("const DATA = " + json.dumps({"root": root, "events": out}, ensure_ascii=False, separators=(",", ":")) + ";\n")
print(len(out), "events,", sum(e["demos"] for e in out), "demos")
