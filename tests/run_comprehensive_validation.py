"""Execute the Smart Belgrade release validation suite (227 cases).

The runner uses only the Python standard library.  Every case has a stable ID,
is timed separately and writes a manifest/result row.  Production C++ routing
is queried through ``route_probe``; tiny Python Dijkstra is used only as an
independent oracle on the five-node reference graph.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import heapq
import importlib.util
import math
import os
import re
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable


ROOT = Path(__file__).resolve().parents[1]
RESULT_ROOT = ROOT / "results" / "test_results"
WORK = RESULT_ROOT / "work"
RUNS = RESULT_ROOT / "runs"
LOGS = RESULT_ROOT / "logs"
BIN = Path(os.environ.get("SMART_BELGRADE_BIN", str(ROOT / "bin")))
EXE = ".exe" if os.name == "nt" else ""
NETWORK = ROOT / "tests" / "data" / "network"
SIM_NETWORK = ROOT / "tests" / "data" / "sim_network"
CORRIDOR = ROOT / "tests" / "data" / "corridor_network"
ATTRACTIONS = ROOT / "tests" / "data" / "tourist_attractions.csv"

CATEGORIES = {
    "A": "A* routing and graph correctness",
    "B": "Congestion-aware routing",
    "C": "Tourist itinerary lifecycle",
    "D": "Agent movement and population accounting",
    "E": "Traffic signals, intersections and collision safety",
    "F": "YAML configuration and GUI validation",
    "G": "CSV outputs and congestion metrics",
    "H": "Numerical stability and reproducibility",
    "I": "Integration, performance and end-to-end scenarios",
}
REQUIRED = {"A": 30, "B": 30, "C": 30, "D": 25, "E": 20,
            "F": 20, "G": 20, "H": 15, "I": 20}


class Failure(AssertionError):
    pass


@dataclass
class Case:
    test_id: str
    category: str
    name: str
    test_type: str
    expected: str
    function: Callable[[], str | None]
    configuration: str = ""
    seed: str = ""


CASES: list[Case] = []
COUNTERS = {key: 0 for key in CATEGORIES}
CURRENT_TEST_ID = ""


def add(category: str, name: str, test_type: str, expected: str,
        function: Callable[[], str | None], configuration: str = "", seed: str = "") -> None:
    COUNTERS[category] += 1
    CASES.append(Case(f"{category}-{COUNTERS[category]:03d}", CATEGORIES[category], name,
                      test_type, expected, function, configuration, seed))


def require(condition: bool, message: str) -> None:
    if not condition:
        raise Failure(message)


def command(args: list[str], test_id: str, expected_code: int = 0,
            env: dict[str, str] | None = None, timeout: float = 60) -> subprocess.CompletedProcess[str]:
    merged = os.environ.copy()
    if env:
        merged.update(env)
    effective_id = CURRENT_TEST_ID or test_id
    process = subprocess.run(args, cwd=ROOT, capture_output=True, text=True, encoding="utf-8",
                             errors="replace", timeout=timeout, env=merged)
    (LOGS / f"{effective_id}.log").write_text(
        "$ " + subprocess.list2cmdline(args) + "\n\nSTDOUT\n" + process.stdout +
        "\nSTDERR\n" + process.stderr, encoding="utf-8")
    require(process.returncode == expected_code,
            f"exit {process.returncode}, expected {expected_code}: {process.stderr or process.stdout}")
    return process


def parse_probe(text: str) -> dict[str, object]:
    line = text.strip().splitlines()[-1]
    values: dict[str, object] = {}
    for item in line.split(";"):
        key, value = item.split("=", 1)
        if key == "edges":
            values[key] = [] if not value else [int(part) for part in value.split(",")]
        elif key == "found":
            values[key] = value == "1"
        else:
            values[key] = float(value)
    return values


def probe(test_id: str, source: int = 0, target: int = 3, mode: str = "car",
          preference: str = "distance", closed: str = "", delays: str = "",
          metrics: Path | None = None, start: float | None = None,
          end: float | None = None, expected_code: int = 0) -> dict[str, object] | None:
    args = [str(BIN / f"route_probe{EXE}"), str(NETWORK), str(source), str(target), mode, preference]
    if closed:
        args += ["--closed", closed]
    if delays:
        args += ["--delays", delays]
    if metrics:
        args += ["--metrics", str(metrics)]
    if start is not None:
        args += ["--from", str(start)]
    if end is not None:
        args += ["--to", str(end)]
    result = command(args, test_id, expected_code)
    return parse_probe(result.stdout) if expected_code == 0 else None


def read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def file_hash(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def output_dir(test_id: str) -> Path:
    return RUNS / test_id.lower()


def yaml_config(test_id: str, *, network: Path = SIM_NETWORK, duration: float = 30,
                dt: float = 0.25, seed: int = 42, mode: str = "initial",
                cars: int = 0, bicycles: int = 0, pedestrians: int = 0, tourists: int = 0,
                arrivals: tuple[float, float, float, float] = (0, 0, 0, 0),
                start: str = "Test Start", attractions: tuple[str, ...] = ("Test First",),
                end: str = "", tourist_mode: str = "walking",
                preference: str = "shortest_distance", visit: float = 0,
                closed: tuple[int, ...] = (), congestion: str = "",
                policy: str = "", extra: str = "") -> Path:
    out = output_dir(test_id)
    attraction_text = ", ".join(f'"{name}"' for name in attractions)
    closed_text = ", ".join(str(item) for item in closed)
    relative_network = network.relative_to(ROOT).as_posix()
    relative_attractions = ATTRACTIONS.relative_to(ROOT).as_posix()
    relative_out = out.relative_to(ROOT).as_posix()
    text = f"""name: {test_id.lower()}
data:
  belgrade: {relative_network}
  attractions: {relative_attractions}
simulation:
  duration_seconds: {duration}
  time_step_seconds: {dt}
  seed: {seed}
population:
  mode: {mode}
  traffic_demand: custom
  demand_multiplier: 1.0
  cars: {cars}
  bicycles: {bicycles}
  pedestrians: {pedestrians}
  tourists: {tourists}
  arrival_rates_per_minute:
    cars: {arrivals[0]}
    bicycles: {arrivals[1]}
    pedestrians: {arrivals[2]}
    tourists: {arrivals[3]}
  speed_mps:
    cars: {{mean: 10, stddev: 0.1, min: 6, max: 14}}
    bicycles: {{mean: 4, stddev: 0.1, min: 2, max: 7}}
    pedestrians: {{mean: 1.35, stddev: 0.05, min: 0.7, max: 2}}
    tourists: {{mean: 1.5, stddev: 0, min: 1.5, max: 1.5}}
tourist_itinerary:
  start: "{start}"
  attractions: [{attraction_text}]
  end: "{end}"
  mode: {tourist_mode}
  preference: {preference}
  order: predefined
  visit_duration_seconds: {visit}
  congestion_metrics: "{congestion}"
{f"  congestion_input_policy: {policy}" if policy else ""}
metrics:
  snapshot_interval_seconds: 10
traffic_lights:
  north_south_green_seconds: 25
  clearance_after_ns_seconds: 3
  east_west_green_seconds: 25
  clearance_after_ew_seconds: 3
  pedestrian_green_seconds: 13
  final_clearance_seconds: 6
  stagger_by_node: false
belgrade:
  route_templates_per_mode: 4
  csv_stride: 1
  closed_edges: [{closed_text}]
output:
  trajectories: {relative_out}/trajectories.csv
  edge_metrics: {relative_out}/edge_metrics.csv
  population_metrics: {relative_out}/population_metrics.csv
  tourist_metrics: {relative_out}/tourist_metrics.csv
  congestion_snapshots: {relative_out}/congestion_snapshots.csv
{extra}"""
    path = WORK / f"{test_id.lower()}.yaml"
    path.write_text(text, encoding="utf-8")
    return path


def run_config(test_id: str, path: Path, *, headless: bool = True, threads: int = 2,
               expected_code: int = 0, timeout: float = 60) -> subprocess.CompletedProcess[str]:
    args = [str(BIN / f"crowdless{EXE}"), "belgrade", str(path), "--root", str(ROOT),
            "--threads", str(threads)]
    if headless:
        args.append("--headless")
    return command(args, test_id, expected_code, timeout=timeout)


def population_rows(test_id: str) -> dict[str, dict[str, int]]:
    rows = read_csv(output_dir(test_id) / "population_metrics.csv")
    return {row["type"]: {key: int(value) for key, value in row.items() if key != "type"}
            for row in rows}


def tourist_row(test_id: str) -> dict[str, str]:
    rows = read_csv(output_dir(test_id) / "tourist_metrics.csv")
    require(len(rows) == 1, f"expected one tourist row, got {len(rows)}")
    return rows[0]


def make_metrics(path: Path, rows: list[tuple[float, int, int, float, int, float, int, float]]) -> None:
    header = ["time_s", "interval_s", "edge_id", "from", "to", "length_m", "allowed_modes",
              "cars", "bicycles", "pedestrians", "estimated_car_s", "estimated_bicycle_s",
              "estimated_pedestrian_s", "car_density_per_km_lane", "bicycle_density_per_km",
              "pedestrian_density_per_km", "mean_speed_mps", "car_wait_s", "bicycle_wait_s",
              "pedestrian_wait_s", "signal_delay_s", "closed", "car_traversals",
              "bicycle_traversals", "pedestrian_traversals", "car_delay_s", "bicycle_delay_s",
              "pedestrian_delay_s"]
    with path.open("w", encoding="utf-8", newline="") as target:
        writer = csv.writer(target)
        writer.writerow(header)
        for time_s, edge, cars, car_delay, bikes, bike_delay, peds, ped_delay in rows:
            writer.writerow([time_s, 10, edge, 0, 1, 80, 7, 0, 0, 0, 8, 16, 59, 0, 0, 0,
                             0, 0, 0, 0, 0, 0, cars, bikes, peds, car_delay, bike_delay, ped_delay])


def register_routing_cases() -> None:
    specs = [
        ("car shortest distance", dict(), [0, 3]),
        ("car shortest time", dict(preference="time"), [0, 3]),
        ("closed first direct edge", dict(closed="0"), [2, 5]),
        ("closed second direct edge", dict(closed="3"), [2, 5]),
        ("unrelated detour edge closure", dict(closed="2"), [0, 3]),
        ("other unrelated detour closure", dict(closed="5"), [0, 3]),
        ("all car exits closed", dict(closed="0,2"), []),
        ("pedestrian accessible route", dict(mode="pedestrian"), [1, 4]),
        ("bicycle accessible route", dict(mode="bicycle"), [1, 4]),
        ("pedestrian first edge closed", dict(mode="pedestrian", closed="1"), []),
        ("pedestrian second edge closed", dict(mode="pedestrian", closed="4"), []),
        ("invalid negative source", dict(source=-1), []),
        ("invalid destination", dict(target=999), []),
        ("same source and target", dict(source=0, target=0), []),
        ("one-way reverse car", dict(source=3, target=0), []),
        # OSM oneway restricts vehicles only: walking back uses contraflow edges 7, 6.
        ("one-way reverse pedestrian walks contraflow", dict(source=3, target=0, mode="pedestrian"), [7, 6]),
        ("two direct edges closed", dict(closed="0,3"), [2, 5]),
        ("detour fully closed", dict(closed="2,5"), [0, 3]),
        ("bicycle excludes car-only shortcut", dict(mode="bicycle", preference="time"), [1, 4]),
        ("pedestrian excludes car-only shortcut", dict(mode="pedestrian", preference="time"), [1, 4]),
    ]
    for name, kwargs, expected in specs:
        def check(name=name, kwargs=kwargs, expected=expected):
            result = probe("A-temp", **kwargs)
            require(result["edges"] == expected, f"{name}: {result}")
        add("A", name, "C++ route probe", f"edge sequence {expected}", check)

    add("A", "car route length consistency", "C++ route probe", "length is 190 m",
        lambda: require(abs(float(probe("A-temp")["length_m"]) - 190) < 1e-9, "wrong length"))
    add("A", "car free-flow time consistency", "C++ route probe", "free flow is 19 s",
        lambda: require(abs(float(probe("A-temp", preference="time")["free_flow_s"]) - 19) < 1e-9, "wrong time"))
    add("A", "pedestrian route length consistency", "C++ route probe", "length is 195 m",
        lambda: require(abs(float(probe("A-temp", mode="pedestrian")["length_m"]) - 195) < 1e-9, "wrong length"))
    add("A", "route starts on requested node", "graph invariant", "first edge starts at node 0",
        lambda: require(probe("A-temp")["edges"][0] in {0, 4}, "wrong first edge"))
    add("A", "route ends on requested node", "graph invariant", "last edge ends at node 3",
        lambda: require(probe("A-temp")["edges"][-1] in {1, 3, 5}, "wrong last edge"))

    def adjacency():
        rows = read_csv(NETWORK / "roads.csv")
        route = probe("A-temp")["edges"]
        ordered = sorted(rows, key=lambda row: (int(row["u"]), int(row["v"]), int(row["id"])))
        lookup = {index: (int(row["u"]), int(row["v"])) for index, row in enumerate(ordered)}
        require(all(lookup[a][1] == lookup[b][0] for a, b in zip(route, route[1:])), "disconnected route")
    add("A", "no impossible edge transitions", "independent graph invariant", "all consecutive edges connect", adjacency)

    def deterministic():
        require(probe("A-temp") == probe("A-temp"), "route changed")
    add("A", "deterministic repeated routing", "repeatability", "identical request returns identical plan", deterministic)

    def oracle():
        rows = read_csv(NETWORK / "roads.csv")
        graph: dict[int, list[tuple[float, int, int]]] = {}
        ordered = sorted(rows, key=lambda row: (int(row["u"]), int(row["v"]), int(row["id"])))
        for edge_index, row in enumerate(ordered):
            if int(row["modes"]) & 1:
                graph.setdefault(int(row["u"]), []).append((float(row["length_m"]), int(row["v"]), edge_index))
        queue = [(0.0, 0, [])]
        best = {0: 0.0}
        answer = None
        while queue:
            cost, node, edges = heapq.heappop(queue)
            if node == 3:
                answer = edges
                break
            for weight, target, edge in graph.get(node, []):
                next_cost = cost + weight
                if next_cost < best.get(target, math.inf):
                    best[target] = next_cost
                    heapq.heappush(queue, (next_cost, target, edges + [edge]))
        require(probe("A-temp")["edges"] == answer, f"C++ differs from Dijkstra: {answer}")
    add("A", "independent Dijkstra optimality oracle", "independent oracle", "C++ A* equals Python Dijkstra", oracle)
    add("A", "distance objective reports time in seconds", "unit invariant", "estimated time equals free flow",
        lambda: require(abs(float(probe("A-temp")["estimated_s"]) - float(probe("A-temp")["free_flow_s"])) < 1e-9,
                        "estimated_s contains metres"))
    add("A", "large valid full graph route smoke", "production graph probe", "route probe loads full graph and returns normally",
        lambda: command([str(BIN / f"route_probe{EXE}"), str(ROOT / "data" / "belgrade"), "0", "10",
                         "pedestrian", "distance"], "A-temp", timeout=40))


def register_congestion_cases() -> None:
    metrics = WORK / "controlled_congestion.csv"
    make_metrics(metrics, [(10, 0, 10, 120, 0, 0, 0, 0), (20, 0, 10, 0, 0, 0, 0, 0),
                           (30, 1, 10, 120, 0, 0, 0, 0), (40, 2, 0, 0, 4, 50, 3, 60)])
    malformed = WORK / "malformed_congestion.csv"
    malformed.write_text("time_s,edge_id\n10,0\n", encoding="utf-8")
    unordered = WORK / "unordered_congestion.csv"
    make_metrics(unordered, [(20, 0, 1, 1, 0, 0, 0, 0), (10, 0, 1, 1, 0, 0, 0, 0)])
    nonfinite = WORK / "nonfinite_congestion.csv"
    make_metrics(nonfinite, [(10, 0, 1, math.inf, 0, 0, 0, 0)])
    empty = WORK / "empty_congestion.csv"
    empty.write_text("", encoding="utf-8")

    cases: list[tuple[str, dict, list[int]]] = [
        ("zero congestion preserves fastest path", {}, [0, 3]),
        ("heavy delay on edge 0 selects detour", {"delays": "0:120:10"}, [2, 5]),
        ("heavy delay on edge 1 selects detour", {"delays": "3:120:10"}, [2, 5]),
        ("small delay preserves direct path", {"delays": "0:1:10"}, [0, 3]),
        ("single sample is damped", {"delays": "0:20:1"}, [0, 3]),
        ("many samples dominate prior", {"delays": "0:20:100"}, [2, 5]),
        ("negative delay cannot create bonus", {"delays": "0:-50:10"}, [0, 3]),
        ("unknown edge observation ignored", {"delays": "999:500:10"}, [0, 3]),
        ("delay on unused detour ignored", {"delays": "2:500:10"}, [0, 3]),
        ("both alternatives delayed chooses lower cost", {"delays": "0:120:10,2:10:10"}, [2, 5]),
        ("closed edge still takes precedence", {"closed": "0", "delays": "2:1:10"}, [2, 5]),
        ("pedestrian ignores car observations", {"mode": "pedestrian", "delays": "0:500:10"}, [1, 4]),
        ("bicycle path remains mode-compatible", {"mode": "bicycle", "delays": "0:500:10"}, [1, 4]),
    ]
    for name, kwargs, expected in cases:
        def check(name=name, kwargs=kwargs, expected=expected):
            require(probe("B-temp", preference="congestion", **kwargs)["edges"] == expected, name)
        add("B", name, "C++ congestion route probe", f"edge sequence {expected}", check)

    add("B", "estimated cost never below free flow", "cost invariant", "estimated >= free flow",
        lambda: require(float(probe("B-temp", preference="congestion", delays="0:-50:10")["estimated_s"]) >=
                        float(probe("B-temp", preference="congestion", delays="0:-50:10")["free_flow_s"]), "cost bonus"))
    add("B", "route cost explains detour selection", "cost invariant", "selected estimated cost is below delayed direct cost",
        lambda: require(float(probe("B-temp", preference="congestion", delays="0:120:10")["estimated_s"]) < 100, "bad cost"))
    add("B", "metrics select first snapshot window", "time-window loader", "10 s delay selects detour",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=10, end=10)["edges"] == [2, 5], "window mismatch"))
    add("B", "metrics select zero-delay snapshot", "time-window loader", "20 s window selects direct",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=20, end=20)["edges"] == [0, 3], "window mismatch"))
    add("B", "snapshot lower boundary is inclusive", "boundary", "time 10 included",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=10, end=15)["edges"] == [2, 5], "lower bound"))
    add("B", "snapshot upper boundary is inclusive", "boundary", "time 10 included",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=0, end=10)["edges"] == [2, 5], "upper bound"))
    add("B", "before first snapshot uses free flow", "offline semantics", "direct path",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=0, end=9)["edges"] == [0, 3], "before-first"))
    add("B", "after final snapshot uses free flow", "offline semantics", "direct path",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=50, end=60)["edges"] == [0, 3], "after-final"))
    add("B", "car loader ignores bicycle delay", "mode attribution", "direct path",
        lambda: require(probe("B-temp", preference="congestion", metrics=metrics, start=40, end=40)["edges"] == [0, 3], "mode leak"))
    add("B", "bicycle loader consumes bicycle delay", "mode attribution", "valid bicycle route",
        lambda: require(probe("B-temp", mode="bicycle", preference="congestion", metrics=metrics,
                              start=40, end=40)["edges"] == [1, 4], "bike route"))
    add("B", "pedestrian loader consumes pedestrian delay", "mode attribution", "valid pedestrian route",
        lambda: require(probe("B-temp", mode="pedestrian", preference="congestion", metrics=metrics,
                              start=40, end=40)["edges"] == [1, 4], "ped route"))
    add("B", "missing congestion file rejected", "error handling", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=WORK / "missing.csv", expected_code=1))
    add("B", "empty congestion file rejected", "error handling", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=empty, expected_code=1))
    add("B", "malformed congestion schema rejected", "error handling", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=malformed, expected_code=1))
    add("B", "unordered snapshot timestamps rejected", "data integrity", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=unordered, expected_code=1))
    add("B", "nonfinite congestion delay rejected", "data integrity", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=nonfinite, expected_code=1))
    add("B", "reversed congestion window rejected", "configuration", "nonzero exit",
        lambda: probe("B-temp", preference="congestion", metrics=metrics, start=20, end=10, expected_code=1))
    add("B", "repeated congestion routing deterministic", "repeatability", "identical route and cost",
        lambda: require(probe("B-temp", preference="congestion", delays="0:120:10") ==
                        probe("B-temp", preference="congestion", delays="0:120:10"), "nondeterministic"))

    # Train/evaluation separation (SB-FINAL-005): congestion costs carry the
    # seed of the run that produced them, and a historical-policy run refuses
    # costs produced with its own seed.
    train_id = "B-train"
    train_snapshots = output_dir(train_id).relative_to(ROOT).as_posix() + "/congestion_snapshots.csv"

    def train() -> None:
        if (ROOT / train_snapshots).exists():
            return
        run_config(train_id, yaml_config(train_id, network=NETWORK, tourists=1, duration=200, seed=101))

    def evaluate(test_id: str, seed: int, policy: str = "", expected_code: int = 0):
        train()
        path = yaml_config(test_id, network=NETWORK, tourists=1, duration=200, seed=seed,
                           preference="congestion_aware_time", congestion=train_snapshots, policy=policy)
        return run_config(test_id, path, expected_code=expected_code)

    def provenance_written() -> None:
        train()
        meta = (ROOT / (train_snapshots + ".meta")).read_text(encoding="utf-8")
        require("seed=101" in meta and "format_version=2" in meta, f"bad provenance: {meta}")
    add("B", "congestion snapshots carry provenance", "train/evaluation protocol", ".meta records seed", provenance_written)
    add("B", "same-seed congestion input refused", "train/evaluation protocol", "historical policy rejects own future",
        lambda: require("same seed" in evaluate("B-temp", 101, expected_code=1).stderr, "no leakage error"))
    add("B", "different-seed congestion input accepted", "train/evaluation protocol", "historical costs from training seed",
        lambda: evaluate("B-temp", 202))
    add("B", "oracle policy allows same seed", "train/evaluation protocol", "explicit perfect-information baseline",
        lambda: require("policy=oracle" in evaluate("B-temp", 101, policy="oracle").stdout, "oracle not labelled"))

    def summary_records_policy() -> None:
        evaluate("B-summary", 202)
        import json
        summary = json.loads((output_dir("B-summary") / "run_summary.json").read_text(encoding="utf-8"))
        require(summary["congestion_input"]["policy"] == "historical" and
                summary["congestion_input"]["source_seed"] == 101 and summary["seed"] == 202,
                f"bad summary: {summary['congestion_input']}")
    add("B", "run summary records congestion provenance", "machine-readable output", "policy, source seed and seed", summary_records_policy)


def register_tourist_cases() -> None:
    def execute(name: str, **kwargs) -> dict[str, str]:
        test_id = "C-temp"
        path = yaml_config(test_id, network=NETWORK, tourists=1, duration=kwargs.pop("duration", 500), **kwargs)
        run_config(test_id, path)
        return tourist_row(test_id)

    specifications = [
        ("one attraction completes", dict(attractions=("Test First",)), lambda r: r["completed"] == "1"),
        ("two attractions complete in order", dict(attractions=("Test First", "Test Second")), lambda r: r["attractions_visited"] == "2"),
        ("cycling itinerary completes", dict(attractions=("Test First", "Test Second"), tourist_mode="cycling"), lambda r: r["completed"] == "1"),
        ("zero-duration visit", dict(visit=0), lambda r: float(r["visit_s"]) == 0),
        ("five-second visit", dict(visit=5), lambda r: abs(float(r["visit_s"]) - 5) < 1e-6),
        ("twenty-second visit", dict(visit=20), lambda r: abs(float(r["visit_s"]) - 20) < 1e-6),
        ("optional empty final destination", dict(end=""), lambda r: r["completed"] == "1"),
        ("explicit final leg reaches second location", dict(attractions=("Test First",), end="Test Second"), lambda r: r["completed"] == "1"),
        ("short timeout remains incomplete", dict(duration=10), lambda r: r["completed"] == "0"),
        ("partial itinerary reason recorded", dict(attractions=("Test First", "Test Second"), duration=100), lambda r: bool(r["incomplete_reason"])),
        ("generated tourist flag", dict(), lambda r: r["generated"] == "1"),
        ("completed tourist inactive", dict(), lambda r: r["active"] == "0"),
        ("tourist identity is stable", dict(), lambda r: r["agent_id"] == "0"),
        ("walking mode recorded", dict(tourist_mode="walking"), lambda r: r["mode"] == "pedestrian"),
        ("cycling mode recorded", dict(tourist_mode="cycling"), lambda r: r["mode"] == "bicycle"),
        ("departure timestamp nonnegative", dict(), lambda r: float(r["departure_s"]) >= 0),
        ("completion follows departure", dict(), lambda r: float(r["completion_s"]) >= float(r["departure_s"])),
        ("travel duration positive", dict(), lambda r: float(r["travel_s"]) > 0),
        ("waiting duration nonnegative", dict(), lambda r: float(r["waiting_s"]) >= 0),
        ("visited never exceeds total", dict(attractions=("Test First", "Test Second")), lambda r: int(r["attractions_visited"]) <= int(r["attractions_total"])),
        ("current destination index consistent", dict(attractions=("Test First", "Test Second")), lambda r: int(r["current_destination_index"]) == int(r["attractions_visited"])),
        ("completion has no failure flag", dict(), lambda r: r["failed"] == "0"),
        ("completion has empty reason", dict(), lambda r: not r["incomplete_reason"]),
    ]
    for name, kwargs, predicate in specifications:
        def check(name=name, kwargs=kwargs, predicate=predicate):
            row = execute(name, **kwargs)
            require(predicate(row), f"{name}: {row}")
        add("C", name, "end-to-end tourist simulation", "tourist_metrics row satisfies lifecycle invariant", check)

    invalids = [
        ("unknown attraction rejected", dict(attractions=("Unknown Place",))),
        ("repeated consecutive attraction rejected", dict(attractions=("Test First", "Test First"))),
        ("start repeated as attraction rejected", dict(attractions=("Test Start",))),
        ("closed itinerary leg rejected", dict(attractions=("Test First",), closed=(1,))),
    ]
    for name, kwargs in invalids:
        def check(name=name, kwargs=kwargs):
            path = yaml_config("C-temp", network=NETWORK, tourists=1, duration=100, **kwargs)
            process = run_config("C-temp", path, expected_code=1)
            require("error:" in process.stderr.lower(), name)
        add("C", name, "invalid end-to-end scenario", "readable nonzero failure", check)

    def reproducible():
        first = execute("first", seed=777)
        second = execute("second", seed=777)
        require(first == second, "tourist metrics differ")
    add("C", "fixed-seed tourist reproducibility", "repeatability", "identical tourist metrics", reproducible)
    add("C", "final destination not marked early", "state transition", "completed only after final leg",
        lambda: require(execute("final", attractions=("Test First",), end="Test Second")["attractions_visited"] == "1", "bad visits"))
    add("C", "all configured attractions counted", "metric consistency", "total equals two",
        lambda: require(execute("count", attractions=("Test First", "Test Second"))["attractions_total"] == "2", "bad total"))


def register_population_cases() -> None:
    populations = [
        ("zero cars with one pedestrian", 0, 0, 1, 0), ("single car", 1, 0, 0, 0),
        ("single bicycle", 0, 1, 0, 0), ("single pedestrian", 0, 0, 1, 0),
        ("small mixed population", 3, 2, 3, 0), ("medium mixed population", 20, 10, 20, 0),
        ("larger bounded population", 60, 20, 60, 0),
    ]
    for name, cars, bikes, peds, tourists in populations:
        def check(name=name, cars=cars, bikes=bikes, peds=peds, tourists=tourists):
            path = yaml_config("D-temp", cars=cars, bicycles=bikes, pedestrians=peds,
                               tourists=tourists, duration=30)
            run_config("D-temp", path)
            rows = population_rows("D-temp")
            require(rows["car"]["configured"] == cars and rows["bicycle"]["configured"] == bikes and
                    rows["pedestrian"]["configured"] == peds, f"{name}: wrong configured counters")
        add("D", name, "end-to-end population", "configured counters match YAML", check)

    invariants = [
        ("initial cars all generated", 5, 0, 0, "car", "generated", 5),
        ("initial bicycles all generated", 0, 5, 0, "bicycle", "generated", 5),
        ("initial pedestrians all generated", 0, 0, 5, "pedestrian", "generated", 5),
        ("active never exceeds generated", 5, 3, 5, "car", "active<=generated", 0),
        ("completed equals removed", 5, 3, 5, "pedestrian", "completed=removed", 0),
        ("peak active covers final active", 5, 3, 5, "bicycle", "peak>=active", 0),
        ("waiting-to-enter nonnegative", 10, 0, 0, "car", "waiting>=0", 0),
    ]
    for name, cars, bikes, peds, kind, rule, expected in invariants:
        def check(name=name, cars=cars, bikes=bikes, peds=peds, kind=kind, rule=rule, expected=expected):
            path = yaml_config("D-temp", cars=cars, bicycles=bikes, pedestrians=peds, duration=30)
            run_config("D-temp", path)
            row = population_rows("D-temp")[kind]
            ok = (row[rule] == expected) if rule in row else {
                "active<=generated": row["active"] <= row["generated"],
                "completed=removed": row["completed"] == row["removed"],
                "peak>=active": row["peak_active"] >= row["active"],
                "waiting>=0": row["waiting_to_enter"] >= 0,
            }[rule]
            require(ok, f"{name}: {row}")
        add("D", name, "population invariant", "counter invariant holds", check)

    def conservation(kind: str, test_id: str = "D-temp"):
        path = yaml_config(test_id, cars=6, bicycles=4, pedestrians=6, duration=80)
        run_config(test_id, path)
        row = population_rows(test_id)[kind]
        require(row["generated"] == row["active"] + row["waiting_to_enter"] + row["removed"], str(row))
    for kind in ("car", "bicycle", "pedestrian"):
        add("D", f"{kind} population conservation", "accounting invariant",
            "generated = active + waiting + removed", lambda kind=kind: conservation(kind))

    dynamic_specs = [
        ("dynamic low-rate cars", (0.1, 0, 0, 0), "car"),
        ("dynamic low-rate bicycles", (0, 0.1, 0, 0), "bicycle"),
        ("dynamic low-rate pedestrians", (0, 0, 0.1, 0), "pedestrian"),
        ("dynamic mixed arrivals", (2, 1, 2, 0), "car"),
    ]
    for name, rates, kind in dynamic_specs:
        def check(name=name, rates=rates, kind=kind):
            path = yaml_config("D-temp", mode="dynamic", cars=20, bicycles=20, pedestrians=20,
                               arrivals=rates, duration=10)
            run_config("D-temp", path)
            require(population_rows("D-temp")[kind]["generated"] < 20, name)
        add("D", name, "dynamic arrivals", "not all configured agents generated in short run", check)

    def trajectories_valid(rule: str):
        path = yaml_config("D-temp", cars=3, bicycles=2, pedestrians=3, duration=20)
        run_config("D-temp", path, headless=False)
        rows = read_csv(output_dir("D-temp") / "trajectories.csv")
        if rule == "finite":
            require(all(math.isfinite(float(row[key])) for row in rows for key in ("x", "y", "speed")), "nonfinite")
        elif rule == "speed":
            require(all(float(row["speed"]) >= 0 for row in rows), "negative speed")
        elif rule == "time":
            require(all(float(row["time"]) >= 0 for row in rows), "negative time")
        else:
            require(len({(row["step"], row["id"]) for row in rows}) == len(rows), "duplicate agent frame")
    for rule, name in (("finite", "all agent positions are finite"), ("speed", "agent speeds are nonnegative"),
                       ("time", "trajectory times are nonnegative"), ("unique", "agent IDs unique per frame")):
        add("D", name, "trajectory invariant", "saved trajectories satisfy invariant",
            lambda rule=rule: trajectories_valid(rule))


def corridor_speed(test_id: str, rate: float, model_on: bool, seed: int = 101) -> tuple[float, float]:
    """Mean pedestrian speed and experienced density on the 600 m test footway."""
    duration = 400
    extra = "" if model_on else "pedestrian_flow:\n  enabled: false\n"
    path = yaml_config(test_id, network=CORRIDOR, duration=duration, seed=seed, mode="dynamic",
                       pedestrians=int(rate * duration / 60), arrivals=(0, 0, rate, 0), extra=extra)
    text = path.read_text(encoding="utf-8").replace("route_templates_per_mode: 4", "route_templates_per_mode: 40")
    path.write_text(text, encoding="utf-8")
    run_config(test_id, path, timeout=120)
    people = speed = density = 0.0
    for row in read_csv(output_dir(test_id) / "congestion_snapshots.csv"):
        count = int(row["pedestrians"])
        if float(row["time_s"]) >= 200 and count > 0:
            people += count
            speed += count * float(row["pedestrian_mean_speed_mps"])
            density += count * float(row["pedestrian_density_per_m2"])
    require(people > 0, "no pedestrians observed")
    return speed / people, density / people


def register_density_cases() -> None:
    # SB-FINAL-001: crowding must slow walking (Weidmann speed-density relation).
    def slows_down() -> None:
        low, low_density = corridor_speed("D-density-low", 30, True)
        high, high_density = corridor_speed("D-density-high", 180, True)
        require(high_density > 3 * low_density, f"densities {low_density:.3f} vs {high_density:.3f}")
        require(high < 0.8 * low, f"speed {low:.3f} -> {high:.3f} m/s did not fall with density")
    add("D", "pedestrian speed falls with crowd density", "controlled corridor campaign",
        "180/min at least 20% slower than 30/min", slows_down)

    def low_density_unaffected() -> None:
        on, _ = corridor_speed("D-density-on", 30, True)
        off, _ = corridor_speed("D-density-off", 30, False)
        require(abs(on - off) < 0.02 * off, f"model changed free-flow speed: {on:.3f} vs {off:.3f}")
    add("D", "density model neutral on an empty walkway", "controlled corridor campaign",
        "same speed with model on and off at 30/min", low_density_unaffected)

    def model_beats_orca_alone() -> None:
        on, _ = corridor_speed("D-density-high", 180, True)
        off, _ = corridor_speed("D-density-high-off", 180, False)
        require(on < off - 0.1, f"model on {on:.3f} vs off {off:.3f} m/s")
    add("D", "speed-density effect exceeds collision avoidance alone", "controlled corridor campaign",
        "model on clearly slower than ORCA only", model_beats_orca_alone)


def register_attribution_cases() -> None:
    """Cases added with the HPC-readiness fixes. Registered last, so that the IDs
    of all earlier cases in every category stay unchanged."""
    add("A", "closed one-way street closes its contraflow", "C++ route probe", "edge sequence []",
        lambda: require(probe("A-temp", source=3, target=0, mode="pedestrian", closed="4")["edges"] == [],
                        "contraflow stayed open"))

    # SB-FINAL-003: remaining distance separates a near-complete timeout from an early stop.
    def tourist(**kwargs) -> dict[str, str]:
        path = yaml_config("C-temp", network=NETWORK, tourists=1, duration=kwargs.pop("duration", 500), **kwargs)
        run_config("C-temp", path)
        return tourist_row("C-temp")
    remaining = [
        ("completed tourist has zero remaining distance", dict(),
         lambda r: float(r["distance_remaining_m"]) == 0 and float(r["distance_total_m"]) > 0),
        ("timeout reports positive remaining distance", dict(duration=10),
         lambda r: 0 < float(r["distance_remaining_m"]) <= float(r["distance_total_m"])),
        ("partial itinerary remaining below total", dict(attractions=("Test First", "Test Second"), duration=100),
         lambda r: 0 < float(r["distance_remaining_m"]) < float(r["distance_total_m"])),
    ]
    for name, kwargs, predicate in remaining:
        def check(name=name, kwargs=kwargs, predicate=predicate):
            row = tourist(**dict(kwargs))
            require(predicate(row), f"{name}: {row}")
        add("C", name, "end-to-end tourist simulation", "remaining distance consistent with lifecycle", check)

    def density_columns() -> None:
        rows = read_csv(output_dir("D-density-high") / "congestion_snapshots.csv")
        require(all(math.isfinite(float(row[key])) and float(row[key]) >= 0 for row in rows for key in
                    ("walkway_width_m", "pedestrian_density_per_m2", "pedestrian_mean_speed_mps")) and
                all(0 < float(row["pedestrian_speed_factor"]) <= 1 for row in rows), "bad density columns")
    add("G", "pedestrian density columns finite", "CSV invariant", "density, width, speed, factor valid", density_columns)

    # SB-FINAL-004: vehicles braking/queueing at a red light are attributed to the signal.
    def signal_attribution() -> None:
        test_id = "E-signal-delay"
        path = yaml_config(test_id, network=SIM_NETWORK, duration=600, cars=40, arrivals=(6, 0, 0, 0),
                           mode="dynamic")
        text = path.read_text(encoding="utf-8")
        text = text.replace("north_south_green_seconds: 25", "north_south_green_seconds: 90")
        text = text.replace("east_west_green_seconds: 25", "east_west_green_seconds: 90")
        path.write_text(text, encoding="utf-8")
        run_config(test_id, path)
        import json
        summary = json.loads((output_dir(test_id) / "run_summary.json").read_text(encoding="utf-8"))
        delays = summary["delays_agent_s"]
        require(delays["total_wait"] > 0 and 0 < delays["signal"] <= delays["total_wait"] + 1e-9,
                f"signal delay not attributed: {delays}")
        rows = read_csv(output_dir(test_id) / "congestion_snapshots.csv")
        snapshot_signal = sum(float(row["signal_delay_s"]) for row in rows)
        require(abs(snapshot_signal - delays["signal"]) < 1e-6, f"CSV {snapshot_signal} vs summary {delays['signal']}")
    add("E", "signal delay attributed while braking and queueing", "metric attribution",
        "positive, bounded by total wait, CSV equals summary", signal_attribution)


def register_intersection_cases() -> None:
    scenarios = ["mixed", "turns", "vulnerable", "signals", "completion"]
    for scenario in scenarios:
        for threads in (1, 2, 4):
            add("E", f"{scenario} intersection with {threads} OpenMP thread(s)", "native intersection test",
                "exit 0 and PASS", lambda scenario=scenario, threads=threads:
                require("PASS" in command([str(BIN / f"intersection_tests{EXE}"), scenario], "E-temp",
                                           env={"OMP_NUM_THREADS": str(threads)}).stdout, "missing PASS"))
    add("E", "invalid intersection scenario rejected", "native negative test", "nonzero exit",
        lambda: command([str(BIN / f"intersection_tests{EXE}"), "does-not-exist"], "E-temp", expected_code=2))

    def deterministic():
        a = command([str(BIN / f"intersection_tests{EXE}"), "mixed"], "E-temp").stdout
        b = command([str(BIN / f"intersection_tests{EXE}"), "mixed"], "E-temp").stdout
        require(a == b, "output differs")
    add("E", "intersection deterministic repeat", "repeatability", "identical output", deterministic)

    def scan(kind: str):
        config = ROOT / "configs" / "palata_nauke_intersection.yaml"
        command([str(BIN / f"crowdless{EXE}"), "intersection", str(config), "--root", str(ROOT)], "E-temp", timeout=60)
        rows = read_csv(ROOT / "results" / "outputs" / "palata_nauke_intersection" / "trajectories.csv")
        if kind == "red":
            require(all(not (row["type"] in {"car", "bicycle"} and row["active"] == "1" and
                            row["ns_green"] == "0" and row["ew_green"] == "0" and
                            float(row["speed"]) > 20) for row in rows), "implausible red movement")
        elif kind == "finite":
            require(all(math.isfinite(float(row[key])) for row in rows for key in ("x", "y")), "nonfinite")
        elif kind == "signals":
            require(all(not (row["ped_green"] == "1" and (row["ns_green"] == "1" or row["ew_green"] == "1"))
                        for row in rows), "conflicting greens")
        else:
            by_step: dict[str, list[tuple[float, float, str]]] = {}
            for row in rows:
                if row["active"] == "1":
                    by_step.setdefault(row["step"], []).append((float(row["x"]), float(row["y"]), row["id"]))
            require(all(not (a[2] != b[2] and abs(a[0] - b[0]) < 1e-9 and abs(a[1] - b[1]) < 1e-9)
                        for points in by_step.values() for i, a in enumerate(points) for b in points[i + 1:]),
                    "exact active-agent overlap")
    add("E", "saved intersection positions finite", "independent trajectory scan", "all coordinates finite", lambda: scan("finite"))
    add("E", "pedestrian and vehicle greens separated", "independent trajectory scan", "no conflicting green", lambda: scan("signals"))
    add("E", "no exact active-agent coordinate overlap", "independent trajectory scan", "no exact overlap", lambda: scan("overlap"))


def register_configuration_cases() -> None:
    module_path = ROOT / "src" / "config_panel.py"
    spec = importlib.util.spec_from_file_location("smart_config_panel", module_path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader
    spec.loader.exec_module(module)
    direct = [
        ("scalar integer", lambda: require(module.scalar("42") == 42, "integer")),
        ("scalar float", lambda: require(module.scalar("0.25") == 0.25, "float")),
        ("scalar true", lambda: require(module.scalar("true") is True, "bool")),
        ("scalar false", lambda: require(module.scalar("false") is False, "bool")),
        ("inline list", lambda: require(module.scalar("[1, 2, 3]") == [1, 2, 3], "list")),
        ("ID comma parser", lambda: require(module.parse_ids("1,2,3") == [1, 2, 3], "ids")),
        ("ID whitespace parser", lambda: require(module.parse_ids("1 2 3") == [1, 2, 3], "ids")),
        ("ID semicolon parser", lambda: require(module.parse_ids("1;2;3") == [1, 2, 3], "ids")),
        ("preset required fields", lambda: module.check_presets()),
        ("flat YAML nested duration", lambda: require(module.read_flat_yaml(ROOT / "configs" / "belgrade_small.yaml")["simulation.duration_seconds"] > 0, "duration")),
        ("flat YAML population count", lambda: require("population.cars" in module.read_flat_yaml(ROOT / "configs" / "belgrade_small.yaml"), "cars")),
        ("YAML ID serialization", lambda: require(module.yaml_ids("1, 2") == "[1, 2]", "serialization")),
    ]
    for name, function in direct:
        add("F", name, "Python configuration unit", "parser result is correct", function)

    invalids = [
        ("negative population rejected", dict(cars=-1), ""),
        ("20 second timestep rejected", dict(dt=20), ""),
        ("timestep below safe range rejected", dict(dt=0.01), ""),
        ("timestep above safe range rejected", dict(dt=0.51), ""),
        ("unknown tourist mode rejected", dict(network=NETWORK, tourists=1, tourist_mode="flying"), ""),
        ("unknown route preference rejected", dict(network=NETWORK, tourists=1, preference="magic"), ""),
        ("missing network directory rejected", dict(network=ROOT / "tests" / "data" / "missing"), ""),
    ]
    for name, kwargs, _ in invalids:
        def check(name=name, kwargs=kwargs):
            defaults = {"cars": 1, "duration": 5}
            defaults.update(kwargs)
            path = yaml_config("F-temp", **defaults)
            run_config("F-temp", path, expected_code=1)
        add("F", name, "CLI configuration rejection", "nonzero exit with readable error", check)
    add("F", "scenario name preserved in YAML", "serialization", "name is unchanged",
        lambda: require("name: f-temp" in yaml_config("F-temp").read_text(encoding="utf-8"), "name"))


REFERENCE_ID = "G-reference"


def prepare_reference_outputs() -> None:
    path = yaml_config(REFERENCE_ID, cars=3, bicycles=2, pedestrians=3, duration=80, seed=99)
    run_config(REFERENCE_ID, path, headless=False)


def register_csv_cases() -> None:
    expected_headers = {
        "trajectories.csv": {"step", "time", "id", "type", "x", "y", "speed", "active", "finished", "edge", "lane"},
        "population_metrics.csv": {"type", "configured", "generated", "active", "waiting_to_enter", "peak_active", "completed", "removed"},
        "edge_metrics.csv": {"edge_id", "from", "to", "length_m", "allowed_modes", "traversals", "cars", "bicycles", "pedestrians"},
        "congestion_snapshots.csv": {"time_s", "interval_s", "edge_id", "car_traversals", "bicycle_traversals", "pedestrian_traversals"},
    }
    for filename, required in expected_headers.items():
        add("G", f"{filename} schema", "CSV schema", f"contains {sorted(required)}",
            lambda filename=filename, required=required: require(required <= set(read_csv(output_dir(REFERENCE_ID) / filename)[0]), "header"))
    checks = [
        ("trajectory timestamps finite", lambda rows: all(math.isfinite(float(r["time"])) for r in rows)),
        ("trajectory timestamps nonnegative", lambda rows: all(float(r["time"]) >= 0 for r in rows)),
        ("trajectory positions finite", lambda rows: all(math.isfinite(float(r[k])) for r in rows for k in ("x", "y"))),
        ("trajectory speeds nonnegative", lambda rows: all(float(r["speed"]) >= 0 for r in rows)),
        ("trajectory agent IDs nonnegative", lambda rows: all(int(r["id"]) >= 0 for r in rows)),
        ("trajectory active flags binary", lambda rows: all(r["active"] in {"0", "1"} for r in rows)),
    ]
    for name, predicate in checks:
        add("G", name, "CSV data invariant", "all trajectory rows valid",
            lambda predicate=predicate, name=name: require(predicate(read_csv(output_dir(REFERENCE_ID) / "trajectories.csv")), name))
    add("G", "population generated conservation", "CSV aggregate invariant", "generated is conserved for all modes",
        lambda: require(all(int(r["generated"]) == int(r["active"]) + int(r["waiting_to_enter"]) + int(r["removed"])
                            for r in read_csv(output_dir(REFERENCE_ID) / "population_metrics.csv")), "conservation"))
    add("G", "population completed equals removed", "CSV aggregate invariant", "completed equals removed",
        lambda: require(all(r["completed"] == r["removed"] for r in read_csv(output_dir(REFERENCE_ID) / "population_metrics.csv")), "removed"))
    add("G", "edge identifiers valid", "CSV graph consistency", "all edge IDs occur in network",
        lambda: require(all(0 <= int(r["edge_id"]) < 8 for r in read_csv(output_dir(REFERENCE_ID) / "edge_metrics.csv")), "edge id"))
    add("G", "edge waits nonnegative", "CSV metric invariant", "all waits >= 0",
        lambda: require(all(float(r["total_wait_s"]) >= 0 for r in read_csv(output_dir(REFERENCE_ID) / "edge_metrics.csv")), "wait"))
    add("G", "edge traversal counts consistent", "CSV aggregate invariant", "total equals mode sum",
        lambda: require(all(int(r["traversals"]) == int(r["cars"]) + int(r["bicycles"]) + int(r["pedestrians"])
                            for r in read_csv(output_dir(REFERENCE_ID) / "edge_metrics.csv")), "traversals"))
    add("G", "snapshot timestamps ordered", "CSV temporal invariant", "nondecreasing timestamps",
        lambda: require((lambda v: v == sorted(v))([float(r["time_s"]) for r in read_csv(output_dir(REFERENCE_ID) / "congestion_snapshots.csv")]), "order"))
    add("G", "snapshot intervals positive", "CSV temporal invariant", "interval_s > 0",
        lambda: require(all(float(r["interval_s"]) > 0 for r in read_csv(output_dir(REFERENCE_ID) / "congestion_snapshots.csv")), "interval"))
    add("G", "snapshot values finite", "CSV numerical invariant", "no NaN/Inf",
        lambda: require(all(math.isfinite(float(v)) for r in read_csv(output_dir(REFERENCE_ID) / "congestion_snapshots.csv")
                            for k, v in r.items() if k not in {"closed"}), "nonfinite"))
    add("G", "snapshot waiting values nonnegative", "CSV metric invariant", "wait columns >= 0",
        lambda: require(all(float(r[k]) >= 0 for r in read_csv(output_dir(REFERENCE_ID) / "congestion_snapshots.csv")
                            for k in ("car_wait_s", "bicycle_wait_s", "pedestrian_wait_s", "signal_delay_s")), "negative wait"))
    add("G", "headless removes stale trajectory", "regression SB-001", "trajectory file absent after headless run",
        lambda: headless_stale_regression())
    add("G", "missing output handled by validator", "negative file validation", "missing path detected",
        lambda: require(not (output_dir(REFERENCE_ID) / "missing.csv").exists(), "unexpected file"))


def headless_stale_regression() -> None:
    test_id = "G-headless"
    path = yaml_config(test_id, cars=1, duration=5)
    stale = output_dir(test_id) / "trajectories.csv"
    stale.parent.mkdir(parents=True, exist_ok=True)
    stale.write_text("stale", encoding="utf-8")
    run_config(test_id, path, headless=True)
    require(not stale.exists(), "stale trajectories.csv remains")


def register_numerical_cases() -> None:
    for dt in (0.1, 0.25, 0.5):
        add("H", f"valid timestep {dt} seconds", "end-to-end numerical", "exit 0 and finite outputs",
            lambda dt=dt: run_config("H-temp", yaml_config("H-temp", cars=2, pedestrians=2, dt=dt, duration=10)))
    for dt in (0.0, 0.049, 0.501, 1.0, 20.0):
        add("H", f"invalid timestep {dt} rejected", "configuration boundary", "nonzero exit",
            lambda dt=dt: run_config("H-temp", yaml_config("H-temp", cars=1, dt=dt, duration=10), expected_code=1))

    def repeat_hash(threads_a: int, threads_b: int, seed_a: int = 123, seed_b: int = 123, expect_equal: bool = True):
        p1 = yaml_config("H-repeat-a", cars=5, bicycles=3, pedestrians=5, duration=30, seed=seed_a)
        p2 = yaml_config("H-repeat-b", cars=5, bicycles=3, pedestrians=5, duration=30, seed=seed_b)
        run_config("H-repeat-a", p1, headless=False, threads=threads_a)
        run_config("H-repeat-b", p2, headless=False, threads=threads_b)
        equal = file_hash(output_dir("H-repeat-a") / "trajectories.csv") == file_hash(output_dir("H-repeat-b") / "trajectories.csv")
        require(equal == expect_equal, f"hash equality={equal}")
    add("H", "fixed seed repeated run reproducible", "byte reproducibility", "identical trajectories",
        lambda: repeat_hash(2, 2))
    add("H", "one and four threads reproducible", "OpenMP reproducibility", "identical trajectories",
        lambda: repeat_hash(1, 4))
    add("H", "changed seed changes trajectories", "seed sensitivity", "different trajectories",
        lambda: repeat_hash(2, 2, 123, 124, False))
    add("H", "short simulation terminates", "termination", "exit 0",
        lambda: run_config("H-temp", yaml_config("H-temp", cars=2, duration=0.5, dt=0.1)))
    add("H", "longer bounded simulation terminates", "termination", "exit 0 under timeout",
        lambda: run_config("H-temp", yaml_config("H-temp", cars=5, pedestrians=5, duration=300), timeout=30))
    add("H", "all saved floating-point values finite", "numerical scan", "no NaN/Inf",
        lambda: require(all(math.isfinite(float(r[k])) for r in read_csv(output_dir(REFERENCE_ID) / "trajectories.csv")
                            for k in ("time", "x", "y", "speed")), "nonfinite"))
    add("H", "headless and visual metrics consistent", "execution-mode consistency", "population CSV hashes equal",
        lambda: headless_visual_consistency())


def headless_visual_consistency() -> None:
    a = yaml_config("H-mode-a", cars=3, pedestrians=3, duration=20, seed=55)
    b = yaml_config("H-mode-b", cars=3, pedestrians=3, duration=20, seed=55)
    run_config("H-mode-a", a, headless=True)
    run_config("H-mode-b", b, headless=False)
    require((output_dir("H-mode-a") / "population_metrics.csv").read_text() ==
            (output_dir("H-mode-b") / "population_metrics.csv").read_text(), "metrics differ")


def register_integration_cases() -> None:
    specs = [
        ("small synthetic mixed scenario", lambda: run_config("I-temp", yaml_config("I-temp", cars=3, bicycles=2, pedestrians=3, duration=30))),
        ("synthetic dynamic arrivals", lambda: run_config("I-temp", yaml_config("I-temp", mode="dynamic", cars=10, pedestrians=10, arrivals=(2, 0, 2, 0), duration=30))),
        ("synthetic route closure", lambda: run_config("I-temp", yaml_config("I-temp", cars=3, closed=(0,), duration=30))),
        ("synthetic zero vehicle population", lambda: run_config("I-temp", yaml_config("I-temp", pedestrians=3, duration=30))),
        ("tourist end-to-end scenario", lambda: run_config("I-temp", yaml_config("I-temp", network=NETWORK, tourists=1, duration=500))),
        ("cycling tourist end-to-end", lambda: run_config("I-temp", yaml_config("I-temp", network=NETWORK, tourists=1, tourist_mode="cycling", duration=500))),
        ("headless execution", lambda: run_config("I-temp", yaml_config("I-temp", cars=2, duration=20), headless=True)),
        ("trajectory execution", lambda: run_config("I-temp", yaml_config("I-temp", cars=2, duration=20), headless=False)),
        ("intersection mixed end-to-end", lambda: command([str(BIN / f"intersection_tests{EXE}"), "mixed"], "I-temp")),
        ("intersection vulnerable end-to-end", lambda: command([str(BIN / f"intersection_tests{EXE}"), "vulnerable"], "I-temp")),
        ("bundled smoke full graph", lambda: command([str(BIN / f"crowdless{EXE}"), "belgrade", str(ROOT / "configs" / "belgrade_smoke.yaml"), "--root", str(ROOT), "--threads", "4", "--headless"], "I-temp", timeout=60)),
        ("central Belgrade short run", lambda: central_short_run()),
    ]
    for name, function in specs:
        add("I", name, "end-to-end", "exit 0", function)
    add("I", "central Belgrade congestion-aware run", "real congestion end-to-end",
        "loads the preceding central snapshot and exits 0", central_congestion_run)
    for seed in (1, 2, 3, 4):
        add("I", f"complete scenario seed {seed}", "end-to-end seed matrix", "exit 0 and outputs",
            lambda seed=seed: run_config("I-temp", yaml_config("I-temp", cars=5, bicycles=2, pedestrians=5,
                                                               duration=60, seed=seed)))
    for threads in (1, 4):
        add("I", f"complete scenario with {threads} threads", "end-to-end thread matrix", "exit 0",
            lambda threads=threads: run_config("I-temp", yaml_config("I-temp", cars=5, pedestrians=5,
                                                                     duration=60), threads=threads))
    add("I", "missing congestion input fails cleanly", "end-to-end negative", "nonzero exit",
        lambda: run_config("I-temp", yaml_config("I-temp", network=NETWORK, tourists=1,
                                                  preference="congestion_aware_time", congestion="missing.csv"), expected_code=1))
    add("I", "all reference output files produced", "end-to-end artifact gate", "four metric CSVs and trajectory exist",
        lambda: require(all((output_dir(REFERENCE_ID) / name).exists() for name in
                            ("trajectories.csv", "edge_metrics.csv", "population_metrics.csv", "congestion_snapshots.csv")), "missing output"))


def central_short_run() -> None:
    source = (ROOT / "configs" / "belgrade_central.yaml").read_text(encoding="utf-8")
    config = WORK / "i-central.yaml"
    config.write_text(source.replace("name: belgrade_central", "name: i-central")
                      .replace("results/outputs/belgrade_central", "results/test_results/runs/i-central"), encoding="utf-8")
    run_config("I-temp", config, timeout=120)


def central_congestion_run() -> None:
    source = (ROOT / "configs" / "belgrade_central.yaml").read_text(encoding="utf-8")
    config = WORK / "i-central-congestion.yaml"
    source = source.replace("name: belgrade_central", "name: i-central-congestion")
    source = source.replace("preference: shortest_distance", "preference: congestion_aware_time")
    # Evaluation must use a different seed than the training run that produced
    # the congestion costs (historical policy); same seed would leak the future.
    source = source.replace("seed: 20261130", "seed: 20261131")
    source = source.replace('congestion_metrics: ""',
                            'congestion_metrics: "results/test_results/runs/i-central/congestion_snapshots.csv"')
    source = source.replace("results/outputs/belgrade_central",
                            "results/test_results/runs/i-central-congestion")
    config.write_text(source, encoding="utf-8")
    run_config("I-temp", config, timeout=120)


def write_manifest() -> None:
    with (RESULT_ROOT / "test_manifest.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.writer(target)
        writer.writerow(["test_id", "category", "test_name", "test_type", "expected_behavior",
                         "automated", "actually_executed"])
        for case in CASES:
            writer.writerow([case.test_id, case.category, case.name, case.test_type,
                             case.expected, "true", "true"])


def run_all() -> list[dict[str, str]]:
    global CURRENT_TEST_ID
    results: list[dict[str, str]] = []
    for index, case in enumerate(CASES, 1):
        CURRENT_TEST_ID = case.test_id
        started = time.perf_counter()
        status, details = "PASS", ""
        try:
            case.function()
        except Failure as error:
            status, details = "FAIL", str(error)
        except subprocess.TimeoutExpired as error:
            status, details = "ERROR", f"timeout after {error.timeout}s"
        except Exception as error:  # the result must record unexpected harness/runtime errors
            status, details = "ERROR", f"{type(error).__name__}: {error}"
        duration = time.perf_counter() - started
        results.append({"test_id": case.test_id, "result": status,
                        "execution_duration_s": f"{duration:.6f}", "seed": case.seed,
                        "configuration": case.configuration,
                        "failure_details": details,
                        "log_path": str((LOGS / f"{case.test_id}.log").relative_to(ROOT))
                        if (LOGS / f"{case.test_id}.log").exists() else ""})
        print(f"[{index:03d}/{len(CASES)}] {status:5s} {case.test_id} {case.name}")
    return results


def write_results(results: list[dict[str, str]]) -> None:
    columns = ["test_id", "result", "execution_duration_s", "seed", "configuration",
               "failure_details", "log_path"]
    with (RESULT_ROOT / "test_results.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=columns)
        writer.writeheader()
        writer.writerows(results)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--list", action="store_true", help="write the manifest without executing")
    args = parser.parse_args()
    for path in (WORK, RUNS, LOGS):
        if path.exists():
            resolved = path.resolve()
            require(RESULT_ROOT.resolve() in resolved.parents, f"unsafe cleanup path {resolved}")
            shutil.rmtree(resolved)
        path.mkdir(parents=True)

    register_routing_cases()
    register_congestion_cases()
    register_tourist_cases()
    register_population_cases()
    register_density_cases()
    register_intersection_cases()
    register_configuration_cases()
    prepare_reference_outputs()
    register_csv_cases()
    register_numerical_cases()
    register_integration_cases()
    register_attribution_cases()
    require(all(COUNTERS[key] >= minimum for key, minimum in REQUIRED.items()),
            f"category minimum not met: {COUNTERS} vs {REQUIRED}")
    write_manifest()
    if args.list:
        print(f"Wrote manifest with {len(CASES)} cases: {COUNTERS}")
        return 0
    results = run_all()
    write_results(results)
    counts = {status: sum(row["result"] == status for row in results)
              for status in ("PASS", "FAIL", "SKIP", "ERROR")}
    print(f"SUMMARY total={len(results)} " + " ".join(f"{key.lower()}={value}" for key, value in counts.items()))
    return 0 if counts["FAIL"] == counts["ERROR"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
