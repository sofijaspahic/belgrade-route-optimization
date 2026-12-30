"""Animate Smart Belgrade trajectories over the real Palata nauke OSM map."""

import argparse
import csv
import json
import math
from collections import defaultdict
from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation
from matplotlib.patches import Circle, Polygon as MplPolygon, Rectangle


PROJECT_ROOT = Path(__file__).resolve().parents[1]


def project_path(value):
    path = Path(value)
    if path.is_absolute() or path.exists():
        return path
    return PROJECT_ROOT / path


parser = argparse.ArgumentParser()
parser.add_argument("csv_path", nargs="?", default="trajectories.csv")
parser.add_argument("--map", dest="map_path", default="data/palata_nauke/palata_nauke.geojson")
parser.add_argument("--scenario", default="data/palata_nauke/palata_nauke_scenario.json")
parser.add_argument("--no-map", action="store_true", help="Use the old synthetic background")
parser.add_argument("--save", help="Save GIF instead of showing animation", default="")
args = parser.parse_args()

frames = defaultdict(list)
with project_path(args.csv_path).open(newline="", encoding="utf-8") as handle:
    for row in csv.DictReader(handle):
        row["x"], row["y"] = float(row["x"]), float(row["y"])
        frames[int(row["step"])].append(row)
keys = sorted(frames)
if not keys:
    raise SystemExit("Empty CSV - run the C++ simulator first")

map_path = project_path(args.map_path)
scenario_path = project_path(args.scenario)
use_real_map = not args.no_map and map_path.exists() and scenario_path.exists()

scenario = {}
geojson = {}
if use_real_map:
    scenario = json.loads(scenario_path.read_text(encoding="utf-8"))
    geojson = json.loads(map_path.read_text(encoding="utf-8-sig"))

view_radius = float(scenario.get("view_radius_m", 30.0)) if use_real_map else 30.0
fig, ax = plt.subplots(figsize=(9, 9))
fig.patch.set_facecolor("#f5f5f2")
ax.set_facecolor("#e8e5df" if use_real_map else "#d9e8d6")
ax.set_xlim(-view_radius, view_radius)
ax.set_ylim(-view_radius, view_radius)
ax.set_aspect("equal")
ax.axis("off")


def sim_to_map(x, y):
    if not use_real_map:
        return x, y
    axes = scenario["simulation_to_map"]
    x_axis = axes["x_axis_east_north"]
    y_axis = axes["y_axis_east_north"]
    return x_axis[0] * x + y_axis[0] * y, x_axis[1] * x + y_axis[1] * y


def geographic_to_local(coordinate):
    lon, lat = coordinate
    origin = scenario["origin"]
    metres_per_degree = 111_320.0
    east = (
        (lon - origin["longitude"])
        * metres_per_degree
        * math.cos(math.radians(origin["latitude"]))
    )
    north = (lat - origin["latitude"]) * metres_per_degree
    return east, north


def line_coordinates(feature):
    return [geographic_to_local(point) for point in feature["geometry"]["coordinates"]]


def road_width_metres(properties):
    width = properties.get("width")
    if width:
        try:
            return float(str(width).split(";")[0])
        except ValueError:
            pass
    try:
        lanes = int(str(properties.get("lanes", "0")).split(";")[0])
    except ValueError:
        lanes = 0
    if lanes:
        return lanes * 3.1
    return {
        "primary": 13.0,
        "secondary": 11.0,
        "tertiary": 8.0,
        "residential": 6.0,
        "service": 4.0,
    }.get(properties.get("highway"), 3.0)


def draw_real_map():
    features = geojson.get("features", [])
    points_per_metre = 72.0 * 9.0 / (2.0 * view_radius)

    for feature in features:
        geometry = feature.get("geometry") or {}
        properties = feature.get("properties") or {}
        if geometry.get("type") != "Polygon" or "building" not in properties:
            continue
        ring = [geographic_to_local(point) for point in geometry["coordinates"][0]]
        ax.add_patch(
            MplPolygon(ring, closed=True, facecolor="#c8c4bb", edgecolor="#99958d",
                       linewidth=0.7, zorder=0)
        )

    road_classes = {"primary", "secondary", "tertiary", "residential", "service"}
    for feature in features:
        geometry = feature.get("geometry") or {}
        properties = feature.get("properties") or {}
        highway = properties.get("highway")
        if geometry.get("type") != "LineString" or highway not in road_classes:
            continue
        coordinates = line_coordinates(feature)
        xs, ys = zip(*coordinates)
        width = road_width_metres(properties) * points_per_metre
        ax.plot(xs, ys, color="#3f454b", linewidth=width + 2.0,
                solid_capstyle="round", zorder=1)
        ax.plot(xs, ys, color="#5a6168", linewidth=width,
                solid_capstyle="round", zorder=1.1)
        if properties.get("oneway") != "yes" and highway in {"primary", "secondary"}:
            ax.plot(xs, ys, color="#e7d66d", linewidth=1.1,
                    linestyle=(0, (5, 6)), zorder=1.3)

    for feature in features:
        geometry = feature.get("geometry") or {}
        properties = feature.get("properties") or {}
        if geometry.get("type") != "LineString" or properties.get("highway") != "footway":
            continue
        coordinates = line_coordinates(feature)
        xs, ys = zip(*coordinates)
        crossing = properties.get("footway") == "crossing" or "crossing" in properties
        ax.plot(xs, ys, color="#faf9f2" if crossing else "#d9c49a",
                linewidth=7.0 if crossing else 2.2,
                solid_capstyle="butt", zorder=3 if crossing else 2)

    for feature in features:
        geometry = feature.get("geometry") or {}
        properties = feature.get("properties") or {}
        if geometry.get("type") == "Point" and properties.get("highway") == "traffic_signals":
            x, y = geographic_to_local(geometry["coordinates"])
            ax.scatter([x], [y], s=28, c="#242424", edgecolor="white",
                       linewidth=0.5, zorder=4)

    ax.text(
        -view_radius + 2.0,
        -view_radius + 1.5,
        scenario.get("attribution", "© OpenStreetMap contributors"),
        fontsize=7,
        color="#555",
        zorder=10,
    )


def draw_synthetic_map():
    ax.add_patch(Rectangle((-30, -6), 60, 12, facecolor="#555d66", zorder=1))
    ax.add_patch(Rectangle((-6, -30), 12, 60, facecolor="#555d66", zorder=1))
    for position in range(-30, 30, 5):
        if abs(position) >= 8:
            ax.plot([position, position + 2], [0, 0], c="#f2d972", lw=1.3, zorder=2)
            ax.plot([0, 0], [position, position + 2], c="#f2d972", lw=1.3, zorder=2)
    for offset in range(-5, 6, 2):
        ax.add_patch(Rectangle((6.5, offset - 0.55), 3.0, 1.1,
                               facecolor="#f7f7f0", zorder=3))
        ax.add_patch(Rectangle((-9.5, offset - 0.55), 3.0, 1.1,
                               facecolor="#f7f7f0", zorder=3))
        ax.add_patch(Rectangle((offset - 0.55, 6.5), 1.1, 3.0,
                               facecolor="#f7f7f0", zorder=3))
        ax.add_patch(Rectangle((offset - 0.55, -9.5), 1.1, 3.0,
                               facecolor="#f7f7f0", zorder=3))


if use_real_map:
    draw_real_map()
else:
    draw_synthetic_map()

signal_positions = [sim_to_map(-7.6, -7.8), sim_to_map(7.6, -7.8), sim_to_map(7.6, 7.8)]
signal_ns = Circle(signal_positions[0], 1.0, facecolor="#e44b42",
                   edgecolor="#222", linewidth=1.2, zorder=7)
signal_ew = Circle(signal_positions[1], 1.0, facecolor="#e44b42",
                   edgecolor="#222", linewidth=1.2, zorder=7)
signal_ped = Circle(signal_positions[2], 1.0, facecolor="#e44b42",
                    edgecolor="#222", linewidth=1.2, zorder=7)
for signal in (signal_ns, signal_ew, signal_ped):
    ax.add_patch(signal)

for label, position in zip(("K. MILOŠA", "KR. MILANA", "PEŠACI"), signal_positions):
    ax.text(position[0] + 1.2, position[1] - 1.5, label, fontsize=7,
            weight="bold", color="#202020", zorder=8)

title = "PALATA NAUKE  |  KRALJA MILANA × KNEZA MILOŠA" if use_real_map else "SMART BELGRADE  |  RASKRSNICA"
ax.text(-view_radius + 2.0, view_radius - 4.0, title,
        fontsize=14, weight="bold", color="#243e3d", zorder=9)
ax.text(-view_radius + 2.0, view_radius - 6.5,
        "Plavo: pešaci   Narandžasto: bicikli   Crveno: automobili",
        fontsize=8, color="#243e3d", zorder=9)
clock = ax.text(-view_radius + 2.0, -view_radius + 4.0, "",
                fontsize=10, weight="bold", color="#243e3d", zorder=9)

ped_art = ax.scatter([], [], s=44, c="#2785d0", edgecolor="white",
                     linewidth=0.6, zorder=6)
bike_art = ax.scatter([], [], s=75, marker="^", c="#f1a433",
                      edgecolor="black", linewidth=0.3, zorder=6)
car_art = ax.scatter([], [], s=150, marker="s", c="#dd4b52",
                     edgecolor="black", linewidth=0.4, zorder=5)


def transformed_positions(rows, kind):
    return [
        sim_to_map(row["x"], row["y"])
        for row in rows
        if row["type"] == kind and row.get("active", "1") == "1"
    ]


def update(step):
    rows = frames[step]
    pedestrians = transformed_positions(rows, "pedestrian")
    bicycles = transformed_positions(rows, "bike")
    cars = transformed_positions(rows, "car")
    ped_art.set_offsets(pedestrians if pedestrians else [[-1000, -1000]])
    bike_art.set_offsets(bicycles if bicycles else [[-1000, -1000]])
    car_art.set_offsets(cars if cars else [[-1000, -1000]])
    first = rows[0]
    signal_ns.set_facecolor("#2bbb6b" if first["ns_green"] == "1" else "#e44b42")
    signal_ew.set_facecolor("#2bbb6b" if first["ew_green"] == "1" else "#e44b42")
    signal_ped.set_facecolor("#2bbb6b" if first["ped_green"] == "1" else "#e44b42")
    clock.set_text(
        f'T={float(first["time"]):.1f}s  |  Pešaci: {len(pedestrians)}  '
        f'Bicikli: {len(bicycles)}  Automobili: {len(cars)}'
    )
    return ped_art, bike_art, car_art, signal_ns, signal_ew, signal_ped, clock


animation = FuncAnimation(fig, update, frames=keys[::2], interval=40,
                          blit=False, repeat=True)
plt.tight_layout()
if args.save:
    animation.save(args.save, writer="pillow", fps=20)
    print("Saved", args.save)
else:
    plt.show()
