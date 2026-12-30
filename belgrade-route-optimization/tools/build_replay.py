"""Build a standalone browser replay from the C++ tourist trace."""
import argparse
import csv
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATES = {"walking": 0, "red": 1, "visit": 2, "waiting": 3, "finished": 4}


def table(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        yield from csv.DictReader(source)


def streets(bounds):
    x0, y0, x1, y1 = bounds
    nodes = {}
    for row in table(ROOT / "data/belgrade/nodes.csv"):
        x = (float(row["lon"]) - 20.455) * math.pi / 180 * 6371000 * math.cos(math.radians(44.815))
        y = (float(row["lat"]) - 44.815) * math.pi / 180 * 6371000
        if x0 - 120 < x < x1 + 120 and y0 - 120 < y < y1 + 120:
            nodes[row["id"]] = (round(x, 1), round(y, 1))
    major = {"primary", "secondary", "tertiary", "trunk", "primary_link", "secondary_link"}
    roads = [[], []]
    for row in table(ROOT / "data/belgrade/roads.csv"):
        a, b = nodes.get(row["u"]), nodes.get(row["v"])
        if a and b:
            roads[int(row["highway"] in major)].extend((*a, *b))
    return roads


def trace(path, summary, stop_count):
    tracks = {}
    geometry = {}
    stops = {}
    for row in table(path):
        agent = int(row["id"])
        t = float(row["time"])
        state = STATES[row["state"]]
        edge = int(row["edge"])
        if edge not in geometry:
            geometry[edge] = [round(float(row[k]), 2) for k in ("from_x", "from_y", "to_x", "to_y")]
        if state == 2:
            stops.setdefault(int(row["stop"]), geometry[edge][2:])
        if agent not in tracks:
            tracks[agent] = {"id": agent, "depart": float(row["departure"]), "frames": []}
        frames = tracks[agent]["frames"]
        sample = [t, round(float(row["x"]), 2), round(float(row["y"]), 2), state, edge,
                  round(float(row["density"]), 3), float(row["wait"]), float(row["visit"]),
                  int(row["stop"]), round(float(row["speed"]), 2)]
        if frames and frames[-1][0] == t:
            frames[-1] = sample
        elif not frames or state != frames[-1][3] or edge != frames[-1][4] or t - frames[-1][0] >= 1:
            frames.append(sample)
    if len(stops) != stop_count - 2:
        raise ValueError(f"Incomplete itinerary in {path}")
    for agent, track in tracks.items():
        end = track["frames"][-1]
        record = summary[agent]
        if (end[3] != 4 or abs(end[0] - track["depart"] - float(record["elapsed_s"])) > 0.01
                or abs(end[7] - float(record["visit_s"])) > 0.01):
            raise ValueError(f"Trace disagrees with recorded trip for {agent}")
        track["travel"] = float(record["travel_s"])
        track["elapsed"] = float(record["elapsed_s"])
    if set(tracks) != set(summary):
        raise ValueError("Missing tourist")
    first = next(iter(tracks.values()))["frames"]
    points = [geometry[first[0][4]][:2], *[stops[i] for i in sorted(stops)], geometry[first[-1][4]][2:]]
    return list(tracks.values()), geometry, points


def build(folder, target, deadline, names):
    summaries = list(table(folder / "tourist_metrics.csv"))
    if any(row["completed"] != "1" for row in summaries):
        raise ValueError("The replay requires completed walking tours. Increase the simulation duration.")
    for row in summaries:
        row["elapsed_s"] = float(row["completion_s"]) - float(row["departure_s"])
    if not names:
        raise ValueError("Provide the stop names in order using --stops")
    labels = {"Republic Square": "Trg republike", "Nikola Tesla Museum": "Muzej Nikole Tesle"}
    names = [labels.get(name, name) for name in names]
    data = {"names": names, "deadline": deadline, "scenarios": [], "edges": {}}
    paths = list(folder.glob("trace_*.csv"))
    if len(paths) != 1:
        raise ValueError("Use a folder with one simulation trace and the corresponding tourist_metrics.csv")
    for path in paths:
        seed = int(path.stem.split("_")[-1])
        summary = {int(row["agent_id"]): row for row in summaries}
        tracks, edges, stops = trace(path, summary, len(names))
        data["scenarios"].append({"seed": seed, "tracks": tracks, "stops": stops})
        data["edges"].update(edges)
    if not data["scenarios"]:
        raise ValueError("No traces found")
    points = list(data["edges"].values())
    xs = [p[i] for p in points for i in (0, 2)]
    ys = [p[i] for p in points for i in (1, 3)]
    data["bounds"] = [min(xs)-350, min(ys)-260, max(xs)+350, max(ys)+260]
    data["roads"] = streets(data["bounds"])
    template = (ROOT / "src/replay/viewer.html").read_text(encoding="utf-8-sig")
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(template.replace("/*DATA*/", payload), encoding="utf-8")
    print(f"{len(data['scenarios'])} scenarios, {len(data['edges'])} route edges, {target}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--deadline", type=float, default=3000)
    parser.add_argument("--stops", nargs="+", required=True)
    args = parser.parse_args()
    build(args.folder, args.target, args.deadline, args.stops)
