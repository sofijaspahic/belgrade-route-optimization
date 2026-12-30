"""Build both fixed campaigns offline from recorded sessions. Never run simulations."""
import argparse
import base64
import csv
import json
import math
import re
import sys
from collections import defaultdict
from datetime import datetime
from pathlib import Path
from statistics import mean, median, stdev, variance

ROOT = Path(__file__).resolve().parents[1]
DASH = ROOT / "dashboard"
METHODS = ["plain", "antithetic", "stratified"]
SESSIONS = {
    "extended": ROOT / "results/outputs/final_extended_20261228_001157/session_20261228_001157_729769",
    "standard": ROOT / "results/outputs/final_standard_20261227_170339/session_20261227_170339_651128",
}
missing = []


def rel(path):
    try:
        return path.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        return path.as_posix()


def number(text):
    try:
        value = float(text)
    except (TypeError, ValueError):
        return text if text else None
    if not math.isfinite(value):
        return None
    return int(value) if value.is_integer() and abs(value) < 1e15 else value


def load(path):
    if not path or not path.is_file():
        missing.append(rel(path) if path else "?")
        return []
    with path.open(encoding="utf-8-sig", newline="") as source:
        return [{k: number(v) for k, v in row.items()} for row in csv.DictReader(source)]


def pick(rows, *keys):
    return [{k: r.get(k) for k in keys} for r in rows]


def environment(folder):
    path = folder / "environment.json"
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}


def risk(values, weights, deadline):
    """Weighted mean, VaR95 and CVaR95 with the same definitions as tools/final_checks.py."""
    total = sum(weights)
    pairs = sorted((v, w / total) for v, w in zip(values, weights))
    mass = 0
    for var, w in pairs:
        mass += w
        if mass >= .95 - 1e-12:
            break
    tail, left = 0, .05
    for v, w in reversed(pairs):
        take = min(w, left)
        tail += take * v
        left -= take
        if left <= 1e-15:
            break
    return dict(mean=sum(v * w for v, w in pairs), late=sum(w for v, w in pairs if v > deadline),
                var95=var, cvar95=tail / .05, n=len(pairs))


def histogram(values, weights, low, high, width):
    total = sum(weights)
    bins = [0.0] * round((high - low) / width)
    for v, w in zip(values, weights):
        bins[min(len(bins) - 1, max(0, int((v - low) // width)))] += w / total
    return dict(low=low, width=width, mass=[round(b, 6) for b in bins])


def scaling(session, campaign):
    rows = load(session / "scaling.csv")
    bench = load(session / "benchmark.csv")
    phases = load(session / "phases.csv")
    src = rel(session / "scaling.csv")
    series = []

    def detail(n, p):
        runs = [b for b in bench if b["series"] == "A" and b["n"] == n and b["p"] == p]
        network = [f["elapsed_time_s"] for f in phases if f["id"] in {r["id"] for r in runs} and f["phase"] == "network"]
        if not runs:
            return {}
        return dict(scenario_mean=median(r["scenario_mean_s"] for r in runs),
                    imbalance=median(r["imbalance"] for r in runs), network=median(network) if network else None)

    for n in sorted({r["n"] for r in rows if r["series"] == "A"}):
        points = [dict(p=r["p"], reps=r["reps"], block=r["batch_s"], block_min=r["batch_min_s"], block_max=r["batch_max_s"],
                       total=r["total_s"], total_min=r["total_min_s"], total_max=r["total_max_s"], **detail(n, r["p"]))
                  for r in sorted(rows, key=lambda r: r["p"]) if r["series"] == "A" and r["n"] == n]
        series.append(dict(id=f"main-{n}", n=n, reps=points[0]["reps"], label=f"{n} scenarija", campaign=environment(campaign)["identity"]["mode"].capitalize(),
                           source=src, points=points))
    for s in series:
        one = next((p for p in s["points"] if p["p"] == 1), None)
        for p in s["points"]:
            for m in ("block", "total"):
                p[m + "_speedup"] = one[m] / p[m] if one else None
                p[m + "_efficiency"] = one[m] / p[m] / p["p"] if one else None
    # Before / after: same scenarios, same thread counts, same definition of time.
    impl = []
    for n in sorted({r["n"] for r in rows if r["variant"] == "baseline"}):
        get = lambda variant, p: next((r for r in rows if r["variant"] == variant and r["n"] == n and r["p"] == p), None)
        top = max(r["p"] for r in rows if r["variant"] == "baseline" and r["n"] == n)
        cells = {k: get(v, p) for k, (v, p) in dict(b1=("baseline", 1), o1=("optimized", 1), bp=("baseline", top),
                                                    op=("optimized", top)).items()}
        if all(cells.values()):
            impl.append(dict(n=n, p=top, reps=cells["b1"]["reps"], source=src,
                             steps=[dict(variant=r["variant"], p=r["p"], block=r["batch_s"], total=r["total_s"])
                                    for r in rows if r["n"] == n and r["p"] == top and r["series"] == "C"],
                             **{k: dict(block=r["batch_s"], block_min=r["batch_min_s"], block_max=r["batch_max_s"],
                                        total=r["total_s"], total_min=r["total_min_s"], total_max=r["total_max_s"])
                                for k, r in cells.items()}))
    env = environment(campaign)
    identity = env.get("identity", {})
    hardware = dict(identity.get("hardware", {}), compiler=next((b["compiler"] for b in bench), None),
                    openmp=next((b["openmp"] for b in bench), None), build=next((b["build_type"] for b in bench), None),
                    flags=identity.get("flags"), power=env.get("power"))
    return dict(series=series, implementation=impl, hardware=hardware)


def monte_carlo(session, campaign):
    runs = load(session / "mc_replications.csv")
    source = rel(session / "mc_replications.csv")
    groups = defaultdict(list)
    for r in runs:
        groups[r["method"], r["n"]].append(r)
    points = []
    for (method, n), rs in groups.items():
        plain = groups["plain", n]
        item = dict(method=method, n=n, reps=len(rs), threads=rs[0]["threads"], time=mean(r["runtime_s"] for r in rs),
                    se=mean(r["se_s"] for r in rs), estimates=[r["mean_s"] for r in rs],
                    intervals=[[r["ci95_low_s"], r["ci95_high_s"]] for r in rs],
                    within=mean(r["estimator_variance_s2"] for r in rs))
        item["within_ratio"] = item["within"] / mean(r["estimator_variance_s2"] for r in plain)
        for key in ("mean_s", "p_late", "cvar95_s"):
            if len(rs) > 1:
                v, base = variance(r[key] for r in rs), variance(r[key] for r in plain)
                item[key] = dict(average=mean(r[key] for r in rs), variance=v, ratio=v / base if base else None)
        points.append(item)
    points.sort(key=lambda r: (METHODS.index(r["method"]), r["n"]))
    ref = []
    if (session / "reference.csv").is_file():
        ref = load(session / "reference.csv")
    metrics = load(session / "efficiency.csv")
    for p in points:
        r = next(r for r in metrics if r["metric"] == "mean_s" and r["method"] == p["method"] and r["n"] == p["n"])
        p.update(rmse=r["rmse_reference_s"], re=r["re"])
    # Distribution of the fixed three-stop tour, pooled over replications with scenario weights.
    index = json.loads((session / "index.json").read_text(encoding="utf-8")) if (session / "index.json").is_file() else {}
    raw_path = None
    if "D" in index.get("paths", {}):
        raw_path = campaign / index["paths"]["D"].replace("\\", "/") / "scenarios.csv"
    raw = load(raw_path) if raw_path else []
    top = max((p["n"] for p in points), default=0)
    spread = {}
    if raw:
        deadline = raw[0]["deadline_s"]
        values = [r["travel_s"] for r in raw]
        width = 50
        low, high = math.floor(min(values) / width) * width, math.ceil((max(values) + 1) / width) * width
        for method in METHODS:
            part = [r for r in raw if r["method"] == method]
            x, w = [r["travel_s"] for r in part], [r["scenario_weight"] for r in part]
            spread[method] = dict(risk(x, w, deadline), hist=histogram(x, w, low, high, width),
                                  reps=len({r["rep"] for r in part}), weights=sorted({round(v, 6) for v in w}))
            # The exported replications use the same weights, so the pooled mean must agree with them.
            check = mean(r["mean_s"] for r in groups[method, top])
            if abs(check - spread[method]["mean"]) > .01:
                sys.exit(f"Raspodela se ne slaže sa mc_replications.csv za {method}.")
        spread = dict(methods=spread, deadline=deadline, low=low, high=high, source=rel(raw_path), n=top,
                      demand={k: len([r for r in raw if r["demand_level"] == k]) for k in ("low", "normal", "high")})
    return dict(points=points, reference=ref[0] if ref else None, source=source, distribution=spread or None,
                combined=load(session / "combined.csv"), combined_source=rel(session / "combined.csv"))


def adaptive(session, campaign):
    """Every tested pilot / error target, each from its own run."""
    tables = [(session / "adaptive_replications.csv", "Task 4, " + environment(campaign)["identity"]["mode"])]
    configs = []
    for path, label in tables:
        rows = load(path)
        for r in rows:
            r["group"] = r.get("series") or "single"
        for group in sorted({r["group"] for r in rows}):
            part = [r for r in rows if r["group"] == group]
            trial = [r for r in part if r["sampling_policy"] == "adaptive"]
            config = dict(label=label, epsilon=trial[0]["epsilon_s"], pilot=trial[0]["pilot_n"], threads=trial[0]["threads"],
                          limit=max(r["total_simulations"] for r in part if r["sampling_policy"] == "fixed"),
                          source=rel(path), methods=[])
            for method in METHODS:
                by = lambda policy: sorted((r for r in part if r["method"] == method and r["sampling_policy"] == policy),
                                           key=lambda r: r["replication"])
                a, f = by("adaptive"), by("fixed")
                if not a or not f:
                    continue
                config["methods"].append(dict(
                    method=method, reps=len(a), requested=mean(r["requested_main_n"] for r in a),
                    calls=mean(r["total_simulations"] for r in a), time=mean(r["total_runtime_s"] for r in a),
                    pilot_time=mean(r["pilot_runtime_s"] for r in a), width=mean(r["achieved_half_width_s"] for r in a),
                    hits=sum(r["target_achieved"] == 1 for r in a), capped=sum(r["budget_limited"] == 1 for r in a),
                    fixed_calls=mean(r["total_simulations"] for r in f), fixed_time=mean(r["total_runtime_s"] for r in f),
                    fixed_width=mean(r["achieved_half_width_s"] for r in f),
                    fixed_hits=sum(r["target_achieved"] == 1 for r in f),
                    runs=[dict(rep=r["replication"], requested=r["requested_main_n"], main=r["actual_main_n"],
                               calls=r["total_simulations"], width=r["achieved_half_width_s"], time=r["total_runtime_s"],
                               hit=r["target_achieved"] == 1, capped=r["budget_limited"] == 1) for r in a],
                    fixed_runs=[dict(rep=r["replication"], width=r["achieved_half_width_s"],
                                     hit=r["target_achieved"] == 1) for r in f]))
            configs.append(config)
    return configs


def routes(session, campaign):
    scores = load(session / "route_scores.csv")
    keep = ["split", "stops", "criterion", "weight", "method", "route", "n", "missing", "train_solver_ms",
            "train_evaluations", "train_gap_pct", "mean_s", "sd_s", "p_late", "var95_s", "cvar95_s", "objective_s",
            "paired_delta_s", "paired_se_s"]
    distribution = load(session / "route_distributions.csv")
    groups = defaultdict(list)
    for r in distribution:
        if r["split"] == "validation" and not r["missing"]:
            groups[r["route"]].append(r["duration_s"])
    spread = {}
    if groups:
        width = 250
        for route, x in groups.items():
            low, high = math.floor(min(x) / width) * width, math.ceil((max(x) + 1) / width) * width
            spread[route] = histogram(x, [1] * len(x), low, high, width)
    source = "results/figures/task5/summary.csv"
    full = {r["method"]: r for r in load(ROOT / source)}
    initial, selected = full["baseline"], full["exact"]
    validation = dict(rows=full, delta=selected["mean_s"] - initial["mean_s"],
                      n=selected["n"], source=source)
    return dict(scores=pick(scores, *keep), source=rel(session / "route_scores.csv"), spread=spread,
                spread_source=rel(session / "route_distributions.csv"), validation=validation)


def headline(hpc, mc, route):
    """The four key results. Each is a ratio of recorded values, with its reference and configuration."""
    result = []
    main = [(p["total_speedup"], s, p) for s in hpc["series"]
            for p in s["points"] if p["total_speedup"]]
    if main:
        value, s, p = max(main, key=lambda x: x[0])
        one = next(q for q in s["points"] if q["p"] == 1)
        result.append(dict(id="speedup", value=value, n=s["n"], p=p["p"], reps=p["reps"], before=one["total"],
                           after=p["total"], source=s["source"]))
    anti = [p for p in mc["points"] if p["method"] == "antithetic"]
    if anti:
        p = max(anti, key=lambda r: r["n"])
        plain = next(q for q in mc["points"] if q["method"] == "plain" and q["n"] == p["n"])
        result.append(dict(id="variance", value=1 - p["mean_s"]["ratio"], n=p["n"], reps=p["reps"], before=plain["mean_s"]["variance"],
                           after=p["mean_s"]["variance"], between=1 - p["mean_s"]["ratio"] if "mean_s" in p else None,
                           source=mc["source"]))
    table = {r["method"]: r for r in route["scores"] if r["split"] == "validation" and r["criterion"] == "cvar95"
             and r["weight"] == 1 and r["stops"] == max(q["stops"] for q in route["scores"])}
    if {"baseline", "two_opt", "exact"} <= set(table):
        a, b, e = table["baseline"], table["two_opt"], table["exact"]
        v = route["validation"]
        initial, selected = v["rows"]["baseline"]["mean_s"], v["rows"]["exact"]["mean_s"]
        result.append(dict(id="route", value=1 - selected / initial, n=v["n"], stops=b["stops"],
                           before=initial, after=selected, source=v["source"]))
        result.append(dict(id="evaluations", value=1 - b["train_evaluations"] / e["train_evaluations"], stops=b["stops"],
                           before=e["train_evaluations"], after=b["train_evaluations"], same=b["route"] == e["route"],
                           source=route["source"]))
    return result




def collect(session, mode):
    campaign = session.parent
    env = environment(campaign)
    checks = json.loads((session / "checks.json").read_text())
    if checks["mode"] != mode or env["identity"]["mode"] != mode or checks["incomplete"]:
        sys.exit(f"Proveri kampanju {mode}: {session}")
    hpc = scaling(session, campaign)
    hpc["weak"] = [r for r in load(session / "scaling.csv") if r["series"] == "B"]
    mc = monte_carlo(session, campaign)
    route = routes(session, campaign)
    configs = adaptive(session, campaign)
    if missing or not mc["distribution"] or not mc["reference"] or not hpc["weak"]:
        sys.exit(f"Nepotpuni podaci za {mode}: {missing}")
    return dict(
        campaign=dict(name=campaign.name, session=session.name, mode=mode, started=env["started"],
                      commit=env.get("git_commit", "")[:7], checks=checks),
        headline=headline(hpc, mc, route), hpc=hpc, mc=mc, adaptive=configs, routes=route,
        missing=[], built=datetime.now().strftime("%d.%m.%Y. %H:%M"))


def page(target):
    data = DASH / "data"
    payload = {}
    for name in ("results", "map", "replay_low", "replay_normal", "replay_high", "replay_initial", "replay_nearest"):
        path = data / f"{name}.json"
        if path.is_file():
            payload[name] = json.loads(path.read_text(encoding="utf-8"))
        else:
            payload.setdefault("absent", []).append(rel(path))
            print("Nedostaje", rel(path))
    if "results" not in payload:
        sys.exit("Nedostaje dashboard/data/results.json.")
    html = (DASH / "src/template.html").read_text(encoding="utf-8")
    style = (DASH / "src/style.css").read_text(encoding="utf-8")

    def font(match):
        blob = base64.b64encode((DASH / "fonts" / match[1]).read_bytes()).decode()
        return f"url(data:font/woff2;base64,{blob})"

    style = re.sub(r"url\(\.\./fonts/([\w.-]+)\)", font, style)
    script = "\n".join((DASH / "src" / n).read_text(encoding="utf-8")
                       for n in ("charts.js", "map.js", "sections.js", "app.js"))
    blob = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    for key, value in (("/*STYLE*/", style), ("/*SCRIPT*/", script), ("/*DATA*/", blob)):
        html = html.replace(key, value)
    temporary = target.with_suffix(".tmp")
    temporary.write_text(html, encoding="utf-8", newline="\n")
    temporary.replace(target)
    print(rel(target), f"{target.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--extended", type=Path, default=SESSIONS["extended"])
    parser.add_argument("--standard", type=Path, default=SESSIONS["standard"])
    parser.add_argument("--page-only", action="store_true", help="Reuse verified two-campaign JSON")
    args = parser.parse_args()
    data = DASH / "data"
    required = ["map", "replay_low", "replay_normal", "replay_high", "replay_initial", "replay_nearest"]
    assets = [data / (k + ".json") for k in required] + [DASH / "media" / f"rvo2_{k}.mp4"
                                                        for k in ("krug", "raskrsnica")]
    if not all(p.is_file() for p in assets):
        sys.exit("Nedostaju lokalni snimci ili mapa. Pogledaj docs/DEMO.md.")
    result = data / "results.json"
    if not args.page_only:
        results = {mode: collect(getattr(args, mode).resolve(), mode) for mode in ("extended", "standard")}
        for mode, campaign in results.items():
            print(mode, campaign["campaign"]["session"])
            for item in campaign["headline"]:
                print(f"  {item['id']:<12}{item['value']:.5f}  {item['source']}")
        result.write_text(json.dumps(results, ensure_ascii=False, indent=1, allow_nan=False), encoding="utf-8")
    if set(json.loads(result.read_text(encoding="utf8"))) != {"extended", "standard"}:
        sys.exit("Zastareo results.json. Obnovi obe kampanje.")
    page(DASH / "index.html")
