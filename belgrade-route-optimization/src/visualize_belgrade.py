"""Interactive visualization for the custom full-Belgrade simulator."""
from __future__ import annotations

import argparse
import csv
import ctypes
import math
import os
import re
import time
from collections import defaultdict
from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation, PillowWriter
from matplotlib.collections import LineCollection
from matplotlib.lines import Line2D

parser = argparse.ArgumentParser()
parser.add_argument("trajectory")
parser.add_argument("--nodes", default="data/belgrade/nodes.csv")
parser.add_argument("--roads", default="data/belgrade/roads.csv")
parser.add_argument("--attractions", default="data/belgrade/attractions.csv")
parser.add_argument("--config", default="")
parser.add_argument("--save", default="")
parser.add_argument("--frame-seconds", type=int, default=3)
parser.add_argument("--fps", type=int, default=15)
parser.add_argument("--map-radius", type=float, default=-1,
                    help="Prikazani poluprečnik u metrima; -1 čita center_radius_m iz YAML-a, 0 prikazuje sve")
parser.add_argument("--profile", action="store_true")
parser.add_argument("--no-show", action="store_true")
args = parser.parse_args()
profile_start = time.perf_counter()


def peak_process_memory_mb():
    if os.name == "nt":
        class ProcessMemoryCounters(ctypes.Structure):
            _fields_ = [("cb", ctypes.c_ulong), ("page_fault_count", ctypes.c_ulong),
                        ("peak_working_set", ctypes.c_size_t), ("working_set", ctypes.c_size_t),
                        ("quota_peak_paged", ctypes.c_size_t), ("quota_paged", ctypes.c_size_t),
                        ("quota_peak_non_paged", ctypes.c_size_t), ("quota_non_paged", ctypes.c_size_t),
                        ("pagefile", ctypes.c_size_t), ("peak_pagefile", ctypes.c_size_t)]
        counters = ProcessMemoryCounters()
        counters.cb = ctypes.sizeof(counters)
        get_current_process = ctypes.windll.kernel32.GetCurrentProcess
        get_current_process.restype = ctypes.c_void_p
        get_memory_info = ctypes.windll.psapi.GetProcessMemoryInfo
        get_memory_info.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ulong]
        if get_memory_info(get_current_process(), ctypes.byref(counters), counters.cb):
            return counters.peak_working_set / (1024 * 1024)
    return 0.0


def config_value(name, default):
    if not args.config or not Path(args.config).exists():
        return default
    pattern = re.compile(rf"^\s*{re.escape(name)}\s*:\s*([^#]+)")
    for line in Path(args.config).read_text(encoding="utf-8").splitlines():
        match = pattern.match(line)
        if match:
            return match.group(1).strip().strip('"\'')
    return default


def itinerary_value(name, default=""):
    if not args.config or not Path(args.config).exists():
        return default
    in_section = False
    for line in Path(args.config).read_text(encoding="utf-8").splitlines():
        if line and not line.startswith(" "):
            in_section = line.strip() == "tourist_itinerary:"
            continue
        if in_section:
            match = re.match(rf"^\s+{re.escape(name)}\s*:\s*(.*?)\s*(?:#.*)?$", line)
            if match:
                return match.group(1).strip().strip('"\'')
    return default


def itinerary_list(name):
    raw = itinerary_value(name, "[]")
    if raw.startswith("[") and raw.endswith("]"):
        return [item.strip().strip('"\'') for item in raw[1:-1].split(",") if item.strip()]
    return []


DT = float(config_value("time_step_seconds", "0.25"))
SIGNAL_PHASES = (
    float(config_value("north_south_green_seconds", "25")),
    float(config_value("clearance_after_ns_seconds", "3")),
    float(config_value("east_west_green_seconds", "25")),
    float(config_value("clearance_after_ew_seconds", "3")),
    float(config_value("pedestrian_green_seconds", "13")),
    float(config_value("final_clearance_seconds", "6")),
)
STAGGER_SIGNALS = str(config_value("stagger_by_node", "true")).lower() in {"true", "yes", "1"}

LAT0, LON0 = 44.815, 20.455
R, D, CELL = 6_371_000.0, math.pi / 180.0, 2_000.0


def project(lat: float, lon: float):
    return (lon - LON0) * D * R * math.cos(LAT0 * D), (lat - LAT0) * D * R


map_center = project(float(config_value("center_lat", str(LAT0))),
                     float(config_value("center_lon", str(LON0))))
map_radius = args.map_radius if args.map_radius >= 0 else float(config_value("center_radius_m", "0"))


def in_map_region(x, y):
    return map_radius <= 0 or math.hypot(x - map_center[0], y - map_center[1]) <= map_radius + 250


trajectory_path = Path(args.trajectory)
if not trajectory_path.exists():
    raise SystemExit(f"Nema rezultata: {trajectory_path}\nPrvo pokreni POKRENI_CEO_BEOGRAD.bat.")

node_x, node_y, node_visible = [], [], []
visible_x, visible_y, signal_x, signal_y, signal_ids = [], [], [], [], []
with Path(args.nodes).open(encoding="utf-8") as source:
    for row in csv.DictReader(source):
        x, y = project(float(row["lat"]), float(row["lon"]))
        node_x.append(x)
        node_y.append(y)
        visible = in_map_region(x, y)
        node_visible.append(visible)
        if visible:
            visible_x.append(x)
            visible_y.append(y)
        if row["signal"] == "1" and visible:
            signal_x.append(x)
            signal_y.append(y)
            signal_ids.append(int(row["id"]))
nodes_loaded_at = time.perf_counter()

attractions = []
attractions_path = Path(config_value("attractions", args.attractions))
if attractions_path.exists():
    with attractions_path.open(encoding="utf-8") as source:
        for row in csv.DictReader(source):
            x, y = project(float(row["lat"]), float(row["lon"]))
            if in_map_region(x, y):
                attractions.append((x, y, row["name"]))

major_types = {"motorway", "trunk", "primary", "secondary", "tertiary",
               "motorway_link", "trunk_link", "primary_link", "secondary_link"}
major_grid, minor_grid = defaultdict(list), defaultdict(list)
label_grid = defaultdict(dict)
seen_segments = set()
with Path(args.roads).open(encoding="utf-8") as source:
    for row in csv.DictReader(source):
        u, v = int(row["u"]), int(row["v"])
        if u >= len(node_x) or v >= len(node_x):
            continue
        if not node_visible[u] and not node_visible[v]:
            continue
        segment_key = (min(u, v), max(u, v))
        if segment_key in seen_segments:  # remove reverse duplicate
            continue
        seen_segments.add(segment_key)
        line = [(node_x[u], node_y[u]), (node_x[v], node_y[v])]
        mx, my = (node_x[u] + node_x[v]) * 0.5, (node_y[u] + node_y[v]) * 0.5
        cell = (math.floor(mx / CELL), math.floor(my / CELL))
        is_major = row["highway"] in major_types
        (major_grid if is_major else minor_grid)[cell].append(line)
        name = row.get("name", "").strip()
        if name:
            label_grid[cell].setdefault(name, (mx, my, is_major))
map_loaded_at = time.perf_counter()

frame_step = max(1, int(round(args.frame_seconds / DT)))
frames = defaultdict(lambda: {
    "car": [], "bicycle": [], "pedestrian": [], "tourist": [], "queue": [],
    "stats": defaultdict(lambda: {"generated": 0, "active": 0, "completed": 0, "waiting": 0}),
})
with trajectory_path.open(encoding="utf-8") as source:
    for row in csv.DictReader(source):
        step = int(row["step"])
        if step % frame_step == 0:
            kind = row["type"]
            stat = frames[step]["stats"][kind]
            stat["generated"] += 1
            if row["active"] == "1":
                stat["active"] += 1
                point = (float(row["x"]), float(row["y"]))
                frames[step][kind].append(point)
                if kind in {"car", "bicycle"} and float(row["speed"]) < 0.15:
                    frames[step]["queue"].append(point)
            elif row["finished"] == "1":
                stat["completed"] += 1
            else:
                stat["waiting"] += 1
trajectory_loaded_at = time.perf_counter()
keys = sorted(frames)
if not keys:
    raise SystemExit("U trajectories.csv nema aktivnih frejmova.")

fig, ax = plt.subplots(figsize=(15, 10))
scenario_label = trajectory_path.parent.name or trajectory_path.stem
fig.canvas.manager.set_window_title(f"Smart Belgrade — {scenario_label}")
fig.patch.set_facecolor("#0c1518")
ax.set_facecolor("#0c1518")
minor_collection = LineCollection([], colors="#395057", linewidths=0.34, alpha=0.72, zorder=1)
major_collection = LineCollection([], colors="#8aa0a4", linewidths=0.82, alpha=0.88, zorder=2)
ax.add_collection(minor_collection)
ax.add_collection(major_collection)
signal_art = ax.scatter(signal_x, signal_y, s=3.2, c="#d9534f", alpha=0.88, zorder=3)
selected_names = itinerary_list("attractions")
start_name = itinerary_value("start")
end_name = itinerary_value("end")
attraction_by_name = {name: (x, y) for x, y, name in attractions}
if attractions:
    selected_points = [attraction_by_name[name] for name in selected_names if name in attraction_by_name]
    itinerary_points = ([attraction_by_name[start_name]] if start_name in attraction_by_name else []) + selected_points
    if end_name in attraction_by_name:
        itinerary_points.append(attraction_by_name[end_name])
    if len(itinerary_points) > 1:
        ax.plot([point[0] for point in itinerary_points], [point[1] for point in itinerary_points],
                color="#d979ff", linewidth=1.1, linestyle="--", alpha=0.8, zorder=10)
    colors = ["#d979ff" if name in selected_names else "#f7c948" for _, _, name in attractions]
    ax.scatter([p[0] for p in attractions], [p[1] for p in attractions], s=34, marker="D",
               c=colors, edgecolors="#fff3bd", linewidths=0.5, zorder=11)
    if start_name in attraction_by_name:
        x, y = attraction_by_name[start_name]
        ax.scatter([x], [y], s=70, marker="o", facecolors="none", edgecolors="#59d36f",
                   linewidths=1.5, zorder=12)
    if end_name in attraction_by_name:
        x, y = attraction_by_name[end_name]
        ax.scatter([x], [y], s=70, marker="s", facecolors="none", edgecolors="#ff525d",
                   linewidths=1.5, zorder=12)
    for x, y, name in attractions:
        ax.text(x, y + 90, name, color="#ffe59a", fontsize=7, ha="center", va="bottom", zorder=11,
                bbox={"facecolor": "#0c1518", "alpha": 0.65, "edgecolor": "none", "pad": 1})
car_art = ax.scatter([], [], s=12, marker="s", c="#ff525d", linewidths=0, zorder=7)
bike_art = ax.scatter([], [], s=13, marker="^", c="#ffad42", linewidths=0, zorder=8)
ped_art = ax.scatter([], [], s=9, c="#4db8ff", linewidths=0, zorder=9)
tourist_art = ax.scatter([], [], s=18, marker="*", c="#d979ff", linewidths=0, zorder=10)
queue_art = ax.scatter([], [], s=24, facecolors="none", edgecolors="#ffffff", linewidths=0.45, zorder=6)

if not visible_x:
    raise SystemExit("Izabrani region nema mrežne čvorove; proveri centar i poluprečnik u YAML-u.")
margin = 500 if map_radius > 0 else 1_800
home_xlim = (min(visible_x) - margin, max(visible_x) + margin)
home_ylim = (min(visible_y) - margin, max(visible_y) + margin)
ax.set_xlim(*home_xlim)
ax.set_ylim(*home_ylim)
ax.set_aspect("equal", adjustable="box")
ax.axis("off")
title = ax.text(0.015, 0.978, "", transform=ax.transAxes, va="top", color="white", fontsize=14,
                weight="bold", bbox={"facecolor": "#081012", "alpha": 0.78, "edgecolor": "none", "pad": 6})
ax.text(0.015, 0.018,
        "Točkić: zum  •  Levi klik + prevlačenje: pomeranje  •  Dupli klik ili H: ceo Beograd",
        transform=ax.transAxes, color="#dce8e7", fontsize=9,
        bbox={"facecolor": "#081012", "alpha": 0.80, "edgecolor": "#33494c", "pad": 5}, zorder=20)

legend_handles = [
    Line2D([], [], marker="s", linestyle="None", color="#ff525d", markersize=7, label="Automobili"),
    Line2D([], [], marker="^", linestyle="None", color="#ffad42", markersize=7, label="Biciklisti"),
    Line2D([], [], marker="o", linestyle="None", color="#4db8ff", markersize=6, label="Pešaci"),
    Line2D([], [], marker="*", linestyle="None", color="#d979ff", markersize=8, label="Turisti"),
    Line2D([], [], marker="D", linestyle="None", color="#f7c948", markersize=6, label="Znamenitosti"),
    Line2D([], [], color="#d979ff", linewidth=1.2, linestyle="--", label="Izabrani turistički itinerar"),
    Line2D([], [], marker="o", linestyle="None", color="#59d36f", markersize=5, label="Semafor: vozila zeleno"),
    Line2D([], [], marker="o", linestyle="None", color="#4db8ff", markersize=5, label="Semafor: pešaci zeleno"),
    Line2D([], [], marker="o", markerfacecolor="none", linestyle="None", color="white", markersize=7, label="Red / zaustavljeno vozilo"),
    Line2D([], [], color="#8aa0a4", linewidth=2, label="Glavne saobraćajnice"),
    Line2D([], [], color="#395057", linewidth=1, label="Lokalne ulice i staze"),
]
legend = ax.legend(handles=legend_handles, loc="upper right", bbox_to_anchor=(0.995, 0.82),
                   facecolor="#081012", edgecolor="#33494c",
                   labelcolor="white", framealpha=0.88, fontsize=9)
legend.set_zorder(30)
street_labels = []


def cells_in_view(xlim, ylim):
    x0, x1, y0, y1 = min(xlim), max(xlim), min(ylim), max(ylim)
    for gx in range(math.floor(x0 / CELL) - 1, math.floor(x1 / CELL) + 2):
        for gy in range(math.floor(y0 / CELL) - 1, math.floor(y1 / CELL) + 2):
            yield gx, gy


def refresh_map():
    xlim, ylim = ax.get_xlim(), ax.get_ylim()
    width = abs(xlim[1] - xlim[0])
    visible_cells = list(cells_in_view(xlim, ylim))
    # Level of detail affects only static minor-road drawing, never simulation
    # updates or agents.  All streets return when zoomed below 10 km.
    minor_stride = 20 if width > 45_000 else 8 if width > 20_000 else 3 if width > 10_000 else 1
    major = [line for cell in visible_cells for line in major_grid.get(cell, ())]
    minor = []
    for cell in visible_cells:
        minor.extend(minor_grid.get(cell, ())[::minor_stride])
    major_collection.set_segments(major)
    minor_collection.set_segments(minor)

    for label in street_labels:
        label.remove()
    street_labels.clear()
    if width < 8_000:
        candidates = [(name, *value) for cell in visible_cells
                      for name, value in label_grid.get(cell, {}).items()]
        candidates.sort(key=lambda item: (not item[3], item[0]))
        used_names = set()
        for name, x, y, is_major in candidates:
            if name in used_names or not (min(xlim) <= x <= max(xlim) and min(ylim) <= y <= max(ylim)):
                continue
            used_names.add(name)
            street_labels.append(ax.text(x, y, name, color="#d9e3df" if is_major else "#93aaa6",
                                         fontsize=7.2 if is_major else 6.3, alpha=0.88,
                                         ha="center", va="center", zorder=4,
                                         bbox={"facecolor": "#0c1518", "alpha": 0.55,
                                               "edgecolor": "none", "pad": 0.6}))
            if len(street_labels) >= 35:
                break
    fig.canvas.draw_idle()


def offsets(points):
    return points if points else [[-1e9, -1e9]]


def update(step):
    frame = frames[step]
    car_art.set_offsets(offsets(frame["car"]))
    bike_art.set_offsets(offsets(frame["bicycle"]))
    ped_art.set_offsets(offsets(frame["pedestrian"]))
    tourist_art.set_offsets(offsets(frame["tourist"]))
    queue_art.set_offsets(offsets(frame["queue"]))
    seconds = step * DT
    ns, clear_ns, ew, clear_ew, ped, clear_final = SIGNAL_PHASES
    cycle = sum(SIGNAL_PHASES)
    signal_colors = []
    for node_id in signal_ids:
        offset = (node_id * 17) % cycle if STAGGER_SIGNALS else 0
        phase = (seconds + offset) % cycle
        if phase < ns or ns + clear_ns <= phase < ns + clear_ns + ew:
            signal_colors.append("#59d36f")
        elif ns + clear_ns + ew + clear_ew <= phase < ns + clear_ns + ew + clear_ew + ped:
            signal_colors.append("#4db8ff")
        else:
            signal_colors.append("#d9534f")
    signal_art.set_color(signal_colors)
    stats = frame["stats"]
    xlim, ylim = ax.get_xlim(), ax.get_ylim()
    in_view = lambda point: (min(xlim) <= point[0] <= max(xlim) and
                             min(ylim) <= point[1] <= max(ylim))
    visible = {kind: sum(in_view(point) for point in frame[kind])
               for kind in ("car", "bicycle", "pedestrian", "tourist")}
    title.set_text(f"SMART BELGRADE   •   {scenario_label}   •   T = {seconds:.0f} s\n"
                   f"AKTIVNI (cela simulacija)  auto {len(frame['car'])}  |  bicikli {len(frame['bicycle'])}  |  "
                   f"pešaci {len(frame['pedestrian'])}  |  turisti {len(frame['tourist'])}  |  red {len(frame['queue'])}\n"
                   f"VIDLJIVI U KADRU  auto {visible['car']}  |  bicikli {visible['bicycle']}  |  "
                   f"pešaci {visible['pedestrian']}  |  turisti {visible['tourist']}\n"
                   f"GENERISANI/ZAVRŠENI  "
                   f"auto {stats['car']['generated']}/{stats['car']['completed']}  |  "
                   f"bicikli {stats['bicycle']['generated']}/{stats['bicycle']['completed']}  |  "
                   f"pešaci {stats['pedestrian']['generated']}/{stats['pedestrian']['completed']}  |  "
                   f"turisti {stats['tourist']['generated']}/{stats['tourist']['completed']}")
    return car_art, bike_art, ped_art, tourist_art, queue_art, signal_art, title


drag = {"active": False, "start": None, "xlim": None, "ylim": None}


def on_scroll(event):
    if event.inaxes != ax or event.xdata is None or event.ydata is None:
        return
    factor = 0.72 if event.button == "up" else 1.38
    xlim, ylim = ax.get_xlim(), ax.get_ylim()
    ax.set_xlim(event.xdata + (xlim[0] - event.xdata) * factor,
                event.xdata + (xlim[1] - event.xdata) * factor)
    ax.set_ylim(event.ydata + (ylim[0] - event.ydata) * factor,
                event.ydata + (ylim[1] - event.ydata) * factor)
    refresh_map()


def on_press(event):
    if event.inaxes != ax:
        return
    if event.dblclick:
        ax.set_xlim(*home_xlim)
        ax.set_ylim(*home_ylim)
        refresh_map()
        return
    toolbar = getattr(fig.canvas.manager, "toolbar", None)
    if event.button == 1 and event.xdata is not None and not getattr(toolbar, "mode", ""):
        drag.update(active=True, start=(event.xdata, event.ydata), xlim=ax.get_xlim(), ylim=ax.get_ylim())


def on_motion(event):
    if not drag["active"] or event.xdata is None or event.ydata is None:
        return
    dx, dy = event.xdata - drag["start"][0], event.ydata - drag["start"][1]
    ax.set_xlim(drag["xlim"][0] - dx, drag["xlim"][1] - dx)
    ax.set_ylim(drag["ylim"][0] - dy, drag["ylim"][1] - dy)
    fig.canvas.draw_idle()


def on_release(_event):
    if drag["active"]:
        drag["active"] = False
        refresh_map()


def on_key(event):
    if event.key and event.key.lower() == "h":
        ax.set_xlim(*home_xlim)
        ax.set_ylim(*home_ylim)
        refresh_map()


fig.canvas.mpl_connect("scroll_event", on_scroll)
fig.canvas.mpl_connect("button_press_event", on_press)
fig.canvas.mpl_connect("motion_notify_event", on_motion)
fig.canvas.mpl_connect("button_release_event", on_release)
fig.canvas.mpl_connect("key_press_event", on_key)

refresh_map()
animation = FuncAnimation(fig, update, frames=keys, interval=1000 / args.fps, blit=False, repeat=True)
plt.tight_layout(pad=0)
if args.profile:
    render_started = time.perf_counter()
    update(keys[0])
    fig.canvas.draw()
    render_finished = time.perf_counter()
    print(f"PROFILE nodes_s={nodes_loaded_at - profile_start:.3f} "
          f"map_s={map_loaded_at - nodes_loaded_at:.3f} "
          f"trajectory_s={trajectory_loaded_at - map_loaded_at:.3f} "
          f"first_frame_s={render_finished - render_started:.3f} "
          f"peak_process_mb={peak_process_memory_mb():.1f} frames={len(keys)} "
          f"segments={len(seen_segments)} radius_m={map_radius:.0f}")
if args.save:
    animation.save(args.save, writer=PillowWriter(fps=args.fps), dpi=85)
    print("Saved", args.save)
elif args.no_show:
    plt.close(fig)
else:
    plt.show()
