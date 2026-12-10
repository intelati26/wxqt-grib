#!/usr/bin/env python3
# Summary of a chart benchmark table (WXQT_OPEN=chartbench:<out.csv>, src/gfs/ChartBench.h): the slowest charts of each mode and the stage that takes most of each, the stages over
# all charts, and the failures by their reason.
#   chartbench_summary.py all.csv [how many]
import csv
import statistics
import sys
from collections import Counter, defaultdict

STAGES = ["find run", "read data", "other runs", "extras", "overlays read", "options", "after read", "prepare", "before probe", "probe", "fill", "overlays",
          "coastlines", "barbs", "contours", "text", "cut", "png"]


def ms(row, stage):
    value = row.get(stage + " ms", "")
    return float(value) if value not in ("", None) else 0.0


def main():
    rows = list(csv.DictReader(open(sys.argv[1])))
    top = int(sys.argv[2]) if len(sys.argv) > 2 else 15
    ok = [r for r in rows if r["ok"] == "1"]
    print(f"{len(rows)} rows, {len(ok)} drawn, {len(rows) - len(ok)} failed; {len({r['model'] for r in rows})} models")
    for mode in ("first", "viewer", "map"):
        these = [r for r in ok if r["mode"] == mode]
        if not these:
            continue
        totals = sorted(float(r["total ms"]) for r in these)
        print(f"\n== {mode}: {len(these)} charts, median {statistics.median(totals):.0f} ms, 90th {totals[int(len(totals) * 0.9) - 1]:.0f} ms, slowest {totals[-1]:.0f} ms")
        stageTotals = {s: sum(ms(r, s) for r in these) for s in STAGES}
        whole = sum(float(r["total ms"]) for r in these)
        print("   where the time goes: " + ", ".join(f"{s} {100 * t / whole:.0f}%" for s, t in sorted(stageTotals.items(), key=lambda x: -x[1]) if t / whole >= 0.02))
        print(f"   {'model':10} {'chart':28} {'hour':>4} {'total':>7}  the largest stages")
        for r in sorted(these, key=lambda r: -float(r["total ms"]))[:top]:
            big = sorted(((ms(r, s), s) for s in STAGES), reverse=True)[:3]
            print(f"   {r['model'][:10]:10} {r['chart'][:28]:28} {r['hour']:>4} {float(r['total ms']):7.0f}  " + ", ".join(f"{s} {t:.0f}" for t, s in big if t >= 1))
    # by model: the median of the drawing alone (viewer) and of the first time
    print("\n== by model (median ms): first / viewer / map")
    byModel = defaultdict(lambda: defaultdict(list))
    for r in ok:
        byModel[r["model"]][r["mode"]].append(float(r["total ms"]))
    for model, modes in sorted(byModel.items(), key=lambda x: -statistics.median(x[1].get("viewer", [0]) or [0])):
        cells = [f"{statistics.median(modes[m]):6.0f}" if modes.get(m) else "     -" for m in ("first", "viewer", "map")]
        print(f"   {model:14} " + " ".join(cells))
    failed = [r for r in rows if r["ok"] != "1"]
    if failed:
        print("\n== failures, by reason")
        reasons = Counter((r["error"] or "(no reason given)")[:90] for r in failed)
        for reason, n in reasons.most_common(25):
            print(f"   {n:3}  {reason}")


if __name__ == "__main__":
    main()
