"""Monte Carlo campaign for the visiting order: train, optimize, evaluate.

1. Training: one simulation per training seed. `crowdless matrix` turns the
   congestion of each run into one travel-time matrix, so a seed is a scenario.
2. Optimization: `optimize_route` compares the methods for every lambda.
3. Evaluation: the predefined route and every route the optimizer found are
   simulated on seeds that were not used in training.

Reads a config such as configs/hpc/optimization_central.yaml and writes to its
`output` folder:
  matrices/seed_*.csv   one travel-time matrix per training seed
  optimization.csv      all methods and lambdas (written by optimize_route)
  evaluation.csv        one row per (route, evaluation seed)
  evaluation_summary.csv  mean over the evaluation seeds per route

Finished simulations are reused, unless --fresh is given or their config changed.

Usage (from the project root):
  python tools/optimization_campaign.py configs/hpc/optimization_central.yaml [--jobs N] [--threads N]
Set SMART_BELGRADE_BIN to the folder with the programs if it is not bin/.
"""
from __future__ import annotations

import argparse
import csv
import json
import os
import re
import statistics
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(os.environ.get("SMART_BELGRADE_BIN", str(ROOT / "bin"))).resolve()
EXE = ".exe" if os.name == "nt" else ""


def read_flat_yaml(path: Path) -> dict:
    """Top-level `key: value` and `key: [a, b]` lines, which is all these configs use."""
    values: dict = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        match = re.match(r"(\w+):\s*([^#]*)", line)
        if not match:
            continue
        key, value = match.group(1), match.group(2).strip()
        if value.startswith("["):
            values[key] = [item.strip() for item in value.strip("[]").split(",") if item.strip()]
        else:
            values[key] = value
    return values


def replace_line(text: str, key: str, value: str) -> str:
    """Sets one key of the scenario YAML, keeping its indentation. The key must occur once."""
    text, count = re.subn(rf"(?m)^(\s*{key}:)[^\n]*$", lambda m: f"{m.group(1)} {value}", text)
    if count != 1:
        raise RuntimeError(f"expected exactly one '{key}:' in the scenario, found {count}")
    return text


def scenario_text(template: str, name: str, seed: int, run_dir: str, stops: list[str] | None = None,
                  preference: str = "shortest_distance", congestion: str = "") -> str:
    text = replace_line(template, "name", name)
    text = replace_line(text, "seed", str(seed))
    text = replace_line(text, "preference", preference)
    text = replace_line(text, "congestion_metrics", f'"{congestion}"')
    if stops is not None:
        text = re.sub(r"(?m)^(\s+attractions:\s*)\[[^\n]*$", lambda m: f"{m.group(1)}[{', '.join(stops)}]", text)
    text = text[:re.search(r"(?m)^output:", text).start()]
    outputs = {"trajectories": "csv", "edge_metrics": "csv", "population_metrics": "csv",
               "tourist_metrics": "csv", "congestion_snapshots": "csv", "run_summary": "json"}
    return text + "output:\n" + "".join(f"  {key}: {run_dir}/{key}.{ext}\n" for key, ext in outputs.items())


def call(program: str, *arguments: str) -> str:
    process = subprocess.run([str(BIN / f"{program}{EXE}"), *arguments, "--root", str(ROOT)], cwd=ROOT,
                             capture_output=True, text=True, encoding="utf-8", errors="replace")
    # Code 3 of `matrix`: some pairs have no route. The optimizer treats them as infeasible.
    if process.returncode != 0 and not (arguments[0] == "matrix" and process.returncode == 3):
        raise RuntimeError(f"{program} {' '.join(arguments)} failed: {process.stderr or process.stdout}")
    return process.stdout


class Campaign:
    def __init__(self, config_path: Path, threads: int, fresh: bool):
        self.config_path, self.threads, self.fresh = config_path, threads, fresh
        self.config = read_flat_yaml(config_path)
        self.train_seeds = [int(seed) for seed in self.config["train_seeds"]]
        self.eval_seeds = [int(seed) for seed in self.config["eval_seeds"]]
        if set(self.train_seeds) & set(self.eval_seeds):
            raise SystemExit("train_seeds and eval_seeds must not overlap")
        if len(self.train_seeds) < 2:
            raise SystemExit("at least two training seeds are needed for a standard deviation")
        self.out = self.config["output"]
        self.template = (ROOT / self.config["scenario"]).read_text(encoding="utf-8")

    def simulate(self, name: str, seed: int, **changes) -> Path:
        run_dir = f"{self.out}/runs/{name}"
        text = scenario_text(self.template, name, seed, run_dir, **changes)
        config = ROOT / run_dir / "config.yaml"
        summary = ROOT / run_dir / "run_summary.json"
        if not self.fresh and summary.exists() and config.read_text(encoding="utf-8") == text:
            print(f"  {name}: reused")
            return ROOT / run_dir
        config.parent.mkdir(parents=True, exist_ok=True)
        summary.unlink(missing_ok=True)
        config.write_text(text, encoding="utf-8")
        call("crowdless", "belgrade", str(config), "--headless", "--threads", str(self.threads))
        print(f"  {name}: done", flush=True)
        return ROOT / run_dir

    def snapshots(self, seed: int) -> str:
        return f"{self.out}/runs/train_{seed}/congestion_snapshots.csv"

    def make_matrix(self, seed: int) -> None:
        # No simulation runs here. The seed only has to differ from the training
        # seed (policy `historical`), so an evaluation seed is written down.
        matrix = f"{self.out}/matrices/seed_{seed}.csv"
        text = scenario_text(self.template, f"matrix_{seed}", self.eval_seeds[0], f"{self.out}/matrices",
                             preference="congestion_aware_time", congestion=self.snapshots(seed))
        config = ROOT / self.out / "runs" / f"train_{seed}" / "matrix.yaml"
        config.write_text(text + f"  matrix: {matrix}\n", encoding="utf-8")
        call("crowdless", "matrix", str(config), "--threads", str(self.threads))

    def evaluate(self, number: int, stops: list[str], seed: int) -> dict:
        # All routes use the same path preference and the same congestion input,
        # so the results differ only by the visiting order.
        run_dir = self.simulate(f"eval_route{number}_{seed}", seed, stops=stops,
                                preference="congestion_aware_time",
                                congestion=self.snapshots(self.train_seeds[0]))
        with (run_dir / "tourist_metrics.csv").open(encoding="utf-8", newline="") as source:
            tourists = list(csv.DictReader(source))
        done = [t for t in tourists if t["completed"] == "1"]
        summary = json.loads((run_dir / "run_summary.json").read_text(encoding="utf-8"))

        def mean(key: str) -> float | str:
            return statistics.mean(float(t[key]) for t in done) if done else ""

        # Averages cover completed tours only; completed_percent shows what they leave out.
        return {"route_id": number, "seed": seed, "tourists": len(tourists),
                "completed_percent": 100 * len(done) / len(tourists) if tourists else 0,
                "travel_s": mean("travel_s"), "waiting_s": mean("waiting_s"),
                "distance_m": mean("distance_total_m"), "wall_s": summary["timing_s"]["wall"]}


def write_csv(path: Path, rows: list[dict]) -> None:
    with path.open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("config", type=Path)
    parser.add_argument("--jobs", type=int, default=1, help="simulations at the same time")
    parser.add_argument("--threads", type=int, default=4, help="OpenMP threads per simulation")
    parser.add_argument("--fresh", action="store_true", help="repeat finished simulations")
    args = parser.parse_args()
    campaign = Campaign(args.config.resolve(), args.threads, args.fresh)
    out = ROOT / campaign.out
    matrices = out / "matrices"
    matrices.mkdir(parents=True, exist_ok=True)

    with ThreadPoolExecutor(args.jobs) as pool:
        print(f"training: {len(campaign.train_seeds)} seeds")
        list(pool.map(lambda seed: campaign.simulate(f"train_{seed}", seed), campaign.train_seeds))
        for stale in matrices.glob("seed_*.csv"):  # every CSV here counts as a scenario
            stale.unlink()
        for seed in campaign.train_seeds:
            campaign.make_matrix(seed)

        print(call("optimize_route", str(campaign.config_path)))
        with (out / "optimization.csv").open(encoding="utf-8", newline="") as source:
            results = [row for row in csv.DictReader(source) if row["feasible"] == "1"]
        # Route 0 is the predefined order; equal routes are simulated once.
        found: dict[str, list[str]] = {}
        for row in sorted(results, key=lambda row: row["method"] != "baseline"):
            found.setdefault(row["route"], []).append(f"{row['method']} (lambda {row['lambda']})")
        if not found:
            raise SystemExit("the optimizer found no feasible route")
        routes = list(found)
        print(f"evaluation: {len(routes)} routes x {len(campaign.eval_seeds)} seeds")
        tasks = [(number, route.split(" > ")[1:-1], seed)
                 for number, route in enumerate(routes) for seed in campaign.eval_seeds]
        rows = list(pool.map(lambda task: campaign.evaluate(*task), tasks))

    write_csv(out / "evaluation.csv", rows)
    summary = []
    for number, route in enumerate(routes):
        group = [row for row in rows if row["route_id"] == number]
        entry = {"route_id": number, "seeds": len(group),
                 "completed_percent": statistics.mean(row["completed_percent"] for row in group)}
        for key in ("travel_s", "waiting_s", "distance_m"):
            values = [row[key] for row in group if row[key] != ""]
            entry[key] = statistics.mean(values) if values else ""
        times = [row["travel_s"] for row in group if row["travel_s"] != ""]
        entry["travel_sd_over_seeds_s"] = statistics.pstdev(times) if times else ""
        entry["route"] = route
        entry["found_by"] = "; ".join(found[route])
        summary.append(entry)
        print({key: round(value, 1) if isinstance(value, float) else value for key, value in entry.items()})
    write_csv(out / "evaluation_summary.csv", summary)
    print(f"output: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
