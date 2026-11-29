"""Check the scene-graph sibling-list invariants in a caldera.log hierarchy dump.

For every parent: walking firstChild -> nextSibling visits exactly its children
in id order; the first child's lastSibling is the last child; other children
have lastSibling -1; a child's level is its parent's level + 1.

Usage: python tools/check_hierarchy.py [caldera.log]
Exits 1 on any violation or if the dump was cut by logHierarchy's row cap.
"""
import collections
import re
import sys

ROW = re.compile(r"\s(\d+)\s+(-?\d+)\s+(-?\d+)\s+(-?\d+)\s+(-?\d+)\s+(\d+)\s+(-?\d+)\s\s(.*)$")

path = sys.argv[1] if len(sys.argv) > 1 else "caldera.log"
rows, truncated = {}, False
# Only the last dump counts: the log may hold several runs.
for line in open(path, encoding="utf-8", errors="replace"):
    if "id parent first" in line:
        rows, truncated = {}, False
    elif re.search(r"\.\.\. \d+ more$", line):
        truncated = True
    elif (m := ROW.search(line)) and "glTF" not in line:
        i, p, f, n, l, lv, _ = map(int, m.groups()[:7])
        rows[i] = dict(parent=p, first=f, next=n, last=l, level=lv)

if not rows:
    sys.exit(f"{path}: no hierarchy dump found")

kids = collections.defaultdict(list)
for i in sorted(rows):
    kids[rows[i]["parent"]].append(i)

errs = [f"root {r}: level {rows[r]['level']} != 0" for r in kids[-1] if rows[r]["level"] != 0]
for par, ch in kids.items():
    if par < 0:
        continue
    walk, c = [], rows[par]["first"]
    while c in rows and len(walk) <= len(ch):
        walk.append(c)
        c = rows[c]["next"]
    if walk != ch:
        errs.append(f"parent {par}: walk {walk[:6]} != children {ch[:6]}")
    if rows[ch[0]]["last"] != ch[-1]:
        errs.append(f"parent {par}: first.last = {rows[ch[0]]['last']}, expected {ch[-1]}")
    errs += [f"node {x}: last = {rows[x]['last']}, expected -1" for x in ch[1:] if rows[x]["last"] != -1]
    errs += [f"node {x}: level {rows[x]['level']} != parent level + 1" for x in ch
             if rows[x]["level"] != rows[par]["level"] + 1]

max_kids = max((len(v) for k, v in kids.items() if k >= 0), default=0)
print(f"{path}: {len(rows)} rows, {len(kids[-1])} roots, max children {max_kids}, {len(errs)} errors")
for e in errs[:20]:
    print("  " + e)
if truncated:
    print("  dump truncated by logHierarchy's kMaxRows; raise it to check the whole scene")
sys.exit(1 if errs or truncated else 0)
