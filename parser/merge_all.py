# Write a .qlm next to the demos of every game the collection has from both players' views, using the games found by
# timeline/build.py (run it first). Existing .qlm files are left alone; qlmerge writes nothing for demos that don't match.
# Usage: merge_all.py [-n]   (-n: only list what would be written)
import concurrent.futures, json, os, re, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
data = json.loads(open(f"{here}/../timeline/data.js", encoding="utf-8").read().removeprefix("const DATA = ").rstrip(";\n"))
jobs = {}  # .qlm path -> its demos
for s in (s for e in data["events"] for st in e["stages"] for s in st["series"]):
    for g in s["games"]:
        by = {}  # one demo per player's view
        for d in sorted(g["demos"], key=lambda d: d["path"]): by.setdefault(d["pov"], d["path"])
        if not all(p in by for p in s["p"]): continue
        demos = [f'{data["root"]}/{by[p]}' for p in s["p"]]
        name = re.sub(r'[/\\:*?"<>|]', "_", f'{s["p"][0]}-vs-{s["p"][1]}-{g["map"]}-{g["f"][0]}-{g["f"][1]}')
        out, n = f"{os.path.dirname(min(demos))}/{name}.qlm", 1
        while out in jobs: n += 1; out = f"{os.path.dirname(min(demos))}/{name} ({n}).qlm"
        jobs[out] = demos

todo = [(out, demos) for out, demos in jobs.items() if not os.path.exists(out)]
if "-n" in sys.argv: sys.exit(print(*(out for out, _ in todo), sep="\n"))

def merge(job):
    r = subprocess.run([f"{here}/qlmerge", job[0], *job[1]], capture_output=True, text=True)
    return job[0], r.returncode, (r.stderr.strip().splitlines() or [""])[-1]

with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
    failed = [(out, err) for out, code, err in pool.map(merge, todo) if code]
for out, err in failed: print("not merged:", out, "-", err)
print(len(todo) - len(failed), "written,", len(failed), "not merged,", len(jobs) - len(todo), "already there")
