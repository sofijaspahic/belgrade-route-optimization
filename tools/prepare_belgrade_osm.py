"""Extract a compact multimodal Belgrade graph from a Geofabrik Serbia PBF.

Dependencies (preparation only): pyosmium, shapely. The generated CSV files are
shipped with the simulator, so end users do not need either package.
"""
from __future__ import annotations

import argparse
import csv
import gc
import math
import re
from pathlib import Path

import osmium
from shapely import intersects_xy, wkt


BELGRADE_RELATION = 1_677_007  # OSM administrative boundary, admin_level=6
CAR = 1
BIKE = 2
FOOT = 4

CAR_HIGHWAYS = {
    "motorway", "motorway_link", "trunk", "trunk_link", "primary", "primary_link",
    "secondary", "secondary_link", "tertiary", "tertiary_link", "unclassified",
    "residential", "living_street", "service", "road",
}
FOOT_HIGHWAYS = CAR_HIGHWAYS | {
    "pedestrian", "footway", "path", "steps", "track", "corridor", "cycleway",
}

DEFAULT_SPEED_KMH = {
    "motorway": 100, "motorway_link": 60, "trunk": 80, "trunk_link": 50,
    "primary": 50, "primary_link": 40, "secondary": 50, "secondary_link": 35,
    "tertiary": 40, "tertiary_link": 30, "unclassified": 35, "residential": 30,
    "living_street": 10, "service": 20, "road": 30, "cycleway": 20,
}


def distance_m(a: tuple[float, float], b: tuple[float, float]) -> float:
    lat1, lon1 = a
    lat2, lon2 = b
    d = math.pi / 180.0
    x = (lon2 - lon1) * d * math.cos((lat1 + lat2) * 0.5 * d)
    y = (lat2 - lat1) * d
    return 6_371_000.0 * math.hypot(x, y)


def integer(value: str | None, default: int) -> int:
    if not value:
        return default
    match = re.search(r"\d+", value)
    return max(1, int(match.group())) if match else default


def speed_mps(value: str | None, highway: str) -> float:
    if value:
        match = re.search(r"\d+(?:\.\d+)?", value)
        if match:
            speed = float(match.group())
            if "mph" in value.lower():
                speed *= 1.609344
            return max(5.0, speed) / 3.6
    return DEFAULT_SPEED_KMH.get(highway, 20) / 3.6


def find_boundary(pbf: Path, cache: Path):
    if cache.exists():
        return wkt.loads(cache.read_text(encoding="utf-8"))
    factory = osmium.geom.WKTFactory()
    processor = osmium.FileProcessor(str(pbf)).with_areas()
    result = None
    for obj in processor:
        if obj.is_area() and obj.orig_id() == BELGRADE_RELATION:
            text = factory.create_multipolygon(obj)
            cache.parent.mkdir(parents=True, exist_ok=True)
            cache.write_text(text, encoding="utf-8")
            result = wkt.loads(text)
            break
    del processor
    gc.collect()
    if result is None:
        raise RuntimeError("OSM relation for Grad Beograd was not found")
    return result


class NetworkExtractor(osmium.SimpleHandler):
    def __init__(self, boundary):
        super().__init__()
        self.boundary = boundary
        self.min_lon, self.min_lat, self.max_lon, self.max_lat = boundary.bounds
        self.nodes: dict[int, tuple[float, float]] = {}
        self.segments: list[tuple] = []
        self.signals: dict[int, tuple[float, float, str]] = {}
        self.crossings: dict[int, tuple[float, float]] = {}
        self.highway_ways = 0

    def node(self, node):
        if not node.location.valid():
            return
        tags = node.tags
        is_signal = tags.get("highway") == "traffic_signals"
        is_crossing = tags.get("highway") == "crossing" or "crossing" in tags
        if not (is_signal or is_crossing):
            return
        lon, lat = node.location.lon, node.location.lat
        if not (self.min_lon <= lon <= self.max_lon and self.min_lat <= lat <= self.max_lat):
            return
        if not intersects_xy(self.boundary, lon, lat):
            return
        if is_signal:
            self.signals[node.id] = (lat, lon, tags.get("crossing", ""))
        if is_crossing:
            self.crossings[node.id] = (lat, lon)

    def way(self, way):
        highway = way.tags.get("highway", "")
        if highway not in FOOT_HIGHWAYS or len(way.nodes) < 2:
            return
        self.highway_ways += 1
        if self.highway_ways % 50_000 == 0:
            print(f"  scanned {self.highway_ways:,} highway ways; kept {len(self.segments):,} segments", flush=True)
        if way.tags.get("access") in {"no", "private"}:
            return
        modes = 0
        if highway in CAR_HIGHWAYS and way.tags.get("motor_vehicle") != "no" and way.tags.get("vehicle") != "no":
            modes |= CAR
        if highway not in {"motorway", "motorway_link", "steps"} and way.tags.get("bicycle") != "no":
            modes |= BIKE
        if highway not in {"motorway", "motorway_link"} and way.tags.get("foot") != "no":
            modes |= FOOT
        if not modes:
            return

        points = []
        for ref in way.nodes:
            if not ref.location.valid():
                return
            points.append((ref.ref, ref.location.lat, ref.location.lon))

        oneway_tag = way.tags.get("oneway", "")
        if oneway_tag in {"yes", "1", "true"} or way.tags.get("junction") == "roundabout":
            oneway = 1
        elif oneway_tag == "-1":
            oneway = -1
        else:
            oneway = 0
        lanes = integer(way.tags.get("lanes"), 1 if highway in {"service", "living_street"} else 2)
        speed = speed_mps(way.tags.get("maxspeed"), highway)
        name = way.tags.get("name:sr-Latn") or way.tags.get("name:en") or way.tags.get("name", "")

        for a, b in zip(points, points[1:]):
            mid_lon = (a[2] + b[2]) * 0.5
            mid_lat = (a[1] + b[1]) * 0.5
            if not (self.min_lon <= mid_lon <= self.max_lon and self.min_lat <= mid_lat <= self.max_lat):
                continue
            if not intersects_xy(self.boundary, mid_lon, mid_lat):
                continue
            length = distance_m((a[1], a[2]), (b[1], b[2]))
            if length < 0.4:
                continue
            self.nodes[a[0]] = (a[1], a[2])
            self.nodes[b[0]] = (b[1], b[2])
            self.segments.append((way.id, a[0], b[0], length, lanes, speed, oneway,
                                  modes, highway, name.replace(",", " ")))


def write_csv(extractor: NetworkExtractor, output: Path):
    output.mkdir(parents=True, exist_ok=True)
    node_index = {osm_id: index for index, osm_id in enumerate(sorted(extractor.nodes))}
    with (output / "nodes.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["id", "osm_id", "lat", "lon", "signal", "crossing"])
        for osm_id, index in node_index.items():
            lat, lon = extractor.nodes[osm_id]
            writer.writerow([index, osm_id, f"{lat:.7f}", f"{lon:.7f}",
                             int(osm_id in extractor.signals), int(osm_id in extractor.crossings)])
    with (output / "roads.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["id", "osm_way", "u", "v", "length_m", "lanes", "speed_mps",
                         "oneway", "modes", "highway", "name"])
        for index, segment in enumerate(extractor.segments):
            way, u, v, length, lanes, speed, oneway, modes, highway, name = segment
            writer.writerow([index, way, node_index[u], node_index[v], f"{length:.2f}", lanes,
                             f"{speed:.3f}", oneway, modes, highway, name])
    with (output / "metadata.txt").open("w", encoding="utf-8") as file:
        file.write("source=OpenStreetMap / Geofabrik Serbia\n")
        file.write("boundary=Grad Beograd, OSM relation 1677007\n")
        file.write(f"nodes={len(node_index)}\nsegments={len(extractor.segments)}\n")
        file.write(f"signals={sum(1 for node in node_index if node in extractor.signals)}\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("pbf", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    print("Reading administrative boundary Grad Beograd ...", flush=True)
    boundary = find_boundary(args.pbf, args.output / "belgrade_boundary.wkt")
    print(f"Boundary bbox: {boundary.bounds}", flush=True)
    print("Extracting multimodal road network ...", flush=True)
    extractor = NetworkExtractor(boundary)
    # Disk-backed node location index avoids loading all Serbian OSM nodes into RAM.
    extractor.apply_file(str(args.pbf), locations=True, idx="sparse_file_array")
    write_csv(extractor, args.output)
    print(f"Belgrade graph: {len(extractor.nodes)} nodes, {len(extractor.segments)} segments, "
          f"{len(extractor.signals)} signal nodes -> {args.output}")


if __name__ == "__main__":
    main()
