"""Figures for the visiting-order optimization (written to results/figures/).

Usage (from the project root):
  python tools/plot_optimization.py results/outputs/optimization_synthetic
  python tools/plot_optimization.py results/outputs/optimization_central

A folder with instances of several sizes gives <name>_methods.png and
<name>_lambda.png. A campaign folder (with evaluation.csv) gives
<name>_objective.png and <name>_evaluation.png.
"""
from __future__ import annotations

import csv
import statistics
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parents[1]
FIGURES = ROOT / "results" / "figures"
INK, MUTED, GRID = "#0b0b0b", "#52514e", "#e4e3df"
METHODS = {  # name in the CSV: (label, colour, marker)
    "baseline": ("bazni redosled", "#7a7974", "D"),
    "nearest_neighbor": ("Nearest Neighbor", "#e8743b", "s"),
    "two_opt": ("2-opt", "#2a78d6", "o"),
    "exact": ("egzaktna metoda", "#1baf7a", "^"),
}
SHOWN_LAMBDA = 1.0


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


def plot_methods(rows: list[dict], name: str) -> None:
    rows = [row for row in rows if float(row["lambda"]) == SHOWN_LAMBDA]
    figure, axes = plt.subplots(1, 2, figsize=(11, 4.4), layout="constrained")
    for method, (label, colour, marker) in METHODS.items():
        gaps, times = {}, {}
        for row in rows:
            if row["method"] != method:
                continue
            times.setdefault(int(row["stops"]), []).append(float(row["runtime_ms"]))
            if row["gap_percent"] != "":
                gaps.setdefault(int(row["stops"]), []).append(float(row["gap_percent"]))
        look = {"color": colour, "marker": marker, "ms": 7, "lw": 2, "label": label}
        if method != "exact" and gaps:
            axes[0].plot(sorted(gaps), [statistics.mean(gaps[n]) for n in sorted(gaps)], **look)
        if times:
            axes[1].plot(sorted(times), [statistics.median(times[n]) for n in sorted(times)], **look)
    count = len({row["instance"] for row in rows if row["stops"] == rows[0]["stops"]})
    style(axes[0], f"Odstupanje od optimuma (λ = {SHOWN_LAMBDA:g}, prosek {count} veštačkih primera)",
          "broj međulokacija", "J iznad egzaktnog rešenja [%]")
    style(axes[1], "Vreme izvršavanja na veštačkim primerima (medijana)", "broj međulokacija", "vreme [ms], log skala")
    axes[0].set_ylim(bottom=0)
    axes[1].set_yscale("log")
    for ax in axes:
        ax.legend(frameon=False)
    save(figure, f"{name}_methods.png")


def plot_lambda(rows: list[dict], name: str) -> None:
    """Price of reliability: how the optimal route changes as lambda grows."""
    exact = [row for row in rows if row["method"] == "exact" and row["feasible"] == "1"]
    lambdas = sorted({float(row["lambda"]) for row in exact})
    points = []
    for value in lambdas:
        group = [row for row in exact if float(row["lambda"]) == value]
        points.append((statistics.mean(float(row["sd_s"]) for row in group) / 60,
                       statistics.mean(float(row["mean_s"]) for row in group) / 60))
    figure, ax = plt.subplots(figsize=(6, 4.4), layout="constrained")
    ax.plot(*zip(*points), color=METHODS["exact"][1], marker="o", ms=8, lw=2)
    for value, point in zip(lambdas, points):
        ax.annotate(f"λ = {value:g}", point, xytext=(8, 6), textcoords="offset points", color=INK)
    style(ax, "Cena pouzdanosti (egzaktna rešenja, veštački primeri)",
          "SD ukupnog vremena [min]", "očekivano ukupno vreme [min]")
    ax.margins(0.15)
    save(figure, f"{name}_lambda.png")


def plot_objective(rows: list[dict], name: str) -> None:
    rows = [row for row in rows if row["feasible"] == "1"]
    lambdas = sorted({float(row["lambda"]) for row in rows})
    figure, ax = plt.subplots(figsize=(8, 4.4), layout="constrained")
    for slot, (method, (label, colour, marker)) in enumerate(METHODS.items()):
        found = {float(row["lambda"]): float(row["objective_s"]) / 60 for row in rows if row["method"] == method}
        xs = [i + 0.14 * (slot - 1.5) for i, value in enumerate(lambdas) if value in found]
        ax.plot(xs, [found[value] for value in lambdas if value in found], ls="none",
                color=colour, marker=marker, ms=9, label=label)
    ax.set_xticks(range(len(lambdas)), [f"λ = {value:g}" for value in lambdas])
    style(ax, f"Funkcija cilja na {rows[0]['scenarios']} trening scenarija", "", "J = E + λ·SD [min]")
    ax.margins(y=0.2)
    ax.legend(frameon=False, loc="upper left", bbox_to_anchor=(1, 1))
    save(figure, f"{name}_objective.png")


def plot_evaluation(folder: Path, name: str) -> None:
    rows, summary = read(folder / "evaluation.csv"), read(folder / "evaluation_summary.csv")
    panels = [("travel_s", "vreme putovanja [min]", 60), ("waiting_s", "čekanje [min]", 60),
              ("distance_m", "dužina [km]", 1000), ("completed_percent", "završeni obilasci [%]", 1)]
    figure, axes = plt.subplots(1, 4, figsize=(13, 1.9 + 0.55 * len(summary)), sharey=True, layout="constrained")
    for ax, (key, title, unit) in zip(axes, panels):
        for y, route in enumerate(summary):
            colour = METHODS["baseline" if route["route_id"] == "0" else "two_opt"][1]
            values = [float(row[key]) / unit for row in rows
                      if row["route_id"] == route["route_id"] and row[key] != ""]
            if not values:
                ax.annotate("nijedan nije završio", (0.05, y), xycoords=("axes fraction", "data"),
                            va="center", color=MUTED, fontsize=9)
                continue
            mean = statistics.mean(values)
            ax.barh(y, mean, height=0.5, color=colour, alpha=0.85)
            ax.plot(values, [y] * len(values), ls="none", marker="o", ms=4, color=INK, alpha=0.6)
            ax.annotate(f"{mean:.1f}", (max(values), y), xytext=(6, 0), textcoords="offset points",
                        va="center", color=INK, fontsize=9)
        style(ax, title, "", "")
        ax.set_xlim(left=0)
        ax.margins(x=0.25)
    axes[0].set_yticks(range(len(summary)), [f"ruta {route['route_id']}" for route in summary])
    axes[0].set_ylim(len(summary) - 0.5, -0.5)
    legend = "\n".join(f"ruta {r['route_id']}{' (bazna)' if r['route_id'] == '0' else ''}: {r['route']}"
                       for r in summary)
    figure.supxlabel(f"{legend}\nTačke su nezavisni evaluacioni seedovi, stubac je prosek. Vreme, čekanje i "
                     "dužina računaju se samo za završene obilaske.", x=0.01, ha="left", fontsize=8, color=MUTED)
    save(figure, f"{name}_evaluation.png")


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 1
    folder = Path(sys.argv[1]).resolve()
    rows = read(folder / "optimization.csv")
    if len({row["stops"] for row in rows}) > 1:
        plot_methods(rows, folder.name)
        plot_lambda(rows, folder.name)
    else:
        plot_objective(rows, folder.name)
        if (folder / "evaluation.csv").exists():
            plot_evaluation(folder, folder.name)
    return 0


if __name__ == "__main__":
    sys.exit(main())
