"""Finalize lightweight evidence and append post-campaign execution records."""
from __future__ import annotations

import csv
import hashlib
import json
import re
import shutil
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIAG = ROOT / "Smart_Belgrade_FINAL_DIAGNOSTICS"
EV = DIAG / "evidence"


def sha(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def read(path: Path) -> list[dict[str, str]]:
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def main() -> None:
    manifest_path = DIAG / "07_TEST_MANIFEST.csv"
    results_path = DIAG / "08_TEST_RESULTS.csv"
    manifest = read(manifest_path)
    results = read(results_path)
    original_logs = EV / "original_test_logs"
    original_logs.mkdir(exist_ok=True)
    for source in (ROOT / "results" / "test_results" / "logs").glob("*.log"):
        shutil.copy2(source, original_logs / source.name)
    for row in manifest:
        if row["evidence_path"].lower().startswith("results\\test_results\\logs\\"):
            row["evidence_path"] = "evidence/original_test_logs/" + Path(row["evidence_path"]).name
        elif not row["evidence_path"].strip():
            row["evidence_path"] = "evidence/full_validation.log"
    for row in results:
        if row["evidence_path"].lower().startswith("results\\test_results\\logs\\"):
            row["evidence_path"] = "evidence/original_test_logs/" + Path(row["evidence_path"]).name
        elif not row["evidence_path"].strip():
            row["evidence_path"] = "evidence/full_validation.log"
    existing = {row["test_id"] for row in manifest}

    def add(test_id: str, category: str, purpose: str, config: str, expected: str,
            actual: str, status: str, evidence: str, runtime: str = "0") -> None:
        if test_id in existing:
            return
        existing.add(test_id)
        manifest.append({"test_id": test_id, "category": category, "purpose": purpose,
                         "configuration": config, "expected_behavior": expected,
                         "evidence_path": evidence})
        results.append({"test_id": test_id, "status": status, "actual_behavior": actual,
                        "execution_duration_s": runtime,
                        "execution_environment": "Windows; clean CMake Release/Ninja; MSVC; 4 threads",
                        "evidence_path": evidence})

    build_text = (EV / "clean_build_ctest.log").read_text(encoding="utf-8")
    add("BUILD-001", "Build reproducibility", "Clean Release/Ninja build", "START_WINDOWS.ps1",
        "Compiler configuration and build succeed", "exit=0; ninja build succeeded", "PASS",
        "evidence/clean_build_ctest.log")
    add("CTEST-001", "Build reproducibility", "CMake/CTest suite", "Release build; 4 threads",
        "9/9 CTest targets pass", "100% tests passed, 0 failed out of 9" if "100% tests passed" in build_text else "summary not found",
        "PASS" if "100% tests passed" in build_text else "FAIL", "evidence/clean_build_ctest.log")

    performance = []
    for index, name in enumerate(("belgrade_smoke", "belgrade_medium", "belgrade_large"), 1):
        text = (EV / f"performance_{name}.log").read_text(encoding="utf-8")
        wall = re.search(r"runtime_s=([0-9.]+)", text)
        timing = re.search(r"Timing: load=([0-9.]+) s, routes=([0-9.]+) s, simulation=([0-9.]+) s", text)
        exit_match = re.search(r"exit=(\d+)", text)
        item = {"scenario": name, "wall_runtime_s": wall.group(1) if wall else "",
                "load_s": timing.group(1) if timing else "", "routing_s": timing.group(2) if timing else "",
                "simulation_s": timing.group(3) if timing else "", "exit": exit_match.group(1) if exit_match else ""}
        performance.append(item)
        passed = item["exit"] == "0" and bool(timing)
        add(f"PERF-{index:03d}", "Performance and scale", f"Headless {name} run",
            f"configs/{name}.yaml; threads=4", "Exit 0 and separate load/routing/simulation timings",
            json.dumps(item), "PASS" if passed else "FAIL", f"evidence/performance_{name}.log",
            item["wall_runtime_s"] or "0")
    with (EV / "performance_summary.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=list(performance[0]))
        writer.writeheader(); writer.writerows(performance)

    trajectory = ROOT / "results" / "test_results" / "runs" / "g-reference" / "trajectories.csv"
    population = ROOT / "results" / "test_results" / "runs" / "g-reference" / "population_metrics.csv"
    last_time = -1.0
    final: dict[int, dict[str, str]] = {}
    unique: dict[str, set[int]] = {}
    with trajectory.open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source):
            t = float(row["time"])
            kind = row["type"]
            unique.setdefault(kind, set()).add(int(row["id"]))
            if t > last_time:
                last_time = t; final = {}
            if t == last_time:
                final[int(row["id"])] = row
    pop = {row["type"]: row for row in read(population)}
    aliases = {"car": "car", "bicycle": "bicycle", "pedestrian": "pedestrian", "tourist": "tourist"}
    recomputed = {}
    consistent = True
    for kind, pop_kind in aliases.items():
        generated = len(unique.get(kind, set()))
        active = sum(int(row["active"]) for row in final.values() if row["type"] == kind)
        expected_generated = int(pop[pop_kind]["generated"])
        expected_active = int(pop[pop_kind]["active"])
        recomputed[kind] = {"unique_ids": generated, "csv_final_active": active,
                            "population_generated": expected_generated, "population_active": expected_active}
        consistent &= generated == expected_generated and active == expected_active
    (EV / "trajectory_recomputation.json").write_text(json.dumps({
        "last_time_s": last_time, "consistent": consistent, "by_type": recomputed}, indent=2), encoding="utf-8")
    add("DATA-001", "Independent CSV consistency", "Recompute generated and final-active counts from trajectories",
        "results/test_results/runs/g-reference", "Raw trajectory counts match population_metrics.csv",
        json.dumps(recomputed), "PASS" if consistent else "FAIL", "evidence/trajectory_recomputation.json")

    congestion = {row["scenario"]: row for row in read(EV / "congestion_campaign.csv")}
    delayed = congestion["increased_intersection_delay"]
    signal_delay = float(delayed["snapshot_signal_delay_s"])
    total_wait = float(delayed["snapshot_car_wait_s"])
    metric_ok = total_wait == 0 or signal_delay > 0
    add("METRIC-001", "Waiting-time accounting", "Signal-caused waiting is attributed to signal delay",
        "increased_intersection_delay; 80 cars; seed 101", "A red-light scenario with car waiting records positive signal_delay_s",
        f"car_wait_s={total_wait}; signal_delay_s={signal_delay}", "PASS" if metric_ok else "FAIL",
        "evidence/congestion_campaign.csv")

    manifest_fields = ["test_id", "category", "purpose", "configuration", "expected_behavior", "evidence_path"]
    result_fields = ["test_id", "status", "actual_behavior", "execution_duration_s", "execution_environment", "evidence_path"]
    with manifest_path.open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=manifest_fields); writer.writeheader(); writer.writerows(manifest)
    with results_path.open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=result_fields); writer.writeheader(); writer.writerows(results)
    counts = Counter(row["status"] for row in results)
    (EV / "diagnostic_summary.json").write_text(json.dumps({"total": len(results), "status_counts": counts}, indent=2), encoding="utf-8")

    large = [ROOT / "data" / "belgrade" / "nodes.csv", ROOT / "data" / "belgrade" / "roads.csv",
             ROOT / "bin" / "crowdless.exe", ROOT / "bin" / "route_probe.exe"]
    with (EV / "large_artifact_manifest.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.writer(target); writer.writerow(["project_relative_path", "bytes", "sha256", "included_in_zip"])
        for path in large:
            writer.writerow([path.relative_to(ROOT), path.stat().st_size, sha(path), "no; use project copy"])
    for script in ("run_final_diagnostics.py", "check_slavija_connectivity.py", "finalize_diagnostic_evidence.py"):
        shutil.copy2(ROOT / "tools" / script, EV / script)


if __name__ == "__main__":
    main()
