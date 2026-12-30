"""Plot one main_hpc run: measured scaling, or the comparison of two routes."""
import argparse
import csv
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

TEAL, ORANGE, GREY = "#07665d", "#b35317", "#8a8a8a"


def read_table(path):
    with path.open(encoding="utf-8", newline="") as source:
        return list(csv.DictReader(source))


def column(rows, name):
    return [float(row[name]) for row in rows]


def finish(fig, axes, destination):
    for axis in axes:
        axis.grid(alpha=0.2)
        axis.spines[["top", "right"]].set_visible(False)
    destination.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(destination, dpi=180)
    plt.close(fig)


def plot_scaling(folder, destination):
    rows = read_table(folder / "benchmark.csv")
    if len(rows) < 2:
        raise SystemExit("benchmark.csv ima samo jedan broj niti, pa ubrzanje ne može da se nacrta")
    threads = [int(row["threads"]) for row in rows]
    seconds, speedup = column(rows, "seconds"), column(rows, "speedup")
    low, high = column(rows, "min_s"), column(rows, "max_s")
    fig, (ax, bx) = plt.subplots(1, 2, figsize=(11, 4.5), layout="constrained")
    ax.errorbar(threads, seconds, yerr=[[s - a for s, a in zip(seconds, low)],
                                        [b - s for s, b in zip(seconds, high)]],
                fmt="o-", color=TEAL, capsize=4)
    ax.set(title="Trajanje serije (medijana, najmanje i najveće)", xlabel="Broj niti",
           ylabel="Vreme (s)", xticks=threads, ylim=(0, None))
    bx.plot(threads, threads, "--", color=GREY, label="Idealno")
    bx.plot(threads, column(rows, "schedule_limit"), ":", color=TEAL, label="Granica zbog podele scenarija")
    bx.plot(threads, speedup, "o-", color=ORANGE, label="Izmereno")
    bx.set(title="Ubrzanje u odnosu na jednu nit", xlabel="Broj niti", ylabel="Ubrzanje",
           xticks=threads, ylim=(0, None))
    bx.legend(frameon=False)
    finish(fig, (ax, bx), destination)


def plot_routes(folder, destination):
    rows = read_table(folder / "comparison_scenarios.csv")
    training = read_table(folder / "convergence.csv")
    before = [x / 60 for x in column(rows, "baseline_travel_s")]
    after = [x / 60 for x in column(rows, "selected_travel_s")]
    fig, (ax, bx) = plt.subplots(1, 2, figsize=(11, 4.5), layout="constrained")
    number = range(1, len(rows) + 1)
    ax.plot(number, before, "o", color=ORANGE, label="Početni redosled")
    ax.plot(number, after, "o", color=TEAL, label="Izabrani redosled")
    ax.set(title="Vreme putovanja na novim scenarijima", xlabel="Scenario za proveru",
           ylabel="Prosek šest turista (min)", ylim=(0, 1.25 * max(before)))
    ax.legend(frameon=False, ncols=2, loc="upper center")
    n = column(training, "n")
    bx.fill_between(n, [x / 60 for x in column(training, "ci95_low")],
                    [x / 60 for x in column(training, "ci95_high")], color="#a6d7d1", label="Približni 95% interval")
    bx.plot(n, [x / 60 for x in column(training, "mean_s")], color=TEAL, label="Prosek")
    bx.set(title="Procena izabrane rute iz trening matrica", xlabel="Broj trening scenarija",
           ylabel="Vreme putovanja (min)")
    bx.ticklabel_format(axis="y", useOffset=False)
    bx.legend(frameon=False)
    finish(fig, (ax, bx), destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("kind", choices=["ubrzanje", "tura"])
    parser.add_argument("folder", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    {"ubrzanje": plot_scaling, "tura": plot_routes}[args.kind](args.folder, args.destination)
