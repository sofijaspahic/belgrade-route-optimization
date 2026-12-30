"""Figures for the report (written to results/figures/).

Usage:
  python src/plot_results.py validation               # our ORCA vs RVO2 (circle + corridor)
  python src/plot_results.py bench                    # ms/step and speedup
  python src/plot_results.py city results/outputs/baseline results/outputs/crowd_aware
"""
from __future__ import annotations

import csv
import math
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "results" / "figures"
# categorical colors (checked for color-vision deficiency); text stays dark
COLORS = ["#2a78d6", "#e8743b", "#1baf7a", "#e34948", "#6250d6"]
ENGINE_STYLE = {"own_orca": ("#2a78d6", "o", "our ORCA"), "rvo2": ("#e8743b", "s", "RVO2"),
                "own_hash": ("#2a78d6", "o", "our ORCA (spatial hash)"),
                "own_bruteforce": ("#1baf7a", "^", "our ORCA (brute force)")}
INK, MUTED, GRID = "#0b0b0b", "#52514e", "#e4e3df"


def read(path: Path) -> list[dict]:
    with open(path) as f:
        return list(csv.DictReader(f))


def style(ax, title: str, xlabel: str, ylabel: str) -> None:
    ax.set_title(title, loc="left", fontsize=11, color=INK)
    ax.set_xlabel(xlabel, color=MUTED)
    ax.set_ylabel(ylabel, color=MUTED)
    ax.grid(color=GRID, lw=0.8)
    ax.set_axisbelow(True)
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)


def weidmann(rho: float) -> float:
    if rho <= 1e-6:
        return 1.34
    rho = min(rho, 5.4 - 1e-6)
    return max(0.0, 1.34 * (1 - math.exp(-1.913 * (1 / rho - 1 / 5.4))))


def validation() -> None:
    d = ROOT / "results" / "outputs" / "validation"
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
    corr = d / "validation_corridor.csv"
    if corr.exists():
        rows = read(corr)
        for eng in ("own_orca", "rvo2"):
            sel = [r for r in rows if r["engine"] == eng]
            if not sel:
                continue
            c, m, lbl = ENGINE_STYLE[eng]
            axes[0].plot([float(r["density"]) for r in sel], [float(r["mean_speed"]) for r in sel], marker=m,
                         color=c, lw=0, ms=8, label=lbl)
        xs = [i / 50 for i in range(5, 150)]
        axes[0].plot(xs, [weidmann(x) for x in xs], color=MUTED, ls="--", lw=1.5, label="Weidmann (real pedestrians)")
        style(axes[0], "Corridor: walking speed vs. density", "density [people/m²]", "mean speed [m/s]")
        axes[0].legend(frameon=False, fontsize=9)
    circ = d / "validation_circle.csv"
    if circ.exists():
        rows = read(circ)
        for k, eng in enumerate(("own_orca", "rvo2")):
            sel = [float(r["mean_arrival_s"]) for r in rows if r["engine"] == eng]
            if not sel:
                continue
            c, m, lbl = ENGINE_STYLE[eng]
            axes[1].scatter([k + 0.08 * (i % 5 - 2) for i in range(len(sel))], sel, color=c, marker=m, s=40, label=lbl)
            axes[1].hlines(sum(sel) / len(sel), k - 0.25, k + 0.25, color=c, lw=2)
        axes[1].set_xticks([0, 1], ["our ORCA", "RVO2"])
        style(axes[1], "Circle (250 agents): mean arrival time per run", "", "mean arrival [s]")
    fig.tight_layout()
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / "validation.png", dpi=140)
    print("written:", OUT / "validation.png")


def bench() -> None:
    rows = read(ROOT / "results" / "outputs" / "bench" / "bench.csv")
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
    by = defaultdict(list)
    for r in rows:
        by[r["engine"]].append(r)
    for eng, sel in by.items():
        c, m, lbl = ENGINE_STYLE.get(eng, (COLORS[4], "D", eng))
        one = sorted([r for r in sel if int(float(r["threads"])) == 1], key=lambda r: float(r["agents"]))
        axes[0].plot([float(r["agents"]) for r in one], [float(r["ms_per_step"]) for r in one], marker=m, color=c,
                     lw=2, label=lbl)
        nmax = max(float(r["agents"]) for r in sel)
        big = sorted([r for r in sel if float(r["agents"]) == nmax], key=lambda r: float(r["threads"]))
        axes[1].plot([float(r["threads"]) for r in big], [float(r["speedup"]) for r in big], marker=m, color=c, lw=2,
                     label=f"{lbl}, {int(nmax)} agents")
    axes[0].set_xscale("log")
    axes[0].set_yscale("log")
    style(axes[0], "Time per step (1 thread)", "agents", "ms per step")
    tmax = max(float(r["threads"]) for r in rows)
    axes[1].plot([1, tmax], [1, tmax], color=MUTED, ls="--", lw=1, label="ideal")
    style(axes[1], "Strong scaling (OpenMP)", "threads", "speedup")
    for ax in axes:
        ax.legend(frameon=False, fontsize=9)
    fig.tight_layout()
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / "bench.png", dpi=140)
    print("written:", OUT / "bench.png")


def city(dirs: list[str]) -> None:
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
    for k, d in enumerate(dirs):
        rows = read(Path(d) / "timeseries.csv")
        t = [float(r["t_s"]) / 60 for r in rows]
        c = COLORS[k % len(COLORS)]
        name = Path(d).name
        axes[0].plot(t, [float(r["speed_ratio"]) for r in rows], color=c, lw=2, label=name)
        axes[1].plot(t, [float(r["max_density"]) for r in rows], color=c, lw=2, label=name)
    style(axes[0], "Walking speed / preferred speed", "minutes", "ratio")
    style(axes[1], "Highest street density", "minutes", "people / m²")
    for ax in axes:
        ax.legend(frameon=False, fontsize=9)
    fig.tight_layout()
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / "city.png", dpi=140)
    print("written:", OUT / "city.png")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    {"validation": lambda: validation(), "bench": lambda: bench(),
     "city": lambda: city(sys.argv[2:])}[sys.argv[1]]()
