"""Create the presentation chart from one intact, fixed-workload run."""
import argparse
import csv
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


def plot(source, target):
    with source.open(encoding="utf-8-sig") as stream:
        rows = list(csv.DictReader(stream))
    threads = [int(row["threads"]) for row in rows]
    times = [float(row["seconds"]) for row in rows]
    count = int(rows[0]["scenarios"])
    if threads[0] != 1 or any(int(r["scenarios"]) != count for r in rows):
        raise ValueError("Expected a single fixed workload with one-thread baseline")
    colors = ["#65798C" if t != min(times) else "#087C74" for t in times]
    fig, ax = plt.subplots(figsize=(10, 5), facecolor="white")
    fig.subplots_adjust(left=.15, right=.88, top=.77, bottom=.18)
    ax.barh(range(len(times)), times, height=.54, color=colors)
    ax.set_yticks(range(len(times)), [f"{p} nit" if p == 1 else f"{p} niti" for p in threads])
    ax.invert_yaxis()
    ax.set_xlim(0, max(times) * 1.22)
    ax.set_xticks(range(0, int(max(times)) + 1, 5))
    ax.tick_params(axis="both", length=0, labelsize=14, colors="#263D50", pad=8)
    ax.spines[:].set_visible(False)
    ax.set_axisbelow(True)
    ax.grid(axis="x", color="#DCE5EA")
    for i, value in enumerate(times):
        ax.text(value + .4, i, f"{value:.2f} s".replace(".", ","), va="center",
                fontsize=16, weight="bold", color="#152F43")
    fig.text(.04, .91, f"Koliko traje obrada {count} scenarija?", size=23, weight="bold", color="#152F43")
    fig.text(.04, .825, "Isti seedovi · simulacija i izvoz matrica · bez učitavanja mape",
             size=14, color="#415B6B")
    fig.text(.04, .04, "Jedno probno merenje. Kraće vreme je bolje.", size=12, color="#415B6B")
    fig.savefig(target, dpi=200)
    plt.close(fig)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    args = parser.parse_args()
    plot(args.source, args.target)
