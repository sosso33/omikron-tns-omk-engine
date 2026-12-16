#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lay the performance sweep's reports of several builds side by side.

    python3 tools/bench_compare.py DIR            every report in a folder copied
                                                  from ux0:data/omk/bench/
    python3 tools/bench_compare.py a.txt b.txt    these files

Reports are `NN-<tag>.txt` (todo/vita-port.md "The bench"): NN the plan's run,
the tag the build's, read from the report's own first line. The first build
named `default`, else the first one met, is what the others are laid against.

A run whose PASS differs between two builds did not measure the same frames;
it is marked and its difference not given.
"""
import os
import re
import sys

STEP = re.compile(r'^step (\d+) "(.*)": work median ([\d.]+) ms \(\d+ fps\), p90 ([\d.]+), max ([\d.]+)'
                  r'(?:; GPU( wait)? ([\d.]+) ms)?.*?sections \(ms a frame\): (.*)$')


def read(path):
    """-> (run, tag, place, {step: row}); None when it is no report"""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    tag = re.search(r"^build (\S+) \(", text, re.M)
    if not tag:
        return None
    place = re.search(r"area (-?\d+) \(([^)]*)\)", text)
    run = re.match(r"(\d+)-", os.path.basename(path))
    steps = {}
    for line in text.splitlines():
        m = STEP.match(line)
        if m:
            steps[m.group(1)] = {"name": m.group(2), "work": float(m.group(3)), "p90": float(m.group(4)),
                                 "max": float(m.group(5)), "waited": bool(m.group(6)),
                                 "gpu": float(m.group(7)) if m.group(7) else None,
                                 "sections": m.group(8).rstrip(", "), "pass": None, "gl": None}
        m = re.match(r"step (\d+) pass: (.*)$", line)
        if m and m.group(1) in steps:
            steps[m.group(1)]["pass"] = m.group(2)
        m = re.match(r"step (\d+) GL: (.*)$", line)
        if m and m.group(1) in steps:
            steps[m.group(1)]["gl"] = m.group(2)
    return (run.group(1) if run else "--", tag.group(1), place.group(2) if place else "?", steps)


def main(argv):
    paths = []
    for a in argv:
        paths += sorted(os.path.join(a, n) for n in os.listdir(a) if n.endswith(".txt")) if os.path.isdir(a) else [a]
    reports = [r for r in map(read, paths) if r]
    if not reports:
        print(__doc__ if not argv else "no bench report in: " + " ".join(argv))
        return 1
    tags = sorted({r[1] for r in reports}, key=lambda t: t != "default")
    rows = {}
    for run, tag, place, steps in reports:
        for n, s in steps.items():
            rows.setdefault((run, n), {"place": place})[tag] = s
        if not steps:
            print(f"run {run} ({tag}): no step measured - it did not finish")
    for (run, n), row in sorted(rows.items()):
        first = next(t for t in tags if t in row)
        print(f"\nrun {run} - {row['place']}, \"{row[first]['name']}\"")
        for t in tags:
            s = row.get(t)
            if not s:
                print(f"  {t:12} not run")
                continue
            line = f"  {t:12} work {s['work']:6.1f} ms  p90 {s['p90']:6.1f}  max {s['max']:6.1f}"
            if s["gpu"] is not None:
                line += f"  GPU {s['gpu']:5.1f}"
                if s["waited"]:
                    line += f"  the rest {s['work'] - s['gpu']:5.1f}"
            if t != first:
                base = row[first]
                if s["pass"] is None or s["pass"] != base["pass"]:
                    line += "   ANOTHER PASS - not comparable"
                else:
                    line += f"   {s['work'] - base['work']:+.1f} ms"
                    if base["work"] > 0:
                        line += f" ({100 * (s['work'] / base['work'] - 1):+.0f}%)"
            print(line)
            print(f"  {'':12} {s['sections']}")
            if s["gl"]:
                print(f"  {'':12} GL: {s['gl']}")
                print(f"  {'':12} (counted: the clock's reads slow this run - its shares, not its work)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
