"""Render one chart set per campaign, without merging different machines or jobs."""
import argparse
import csv
from pathlib import Path
from statistics import median
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator

NAVY, TEAL, RED = "#19364e", "#007e78", "#bc4e33"
plt.rcParams.update({"font.family":"DejaVu Sans", "text.color":NAVY, "axes.labelcolor":NAVY,
                     "axes.spines.top":False, "axes.spines.right":False, "axes.spines.left":False,
                     "axes.edgecolor":"#b9c7cd", "xtick.color":NAVY, "ytick.color":NAVY,
                     "svg.fonttype":"none", "svg.hashsalt":"finetech"})


def rows(path):
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))


def plots(root, out):
    obs = rows(root/"benchmark.csv")
    summary = rows(root/"summary.csv")
    workers = rows(root/"threads.csv")
    phases = rows(root/"phases.csv")
    mode = obs[0]["mode"]
    if len({(r["hardware_id"], r["git_commit"],r["build_type"]) for r in obs}) != 1:
        raise ValueError("mixed campaign")
    out.mkdir(parents=True,exist_ok=False)
    names = []

    def chart(title, unit):
        fig, ax = plt.subplots(figsize=(9.4,5.4))
        fig.subplots_adjust(left=.11,bottom=.21,top=.79,right=.965)
        fig.text(.11,.912,"FINETECH    /    BEOGRAD     •     "+mode.upper(),color=TEAL,weight="bold",size=10)
        fig.text(.11,.835,title,weight="bold",size=17)
        ax.grid(axis="y",color="#e2eaed",lw=.85)
        ax.set_axisbelow(True)
        ax.set_ylabel(unit)
        ax.yaxis.set_major_locator(MaxNLocator(6))
        return fig,ax

    def save(name, fig, ax, note):
        ax.set_ylim(bottom=0)
        fig.text(.11,.046,note,fontsize=9,color="#466479")
        for ext in ["png","svg"]:
            fig.savefig(out/f"{name}.{ext}",dpi=160,metadata={"Date":None} if ext=="svg" else None)
        plt.close(fig)
        names.append(name)

    def line(ax, data, key, label, color, xkey="actual_threads", bounds=None):
        x = [int(r[xkey]) for r in data]
        y = [float(r[key]) for r in data]
        ax.plot(x,y,"o-",label=label,color=color,lw=2.3)
        if bounds and len(data)>0 and int(data[0]["repetitions"])>1:
            ax.fill_between(x,[float(r[bounds[0]]) for r in data],
                            [float(r[bounds[1]]) for r in data],alpha=.14,color=color)
        ax.set_xticks(x)
        ax.set_xlabel("Broj niti" if xkey=="actual_threads" else "Broj scenarija")

    def bars(name, title, labels, vals, note, errors=None):
        fig,ax = chart(title,"Sekunde")
        bars = ax.bar(labels,vals,color=[TEAL if v==min(vals) else NAVY for v in vals],
                      width=.64,yerr=errors,capsize=4,ecolor=RED)
        ax.bar_label(bars,fmt="%.3f",padding=5,fontsize=10)
        ax.margins(y=.22)
        save(name,fig,ax,note)

    s = sorted(summary,key=lambda r:int(r["actual_threads"]))
    reps = int(s[0]["repetitions"])
    note = f"{s[0]['sampling_method']} MC   •   " + (
        f"Broj ponavljanja po tački {reps}   •   Medijane i raspon min–max." if reps>1 else "Jedno merenje po tački.")
    if mode in ("strong","small","smoke","weak") and len(s)>1:
        if mode!="weak" and len({r["scenario_count"] for r in s})!=1:
            raise ValueError("use size mode for multiple N")
        subtitle = note + ("   N po niti = "+s[0]["scenario_count"] if mode=="weak" and s[0]["actual_threads"]=="1"
                           else "   N = "+s[0]["scenario_count"] if mode!="weak" else "")
        for name,title,unit,key,batch in [
                ("time","Trajanje ogleda i bloka scenarija","Sekunde","median_s","batch_median_s"),
                ("throughput","Protok simulacija","Scenariji / s","throughput","batch_throughput"),
                ("speedup","Ubrzanje prema jednoj niti","Ubrzanje (×)","speedup","batch_speedup"),
                ("efficiency","Paralelna efikasnost","Efikasnost","parallel_efficiency","batch_efficiency"),
                ("weak","Slabo skaliranje pri istom broju scenarija po niti","Efikasnost","weak_efficiency","batch_weak_efficiency")]:
            if not all(r[key] for r in s):
                continue
            fig,ax = chart(title,unit)
            line(ax,s,key,"Ceo ogled",NAVY,bounds=("min_s","max_s") if name=="time" else None)
            line(ax,s,batch,"Blok scenarija",TEAL,bounds=("batch_min_s","batch_max_s") if name=="time" else None)
            if name=="speedup":
                x = [int(r["actual_threads"]) for r in s]
                ax.plot(x,x,ls="--",color=RED,label="Idealno linearno")
            if name in ("weak","efficiency"):
                ax.axhline(1,ls="--",color=RED,label="Idealno")
            ax.legend(frameon=False,ncol=3,fontsize=9)
            save(name,fig,ax,subtitle if name=="time" else subtitle.replace(" i raspon min–max",""))
        if mode=="strong" and s[0]["speedup"]:
            fig,ax = chart("Jako skaliranje pri fiksnom broju scenarija","Sekunde")
            line(ax,s,"batch_median_s","Izmereno",TEAL,bounds=("batch_min_s","batch_max_s"))
            x = [int(r["actual_threads"]) for r in s]
            ax.plot(x,[float(s[0]["batch_median_s"])/p for p in x],"--",color=RED,label="Idealno T₁/p")
            ax.legend(frameon=False)
            save("strong",fig,ax,subtitle)
    if mode=="size":
        for p in sorted({r["actual_threads"] for r in s}):
            data = sorted([r for r in s if r["actual_threads"]==p],key=lambda r:int(r["scenario_count"]))
            if len(data)<2:
                continue
            fig,ax = chart(f"Veličina problema pri {p} niti","Sekunde")
            line(ax,data,"median_s","Ceo ogled",NAVY,"scenario_count",("min_s","max_s"))
            line(ax,data,"batch_median_s","Blok scenarija",TEAL,"scenario_count",("batch_min_s","batch_max_s"))
            ax.legend(frameon=False)
            save("size_"+p,fig,ax,note)
    if mode in ("ablation","schedule","overhead"):
        labels = dict(baseline="Početno",io="I/O",storage="Memorija",schedule="Raspodela",
                      combined="Zajedno",no_export="Bez izvoza*",on="Uključeno",off="Isključeno",static0="static")
        title = dict(ablation="Uticaj izmena na vreme bloka",schedule="OpenMP raspodela scenarija",
                     overhead="Trošak detaljnog merenja")[mode]
        for p,n in sorted({(r["actual_threads"],r["scenario_count"]) for r in s}):
            group = [r for r in s if (r["actual_threads"],r["scenario_count"])==(p,n)]
            values = [float(r["batch_median_s"]) for r in group]
            err = [[v-float(r["batch_min_s"]) for v,r in zip(values,group)],
                   [float(r["batch_max_s"])-v for v,r in zip(values,group)]]
            bars(f"{mode}_{p}_{n}",title,[labels.get(r["optimization_variant"],r["optimization_variant"]) for r in group],
                 values,f"N = {n}, p = {p}   •   "+note+("   * Bez CSV matrica." if mode=="ablation" else ""),
                 err if reps>1 else None)

    # Select an actual observation nearest the median at the highest thread count.
    focus = s[-1]
    if mode=="ablation":
        focus = next(r for r in s if r["optimization_variant"]=="baseline")
    group = [r for r in obs if all(r[k]==focus[k] for k in ("actual_threads","optimization_variant","scenario_count"))]
    row = min(group,key=lambda r:abs(float(r["batch_s"])-float(focus["batch_median_s"])))
    ident = row["benchmark_id"]
    caption = f"{ident}   •   {row['optimization_variant']}   •   N = {row['scenario_count']}, p = {row['actual_threads']}"
    work = [r for r in workers if r["benchmark_id"]==ident]
    bars("work","Zbir trajanja scenarija na svakoj niti",[r["thread_id"] for r in work],
         [float(r["total_task_time_s"]) for r in work],caption+"   •   Osa x prikazuje ID niti.")
    elapsed = {r["phase"]:float(r["elapsed_time_s"]) for r in phases if r["benchmark_id"]==ident}
    if "simulation" in elapsed:
        bars("phases","Vreme faza sabrano kroz scenarije",["Priprema","Inicijalizacija","Simulacija","Matrica","Upis","Čitanje"],
             [elapsed[k] for k in ("preparation","initialization","simulation","matrix_generation","matrix_write","matrix_read")],
             caption+"   •   Faze na različitim nitima mogu se preklapati.")
    print(root, "->", ", ".join(names), "(skipped unrelated or unavailable series)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("campaigns", nargs="+", type=Path)
    parser.add_argument("--out", type=Path,default=Path("results/figures"))
    args = parser.parse_args()
    for path in args.campaigns:
        plots(path,args.out/path.name)
