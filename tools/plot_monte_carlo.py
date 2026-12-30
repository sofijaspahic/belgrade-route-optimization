"""Figures for the Monte Carlo experiment (written to results/figures/).

Usage (from the project root):
  python tools/plot_monte_carlo.py results/outputs/monte_carlo_ture

Files present in the folder decide what is drawn:
  train/scenarios.csv     -> <name>_inputs.png
  train/route_totals.csv  -> <name>_distribution.png, <name>_convergence.png
  benchmark.csv           -> <name>_speedup.png (at least two thread counts)
It also prints how much of the variance comes from the walking speed and how
much from the simulated delays.
"""
from __future__ import annotations

import csv
import math
import statistics
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import matplotlib.ticker

ROOT = Path(__file__).resolve().parents[1]
FIGURES = ROOT / "results" / "figures"
INK, MUTED, GRID = "#0b0b0b", "#52514e", "#e4e3df"
BLUE, GRAY = "#2a78d6", "#7a7974"
ORDERS = {"initial": ("početni redosled", GRAY), "selected": ("izabrani redosled", BLUE)}


def read(path: Path) -> list[dict]:
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def style(ax, title: str, xlabel: str, ylabel: str) -> None:
    ax.set_title(title, loc="left", fontsize=11, color=INK)
    ax.set_xlabel(xlabel, color=MUTED)
    ax.set_ylabel(ylabel, color=MUTED)
    ax.grid(color=GRID, lw=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)


def save(figure, name: str) -> None:
    FIGURES.mkdir(parents=True, exist_ok=True)
    figure.savefig(FIGURES / name, dpi=150)
    plt.close(figure)
    print(f"written: {FIGURES / name}")


def plot_inputs(rows: list[dict], name: str) -> None:
    panels = [("pedestrians_per_min", "pešaci [dolazaka/min]"), ("cars_per_min", "automobili [dolazaka/min]"),
              ("bicycles_per_min", "bicikli [dolazaka/min]"), ("pedestrian_speed_mps", "srednja brzina pešaka [m/s]"),
              ("tourist_speed_mps", "srednja brzina turista [m/s]"), ("visit_s", "trajanje posete [s]")]
    panels = [(key, label) for key, label in panels if rows[0][key] != ""]
    figure, axes = plt.subplots(2, 3, figsize=(11, 5.6), layout="constrained")
    for ax, (key, label) in zip(axes.flat, panels):
        ax.hist([float(row[key]) for row in rows], bins=20, color=BLUE, edgecolor="white", lw=1)
        style(ax, "", label, "")
        ax.grid(axis="x", visible=False)
    for ax in list(axes.flat)[len(panels):]:
        ax.set_visible(False)
    for ax in axes[:, 0]:
        ax.set_ylabel("broj scenarija", color=MUTED)
    figure.suptitle(f"Slučajni ulazi u {len(rows)} scenarija", x=0.01, ha="left", fontsize=12, color=INK)
    save(figure, f"{name}_inputs.png")


def totals_by_order(rows: list[dict]) -> dict[str, list[float]]:
    return {order: [float(r["total_s"]) for r in rows if r["order"] == order and r["total_s"] != ""]
            for order in ORDERS}


def plot_distribution(totals: dict[str, list[float]], name: str) -> None:
    everything = [value / 60 for values in totals.values() for value in values]
    low, high = min(everything), max(everything)
    bins = [low + (high - low) * i / 40 for i in range(41)]
    figure, axes = plt.subplots(2, 1, figsize=(8, 5), sharex=True, sharey=True, layout="constrained")
    for ax, (order, (label, colour)) in zip(axes, ORDERS.items()):
        values = [value / 60 for value in totals[order]]
        ax.hist(values, bins=bins, color=colour, edgecolor="white", lw=1)
        mean, p95 = statistics.mean(values), statistics.quantiles(values, n=20, method="inclusive")[-1]
        ax.axvline(mean, color=INK, lw=1.5)
        ax.axvline(p95, color=INK, lw=1.5, ls="--")
        style(ax, f"{label.capitalize()}: sredina {mean:.1f} min (puna linija), 95. percentil {p95:.1f} min (isprekidana)",
              "", "broj scenarija")
        ax.grid(axis="x", visible=False)
    axes[1].set_xlabel("ukupno vreme hoda iz matrice, bez poseta [min]", color=MUTED)
    save(figure, f"{name}_distribution.png")


def plot_convergence(rows: list[dict], name: str) -> None:
    figure, axes = plt.subplots(1, 2, figsize=(11, 4.4), layout="constrained")
    n = [int(row["n"]) for row in rows]
    column = lambda key: [float(row[key]) / 60 for row in rows]
    # The first intervals are huge and would flatten the rest of the curve.
    first = next((i for i, count in enumerate(n) if count >= min(10, n[-1])), 0)
    mean = column("mean_s")
    axes[0].fill_between(n[first:], column("ci95_low_s")[first:], column("ci95_high_s")[first:],
                         color=BLUE, alpha=0.18, lw=0, label="95% interval poverenja")
    axes[0].plot(n[first:], mean[first:], color=BLUE, lw=2, label="sredina prvih N scenarija")
    axes[0].axhline(mean[-1], color=MUTED, lw=1, ls="--", label=f"procena za svih {n[-1]} scenarija")
    style(axes[0], "Procena se smiruje, interval se sužava", "broj scenarija N", "ukupno vreme početnog redosleda [min]")
    axes[0].legend(frameon=False)

    half = [(float(r["ci95_high_s"]) - float(r["ci95_low_s"])) / 2 for r in rows]
    sd = float(rows[-1]["sd_s"])
    axes[1].plot(n[first:], half[first:], color=BLUE, lw=2, label="izmerena poluširina")
    axes[1].plot(n[first:], [1.96 * sd / math.sqrt(count) for count in n[first:]], color=MUTED, lw=1.5, ls="--",
                 label="teorija: 1,96·SD/√N")
    axes[1].set_xscale("log")
    axes[1].set_yscale("log")
    for axis in (axes[1].xaxis, axes[1].yaxis):
        axis.set_major_locator(matplotlib.ticker.LogLocator(subs=(1, 2, 5)))
        axis.set_major_formatter(matplotlib.ticker.StrMethodFormatter("{x:g}"))
        axis.set_minor_formatter(matplotlib.ticker.NullFormatter())
    style(axes[1], "Greška opada kao 1/√N", "broj scenarija N (log)", "poluširina 95% intervala [s] (log)")
    axes[1].legend(frameon=False)
    save(figure, f"{name}_convergence.png")


def plot_speedup(rows: list[dict], name: str) -> None:
    rows = [row for row in rows if row["speedup"] != ""]
    if len(rows) < 2:
        print("speedup figure skipped: it needs 1 thread and at least one more thread count")
        return
    threads = [int(row["threads"]) for row in rows]
    processors = int(rows[0]["logical_processors"])
    panels = [("median_s", "Vreme", "medijana [s]", None),
              ("speedup", "Ubrzanje", "T(1) / T(p)", [min(p, processors) for p in threads]),
              ("efficiency", "Efikasnost", "ubrzanje / p", [min(1, processors / p) for p in threads])]
    figure, axes = plt.subplots(1, 3, figsize=(12, 4), layout="constrained")
    for ax, (key, title, ylabel, limit) in zip(axes, panels):
        values = [float(row[key]) for row in rows]
        if limit:
            ax.plot(threads, limit, color=MUTED, lw=1.5, ls="--", label=f"granica za {processors} logička procesora"
                    if processors in (2, 3, 4) else f"granica za {processors} logičkih procesora")
            ax.legend(frameon=False, fontsize=9)
        ax.plot(threads, values, color=BLUE, marker="o", ms=8, lw=2)
        for x, y in zip(threads, values):
            ax.annotate(f"{y:.0f}" if key == "median_s" else f"{y:.2f}", (x, y), xytext=(0, -16),
                        textcoords="offset points", ha="center", fontsize=9, color=INK)
        ax.set_xscale("log", base=2)
        ax.set_xticks(threads, [str(p) for p in threads])
        ax.minorticks_off()
        style(ax, title, "broj niti p", ylabel)
        ax.margins(x=0.1)
        ax.set_ylim(0, 1.25 * max(values + (limit or [])))
    save(figure, f"{name}_speedup.png")


def print_variance_shares(folder: Path, rows: list[dict]) -> None:
    """Total = free flow (depends only on the drawn speed) + simulated delay."""
    for order in ORDERS:
        selected = [row for row in rows if row["order"] == order and row["total_s"] != ""]
        free, delay = [], []
        for row in selected:
            matrix = {(r["from_name"], r["to_name"]): r
                      for r in read(folder / "train" / "matrices" / f"seed_{row['seed']}.csv")}
            stops = row["route"].split(" > ")
            legs = [matrix[leg] for leg in zip(stops, stops[1:])]
            free.append(sum(float(leg["free_flow_s"]) for leg in legs))
            delay.append(sum(float(leg["estimated_s"]) - float(leg["free_flow_s"]) for leg in legs))
        total = statistics.variance([a + b for a, b in zip(free, delay)])
        print(f"{order}: free flow mean {statistics.mean(free):.1f} s, SD {statistics.stdev(free):.1f} s; "
              f"delay mean {statistics.mean(delay):.1f} s, SD {statistics.stdev(delay):.1f} s; "
              f"free-flow variance / total variance = {statistics.variance(free) / total:.4f}")


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    folder = Path(sys.argv[1]).resolve()
    train = folder / "train"
    plot_inputs(read(train / "scenarios.csv"), folder.name)
    route_totals = read(train / "route_totals.csv")
    plot_distribution(totals_by_order(route_totals), folder.name)
    plot_convergence(read(train / "convergence.csv"), folder.name)
    if (folder / "benchmark.csv").exists():
        plot_speedup(read(folder / "benchmark.csv"), folder.name)
    print_variance_shares(folder, route_totals)
    return 0


if __name__ == "__main__":
    sys.exit(main())
