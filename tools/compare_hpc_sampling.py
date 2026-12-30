"""Compare independent adaptive_mc series without pooling repeated timing runs."""
import argparse
from collections import defaultdict
from pathlib import Path
from statistics import mean, variance
from benchmark_hpc import read, write


def compare(folder, groups):
    results = []
    for (method, policy), sample in sorted(groups.items()):
        times = [float(r["total_runtime_s"]) for r in sample]
        complete = all(r["mean_s"] for r in sample)
        unique = len({r["main_seed"] for r in sample}) == len(sample)
        avg = lambda k: mean(float(r[k]) for r in sample)
        v = variance(float(r["mean_s"]) for r in sample) if complete and unique and len(sample)>1 else None
        results.append(dict(series=folder.name,method=method,policy=policy,threads=sample[0]["threads"],
                            pilot_n=sample[0]["pilot_n"],pilot_s=avg("pilot_runtime_s"),
                            calls=avg("total_simulations"),seconds=mean(times),replications=len(sample),
                            epsilon_s=sample[0]["epsilon_s"],hit_rate=sum(r["target_achieved"]=="1" for r in sample)/len(sample),
                            mean_se_s=avg("standard_error_s") if complete else "",
                            half_width_s=avg("achieved_half_width_s") if complete else "",
                            empirical_variance=v if v is not None else "",
                            variance_time=v*mean(times) if v is not None else ""))
    return results


def main():
    p = argparse.ArgumentParser(description="Use comparable runs from one machine, route, deadline, confidence and I/O mode.")
    p.add_argument("folders",type=Path,nargs="+",help="first folder supplies the fixed plain reference")
    p.add_argument("--output",required=True,type=Path)
    p.add_argument("--seconds",type=float,help="predeclared mean time budget in seconds")
    p.add_argument("--tolerance",type=float,default=.05)
    a = p.parse_args()
    if a.tolerance<0 or (a.seconds is not None and a.seconds<=0):
        p.error("check time budget")
    rows = []
    for folder in a.folders:
        groups = defaultdict(list)
        for r in read(folder/"replications.csv"):
            groups[r["method"],r["sampling_policy"]].append(r)
        rows.extend(compare(folder,groups))
    base = next(r for r in rows if r["method"]=="plain" and r["policy"]=="fixed")
    budget = a.seconds or base["seconds"]
    for r in rows:
        r["same_mean_calls"] = int(r["calls"]==base["calls"])
        r["time_budget_s"] = budget
        r["within_time_budget_band"] = int(abs(r["seconds"]-budget)<=budget*a.tolerance)
        r["relative_efficiency"] = (base["variance_time"]/r["variance_time"]
                                    if base["variance_time"] and r["variance_time"] else "")
    if a.output.exists():
        raise FileExistsError(a.output)
    write(a.output,rows)


if __name__=="__main__":
    main()
