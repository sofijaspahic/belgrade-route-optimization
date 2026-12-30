"""Combined CrowdLess city map + Smart Belgrade intersection animation."""
from __future__ import annotations

import argparse
import csv
import json
import math
from collections import defaultdict
from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation, PillowWriter
from matplotlib.patches import Circle, Polygon


parser = argparse.ArgumentParser()
parser.add_argument("--city", default="results/outputs/palata_nauke_city/trajectories.csv")
parser.add_argument("--intersection", default="results/outputs/palata_nauke_intersection/trajectories.csv")
parser.add_argument("--map", dest="map_path", default="data/palata_nauke/palata_nauke.geojson")
parser.add_argument("--scenario", default="data/palata_nauke/palata_nauke_scenario.json")
parser.add_argument("--save", default="")
parser.add_argument("--fps", type=int, default=20)
parser.add_argument("--stride", type=int, default=2, help="Use every Nth 0.75 s frame")
args = parser.parse_args()

scenario = json.loads(Path(args.scenario).read_text(encoding="utf-8"))
geojson = json.loads(Path(args.map_path).read_text(encoding="utf-8-sig"))
origin_lat = float(scenario["origin"]["latitude"])
origin_lon = float(scenario["origin"]["longitude"])
meters_lat = 111_320.0
meters_lon = meters_lat * math.cos(math.radians(origin_lat))


def local_xy(lon: float, lat: float) -> tuple[float, float]:
    return (lon - origin_lon) * meters_lon, (lat - origin_lat) * meters_lat


axes = scenario["simulation_to_map"]
x_axis = axes["x_axis_east_north"]
y_axis = axes["y_axis_east_north"]


def sim_xy(x: float, y: float) -> tuple[float, float]:
    return x * x_axis[0] + y * y_axis[0], x * x_axis[1] + y * y_axis[1]


# CitySim stores coordinates in its fixed Belgrade projection (geometry.hpp).
projection_lat0, projection_lon0 = 44.815, 20.455
projection_m_lon = meters_lat * math.cos(math.radians(projection_lat0))
origin_global_x = (origin_lon - projection_lon0) * projection_m_lon
origin_global_y = (origin_lat - projection_lat0) * meters_lat


def city_xy(x: float, y: float) -> tuple[float, float]:
    return x - origin_global_x, y - origin_global_y


def read_frames(path: str, smart: bool) -> dict[float, list[dict[str, str]]]:
    frames: dict[float, list[dict[str, str]]] = defaultdict(list)
    with Path(path).open(encoding="utf-8") as source:
        for row in csv.DictReader(source):
            raw = float(row["time"] if smart else row["t"])
            key = round(round(raw / 0.75) * 0.75, 2)
            frames[key].append(row)
    return dict(frames)


city_frames = read_frames(args.city, False)
smart_frames = read_frames(args.intersection, True)
end_time = max(max(city_frames, default=0), max(smart_frames, default=0))
times = [round(i * 0.75, 2) for i in range(0, int(end_time / 0.75) + 1, max(1, args.stride))]


def polygon_rings(geometry: dict):
    kind, coords = geometry.get("type"), geometry.get("coordinates", [])
    if kind == "Polygon":
        yield from coords[:1]
    elif kind == "MultiPolygon":
        for polygon in coords:
            yield from polygon[:1]


def line_strings(geometry: dict):
    kind, coords = geometry.get("type"), geometry.get("coordinates", [])
    if kind == "LineString":
        yield coords
    elif kind == "MultiLineString":
        yield from coords


all_map_points: list[tuple[float, float]] = []
for feature in geojson.get("features", []):
    geom = feature.get("geometry") or {}
    for line in line_strings(geom):
        all_map_points.extend(local_xy(float(p[0]), float(p[1])) for p in line)
    for ring in polygon_rings(geom):
        all_map_points.extend(local_xy(float(p[0]), float(p[1])) for p in ring)

xs = [p[0] for p in all_map_points]
ys = [p[1] for p in all_map_points]
map_bounds = (min(xs), max(xs), min(ys), max(ys))


def draw_map(ax, local_view: bool = False):
    ax.set_facecolor("#f3f1ec")
    for feature in geojson.get("features", []):
        geom, props = feature.get("geometry") or {}, feature.get("properties") or {}
        for ring in polygon_rings(geom):
            points = [local_xy(float(p[0]), float(p[1])) for p in ring]
            if len(points) < 3:
                continue
            if props.get("building"):
                color, edge, z = "#dedbd5", "#c5c0b8", 1
            elif props.get("leisure") in {"park", "garden", "grass", "playground"}:
                color, edge, z = "#dce7cb", "#c5d4ad", 0
            elif props.get("natural") == "water" or props.get("waterway"):
                color, edge, z = "#c6dfe9", "#a5cbd9", 0
            else:
                color, edge, z = "#ebe8e2", "#dad5cd", 0
            ax.add_patch(Polygon(points, closed=True, facecolor=color, edgecolor=edge,
                                 linewidth=0.35, zorder=z))
        for line in line_strings(geom):
            points = [local_xy(float(p[0]), float(p[1])) for p in line]
            if len(points) < 2:
                continue
            highway = props.get("highway", "")
            major = highway in {"primary", "secondary", "tertiary", "trunk"}
            width = 2.2 if major else (1.25 if highway else 0.55)
            color = "#ffffff" if highway else "#bbb7b0"
            ax.plot([p[0] for p in points], [p[1] for p in points], color="#c8c3bc",
                    linewidth=width + 0.8, zorder=2)
            ax.plot([p[0] for p in points], [p[1] for p in points], color=color,
                    linewidth=width, zorder=3)
    ax.set_aspect("equal", adjustable="box")
    ax.axis("off")
    if local_view:
        ax.set_xlim(-58, 58)
        ax.set_ylim(-58, 58)
        ax.set_title("Kontrolisana raskrsnica", fontsize=11, weight="bold")
    else:
        lo_x, hi_x, lo_y, hi_y = map_bounds
        pad = 25
        ax.set_xlim(lo_x - pad, hi_x + pad)
        ax.set_ylim(lo_y - pad, hi_y + pad)
        ax.set_title("CrowdLess mapa centra Beograda", fontsize=13, weight="bold")


fig, (map_ax, local_ax) = plt.subplots(1, 2, figsize=(15, 8), gridspec_kw={"width_ratios": [2.15, 1]})
draw_map(map_ax, False)
draw_map(local_ax, True)
for ax in (map_ax, local_ax):
    ax.add_patch(Circle((0, 0), 5.0, fill=False, edgecolor="#d74d45", linewidth=1.3,
                        linestyle="--", zorder=8))

artists = []
for ax in (map_ax, local_ax):
    city = ax.scatter([], [], s=12 if ax is map_ax else 28, c="#327bb8", alpha=0.82,
                      edgecolors="white", linewidths=0.25, zorder=7, label="Gradski pešaci")
    pedestrians = ax.scatter([], [], s=18 if ax is map_ax else 42, c="#175fa3",
                             edgecolors="white", linewidths=0.35, zorder=9)
    bikes = ax.scatter([], [], s=25 if ax is map_ax else 60, marker="^", c="#ef9d32",
                       edgecolors="#333", linewidths=0.35, zorder=9)
    cars = ax.scatter([], [], s=32 if ax is map_ax else 82, marker="s", c="#d94a51",
                      edgecolors="#333", linewidths=0.35, zorder=8)
    artists.append((city, pedestrians, bikes, cars))

signal = Circle((0, 0), 2.4, facecolor="#d94a51", edgecolor="#222", linewidth=0.7, zorder=12)
local_ax.add_patch(signal)
status = fig.text(0.015, 0.018, "", fontsize=10, weight="bold", color="#263b3a")
fig.text(0.50, 0.018, "Plavo: pešaci  ·  Narandžasto: bicikli  ·  Crveno: automobili",
         ha="center", fontsize=9, color="#485b59")


def points_for_time(t: float):
    city_points = [city_xy(float(r["x"]), float(r["y"])) for r in city_frames.get(t, [])]
    smart = smart_frames.get(t, [])
    by_type = {}
    for kind in ("pedestrian", "bike", "car"):
        by_type[kind] = [sim_xy(float(r["x"]), float(r["y"])) for r in smart
                         if r["type"] == kind and r.get("active", "1") == "1"]
    return city_points, by_type


def offsets(points):
    return points if points else [[-10_000, -10_000]]


def update(t: float):
    city_points, smart = points_for_time(t)
    for city_art, ped_art, bike_art, car_art in artists:
        city_art.set_offsets(offsets(city_points))
        ped_art.set_offsets(offsets(smart["pedestrian"]))
        bike_art.set_offsets(offsets(smart["bike"]))
        car_art.set_offsets(offsets(smart["car"]))
    phase = t % 56.0
    ped_green = 38.0 <= phase < 51.0
    ns_green = phase < 16.0
    ew_green = 19.0 <= phase < 35.0
    signal.set_facecolor("#2eb86d" if ped_green else "#d94a51")
    phase_name = "PEŠACI ZELENO" if ped_green else ("VOZILA N–S" if ns_green else
                 ("VOZILA I–Z" if ew_green else "ALL RED"))
    status.set_text(f"T = {t:5.1f} s   |   {phase_name}   |   gradski pešaci: {len(city_points)}   "
                    f"automobili: {len(smart['car'])}")
    return [item for group in artists for item in group] + [signal, status]


animation = FuncAnimation(fig, update, frames=times, interval=1000 / args.fps,
                          blit=False, repeat=True)
plt.tight_layout(rect=(0, 0.04, 1, 1))
if args.save:
    animation.save(args.save, writer=PillowWriter(fps=args.fps), dpi=90)
    print("Saved", args.save)
else:
    plt.show()
