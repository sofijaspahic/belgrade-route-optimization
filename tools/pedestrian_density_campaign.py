"""Controlled pedestrian density campaign (validates the SB-FINAL-001 fix).

Runs the real simulator on a 600 m two-way footway (tests/data/corridor_network,
30 segments of 20 m, 2 m assumed width) at increasing pedestrian demand, with
the Weidmann speed-density model on and off, over several fixed seeds.

Writes results/density_validation/:
  density_campaign.csv      one row per (model, demand, seed)
  density_summary.csv       mean over seeds per (model, demand)
  speed_density_samples.csv snapshot rows (density, measured mean speed)
  density_campaign.png      plots (if matplotlib is installed)

Exit code 1 if, with the model on, normalized pedestrian speed does not fall
monotonically with demand or the highest demand is not clearly slower.

Usage (from the project root):
  python tools/pedestrian_density_campaign.py [--quick]
Set SMART_BELGRADE_BIN to the folder with crowdless(.exe) if it is not bin/.
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import os
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(os.environ.get("SMART_BELGRADE_BIN", str(ROOT / "bin")))
EXE = ".exe" if os.name == "nt" else ""
NETWORK = "tests/data/corridor_network"
OUT = ROOT / "results" / "density_validation"
WARM_UP_S = 200.0


def config_text(name: str, rate: float, seed: int, model_on: bool, duration: float) -> str:
    out = f"results/density_validation/runs/{name}"
    pedestrians = int(math.ceil(rate * duration / 60.0))
    return f"""name: {name}
data:
  belgrade: {NETWORK}
  attractions: tests/data/tourist_attractions.csv
simulation:
  duration_seconds: {duration}
  time_step_seconds: 0.25
  seed: {seed}
population:
  mode: dynamic
  traffic_demand: custom
  demand_multiplier: 1.0
  cars: 0
  bicycles: 0
  pedestrians: {pedestrians}
  tourists: 0
  arrival_rates_per_minute: {{cars: 0, bicycles: 0, pedestrians: {rate}, tourists: 0}}
  speed_mps:
    pedestrians: {{mean: 1.34, stddev: 0.1, min: 0.8, max: 1.8}}
pedestrian_flow:
  enabled: {"true" if model_on else "false"}
metrics:
  snapshot_interval_seconds: 30
belgrade:
  route_templates_per_mode: 40
  csv_stride: 4
  closed_edges: []
output:
  trajectories: {out}/trajectories.csv
  edge_metrics: {out}/edge_metrics.csv
  population_metrics: {out}/population_metrics.csv
  tourist_metrics: {out}/tourist_metrics.csv
  congestion_snapshots: {out}/congestion_snapshots.csv
  run_summary: {out}/run_summary.json
"""


def run(name: str, rate: float, seed: int, model_on: bool, duration: float) -> dict:
    config = OUT / "configs" / f"{name}.yaml"
    config.parent.mkdir(parents=True, exist_ok=True)
    config.write_text(config_text(name, rate, seed, model_on, duration), encoding="utf-8")
    process = subprocess.run([str(BIN / f"crowdless{EXE}"), "belgrade", str(config), "--root", str(ROOT),
                              "--headless", "--threads", "2"], cwd=ROOT, capture_output=True, text=True,
                             encoding="utf-8", errors="replace", timeout=900)
    if process.returncode != 0:
        raise RuntimeError(f"{name} failed: {process.stderr or process.stdout}")
    run_dir = OUT / "runs" / name
    summary = json.loads((run_dir / "run_summary.json").read_text(encoding="utf-8"))
    people = speed_sum = density_sum = 0.0
    traversals = delay_sum = 0.0
    samples = []
    with (run_dir / "congestion_snapshots.csv").open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source):
            if float(row["time_s"]) < WARM_UP_S:
                continue
            count = int(row["pedestrians"])
            if count > 0:
                # Each directed edge row: people on it, their mean speed and the
                # density of the whole physical segment they share.
                people += count
                speed_sum += count * float(row["pedestrian_mean_speed_mps"])
                density_sum += count * float(row["pedestrian_density_per_m2"])
                samples.append((float(row["pedestrian_density_per_m2"]), float(row["pedestrian_mean_speed_mps"]), count))
            n = int(row["pedestrian_traversals"])
            if n > 0:
                traversals += n
                delay_sum += n * float(row["pedestrian_delay_s"])
    return {
        "model": "weidmann" if model_on else "off", "rate_per_min": rate, "seed": seed,
        "generated": summary["population"]["pedestrians"]["generated"],
        "completed": summary["population"]["pedestrians"]["completed"],
        "experienced_density_per_m2": density_sum / people if people else 0.0,
        "mean_speed_mps": speed_sum / people if people else 0.0,
        "mean_delay_per_20m_s": delay_sum / traversals if traversals else 0.0,
        "crowd_slowdown_agent_s": summary["delays_agent_s"]["pedestrian_crowd_slowdown"],
        "simulation_s": summary["timing_s"]["simulation"],
        "_samples": samples,
    }


def weidmann(rho: float) -> float:
    if rho <= 0:
        return 1.0
    if rho >= 5.4:
        return 0.05
    return max(0.05, 1 - math.exp(-1.913 * (1 / rho - 1 / 5.4)))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--quick", action="store_true", help="fewer levels and one seed (CI smoke)")
    args = parser.parse_args()
    # A 2 m footway carries roughly 150-250 persons/min in this layout; the top
    # level is a deliberate overload.
    rates = [30, 120, 240] if args.quick else [30, 60, 120, 180, 240, 360]
    seeds = [101] if args.quick else [101, 202, 303]
    duration = 400.0 if args.quick else 600.0
    rows = []
    for model_on in (True, False):
        for rate in rates:
            for seed in seeds:
                name = f"{'weidmann' if model_on else 'off'}_r{rate}_s{seed}"
                row = run(name, rate, seed, model_on, duration)
                rows.append(row)
                print(f"{name:24s} density={row['experienced_density_per_m2']:.3f}/m2 "
                      f"speed={row['mean_speed_mps']:.3f} m/s delay/20m={row['mean_delay_per_20m_s']:.2f} s")
    OUT.mkdir(parents=True, exist_ok=True)
    fields = [key for key in rows[0] if not key.startswith("_")]
    with (OUT / "density_campaign.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=fields)
        writer.writeheader()
        writer.writerows({key: row[key] for key in fields} for row in rows)
    summary = []
    for model in ("weidmann", "off"):
        for rate in rates:
            group = [row for row in rows if row["model"] == model and row["rate_per_min"] == rate]
            summary.append({
                "model": model, "rate_per_min": rate, "seeds": len(group),
                "experienced_density_per_m2": statistics.mean(r["experienced_density_per_m2"] for r in group),
                "mean_speed_mps": statistics.mean(r["mean_speed_mps"] for r in group),
                "speed_stdev_over_seeds": statistics.pstdev(r["mean_speed_mps"] for r in group),
                "mean_delay_per_20m_s": statistics.mean(r["mean_delay_per_20m_s"] for r in group),
                "weidmann_reference_speed_mps": 1.34 * weidmann(
                    statistics.mean(r["experienced_density_per_m2"] for r in group)),
            })
    with (OUT / "density_summary.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=list(summary[0]))
        writer.writeheader()
        writer.writerows(summary)
    with (OUT / "speed_density_samples.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.writer(target)
        writer.writerow(["model", "rate_per_min", "seed", "density_per_m2", "mean_speed_mps", "pedestrians"])
        for row in rows:
            for density, speed, count in row["_samples"]:
                writer.writerow([row["model"], row["rate_per_min"], row["seed"], density, speed, count])

    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        figure, axes = plt.subplots(1, 2, figsize=(11, 4.2))
        for model, colour in (("weidmann", "#c2410c"), ("off", "#64748b")):
            group = [row for row in summary if row["model"] == model]
            axes[0].plot([r["rate_per_min"] for r in group], [r["mean_speed_mps"] for r in group],
                         marker="o", color=colour, label=f"model {model}")
        axes[0].set_xlabel("pedestrian demand [persons/min]")
        axes[0].set_ylabel("mean walking speed [m/s]")
        axes[0].set_title("Speed vs demand (600 m footway, 3 seeds)")
        axes[0].set_ylim(bottom=0)
        axes[0].legend()
        points = [(d, s) for row in rows if row["model"] == "weidmann" for d, s, _ in row["_samples"]]
        axes[1].scatter([p[0] for p in points], [p[1] for p in points], s=6, alpha=0.25, color="#c2410c",
                        label="simulated segments")
        grid = [i / 100 for i in range(1, 400)]
        axes[1].plot(grid, [1.34 * weidmann(x) for x in grid], color="#111827", label="Weidmann (1993)")
        axes[1].set_xlabel("pedestrian density [persons/m²]")
        axes[1].set_ylabel("mean speed on segment [m/s]")
        axes[1].set_title("Fundamental diagram check")
        axes[1].set_xlim(0, 4)
        axes[1].set_ylim(0, 2)
        axes[1].legend()
        figure.tight_layout()
        figure.savefig(OUT / "density_campaign.png", dpi=130)
    except ImportError:
        print("matplotlib not installed: plot skipped")

    model_rows = [row for row in summary if row["model"] == "weidmann"]
    speeds = [row["mean_speed_mps"] for row in model_rows]
    monotonic = all(b < a + 1e-9 for a, b in zip(speeds, speeds[1:]))
    clear_drop = speeds[-1] < 0.85 * speeds[0]
    print(f"model on: speeds by demand {['%.3f' % s for s in speeds]} monotonic={monotonic} clear_drop={clear_drop}")
    return 0 if monotonic and clear_drop else 1


if __name__ == "__main__":
    sys.exit(main())
