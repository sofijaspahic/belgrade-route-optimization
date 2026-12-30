"""Prepare simulator input data (writes data/processed/*.csv and data/raw/pois.csv).

Usage:
  python src/prepare_data.py osm data/raw/centar.json        # real streets from an Overpass export
  python src/prepare_data.py geojson data/raw/centar.geojson # real streets from `osmium export` (Geofabrik)
  python src/prepare_data.py testgrid [N]                    # synthetic N x N street grid (default 14)
  python src/prepare_data.py areas data/raw/beograd-areas.geojsonseq
                                                             # buildings, parks, water for the viewer's map

Outputs (data/processed/):
  nodes.csv   id,lat,lon
  edges.csv   u,v,length_m,width_m,highway,name
and data/raw/pois.csv with the tourist attraction catalog.
`areas` writes data/processed/areas.csv (only the live viewer uses it; the simulation does not).

Only the Python standard library is used.
"""
from __future__ import annotations

import csv
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "data" / "raw"
PROCESSED = ROOT / "data" / "processed"

# Walkable width [m] by OSM highway type (assumptions; sidewalks on both sides for roads).
WIDTH = {
    "pedestrian": 10.0, "living_street": 6.0, "footway": 3.0, "path": 2.0, "steps": 2.5,
    "residential": 4.0, "unclassified": 4.0, "service": 3.0, "tertiary": 5.0,
    "secondary": 6.0, "primary": 6.0, "trunk": 4.0,
    "primary_link": 3.0, "secondary_link": 3.0, "tertiary_link": 3.0, "trunk_link": 2.5,
    "cycleway": 2.5, "track": 3.0, "corridor": 3.0, "elevator": 1.5, "bridleway": 2.0,
}

# Tourist attractions in Belgrade (approximate coordinates; check before final runs).
# id, name, lat, lon, visit_min, capacity, popularity
POIS = [
    ("kalemegdan", "Belgrade Fortress / Kalemegdan", 44.8231, 20.4504, 90, 2500, 1.00),
    ("zoo", "Belgrade Zoo", 44.8250, 20.4537, 90, 800, 0.50),
    ("knez_mihailova", "Knez Mihailova Street", 44.8178, 20.4569, 40, 3000, 0.95),
    ("trg_republike", "Republic Square", 44.8165, 20.4602, 15, 2000, 0.80),
    ("narodni_muzej", "National Museum", 44.8167, 20.4597, 90, 400, 0.60),
    ("skadarlija", "Skadarlija", 44.8180, 20.4655, 60, 1500, 0.80),
    ("kosancicev_venac", "Kosancicev Venac", 44.8193, 20.4520, 25, 400, 0.40),
    ("saborna_crkva", "Cathedral Church of St. Michael", 44.8183, 20.4527, 20, 250, 0.50),
    ("konak_ljubice", "Residence of Princess Ljubica", 44.8185, 20.4533, 40, 80, 0.30),
    ("skupstina", "National Assembly", 44.8117, 20.4651, 15, 600, 0.50),
    ("hram_svetog_save", "Church of Saint Sava", 44.7981, 20.4688, 45, 1500, 0.95),
    ("muzej_tesle", "Nikola Tesla Museum", 44.8048, 20.4713, 60, 120, 0.85),
    ("tasmajdan", "Tasmajdan Park", 44.8082, 20.4730, 30, 1500, 0.35),
    ("savska_promenada", "Sava Promenade", 44.8085, 20.4475, 45, 3000, 0.55),
    ("muzej_jugoslavije", "Museum of Yugoslavia", 44.7866, 20.4510, 90, 400, 0.65),
    ("ada_ciganlija", "Ada Ciganlija", 44.7875, 20.4115, 120, 10000, 0.50),
    ("usce_park", "Usce Park", 44.8180, 20.4395, 40, 3000, 0.30),
    ("msu", "Museum of Contemporary Art", 44.8165, 20.4375, 75, 300, 0.35),
    ("gardos", "Gardos Tower", 44.8475, 20.4097, 40, 150, 0.60),
    ("zemunski_kej", "Zemun Quay", 44.8440, 20.4135, 50, 3000, 0.55),
]


def street_name(tags: dict) -> str:
    """Latin-script name if OSM has one (Belgrade streets are tagged in Cyrillic and Latin)."""
    return tags.get("name:sr-Latn") or tags.get("name:en") or tags.get("name", "")


def haversine(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    r, d = 6371000.0, math.pi / 180
    a = math.sin((lat2 - lat1) * d / 2) ** 2 + math.cos(lat1 * d) * math.cos(lat2 * d) * math.sin((lon2 - lon1) * d / 2) ** 2
    return 2 * r * math.asin(math.sqrt(a))


def largest_component(nodes: dict, edges: list) -> tuple[dict, list]:
    adj = defaultdict(list)
    for u, v, *_ in edges:
        adj[u].append(v)
        adj[v].append(u)
    seen, best = set(), set()
    for start in nodes:
        if start in seen:
            continue
        comp, stack = {start}, [start]
        seen.add(start)
        while stack:
            x = stack.pop()
            for y in adj[x]:
                if y not in seen:
                    seen.add(y)
                    comp.add(y)
                    stack.append(y)
        if len(comp) > len(best):
            best = comp
    return {k: v for k, v in nodes.items() if k in best}, [e for e in edges if e[0] in best]


def write_network(nodes: dict, edges: list) -> None:
    nodes, edges = largest_component(nodes, edges)
    index = {nid: i for i, nid in enumerate(sorted(nodes))}
    PROCESSED.mkdir(parents=True, exist_ok=True)
    with open(PROCESSED / "nodes.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["id", "lat", "lon"])
        for nid in sorted(nodes):
            w.writerow([index[nid], f"{nodes[nid][0]:.7f}", f"{nodes[nid][1]:.7f}"])
    with open(PROCESSED / "edges.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["u", "v", "length_m", "width_m", "highway", "name"])
        for u, v, length, width, hw, name in edges:
            w.writerow([index[u], index[v], f"{length:.2f}", width, hw, name.replace(",", " ")])
    print(f"network: {len(nodes)} nodes, {len(edges)} edges -> {PROCESSED}")


def write_pois() -> None:
    RAW.mkdir(parents=True, exist_ok=True)
    with open(RAW / "pois.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["id", "name", "lat", "lon", "visit_min", "capacity", "popularity"])
        w.writerows(POIS)
    print(f"pois: {len(POIS)} -> {RAW / 'pois.csv'}")


def from_osm(path: Path) -> None:
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    nodes, edges, seen = {}, [], set()
    for el in data.get("elements", []):
        if el.get("type") != "way" or "geometry" not in el:
            continue
        tags = el.get("tags", {})
        hw = tags.get("highway", "")
        if hw not in WIDTH or tags.get("access") in ("private", "no") or tags.get("foot") == "no":
            continue
        width = WIDTH[hw]
        name = street_name(tags)
        ids, geom = el["nodes"], el["geometry"]
        for nid, g in zip(ids, geom):
            nodes[nid] = (g["lat"], g["lon"])
        for a, b in zip(ids, ids[1:]):
            key = (min(a, b), max(a, b))
            if a == b or key in seen:
                continue
            seen.add(key)
            length = haversine(*nodes[a], *nodes[b])
            edges.append((a, b, max(length, 0.5), width, hw, name))
    if not edges:
        sys.exit("no walkable ways found: is this an Overpass JSON export with 'out geom'?")
    write_network(nodes, edges)


def from_geojson(path: Path) -> None:
    """LineStrings exported by `osmium export`; nodes are matched by identical coordinates."""
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    nodes, index, edges, seen = {}, {}, [], set()

    def node_id(lon: float, lat: float) -> int:
        key = (round(lat, 7), round(lon, 7))
        if key not in index:
            index[key] = len(index)
            nodes[index[key]] = key
        return index[key]

    for feat in data.get("features", []):
        geom, props = feat.get("geometry") or {}, feat.get("properties") or {}
        hw = props.get("highway", "")
        if geom.get("type") != "LineString" or hw not in WIDTH:
            continue
        if props.get("access") in ("private", "no") or props.get("foot") == "no":
            continue
        ids = [node_id(lon, lat) for lon, lat in geom["coordinates"]]
        for a, b in zip(ids, ids[1:]):
            key = (min(a, b), max(a, b))
            if a == b or key in seen:
                continue
            seen.add(key)
            length = haversine(*nodes[a], *nodes[b])
            edges.append((a, b, max(length, 0.5), WIDTH[hw], hw, street_name(props)))
    if not edges:
        sys.exit("no walkable LineStrings found in the GeoJSON")
    write_network(nodes, edges)


def test_grid(n: int = 14, spacing_m: float = 120.0) -> None:
    """A synthetic n x n street grid around the Belgrade center; one wide pedestrian street."""
    lat0, lon0 = 44.812, 20.458
    dlat = spacing_m / 111_320.0
    dlon = spacing_m / (111_320.0 * math.cos(math.radians(lat0)))
    nodes, edges = {}, []
    for i in range(n):
        for j in range(n):
            nodes[i * n + j] = (lat0 + (i - n / 2) * dlat, lon0 + (j - n / 2) * dlon)
    for i in range(n):
        for j in range(n):
            a = i * n + j
            for b, hw in (((i + 1) * n + j, "residential"), (i * n + j + 1, "residential")):
                if (b == (i + 1) * n + j and i + 1 < n) or (b == i * n + j + 1 and j + 1 < n):
                    if i == n // 2 and b == a + 1:
                        hw = "pedestrian"   # the "Knez Mihailova" of the test grid
                    edges.append((a, b, spacing_m, WIDTH[hw], hw, f"street_{i}_{j}"))
    write_network(nodes, edges)


# ---------------------------------------------------------------- areas for the viewer's map
# One line per polygon: kind,levels,rings  with rings = "lat lon;lat lon;..." and holes after "|".
# kind: building | water | green | wood | plaza. Only the live viewer reads this file.
GREEN = {"park", "garden", "playground", "pitch", "golf_course", "grass", "meadow", "recreation_ground",
         "village_green", "cemetery", "allotments", "dog_park", "flowerbed"}
LOW_BUILDINGS = {"house", "detached", "semidetached_house", "garage", "garages", "shed", "kiosk", "hut", "roof",
                 "carport", "greenhouse", "cabin", "service"}


def area_kind(tags: dict) -> tuple[str, float] | None:
    b = tags.get("building")
    if b and b != "no":
        try:
            levels = float(str(tags.get("building:levels", "")).split(";")[0])
        except ValueError:
            levels = 1.5 if b in LOW_BUILDINGS else 4.0   # assumption when OSM has no level count
        return "building", max(1.0, min(levels, 40.0))
    if tags.get("natural") == "water" or tags.get("waterway") == "riverbank" or tags.get("landuse") in ("reservoir", "basin"):
        return "water", 0
    if tags.get("landuse") == "forest" or tags.get("natural") in ("wood", "scrub"):
        return "wood", 0
    if tags.get("leisure") in GREEN or tags.get("landuse") in GREEN:
        return "green", 0
    if tags.get("place") == "square" or (tags.get("highway") == "pedestrian" and tags.get("area") == "yes"):
        return "plaza", 0
    return None


def geojson_features(path: Path):
    """Features from a GeoJSON file or a GeoJSON sequence (osmium -f geojsonseq, one feature per line)."""
    with open(path, encoding="utf-8") as f:
        first = f.read(1)
        f.seek(0)
        if first == "\x1e" or str(path).endswith("seq"):
            for line in f:
                line = line.strip().lstrip("\x1e")
                if line:
                    yield json.loads(line)
        else:
            yield from json.load(f).get("features", [])


def from_areas(path: Path) -> None:
    counts = defaultdict(int)
    PROCESSED.mkdir(parents=True, exist_ok=True)
    with open(PROCESSED / "areas.csv", "w", encoding="utf-8") as out:
        out.write("kind,levels,rings\n")
        for feat in geojson_features(path):
            geom, props = feat.get("geometry") or {}, feat.get("properties") or {}
            k = area_kind(props)
            if not k:
                continue
            if geom.get("type") == "Polygon":
                polys = [geom["coordinates"]]
            elif geom.get("type") == "MultiPolygon":
                polys = geom["coordinates"]
            else:
                continue
            for rings in polys:
                parts = []
                for ring in rings:
                    pts = ring[:-1] if len(ring) > 1 and ring[0] == ring[-1] else ring
                    if len(pts) >= 3:
                        parts.append(";".join(f"{lat:.6f} {lon:.6f}" for lon, lat in pts))
                if parts:
                    out.write(f"{k[0]},{k[1]:g},{'|'.join(parts)}\n")
                    counts[k[0]] += 1
    print("areas:", ", ".join(f"{n} {k}" for k, n in sorted(counts.items())), "->", PROCESSED / "areas.csv")


def main() -> None:
    if len(sys.argv) < 2 or sys.argv[1] not in ("osm", "geojson", "testgrid", "areas"):
        sys.exit(__doc__)
    if sys.argv[1] == "areas":
        if len(sys.argv) < 3:
            sys.exit(__doc__)
        from_areas(Path(sys.argv[2]))
        return
    if sys.argv[1] in ("osm", "geojson"):
        if len(sys.argv) < 3:
            sys.exit(__doc__)
        (from_osm if sys.argv[1] == "osm" else from_geojson)(Path(sys.argv[2]))
    else:
        test_grid(int(sys.argv[2]) if len(sys.argv) > 2 else 14)
    write_pois()


if __name__ == "__main__":
    main()
