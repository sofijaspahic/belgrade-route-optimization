"""Convert recorded simulator output into compact dashboard files (map, replays, route geometry).

Reads results/outputs/dashboard_<name>/ produced by configs/dashboard/dashboard_<name>.yaml and
the street network in data/belgrade. Writes dashboard/data/map.json and dashboard/data/replay_*.json.
Nothing is simulated or estimated here. Positions are thinned with a 3 m tolerance.
"""
import json
import math
from collections import defaultdict
from pathlib import Path

from build_replay import ROOT, STATES, table

OUT = ROOT / "dashboard/data"
BOUNDS = (-3500, -2450, 4700, 1500)
CELL_S = 600
RUNS = {"low": "Niska potražnja", "normal": "Srednja potražnja", "high": "Visoka potražnja",
        "initial": "Početni redosled", "nearest": "Najbliži sused"}
KINDS = ["tourist", "pedestrian", "bicycle", "car"]


def project(lat, lon):
    return ((lon - 20.455) * math.pi / 180 * 6371000 * math.cos(math.radians(44.815)),
            (lat - 44.815) * math.pi / 180 * 6371000)


def inside(x, y, pad=0):
    return BOUNDS[0] - pad < x < BOUNDS[2] + pad and BOUNDS[1] - pad < y < BOUNDS[3] + pad


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(path.relative_to(ROOT), round(path.stat().st_size / 1024), "kB")


def thin(frames, tolerance=3.0):
    """Douglas-Peucker in time: keep samples that linear interpolation would misplace."""
    if len(frames) < 3:
        return frames
    keep, stack = {0, len(frames) - 1}, [(0, len(frames) - 1)]
    while stack:
        a, b = stack.pop()
        t0, x0, y0 = frames[a][:3]
        t1, x1, y1 = frames[b][:3]
        worst, index = tolerance, None
        for i in range(a + 1, b):
            w = (frames[i][0] - t0) / (t1 - t0)
            error = math.hypot(frames[i][1] - x0 - w * (x1 - x0), frames[i][2] - y0 - w * (y1 - y0))
            if error > worst:
                worst, index = error, i
        if index is not None:
            keep.add(index)
            stack += [(a, index), (index, b)]
    return [frames[i] for i in sorted(keep)]


def streets():
    nodes, signals = {}, []
    for row in table(ROOT / "data/belgrade/nodes.csv"):
        x, y = project(float(row["lat"]), float(row["lon"]))
        if inside(x, y, 100):
            nodes[row["id"]] = (round(x), round(y))
            if row["signal"] == "1":
                signals += [round(x), round(y)]
    major = {"primary", "secondary", "tertiary", "trunk", "motorway",
             "primary_link", "secondary_link", "trunk_link", "motorway_link"}
    links = [defaultdict(set), defaultdict(set), defaultdict(set)]
    count = 0
    for row in table(ROOT / "data/belgrade/roads.csv"):
        a, b = row["u"], row["v"]
        if a not in nodes or b not in nodes or a == b or row["highway"] == "track":
            continue
        # Classes: 0 local street, 1 main road, 2 closed to cars (pedestrian network)
        kind = 2 if not int(row["modes"]) & 1 else 1 if row["highway"] in major else 0
        count += b not in links[kind][a]
        links[kind][a].add(b)
        links[kind][b].add(a)
    layers = []
    for graph in links:
        lines = []
        for start in sorted(graph, key=lambda n: (len(graph[n]) == 2, n)):
            while graph[start]:
                line, node = [start], start
                while graph[node]:
                    following = graph[node].pop()
                    graph[following].discard(node)
                    line.append(following)
                    node = following
                    if len(graph[node]) != 1:
                        break
                flat = [nodes[line[0]]]
                for n in line[1:]:
                    if nodes[n] != flat[-1]:
                        flat.append(nodes[n])
                if len(flat) > 1:
                    # First point absolute, then differences
                    lines.append([*flat[0], *(c for p, q in zip(flat, flat[1:]) for c in (q[0] - p[0], q[1] - p[1]))])
        layers.append(lines)
    print(count, "street segments")
    attractions = [dict(name=r["name"], at=[round(c) for c in project(float(r["lat"]), float(r["lon"]))])
                   for r in table(ROOT / "data/belgrade/attractions_tourist.csv")]
    areas = OUT / "osm_areas.json"
    areas = json.loads(areas.read_text(encoding="utf-8")) if areas.exists() else {}
    save(OUT / "map.json", dict(bounds=BOUNDS, local=layers[0], major=layers[1], walk=layers[2], signals=signals,
                                segments=count, attractions=attractions, water=areas.get("water", []),
                                park=areas.get("park", [])))


def tourists(folder):
    """Tourist tracks with recorded states, plus the walked street geometry between stops."""
    path, = folder.glob("trace_*.csv")
    tracks, legs, first = {}, [[]], None
    for row in table(path):
        agent, stop = int(row["id"]), int(row["stop"])
        first = agent if first is None else first
        sample = [round(float(row["time"]), 1), round(float(row["x"]), 1), round(float(row["y"]), 1),
                  STATES[row["state"]], stop]
        frames = tracks.setdefault(agent, [])
        if frames and frames[-1][0] == sample[0]:
            frames[-1] = sample
        elif not frames or frames[-1][3:] != sample[3:] or sample[0] - frames[-1][0] >= 2 or row["state"] == "finished":
            frames.append(sample)
        if agent == first:
            while len(legs) <= stop:
                legs.append([])
            for p in ([row["from_x"], row["from_y"]], [row["to_x"], row["to_y"]]):
                p = [round(float(v)) for v in p]
                if not legs[stop] or legs[stop][-1] != p:
                    legs[stop].append(p)
    result = {}
    for agent, frames in tracks.items():
        parts, start = [], 0
        for i in range(1, len(frames) + 1):
            if i == len(frames) or frames[i][3:] != frames[start][3:]:
                chunk = thin(frames[start:i])
                parts.append([frames[start][3], frames[start][4],
                              [[f[0], round(f[1]), round(f[2])] for f in chunk]])
                start = i
        result[agent] = parts
    legs = [leg for leg in legs if len(leg) > 1]
    return result, legs


def queues(folder):
    """Recorded waiting time (person-seconds) per junction and 10-minute interval."""
    nodes = {}
    waits = defaultdict(lambda: defaultdict(float))
    for row in table(folder / "congestion_snapshots.csv"):
        total = float(row["car_wait_s"]) + float(row["bicycle_wait_s"]) + float(row["pedestrian_wait_s"])
        if total > 0:
            waits[row["to"]][int(max(0, float(row["time_s"]) - 1) // CELL_S)] += total
    for row in table(ROOT / "data/belgrade/nodes.csv"):
        if row["id"] in waits:
            nodes[row["id"]] = project(float(row["lat"]), float(row["lon"]))
    everything = sum(sum(w.values()) for w in waits.values())
    result = [[round(nodes[n][0]), round(nodes[n][1]), [[k, round(v)] for k, v in sorted(w.items())]]
              for n, w in waits.items() if inside(*nodes[n]) and max(w.values()) >= 20]
    return result, round(everything)


def replay(name):
    folder = ROOT / f"results/outputs/dashboard_{name}"
    summary = json.loads((folder / "run_summary.json").read_text(encoding="utf-8"))
    metrics = list(table(folder / "tourist_metrics.csv"))
    if any(r["completed"] != "1" for r in metrics):
        raise ValueError(f"{name}: unfinished tour, increase duration_seconds")
    end = max(float(r["completion_s"]) for r in metrics)
    tracks, legs = tourists(folder)
    order = next(line.split("[")[1].split("]")[0].split(", ") for line in
                 (ROOT / f"configs/dashboard/dashboard_{name}.yaml").read_text(encoding="utf-8").splitlines()
                 if line.strip().startswith("attractions: ["))
    data = dict(name=name, title=RUNS[name], seed=summary["seed"], demand=1,
                order=["Republic Square", *order, "Slavija"], end=math.ceil(end / 60) * 60, legs=legs,
                tourists=[dict(id=k, parts=v) for k, v in tracks.items()],
                trips=[dict(id=int(r["agent_id"]), depart=float(r["departure_s"]), arrive=float(r["completion_s"]),
                            travel=float(r["travel_s"]), wait=float(r["waiting_s"]), visit=float(r["visit_s"]),
                            distance=float(r["distance_total_m"])) for r in metrics])
    if name in ("low", "normal", "high"):
        data["demand"] = {"low": 0.65, "normal": 1, "high": 1.6}[name]
        frames, series = defaultdict(list), []
        moment, tally = None, None
        kinds = {}
        for row in table(folder / "trajectories.csv"):
            t = float(row["time"])
            if t > data["end"]:
                break
            if t != moment:
                if t % 30 == 0:
                    tally = [int(t), *[0] * 8, 0]  # active, finished per kind, then standing
                    series.append(tally)
                else:
                    tally = None
                moment = t
            kind = KINDS.index(row["type"])
            active, done = row["active"] == "1", row["finished"] == "1"
            if tally:
                tally[1 + kind] += active
                tally[5 + kind] += done
                tally[9] += active and float(row["speed"]) < 0.15
            if active and kind:
                kinds[row["id"]] = kind
                frames[row["id"]].append((t, float(row["x"]), float(row["y"])))
        agents = []
        for agent, samples in frames.items():
            kept = thin(samples)
            if any(inside(x, y) for _, x, y in kept):
                flat = [kinds[agent]]
                last = (0, 0, 0)
                for s in kept:
                    s = tuple(round(v) for v in s)
                    flat += [s[0] - last[0], s[1] - last[1], s[2] - last[2]]
                    last = s
                agents.append(flat)
        data.update(agents=agents, series=series, cell=CELL_S)
        data["queues"], data["queue_total"] = queues(folder)
        recorded = summary["delays_agent_s"]["total_wait"]
        if abs(recorded - data["queue_total"]) > 0.02 * recorded:
            raise ValueError(f"{name}: waiting time disagrees with run_summary.json")
        data["wait"] = summary["delays_agent_s"]
        data["safety"] = summary["safety"]
    save(OUT / f"replay_{name}.json", data)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    streets()
    for run in RUNS:
        replay(run)
