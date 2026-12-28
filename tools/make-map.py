#!/usr/bin/env python3
"""Makes content/map.bin, the outlines under the radar, from Natural Earth (public domain). The result is in the repository.

  python tools/make-map.py <folder with ne_10m_land, ne_10m_lakes and ne_10m_admin_0_boundary_lines_land .geojson>
  from https://github.com/nvkelso/natural-earth-vector/tree/master/geojson

The file, little endian: "MAP1", the number of lines, then for each: kind (0 the edge of land or of a lake, 1 a border), number of
points, the box around it (x0 y0 x1 y1) and the points, the first absolute, the others as steps. A point is on the Mercator map, on which the
world is 2^20 wide: a unit is 38 m at the equator, and a dot of the closest radar is 11 of them."""
import json
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORLD, ERROR = 1 << 20, 8


def point(p):
    s = math.sin(math.radians(max(-85.0, min(85.0, p[1]))))
    return round((p[0] + 180) / 360 * WORLD), round((0.5 - math.atanh(s) / (2 * math.pi)) * WORLD)


def simpler(p):
    """Douglas and Peucker: leaves out what is not missed by more than ERROR"""
    keep, todo = {0, len(p) - 1}, [(0, len(p) - 1)]
    while todo:
        a, b = todo.pop()
        (x0, y0), (x1, y1) = p[a], p[b]
        dx, dy = x1 - x0, y1 - y0; n = math.hypot(dx, dy); most, at = 0, 0
        for i in range(a + 1, b):
            d = abs((p[i][0] - x0) * dy - (p[i][1] - y0) * dx) / n if n else math.hypot(p[i][0] - x0, p[i][1] - y0)
            if d > most: most, at = d, i
        if most > ERROR: keep.add(at); todo += [(a, at), (at, b)]
    return [p[i] for i in sorted(keep)]


out = []
for name, kind in (("ne_10m_land", 0), ("ne_10m_lakes", 0), ("ne_10m_admin_0_boundary_lines_land", 1)):
    for f in json.load(open(os.path.join(sys.argv[1], name + ".geojson"), encoding="utf-8"))["features"]:
        g = f["geometry"]; c = g["coordinates"]
        for line in {"Polygon": lambda: c, "MultiPolygon": lambda: [r for p in c for r in p], "LineString": lambda: [c], "MultiLineString": lambda: c}[g["type"]]():
            p = simpler([point(q) for q in line]); xs, ys = [q[0] for q in p], [q[1] for q in p]
            if max(max(xs) - min(xs), max(ys) - min(ys)) < 30 or (kind == 0 and len(p) < 4): continue
            full = [p[0]]
            for q in p[1:]:                             # steps have 16 bits
                a = full[-1]; n = max(abs(q[0] - a[0]), abs(q[1] - a[1])) // 32000 + 1
                full += [(a[0] + (q[0] - a[0]) * i // n, a[1] + (q[1] - a[1]) * i // n) for i in range(1, n + 1)]
            out.append(struct.pack("<II4i2i", kind, len(full), min(xs), min(ys), max(xs), max(ys), *full[0]) + b"".join(struct.pack("<hh", q[0] - a[0], q[1] - a[1]) for a, q in zip(full, full[1:])))
data = b"MAP1" + struct.pack("<I", len(out)) + b"".join(out)
open(os.path.join(HERE, "content", "map.bin"), "wb").write(data)
print("%d lines, %d kB" % (len(out), len(data) // 1024))
