"""Replay frozen Task 4 itineraries in the full simulator, with paired fresh seeds."""
import argparse
import datetime
import math
import os
from pathlib import Path
import re
import statistics as st
import subprocess

from benchmark_hpc import read, write

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "configs/hpc/task5_routes.yaml"
SCORES = ROOT / "results/figures/task4/route_scores.csv"
METHODS = ("baseline", "exact", "nearest_neighbor")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def routes():
    chosen = {}
    for r in read(SCORES):
        if (r["split"], r["stops"], r["criterion"], r["weight"]) == ("train", "5", "cvar95", "1"):
            require(r["method"] not in chosen, "duplicate training result")
            chosen[r["method"]] = r["route"].split(" > ")
    base = chosen["baseline"]
    require(len(base) == len(set(base)) == 7 and chosen["exact"] == chosen["two_opt"], "unexpected Task 4 routes")
    for method in METHODS:
        order = chosen[method]
        require(order[0] == base[0] and order[-1] == base[-1] and sorted(order) == sorted(base), method)
    return chosen


def summarize(out, chosen, template):
    def setting(key):
        value, = re.findall(r"^  " + key + r": (\d+)$", template, re.M)
        return int(value)

    n, count, limit = setting("scenarios"), setting("tourists"), setting("deadline_s")
    master, first = setting("master_seed"), setting("seed")
    pairs, summary, matrices, inputs, base_means = [], [], [], [], []
    for method in METHODS:
        folder = out / method
        observations = read(folder / "scenarios.csv")
        agents = read(folder / "tourists.csv")
        require(len(observations) == n and len(agents) == n * count, "incomplete export")
        order = chosen[method]
        times, estimates, differences = [], [], []
        completed = generated = late = 0
        for i, row in enumerate(observations):
            group = [a for a in agents if int(a["scenario_id"]) == i]
            ids = sorted(int(a["agent_id"]) for a in group)
            require(len(group) == len(set(ids)) == count and int(row["tourists"]) == count, "tourist count")
            u = [v for k, v in row.items() if k.startswith("u_")]
            require(len(u) == 9 and int(row["input_seed"]) == master and int(row["scenario_id"]) == i
                    and int(row["scenario_seed"]) == first+i and float(row["deadline_s"]) == limit, "seed or model")
            if method == "baseline":
                inputs.append((u, ids))
                legs = read(folder / row["matrix"])
                matrices.append({(e["from_name"], e["to_name"]): float(e["estimated_s"])
                                 for e in legs if e["found"] == "1"})
            require((u, ids) == inputs[i], "unpaired scenario")
            estimate = sum(matrices[i][leg] for leg in zip(order, order[1:]))
            require(math.isfinite(estimate) and estimate >= 0, "missing matrix estimate")
            estimates.append(estimate)
            done = [a for a in group if a["completed"] == "1"]
            generated += sum(int(a["generated"]) for a in group)
            completed += len(done)
            require(len(done) == int(row["completed_tourists"]) and
                    all(a["generated"] == "1" for a in done), "completion mismatch")
            mean = None
            if len(done) == count:
                mean = st.mean(float(a["travel_s"]) for a in done)
                require(math.isclose(mean, float(row["travel_s"]), abs_tol=1e-7), "mean mismatch")
                times.append(mean)
                late += sum(float(a["travel_s"]) > limit for a in done)
            else:
                require(not row["travel_s"], "censored duration reported as complete")
            if method == "baseline":
                base_means.append(mean)
            if mean is not None and base_means[i] is not None:
                differences.append(mean - base_means[i])
            pairs.append(dict(method=method, seed=first+i, completed=len(done), matrix_s=estimate,
                              simulator_s=mean, late=int(mean > limit) if mean is not None else None))
        complete = len(times) == n
        paired = len(differences) == n
        summary.append(dict(method=method, n=n, full_groups=len(times), planned=n*count, generated=generated,
                            completed=completed, completed_pct=100*completed/(n*count), deadline_s=limit,
                            mean_s=st.mean(times) if complete else None, sd_s=st.pstdev(times) if complete else None,
                            p_late=sum(t > limit for t in times)/n if complete else None,
                            individual_p_late=late/(n*count) if complete else None, matrix_s=st.mean(estimates),
                            full_minus_matrix_s=st.mean(times)-st.mean(estimates) if complete else None,
                            delta_vs_base_s=st.mean(differences) if paired else None,
                            paired_se_s=st.stdev(differences)/math.sqrt(n) if paired else None))
    write(out / "paired.csv", pairs)
    write(out / "summary.csv", summary)
    print((out / "summary.csv").read_text(encoding="utf8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=Path("build-task5-clean"))
    args = parser.parse_args()
    exe = args.build.resolve() / ("profile_hpc.exe" if os.name == "nt" else "profile_hpc")
    chosen = routes()
    template = CONFIG.read_text(encoding="utf8")
    key = "  attractions: [" + ", ".join(chosen["baseline"][1:-1]) + "]"
    require(template.count(key) == 1 and "  optimize: false" in template, "unexpected template")
    out = ROOT / "results/outputs" / datetime.datetime.now().strftime("task5_%Y%m%d_%H%M%S_%f")
    out.mkdir(parents=True, exist_ok=False)
    print(out, flush=True)
    for name in METHODS:
        cfg = out / (name + ".yaml")
        line = "  attractions: [" + ", ".join(chosen[name][1:-1]) + "]"
        cfg.write_text(template.replace(key, line), encoding="utf8")
        print(name, flush=True)
        subprocess.run([exe, cfg.relative_to(ROOT), (out / name).relative_to(ROOT)], cwd=ROOT, check=True)
    summarize(out, chosen, template)


if __name__ == "__main__":
    main()
