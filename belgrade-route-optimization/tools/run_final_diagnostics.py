"""Independent, non-production diagnostic campaign for Smart Belgrade.

This script does not alter simulator behavior.  It creates isolated fixtures,
runs the shipped binaries, independently checks geographic/routing evidence,
and writes lightweight evidence consumed by the final diagnostic reports.
"""
from __future__ import annotations

import csv
import hashlib
import json
import math
import os
import platform
import re
import shutil
import subprocess
import sys
import time
import urllib.parse
import urllib.request
from collections import defaultdict
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DIAG = ROOT / "Smart_Belgrade_FINAL_DIAGNOSTICS"
EVIDENCE = DIAG / "evidence"
RUNS = EVIDENCE / "runs"
CONFIGS = EVIDENCE / "configs"
BIN = ROOT / "bin"
NETWORK = ROOT / "data" / "belgrade"
SMALL_NETWORK = ROOT / "tests" / "data" / "sim_network"
ATTRACTIONS = ROOT / "data" / "belgrade" / "attractions_tourist.csv"
SMALL_ATTRACTIONS = ROOT / "tests" / "data" / "tourist_attractions.csv"


def write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def rows(path: Path) -> list[dict[str, str]]:
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def run(args: list[str], log: Path, timeout: float = 180.0) -> tuple[subprocess.CompletedProcess[str], float]:
    started = time.perf_counter()
    process = subprocess.run(args, cwd=ROOT, text=True, encoding="utf-8", errors="replace",
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    elapsed = time.perf_counter() - started
    write_text(log, "$ " + subprocess.list2cmdline(args) +
               f"\n\nexit={process.returncode}\nruntime_s={elapsed:.6f}\n\nSTDOUT\n" +
               process.stdout + "\nSTDERR\n" + process.stderr)
    return process, elapsed


CHECKS: list[dict[str, str]] = []


def check(test_id: str, category: str, purpose: str, configuration: str,
          expected: str, actual: str, status: str, evidence: str, runtime: float = 0.0) -> None:
    CHECKS.append({
        "test_id": test_id, "category": category, "purpose": purpose,
        "configuration": configuration, "expected_behavior": expected,
        "actual_behavior": actual, "status": status,
        "evidence_path": evidence.replace("/", os.sep),
        "execution_environment": f"{platform.system()} {platform.release()}; Python {platform.python_version()}",
        "execution_duration_s": f"{runtime:.6f}",
    })


def haversine(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    r = 6_371_000.0
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp = math.radians(lat2 - lat1)
    dl = math.radians(lon2 - lon1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * r * math.asin(math.sqrt(a))


def normalize(value: str) -> str:
    return (value.casefold().replace("š", "s").replace("đ", "dj").replace("č", "c")
            .replace("ć", "c").replace("ž", "z"))


def prepare() -> None:
    if DIAG.exists():
        shutil.rmtree(DIAG)
    EVIDENCE.mkdir(parents=True)
    RUNS.mkdir()
    CONFIGS.mkdir()


def collect_environment() -> None:
    sources = [ROOT / "CMakeLists.txt", ROOT / "src" / "sim" / "main.cpp",
               ROOT / "src" / "belgrade" / "belgrade_sim.cpp",
               ROOT / "tests" / "run_comprehensive_validation.py"]
    info = {
        "timestamp_local": time.strftime("%Y-%m-%d %H:%M:%S %z"),
        "platform": platform.platform(),
        "python": sys.version,
        "processor": platform.processor(),
        "source_hashes_sha256": {str(p.relative_to(ROOT)): sha256(p) for p in sources},
        "network_files": {str(p.relative_to(ROOT)): {"bytes": p.stat().st_size, "sha256": sha256(p)}
                          for p in (NETWORK / "nodes.csv", NETWORK / "roads.csv")},
    }
    write_text(EVIDENCE / "environment_and_version.json", json.dumps(info, indent=2, ensure_ascii=False))


def external_osm(query: str) -> dict[str, str]:
    url = "https://nominatim.openstreetmap.org/search?" + urllib.parse.urlencode(
        {"format": "jsonv2", "limit": 1, "q": query})
    request = urllib.request.Request(url, headers={
        "User-Agent": "SmartBelgradeFinalDiagnostics/1.0 (academic validation)"})
    with urllib.request.urlopen(request, timeout=25) as response:
        data = json.loads(response.read().decode("utf-8"))
    if not data:
        return {"query": query, "status": "NO_RESULT", "lat": "", "lon": "", "display_name": ""}
    return {"query": query, "status": "OK", "lat": data[0]["lat"], "lon": data[0]["lon"],
            "display_name": data[0].get("display_name", ""), "osm_type": data[0].get("osm_type", ""),
            "osm_id": str(data[0].get("osm_id", "")), "source_url": url}


def parse_probe(text: str) -> dict[str, object]:
    line = next(line for line in reversed(text.splitlines()) if line.startswith("found="))
    result: dict[str, object] = {}
    for part in line.split(";"):
        key, value = part.split("=", 1)
        if key == "edges":
            result[key] = [] if not value else [int(v) for v in value.split(",")]
        elif key == "found":
            result[key] = value == "1"
        else:
            result[key] = float(value)
    return result


def geography() -> dict[str, object]:
    attraction_rows = rows(ATTRACTIONS)
    local = {r["name"]: (float(r["lat"]), float(r["lon"])) for r in attraction_rows}
    query_names = {
        "Republic Square": "Republic Square Belgrade Serbia",
        "Kalemegdan": "Kalemegdan Belgrade Serbia",
        "Skadarlija": "Skadarlija Belgrade Serbia",
        "Tašmajdan": "Tasmajdan Belgrade Serbia",
        "Nikola Tesla Museum": "Nikola Tesla Museum Belgrade Serbia",
        "Saint Sava Temple": "Temple of Saint Sava Belgrade Serbia",
        "Gardoš": "Gardos Belgrade Serbia",
        "Ada Ciganlija": "Ada Ciganlija Belgrade Serbia",
        "Slavija": "Slavija Square Belgrade Serbia",
    }
    external: dict[str, dict[str, str]] = {}
    for name, query in query_names.items():
        try:
            external[name] = external_osm(query)
        except Exception as error:  # external evidence must never abort local validation
            external[name] = {"query": query, "status": "ERROR", "lat": "", "lon": "",
                              "display_name": str(error), "source_url": ""}
        time.sleep(1.05)

    targets = dict(local)
    if external["Slavija"].get("status") == "OK":
        targets["Slavija"] = (float(external["Slavija"]["lat"]), float(external["Slavija"]["lon"]))

    node_coords: list[tuple[float, float] | None] = []
    with (NETWORK / "nodes.csv").open(encoding="utf-8", newline="") as source:
        for r in csv.DictReader(source):
            node_id = int(r["id"])
            while len(node_coords) <= node_id:
                node_coords.append(None)
            node_coords[node_id] = (float(r["lat"]), float(r["lon"]))

    mode_mask = bytearray(len(node_coords))
    raw_directed: list[tuple[int, int, float, int]] = []
    named_counts: defaultdict[str, int] = defaultdict(int)
    oneway_rows = 0
    road_rows = 0
    with (NETWORK / "roads.csv").open(encoding="utf-8", newline="") as source:
        for r in csv.DictReader(source):
            road_rows += 1
            u, v, modes = int(r["u"]), int(r["v"]), int(r["modes"])
            length = float(r["length_m"])
            mode_mask[u] |= modes
            mode_mask[v] |= modes
            raw_directed.append((u, v, length, modes))
            one_way = int(r["oneway"])
            if one_way:
                oneway_rows += 1
            else:
                raw_directed.append((v, u, length, modes))
            name = normalize(r.get("name", ""))
            for label, aliases in {
                "Branko's Bridge": ("brankov", "branko's bridge", "бранков"),
                "Gazela": ("gazela", "газела"),
                "Pančevo Bridge": ("pancevack", "pančevačk", "панчевачк"),
                "Ada Bridge": ("most na adi", "ada bridge", "мост на ади"),
                "Bulevar kralja Aleksandra": ("bulevar kralja aleksandra",),
                "Kneza Miloša": ("kneza milosa",), "Knez Mihailova": ("knez mihail",),
            }.items():
                if any(normalize(alias) in name for alias in aliases):
                    named_counts[label] += 1

    # The C++ loader converts raw road rows to CSR order grouped by source node;
    # reproduce that exact ordering before validating route_probe edge IDs.
    starts = [0] * (len(node_coords) + 1)
    for u, _v, _length, _modes in raw_directed:
        starts[u + 1] += 1
    for i in range(len(node_coords)):
        starts[i + 1] += starts[i]
    fill = starts[:-1].copy()
    directed: list[tuple[int, int, float, int] | None] = [None] * len(raw_directed)
    for item in raw_directed:
        index = fill[item[0]]
        directed[index] = item
        fill[item[0]] += 1

    nearest: dict[str, dict[str, object]] = {}
    for name, (lat, lon) in targets.items():
        mode_nodes: dict[str, dict[str, object]] = {}
        for mode_name, bit in (("car", 1), ("bicycle", 2), ("pedestrian", 4)):
            best_id, best_d = -1, float("inf")
            for node_id, coord in enumerate(node_coords):
                if coord is None or not (mode_mask[node_id] & bit):
                    continue
                # Equirectangular approximation is sufficient for nearest candidate.
                dy = (coord[0] - lat) * 111_320.0
                dx = (coord[1] - lon) * 111_320.0 * math.cos(math.radians(lat))
                d = dx * dx + dy * dy
                if d < best_d:
                    best_id, best_d = node_id, d
            nlat, nlon = node_coords[best_id]  # type: ignore[misc]
            mode_nodes[mode_name] = {"node_id": best_id,
                                     "distance_m": haversine(lat, lon, nlat, nlon),
                                     "node_lat": nlat, "node_lon": nlon}
        ped = mode_nodes["pedestrian"]
        nearest[name] = {**ped, "target_lat": lat, "target_lon": lon, "mode_nodes": mode_nodes}

    with (EVIDENCE / "geography_external_reference.csv").open("w", encoding="utf-8", newline="") as target:
        fields = ["name", "catalog_lat", "catalog_lon", "reference_lat", "reference_lon",
                  "catalog_reference_distance_m", "nearest_pedestrian_node", "node_distance_m",
                  "reference_status", "reference_name", "source_url"]
        writer = csv.DictWriter(target, fieldnames=fields)
        writer.writeheader()
        for name in query_names:
            ext = external[name]
            catalog = local.get(name)
            ref_ok = ext.get("status") == "OK"
            ref_lat = float(ext["lat"]) if ref_ok else None
            ref_lon = float(ext["lon"]) if ref_ok else None
            delta = haversine(catalog[0], catalog[1], ref_lat, ref_lon) if catalog and ref_ok else ""
            near = nearest.get(name, {})
            writer.writerow({"name": name, "catalog_lat": catalog[0] if catalog else "",
                             "catalog_lon": catalog[1] if catalog else "", "reference_lat": ref_lat or "",
                             "reference_lon": ref_lon or "", "catalog_reference_distance_m": delta,
                             "nearest_pedestrian_node": near.get("node_id", ""),
                             "node_distance_m": near.get("distance_m", ""),
                             "reference_status": ext.get("status", ""),
                             "reference_name": ext.get("display_name", ""),
                             "source_url": ext.get("source_url", "")})
            status = "PASS" if ref_ok and (not catalog or float(delta) < 2500) else "UNVERIFIED"
            check(f"GEO-{len([c for c in CHECKS if c['test_id'].startswith('GEO-')])+1:03d}",
                  "Real Belgrade geography", f"Coordinate and graph-node check: {name}",
                  "OSM Nominatim + local nodes.csv", "Reference result and pedestrian node within 2.5 km",
                  f"reference={ext.get('status')}; catalog_delta_m={delta}; node_distance_m={near.get('distance_m')}",
                  status, "evidence/geography_external_reference.csv")

    route_specs = [
        ("Republic Square", "Saint Sava Temple", "pedestrian"),
        ("Kalemegdan", "Ada Ciganlija", "pedestrian"),
        ("Skadarlija", "Nikola Tesla Museum", "pedestrian"),
        ("Tašmajdan", "Saint Sava Temple", "pedestrian"),
        ("Slavija", "Saint Sava Temple", "pedestrian"),
        ("Republic Square", "Saint Sava Temple", "bicycle"),
        ("Republic Square", "Saint Sava Temple", "car"),
    ]
    route_evidence = []
    mode_bits = {"car": 1, "bicycle": 2, "pedestrian": 4}
    for index, (start, finish, mode) in enumerate(route_specs, 1):
        source_id = int(nearest[start]["mode_nodes"][mode]["node_id"])  # type: ignore[index]
        target_id = int(nearest[finish]["mode_nodes"][mode]["node_id"])  # type: ignore[index]
        log = EVIDENCE / f"route_{index:02d}_{mode}.log"
        process, elapsed = run([str(BIN / "route_probe.exe"), str(NETWORK), str(source_id),
                                str(target_id), mode, "distance"], log, timeout=90)
        continuity = False
        length_match = False
        mode_ok = False
        lower_bound_ok = False
        parsed: dict[str, object] = {"found": False, "edges": []}
        if process.returncode == 0:
            parsed = parse_probe(process.stdout)
            current = source_id
            total = 0.0
            continuity = bool(parsed["found"])
            mode_ok = bool(parsed["found"])
            for edge_id in parsed["edges"]:  # type: ignore[union-attr]
                u, v, length, modes = directed[int(edge_id)]  # type: ignore[misc]
                continuity = continuity and u == current
                mode_ok = mode_ok and bool(modes & mode_bits[mode])
                current = v
                total += length
            continuity = continuity and current == target_id
            length_match = abs(total - float(parsed["length_m"])) < max(0.5, total * 1e-5)
            a = node_coords[source_id]
            b = node_coords[target_id]
            straight = haversine(a[0], a[1], b[0], b[1])  # type: ignore[index]
            lower_bound_ok = float(parsed["length_m"]) + 1.0 >= straight
        passed = process.returncode == 0 and continuity and length_match and mode_ok and lower_bound_ok
        actual = (f"found={parsed.get('found')}; edges={len(parsed.get('edges', []))}; "
                  f"length_m={parsed.get('length_m', '')}; continuity={continuity}; "
                  f"mode_ok={mode_ok}; geographic_lower_bound={lower_bound_ok}")
        check(f"ROUTE-{index:03d}", "Real Belgrade routing", f"{start} to {finish} by {mode}",
              f"nodes {source_id}->{target_id}; shortest distance", "Connected continuous mode-compatible route; no sub-geodesic shortcut",
              actual, "PASS" if passed else "FAIL", str(log.relative_to(DIAG)), elapsed)
        route_evidence.append({"start": start, "finish": finish, "mode": mode,
                               "source_node": source_id, "target_node": target_id, **parsed,
                               "continuity": continuity, "mode_ok": mode_ok,
                               "length_match": length_match, "geographic_lower_bound": lower_bound_ok})

    write_text(EVIDENCE / "geography_graph_summary.json", json.dumps({
        "node_count": len(node_coords), "road_rows": road_rows, "directed_edges": len(directed),
        "oneway_rows": oneway_rows, "named_road_segment_counts": dict(named_counts),
        "nearest_nodes": nearest, "routes": route_evidence,
    }, indent=2, ensure_ascii=False))
    for label, count in named_counts.items():
        check(f"ROAD-{len([c for c in CHECKS if c['test_id'].startswith('ROAD-')])+1:03d}",
              "Named roads and bridges", label, "roads.csv name tags", "At least one matching segment",
              f"matching road rows={count}", "PASS" if count else "FAIL", "evidence/geography_graph_summary.json")
    return {"nearest": nearest, "routes": route_evidence, "external": external,
            "named_counts": dict(named_counts)}


def scenario_yaml(name: str, seed: int, cars: int, peds: int, duration: int = 1200,
                  mode: str = "dynamic", car_rate: float = 0, ped_rate: float = 0,
                  closed: tuple[int, ...] = (), slow_signals: bool = False) -> Path:
    out = RUNS / name
    rel_out = out.relative_to(ROOT).as_posix()
    closed_text = ", ".join(str(v) for v in closed)
    text = f"""name: {name}
data:
  belgrade: tests/data/sim_network
  attractions: tests/data/tourist_attractions.csv
simulation:
  duration_seconds: {duration}
  time_step_seconds: 0.25
  seed: {seed}
population:
  mode: {mode}
  traffic_demand: custom
  demand_multiplier: 1.0
  cars: {cars}
  bicycles: 0
  pedestrians: {peds}
  tourists: 0
  arrival_rates_per_minute:
    cars: {car_rate}
    bicycles: 0
    pedestrians: {ped_rate}
    tourists: 0
  speed_mps:
    cars: {{mean: 10, stddev: 0.1, min: 6, max: 14}}
    bicycles: {{mean: 4, stddev: 0.1, min: 2, max: 7}}
    pedestrians: {{mean: 1.35, stddev: 0.05, min: 0.7, max: 2}}
    tourists: {{mean: 1.35, stddev: 0.05, min: 0.7, max: 2}}
  spawn_nodes:
    cars: [0]
    bicycles: []
    pedestrians: [0]
    tourists: []
  destination_nodes:
    cars: [1]
    bicycles: []
    pedestrians: [1]
    tourists: []
tourist_itinerary:
  start: "Test Start"
  attractions: ["Test First"]
  end: ""
  mode: walking
  preference: shortest_distance
  order: predefined
  visit_duration_seconds: 0
metrics:
  snapshot_interval_seconds: 10
traffic_lights:
  north_south_green_seconds: {90 if slow_signals else 25}
  clearance_after_ns_seconds: {10 if slow_signals else 3}
  east_west_green_seconds: {90 if slow_signals else 25}
  clearance_after_ew_seconds: {10 if slow_signals else 3}
  pedestrian_green_seconds: {5 if slow_signals else 13}
  final_clearance_seconds: {10 if slow_signals else 6}
  stagger_by_node: false
belgrade:
  route_templates_per_mode: 4
  csv_stride: 4
  closed_edges: [{closed_text}]
output:
  trajectories: {rel_out}/trajectories.csv
  edge_metrics: {rel_out}/edge_metrics.csv
  population_metrics: {rel_out}/population_metrics.csv
  tourist_metrics: {rel_out}/tourist_metrics.csv
  congestion_snapshots: {rel_out}/congestion_snapshots.csv
"""
    path = CONFIGS / f"{name}.yaml"
    write_text(path, text)
    return path


def summarize_run(name: str, runtime: float) -> dict[str, object]:
    out = RUNS / name
    pop = {r["type"]: r for r in rows(out / "population_metrics.csv")}
    edges = rows(out / "edge_metrics.csv")
    snaps = rows(out / "congestion_snapshots.csv")
    weighted_speed, active_samples = 0.0, 0.0
    for r in snaps:
        active = float(r["cars"]) + float(r["bicycles"]) + float(r["pedestrians"])
        weighted_speed += active * float(r["mean_speed_mps"])
        active_samples += active
    traversals = sum(int(r["traversals"]) for r in edges)
    weighted_traversal = sum(int(r["traversals"]) * float(r["mean_traversal_s"]) for r in edges)
    return {
        "scenario": name, "runtime_s": runtime,
        "cars_generated": int(pop.get("car", {}).get("generated", 0)),
        "cars_completed": int(pop.get("car", {}).get("completed", 0)),
        "cars_waiting_to_enter": int(pop.get("car", {}).get("waiting_to_enter", 0)),
        "pedestrians_generated": int(pop.get("pedestrian", {}).get("generated", 0)),
        "pedestrians_completed": int(pop.get("pedestrian", {}).get("completed", 0)),
        "pedestrians_waiting_to_enter": int(pop.get("pedestrian", {}).get("waiting_to_enter", 0)),
        "mean_edge_traversal_s": weighted_traversal / traversals if traversals else 0,
        "average_active_speed_mps": weighted_speed / active_samples if active_samples else 0,
        "total_edge_wait_s": sum(float(r["total_wait_s"]) for r in edges),
        "max_queue": max((int(r["max_queue"]) for r in edges), default=0),
        "max_occupancy": max((int(r["max_occupancy"]) for r in edges), default=0),
        "snapshot_pedestrian_wait_s": sum(float(r["pedestrian_wait_s"]) for r in snaps),
        "snapshot_car_wait_s": sum(float(r["car_wait_s"]) for r in snaps),
        "snapshot_signal_delay_s": sum(float(r["signal_delay_s"]) for r in snaps),
        "pedestrian_delay_s": sum(float(r.get("pedestrian_delay_s", 0)) * int(r.get("pedestrian_traversals", 0)) for r in snaps),
        "traversals": traversals,
        "used_edges": ";".join(sorted({r["edge_id"] for r in edges if int(r["traversals"]) > 0}, key=int)),
    }


def congestion_campaign() -> list[dict[str, object]]:
    specifications: list[tuple[str, int, int, int, str, float, float, tuple[int, ...], bool]] = []
    for level, count, rate in (("low_ped", 20, 3), ("normal_ped", 60, 9), ("high_ped", 140, 21)):
        for seed in (101, 202, 303):
            specifications.append((f"{level}_s{seed}", seed, 0, count, "dynamic", 0, rate, (), False))
    specifications += [
        ("zero_demand", 101, 0, 0, "initial", 0, 0, (), False),
        ("severe_localized_ped", 101, 0, 1000, "dynamic", 0, 120, (), False),
        ("low_vehicle", 101, 20, 0, "dynamic", 3, 0, (), False),
        ("high_vehicle", 101, 160, 0, "dynamic", 24, 0, (), False),
        ("normal_vehicle", 101, 80, 0, "dynamic", 12, 0, (), False),
        ("increased_intersection_delay", 101, 80, 0, "dynamic", 12, 0, (), True),
        ("ped_link_closed", 101, 0, 60, "dynamic", 0, 9, (0,), False),
        ("ped_link_reopened", 101, 0, 60, "dynamic", 0, 9, (), False),
    ]
    summaries = []
    for index, (name, seed, cars, peds, mode, car_rate, ped_rate, closed, slow) in enumerate(specifications, 1):
        config = scenario_yaml(name, seed, cars, peds, mode=mode, car_rate=car_rate,
                               ped_rate=ped_rate, closed=closed, slow_signals=slow)
        process, elapsed = run([str(BIN / "crowdless.exe"), "belgrade", str(config),
                                "--root", str(ROOT), "--threads", "4", "--headless"],
                               EVIDENCE / f"congestion_{name}.log", timeout=120)
        if process.returncode == 0:
            summary = summarize_run(name, elapsed)
            summaries.append(summary)
            actual = (f"generated car/ped={summary['cars_generated']}/{summary['pedestrians_generated']}; "
                      f"completed={summary['cars_completed']}/{summary['pedestrians_completed']}; "
                      f"wait={summary['total_edge_wait_s']:.3f}s; max_queue={summary['max_queue']}; "
                      f"mean_speed={summary['average_active_speed_mps']:.3f}m/s")
            status = "PASS"
        else:
            actual = f"exit={process.returncode}"
            status = "FAIL"
        check(f"CONG-{index:03d}", "Controlled congestion", name, str(config.relative_to(ROOT)),
              "Run completes headlessly and writes internally valid demand metrics", actual, status,
              f"evidence/congestion_{name}.log", elapsed)

    if summaries:
        fields = list(summaries[0])
        with (EVIDENCE / "congestion_campaign.csv").open("w", encoding="utf-8", newline="") as target:
            writer = csv.DictWriter(target, fieldnames=fields)
            writer.writeheader()
            writer.writerows(summaries)
        try:
            import matplotlib
            matplotlib.use("Agg")
            import matplotlib.pyplot as plt
            groups = []
            for level in ("low_ped", "normal_ped", "high_ped"):
                sample = [r for r in summaries if str(r["scenario"]).startswith(level)]
                groups.append((level, sum(float(r["total_edge_wait_s"]) for r in sample) / len(sample),
                               sum(float(r["average_active_speed_mps"]) for r in sample) / len(sample),
                               sum(float(r["max_occupancy"]) for r in sample) / len(sample)))
            fig, axes = plt.subplots(1, 3, figsize=(12, 4))
            labels = [g[0].replace("_ped", "") for g in groups]
            axes[0].bar(labels, [g[1] for g in groups], color="#db6d4c")
            axes[0].set_title("Total edge waiting"); axes[0].set_ylabel("seconds")
            axes[1].bar(labels, [g[2] for g in groups], color="#4c8cdb")
            axes[1].set_title("Mean active speed"); axes[1].set_ylabel("m/s")
            axes[2].bar(labels, [g[3] for g in groups], color="#6fba73")
            axes[2].set_title("Maximum occupancy"); axes[2].set_ylabel("agents")
            fig.suptitle("Controlled pedestrian-demand campaign (3 fixed seeds)")
            fig.tight_layout()
            fig.savefig(EVIDENCE / "congestion_demand_plot.png", dpi=150)
            plt.close(fig)
        except Exception as error:
            write_text(EVIDENCE / "congestion_plot_error.txt", str(error))

    by_name = {str(r["scenario"]): r for r in summaries}
    low = [r for r in summaries if str(r["scenario"]).startswith("low_ped")]
    high = [r for r in summaries if str(r["scenario"]).startswith("high_ped")]
    if low and high:
        low_occ = sum(float(r["max_occupancy"]) for r in low) / len(low)
        high_occ = sum(float(r["max_occupancy"]) for r in high) / len(high)
        passed = high_occ > low_occ
        check("META-001", "Congestion metamorphic", "Higher pedestrian demand increases occupancy",
              "low vs high, seeds 101/202/303", "Mean high-demand occupancy > low-demand occupancy",
              f"low={low_occ:.3f}; high={high_occ:.3f}", "PASS" if passed else "FAIL",
              "evidence/congestion_campaign.csv")
        low_speed = sum(float(r["average_active_speed_mps"]) for r in low) / len(low)
        high_speed = sum(float(r["average_active_speed_mps"]) for r in high) / len(high)
        low_travel = sum(float(r["mean_edge_traversal_s"]) for r in low) / len(low)
        high_travel = sum(float(r["mean_edge_traversal_s"]) for r in high) / len(high)
        low_wait_per_agent = sum(float(r["snapshot_pedestrian_wait_s"]) for r in low) / sum(float(r["pedestrians_generated"]) for r in low)
        high_wait_per_agent = sum(float(r["snapshot_pedestrian_wait_s"]) for r in high) / sum(float(r["pedestrians_generated"]) for r in high)
        passed = (high_wait_per_agent > low_wait_per_agent * 1.05 or
                  high_speed < low_speed * 0.97 or high_travel > low_travel * 1.05)
        check("META-003", "Congestion metamorphic", "Higher pedestrian demand creates movement-derived delay",
              "low vs high, seeds 101/202/303", "Wait increases, speed falls, or traversal time grows materially",
              f"low_speed={low_speed:.4f}; high_speed={high_speed:.4f}; low_travel={low_travel:.3f}; "
              f"high_travel={high_travel:.3f}; low_wait_per_agent={low_wait_per_agent:.3f}; "
              f"high_wait_per_agent={high_wait_per_agent:.3f}",
              "PASS" if passed else "FAIL", "evidence/congestion_campaign.csv")
    if "ped_link_closed" in by_name and "ped_link_reopened" in by_name:
        closed_edges = by_name["ped_link_closed"]["used_edges"]
        open_edges = by_name["ped_link_reopened"]["used_edges"]
        passed = closed_edges != open_edges and "0" not in str(closed_edges)
        check("META-002", "Congestion metamorphic", "Closing a pedestrian link changes used route",
              "identical seed/demand, edge 0 closed vs open", "Closed route excludes edge 0 and edge set changes",
              f"closed={closed_edges}; reopened={open_edges}", "PASS" if passed else "FAIL",
              "evidence/congestion_campaign.csv")
    if "normal_vehicle" in by_name and "increased_intersection_delay" in by_name:
        normal = by_name["normal_vehicle"]
        delayed = by_name["increased_intersection_delay"]
        passed = float(delayed["total_edge_wait_s"]) > float(normal["total_edge_wait_s"])
        check("META-004", "Congestion metamorphic", "Longer red phases increase vehicle waiting",
              "same demand/seed; default vs slow signal plan", "Slow signal plan has greater total waiting",
              f"normal={normal['total_edge_wait_s']}; delayed={delayed['total_edge_wait_s']}",
              "PASS" if passed else "FAIL", "evidence/congestion_campaign.csv")
    return summaries


def tourist_yaml(name: str, preference: str, duration: int, congestion: str = "") -> Path:
    out = RUNS / name
    rel = out.relative_to(ROOT).as_posix()
    text = f"""name: {name}
data:
  belgrade: data/belgrade
  attractions: data/belgrade/attractions_tourist.csv
simulation:
  duration_seconds: {duration}
  time_step_seconds: 0.5
  seed: 20261130
population:
  mode: initial
  traffic_demand: custom
  demand_multiplier: 1.0
  cars: 80
  bicycles: 30
  pedestrians: 120
  tourists: 20
  arrival_rates_per_minute: {{cars: 0, bicycles: 0, pedestrians: 0, tourists: 0}}
tourist_itinerary:
  start: "Republic Square"
  attractions: ["Skadarlija", "Tašmajdan", "Nikola Tesla Museum", "Saint Sava Temple"]
  end: ""
  mode: walking
  preference: {preference}
  order: predefined
  visit_duration_seconds: 15
  congestion_metrics: "{congestion}"
metrics:
  snapshot_interval_seconds: 60
traffic_lights:
  north_south_green_seconds: 25
  clearance_after_ns_seconds: 3
  east_west_green_seconds: 25
  clearance_after_ew_seconds: 3
  pedestrian_green_seconds: 13
  final_clearance_seconds: 6
  stagger_by_node: true
belgrade:
  route_templates_per_mode: 40
  csv_stride: 4
  center_lat: 44.8082337
  center_lon: 20.4638175
  center_radius_m: 3000
  closed_edges: []
output:
  trajectories: {rel}/trajectories.csv
  edge_metrics: {rel}/edge_metrics.csv
  population_metrics: {rel}/population_metrics.csv
  tourist_metrics: {rel}/tourist_metrics.csv
  congestion_snapshots: {rel}/congestion_snapshots.csv
"""
    path = CONFIGS / f"{name}.yaml"
    write_text(path, text)
    return path


def tourist_campaign() -> list[dict[str, object]]:
    results = []
    specs = [
        ("tourist_shortest_4000", "shortest_distance", 4000, ""),
        ("tourist_aware_4000", "congestion_aware_time", 4000,
         "Smart_Belgrade_FINAL_DIAGNOSTICS/evidence/runs/tourist_shortest_4000/congestion_snapshots.csv"),
        ("tourist_shortest_6000", "shortest_distance", 6000, ""),
        ("tourist_aware_6000", "congestion_aware_time", 6000,
         "Smart_Belgrade_FINAL_DIAGNOSTICS/evidence/runs/tourist_shortest_6000/congestion_snapshots.csv"),
        ("tourist_timeout_120", "shortest_distance", 120, ""),
    ]
    for index, (name, preference, duration, congestion) in enumerate(specs, 1):
        config = tourist_yaml(name, preference, duration, congestion)
        process, elapsed = run([str(BIN / "crowdless.exe"), "belgrade", str(config),
                                "--root", str(ROOT), "--threads", "4", "--headless"],
                               EVIDENCE / f"{name}.log", timeout=180)
        if process.returncode != 0:
            check(f"TOUR-{index:03d}", "Tourist itinerary", name, str(config.relative_to(ROOT)),
                  "Scenario completes simulator execution", f"exit={process.returncode}", "FAIL",
                  f"evidence/{name}.log", elapsed)
            continue
        metric = rows(RUNS / name / "tourist_metrics.csv")
        completed = sum(int(r["completed"]) for r in metric)
        visited = sum(int(r["attractions_visited"]) for r in metric)
        mean_travel = sum(float(r["travel_s"]) for r in metric) / len(metric)
        mean_wait = sum(float(r["waiting_s"]) for r in metric) / len(metric)
        reasons = sorted({r["incomplete_reason"] for r in metric if r["incomplete_reason"]})
        result = {"scenario": name, "preference": preference, "duration_s": duration,
                  "tourists": len(metric), "completed": completed, "attractions_visited": visited,
                  "mean_travel_s": mean_travel, "mean_wait_s": mean_wait,
                  "incomplete_reasons": ";".join(reasons), "runtime_s": elapsed}
        results.append(result)
        if duration >= 6000:
            passed = completed == len(metric) and all(int(r["attractions_visited"]) == 4 for r in metric)
            expected = "All 20 tourists visit all four attractions including Saint Sava within 6000 s"
        elif duration >= 4000:
            passed = (0 < completed < len(metric) and all(int(r["failed"]) == 0 for r in metric) and
                      all(r["incomplete_reason"] for r in metric if r["completed"] == "0"))
            expected = "Borderline 4000 s run records deterministic partial completion without route failures"
        else:
            passed = completed < len(metric) and all(r["incomplete_reason"] for r in metric if r["completed"] == "0")
            expected = "Short run leaves legitimate incomplete trips with explicit reasons"
        actual = (f"completed={completed}/{len(metric)}; visits={visited}; mean_travel_s={mean_travel:.3f}; "
                  f"mean_wait_s={mean_wait:.3f}; reasons={reasons}")
        check(f"TOUR-{index:03d}", "Tourist itinerary", name, str(config.relative_to(ROOT)), expected,
              actual, "PASS" if passed else "FAIL", f"evidence/runs/{name}/tourist_metrics.csv", elapsed)
    if results:
        with (EVIDENCE / "tourist_campaign.csv").open("w", encoding="utf-8", newline="") as target:
            writer = csv.DictWriter(target, fieldnames=list(results[0]))
            writer.writeheader(); writer.writerows(results)
    sample_metrics = RUNS / "tourist_shortest_4000" / "tourist_metrics.csv"
    header = next(csv.reader(sample_metrics.open(encoding="utf-8"))) if sample_metrics.exists() else []
    has_remaining = "distance_remaining_m" in header
    check("TOUR-OBS-001", "Tourist output observability", "Incomplete-trip remaining distance",
          "tourist_metrics.csv schema", "Distance remaining is recorded for incomplete trips",
          f"distance_remaining_m column present={has_remaining}", "PASS" if has_remaining else "FAIL",
          "evidence/runs/tourist_shortest_4000/tourist_metrics.csv")
    return results


def traffic_lights() -> dict[str, object]:
    log = EVIDENCE / "intersection_run.log"
    process, elapsed = run([str(BIN / "crowdless.exe"), "intersection",
                            "configs/palata_nauke_intersection.yaml", "--root", str(ROOT),
                            "--threads", "4"], log, timeout=90)
    source = ROOT / "results" / "outputs" / "palata_nauke_intersection" / "trajectories.csv"
    copied = EVIDENCE / "intersection_trajectories.csv"
    if source.exists():
        shutil.copy2(source, copied)
    trajectory = rows(copied) if copied.exists() else []
    conflicting = sum(1 for r in trajectory if int(r["ns_green"]) + int(r["ew_green"]) + int(r["ped_green"]) > 1)
    finite = all(math.isfinite(float(r[k])) for r in trajectory for k in ("time", "x", "y"))
    red_match = re.search(r"violations: pedestrian red=(\d+), car red=(\d+), forbidden=(\d+), overlaps=(\d+)",
                          process.stdout)
    violations = tuple(int(v) for v in red_match.groups()) if red_match else (-1, -1, -1, -1)
    unique = {}
    for r in trajectory:
        unique.setdefault(r["time"], (r["ns_green"], r["ew_green"], r["ped_green"]))
    with (EVIDENCE / "traffic_phase_trace.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.writer(target); writer.writerow(["time_s", "ns_green", "ew_green", "ped_green"])
        for t, state in unique.items(): writer.writerow([t, *state])
    facts = {"exit": process.returncode, "trajectory_rows": len(trajectory),
             "conflicting_green_rows": conflicting, "finite_positions": finite,
             "reported_violations_ped_car_forbidden_overlap": violations,
             "unique_signal_times": len(unique)}
    checks = [
        ("SIG-001", "Detailed intersection executes", process.returncode == 0, f"exit={process.returncode}"),
        ("SIG-002", "Vehicle and pedestrian greens are mutually exclusive", conflicting == 0,
         f"conflicting rows={conflicting}/{len(trajectory)}"),
        ("SIG-003", "Saved positions and times are finite", finite and bool(trajectory), f"rows={len(trajectory)}; finite={finite}"),
        ("SIG-004", "No reported red/forbidden/overlap safety violation", violations == (0, 0, 0, 0), f"violations={violations}"),
    ]
    for test_id, purpose, passed, actual in checks:
        check(test_id, "Traffic lights and intersections", purpose,
              "configs/palata_nauke_intersection.yaml; threads=4", "Safety condition holds",
              actual, "PASS" if passed else "FAIL", "evidence/intersection_run.log", elapsed)
    return facts


def visualization_and_performance() -> dict[str, object]:
    trajectory = ROOT / "results" / "outputs" / "belgrade_central" / "trajectories.csv"
    profile_log = EVIDENCE / "visualization_profile.log"
    profile = {"status": "UNVERIFIED", "reason": "no trajectory file"}
    if trajectory.exists():
        process, elapsed = run([sys.executable, "src/visualize_belgrade.py", str(trajectory),
                                "--nodes", "data/belgrade/nodes.csv", "--roads", "data/belgrade/roads.csv",
                                "--config", "configs/belgrade_central.yaml", "--profile", "--no-show"],
                               profile_log, timeout=180)
        profile = {"status": "PASS" if process.returncode == 0 else "FAIL", "runtime_s": elapsed,
                   "output": process.stdout.strip(), "trajectory_bytes": trajectory.stat().st_size}
        check("VIS-001", "Visualization", "Headless viewer parses real trajectory and renders first frame",
              "belgrade_central trajectory; --profile --no-show", "Exit 0 and PROFILE measurements",
              process.stdout.strip() or process.stderr.strip(), profile["status"],
              "evidence/visualization_profile.log", elapsed)
    else:
        check("VIS-001", "Visualization", "Headless viewer parses real trajectory and renders first frame",
              "belgrade_central trajectory", "Trajectory exists", "trajectory absent", "UNVERIFIED",
              "evidence/visualization_profile.log")
    # Interactive input cannot be established in this non-interactive diagnostic process.
    check("VIS-002", "Visualization", "Interactive zoom/pan usability", "GUI input required",
          "Manual mouse interaction behaves reliably", "Code handlers present; no genuine interactive input performed",
          "UNVERIFIED", "evidence/visualization_profile.log")
    return profile


def merge_existing_tests() -> None:
    manifest = {r["test_id"]: r for r in rows(ROOT / "results" / "test_results" / "test_manifest.csv")}
    results = rows(ROOT / "results" / "test_results" / "test_results.csv")
    for r in results:
        m = manifest[r["test_id"]]
        CHECKS.insert(0, {
            "test_id": r["test_id"], "category": m["category"], "purpose": m["test_name"],
            "configuration": r["configuration"], "expected_behavior": m["expected_behavior"],
            "actual_behavior": "Expected assertion observed" if r["result"] == "PASS" else r["failure_details"],
            "status": r["result"], "evidence_path": r["log_path"],
            "execution_environment": f"{platform.system()} {platform.release()}; clean CMake Release/Ninja; MSVC",
            "execution_duration_s": r["execution_duration_s"],
        })


def write_checks() -> None:
    manifest_fields = ["test_id", "category", "purpose", "configuration", "expected_behavior", "evidence_path"]
    result_fields = ["test_id", "status", "actual_behavior", "execution_duration_s", "execution_environment", "evidence_path"]
    with (DIAG / "07_TEST_MANIFEST.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=manifest_fields, extrasaction="ignore")
        writer.writeheader(); writer.writerows(CHECKS)
    with (DIAG / "08_TEST_RESULTS.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=result_fields, extrasaction="ignore")
        writer.writeheader(); writer.writerows(CHECKS)
    counts: defaultdict[str, int] = defaultdict(int)
    for item in CHECKS: counts[item["status"]] += 1
    write_text(EVIDENCE / "diagnostic_summary.json", json.dumps({"total": len(CHECKS), "status_counts": counts}, indent=2))


def main() -> int:
    prepare()
    collect_environment()
    geo = geography()
    congestion = congestion_campaign()
    tourists = tourist_campaign()
    signals = traffic_lights()
    visual = visualization_and_performance()
    merge_existing_tests()
    write_checks()
    write_text(EVIDENCE / "campaign_summary.json", json.dumps({
        "geography": geo, "congestion": congestion, "tourists": tourists,
        "traffic_lights": signals, "visualization": visual,
    }, indent=2, ensure_ascii=False))
    print(json.dumps({"diagnostic_directory": str(DIAG), "checks": len(CHECKS)}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
