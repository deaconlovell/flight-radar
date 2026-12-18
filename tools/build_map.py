#!/usr/bin/env python3
"""Build the radar's map pack (data/map.bin) for LittleFS.

Downloads public-domain data, keeps what falls inside a bounding box, simplifies and quantizes it, and
packs it into a compact binary the firmware reads (src/map/mapdata.cpp):

  * Natural Earth 1:10m  - coastlines, lakes, country borders, state/province borders
                           https://www.naturalearthdata.com  (public domain)
  * OurAirports          - large and medium airports (ICAO/IATA code, name, lat/lon)
                           https://ourairports.com/data/      (public domain)

Usage (standard library only; PlatformIO's Python is fine):
  python tools/build_map.py                         # default box: North America
  python tools/build_map.py --bbox 35 -125 50 -65   # minLat minLon maxLat maxLon
Then upload it to the radar:  pio run -t uploadfs

File format (little-endian), version 1:
  header   "FRM1" u16 version u16 layers u32 unitsPerDeg  i32 minLat minLon maxLat maxLon (units)
           u32 chunkCount u32 chunkOffset u32 airportCount u32 airportOffset
  chunk    u8 layer u8 0 u16 nPoints i32 minLat minLon maxLat maxLon (units) u16 dataLen
           data: zig-zag varints, first point relative to (minLat, minLon), then deltas (lat, lon)
  airport  i32 lat i32 lon (units) u8 size (2 large, 1 medium) char icao[4] char iata[3]
           u8 nameLen char name[nameLen]
"""
import argparse
import csv
import io
import json
import os
import struct
import sys
import urllib.request

NE = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/"
LAYERS = [  # (layer id, file, simplify tolerance in degrees)
    (0, "ne_10m_coastline.geojson", 0.002),
    (1, "ne_10m_lakes.geojson", 0.002),
    (2, "ne_10m_admin_0_boundary_lines_land.geojson", 0.002),
    (3, "ne_10m_admin_1_states_provinces_lines.geojson", 0.004),
]
AIRPORTS = "https://davidmegginson.github.io/ourairports-data/airports.csv"
Q = 2500           # quantization: 1/2500 degree (~44 m, about 1 pixel at the 2 nm range)
CHUNK_POINTS = 200 # long lines are split so the radar can skip far-away pieces cheaply
NORTH_LAT = 56.0   # sparsely populated far north: coarser detail to save space
NORTH_TOL_MUL = 3.0
UA = "FlightRadar-map-builder/1.0 (desk flight radar build script)"

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CACHE = os.path.join(HERE, ".cache")


def fetch(url):
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, url.rsplit("/", 1)[1])
    if not os.path.exists(path):
        print("  downloading", url)
        req = urllib.request.Request(url, headers={"User-Agent": UA})
        with urllib.request.urlopen(req, timeout=300) as r, open(path + ".part", "wb") as f:
            while True:
                b = r.read(1 << 16)
                if not b:
                    break
                f.write(b)
        os.replace(path + ".part", path)
    return path


def lines_of(geom):
    """Yield coordinate lists [(lon, lat), ...] for any (multi)line/polygon geometry."""
    t, c = geom["type"], geom["coordinates"]
    if t == "LineString":
        yield c
    elif t == "MultiLineString":
        yield from c
    elif t == "Polygon":
        yield from c
    elif t == "MultiPolygon":
        for poly in c:
            yield from poly


def simplify(pts, tol):
    """Douglas-Peucker, iterative."""
    if len(pts) < 3:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    t2 = tol * tol
    while stack:
        a, b = stack.pop()
        ax, ay = pts[a]
        bx, by = pts[b]
        dx, dy = bx - ax, by - ay
        L = dx * dx + dy * dy
        best, bi = -1.0, -1
        for i in range(a + 1, b):
            px, py = pts[i]
            if L == 0:
                d = (px - ax) ** 2 + (py - ay) ** 2
            else:
                u = ((px - ax) * dx + (py - ay) * dy) / L
                u = max(0.0, min(1.0, u))
                d = (ax + u * dx - px) ** 2 + (ay + u * dy - py) ** 2
            if d > best:
                best, bi = d, i
        if best > t2:
            keep[bi] = True
            stack.append((a, bi))
            stack.append((bi, b))
    return [p for p, k in zip(pts, keep) if k]


def clip_runs(pts, box):
    """Split a line into runs that stay inside the box (with one point of overlap each side)."""
    minLat, minLon, maxLat, maxLon = box
    inside = [minLat <= la <= maxLat and minLon <= lo <= maxLon for lo, la in pts]
    run = []
    for i, p in enumerate(pts):
        near = inside[i] or (i > 0 and inside[i - 1]) or (i + 1 < len(pts) and inside[i + 1])
        if near:
            run.append(p)
        elif run:
            if len(run) > 1:
                yield run
            run = []
    if len(run) > 1:
        yield run


def zz(v):
    return (v << 1) ^ (v >> 31)


def varint(v, out):
    v &= 0xFFFFFFFF
    while v >= 0x80:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)


def pack_chunk(layer, q):
    lats = [p[1] for p in q]
    lons = [p[0] for p in q]
    mnA, mnO, mxA, mxO = min(lats), min(lons), max(lats), max(lons)
    data = bytearray()
    pa, po = mnA, mnO
    for lo, la in q:
        varint(zz(la - pa), data)
        varint(zz(lo - po), data)
        pa, po = la, lo
    return struct.pack("<BBHiiiiH", layer, 0, len(q), mnA, mnO, mxA, mxO, len(data)) + bytes(data)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, metavar=("MINLAT", "MINLON", "MAXLAT", "MAXLON"),
                    default=[7.0, -170.0, 72.0, -50.0], help="region to keep (default: North America)")
    ap.add_argument("--out", default=os.path.join(ROOT, "data", "map.bin"))
    ap.add_argument("--budget", type=int, default=600 * 1024, help="max pack size in bytes")
    a = ap.parse_args()
    box = tuple(a.bbox)

    chunks = []
    for layer, name, tol in LAYERS:
        path = fetch(NE + name)
        with open(path, encoding="utf-8") as f:
            gj = json.load(f)
        npts = 0
        nb = sum(len(c) for c in chunks)
        for feat in gj["features"]:
            g = feat.get("geometry")
            if not g:
                continue
            for line in lines_of(g):
                for run in clip_runs([(float(p[0]), float(p[1])) for p in line], box):
                    far_north = min(p[1] for p in run) > NORTH_LAT
                    s = simplify(run, tol * (NORTH_TOL_MUL if far_north else 1.0))
                    q = []
                    for lo, la in s:
                        qp = (round(lo * Q), round(la * Q))
                        if not q or q[-1] != qp:
                            q.append(qp)
                    if len(q) < 2:
                        continue
                    for i in range(0, len(q) - 1, CHUNK_POINTS - 1):
                        part = q[i:i + CHUNK_POINTS]
                        if len(part) >= 2:
                            chunks.append(pack_chunk(layer, part))
                            npts += len(part)
        print("  layer %d %-48s %7d points %6.1f KB" % (layer, name, npts,
                                                              (sum(len(c) for c in chunks) - nb) / 1024))

    path = fetch(AIRPORTS)
    airports = []
    with open(path, encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            if r["type"] not in ("large_airport", "medium_airport"):
                continue
            try:
                la, lo = float(r["latitude_deg"]), float(r["longitude_deg"])
            except ValueError:
                continue
            if not (box[0] <= la <= box[2] and box[1] <= lo <= box[3]):
                continue
            icao = (r.get("icao_code") or r.get("gps_code") or r["ident"] or "").strip()[:4]
            iata = (r.get("iata_code") or "").strip()[:3]
            name = r["name"].encode("ascii", "replace")[:60]
            airports.append(struct.pack("<iiB4s3sB", round(la * Q), round(lo * Q),
                                        2 if r["type"] == "large_airport" else 1,
                                        icao.encode("ascii", "replace"), iata.encode("ascii", "replace"),
                                        len(name)) + name)
    print("  airports (large + medium)", len(airports))

    hdr_len = 4 + 2 + 2 + 4 + 16 + 16
    chunk_bytes = b"".join(chunks)
    ap_off = hdr_len + len(chunk_bytes)
    hdr = b"FRM1" + struct.pack("<HHI", 1, len(LAYERS), Q) + struct.pack(
        "<iiii", *(round(v * Q) for v in box)) + struct.pack("<IIII", len(chunks), hdr_len, len(airports), ap_off)
    blob = hdr + chunk_bytes + b"".join(airports)
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "wb") as f:
        f.write(blob)
    print("wrote %s: %d chunks, %d airports, %.1f KB (budget %d KB)" %
          (a.out, len(chunks), len(airports), len(blob) / 1024, a.budget // 1024))
    if len(blob) > a.budget:
        print("!! pack is over budget: use a smaller --bbox or raise the simplify tolerances")
        sys.exit(1)


if __name__ == "__main__":
    main()
