"""Recheck raw outputs, join independent stages and render the smoke/approved campaign."""
import json
import math
from pathlib import Path
from statistics import mean, median, stdev, variance
import sys

from benchmark_hpc import fingerprint, write
from final_checks import Audit, METHODS, check, groups, load, near, risk


def avg(rows,key):
    return mean(float(r[key]) for r in rows) if all(r[key]!="" for r in rows) else ""


def scaling(paths, out, cfg, audit):
    values, phases, hashes = [],[],{}
    for k,path in paths.items():
        if not k.startswith(("A_","B_","C_")):
            continue
        meta = json.loads((path.parent.parent/"completed.json").read_text())
        n,p,variant = meta["n"],meta["threads"],meta["variant"]
        code = fingerprint(path)
        check(code==hashes.setdefault(n,code),"HPC mismatch")
        obs = load(path/"observation.csv")[0]
        check(int(obs["actual_threads"])==p and int(obs["tourist_count"])==6,"profile settings")
        check(len(audit.raw(path,False)["plain","1"])==n,"profile count")
        times = load(path/"timing.csv")
        wall = sum(float(t["elapsed_time_s"]) for t in times if t["measurement_type"]=="wall" and t["phase"]!="total")
        check(0<=float(obs["total_wall_time_s"])-wall<.1,"wall time mismatch")
        for t in times:
            phases.append(dict(id=k,n=n,p=p,**t))
        values.append(dict(id=k,series=k[0],variant=variant,n=n,p=p,checksum=code,
                           power=meta["power_before"],**obs))
    if not values:
        return
    write(out/"benchmark.csv",values)
    write(out/"phases.csv",phases)
    summary = []
    for (s,v,n,p),rows in groups(values,"series","variant","n","p").items():
        check(len(rows)==cfg["repeat"],"missing timing repetitions")
        stats = dict(series=s,variant=v,n=n,p=p,reps=len(rows))
        for col,label in [("batch_s","batch"),("total_wall_time_s","total")]:
            t = [float(r[col]) for r in rows]
            stats.update({label+"_s":median(t),label+"_min_s":min(t),label+"_max_s":max(t),
                          label+"_sd_s":stdev(t) if len(t)>1 else "",label+"_per_s":n/median(t)})
        summary.append(stats)
    for r in summary:
        for metric in ("batch","total"):
            k = metric+"_s"
            ref = next((a for a in summary if a["series"]==r["series"] and a["variant"]==r["variant"]
                        and a["p"]==1 and (a["n"]==r["n"] or r["series"]=="B")),None)
            ratio = ref[k]/r[k] if ref else None
            r[metric+"_speedup"] = ratio if ref and r["series"]!="B" else ""
            r[metric+"_efficiency"] = ratio/(1 if r["series"]=="B" else r["p"]) if ref else ""
            old = next((a for a in summary if a["variant"]=="baseline" and a["p"]==r["p"] and a["n"]==r["n"]),None)
            r[metric+"_implementation_x"] = old[k]/r[k] if old and r["series"]!="B" else ""
            r[metric+"_saving_pct"] = 100*(1-r[k]/old[k]) if old and r["series"]!="B" else ""
            seq = next((a for a in summary if a["variant"]=="baseline" and a["p"]==1 and a["n"]==r["n"]),None)
            r[metric+"_combined_x"] = seq[k]/r[k] if seq and r["series"]=="A" else ""
    write(out/"scaling.csv",summary)


def mc(paths,out,c,audit):
    reference = None
    if "F_reference" in paths:
        f = paths["F_reference"]
        ref = load(f/"statistics.csv")[0]
        raw = audit.raw(f)["plain","1"]
        check(len(raw)>max(c["sizes"]),"reference too small")
        if ref["complete"]=="1":
            reference = float(ref["mean_s"])
            near(reference,mean(float(r["travel_s"]) for r in raw),"reference")
        write(out/"reference.csv",[dict(n=len(raw),**ref)])
    if "D" not in paths:
        return
    d = paths["D"]
    records = audit.compare(d,c["sizes"],c["replications"])
    table = load(d/"comparison.csv")
    metrics = []
    for (method,n),rows in groups(records,"method","n").items():
        for metric in ("mean_s","cvar95_s"):
            item, = [r for r in table if (r["method"],r["n"],r["metric"])==(method,n,metric)]
            if item["average"]:
                xs = [float(r[metric]) for r in rows]
                near(mean(xs),item["average"],"mean")
                near(variance(xs),item["empirical_variance"],"empirical variance")
                near(avg(rows,"runtime_s"),item["mean_runtime_s"],"mean time")
                base, = [r for r in table if (r["method"],r["n"],r["metric"])==("plain",n,metric)]
                if item["re"]:
                    vrf = float(base["empirical_variance"])/variance(xs)
                    near(vrf,item["vrf"],"VRF")
                    near(100*(1-1/vrf),item["vr_percent"],"VR")
                    near(vrf*float(base["mean_runtime_s"])/avg(rows,"runtime_s"),item["re"],"RE")
            extra = dict(average_se_s="",rmse_reference_s="",interval_contains_reference="")
            if metric=="mean_s" and item["average"]:
                extra["average_se_s"]=avg(rows,"se_s")
                if reference is not None:
                    extra["rmse_reference_s"]=math.sqrt(mean((x-reference)**2 for x in xs))
                    extra["interval_contains_reference"]=mean(float(r["ci95_low_s"])<=reference<=float(r["ci95_high_s"]) for r in rows)
            metrics.append(dict(**item,**extra))
    write(out/"efficiency.csv",metrics)
    write(out/"mc_replications.csv",records)


def adaptive(paths,out,c,audit):
    data, summary, units = [],[],[]
    for pilot,eps in c["pilots"]:
        name = f"G_{pilot}_{eps}"
        if name not in paths:
            continue
        rows = audit.adaptive(paths[name],pilot,eps,c)
        units.extend(dict(series=name,**r) for r in load(paths[name]/"units.csv"))
        data.extend(dict(series=name,**r) for r in rows)
        for m in METHODS:
            def by(policy):
                return [r for r in rows if r["sampling_policy"]==policy and r["method"]==m]
            a,b = by("adaptive"),by("fixed")
            complete = all(r["mean_s"] for r in a+b)
            item = dict(series=name,method=m,pilot=pilot,epsilon_s=eps,reps=len(a),limit=c["budget"],
                        fixed_time_s=avg(b,"total_runtime_s"),adaptive_time_s=avg(a,"total_runtime_s"),
                        pilot_time_s=avg(a,"pilot_runtime_s"),main_time_s=avg(a,"main_runtime_s"),
                        adaptive_calls=avg(a,"total_simulations"),adaptive_width_s=avg(a,"achieved_half_width_s"),
                        fixed_width_s=avg(b,"achieved_half_width_s"),limited=sum(int(r["budget_limited"]) for r in a),
                        adaptive_hits=sum(r["target_achieved"]=="1" for r in a),
                        fixed_hits=sum(r["target_achieved"]=="1" for r in b),complete=int(complete))
            item["calls_saved_pct"]=100*(1-item["adaptive_calls"]/c["budget"]) if complete else ""
            item["time_saved_pct"]=100*(1-item["adaptive_time_s"]/item["fixed_time_s"]) if complete else ""
            summary.append(item)
    if data:
        write(out/"adaptive.csv",summary)
        write(out/"adaptive_replications.csv",data)
        write(out/"adaptive_units.csv",units)
    return data


def route_data(paths,out,c,audit):
    if "H_train" not in paths:
        return
    choices = load(out.parent/"frozen_routes.csv")
    check(len(choices)==64 and len(groups(choices,"stops","criterion","lambda","method"))==64,"route coverage")
    chosen = groups(choices,"stops","criterion","lambda")
    table,distribution = [],[]
    for split,name in [("train","H_train"),("validation","J_holdout")]:
        if name not in paths:
            continue
        path = paths[name]
        raw = audit.raw(path)["plain","1"]
        check(len(raw)==c["routes"] and not load(path/"routes.csv"),"route split")
        matrices = []
        for row in raw:
            legs = load(path/row["matrix"])
            matrix = {(v["from_name"],v["to_name"]):float(v["estimated_s"]) if v["found"]=="1" else math.inf for v in legs}
            check(len(matrix)==len(legs)==72,"expected all directed pairs")
            matrices.append(matrix)
        times = {}
        for r in choices:
            key = r["route"]
            if key in times:
                continue
            stops = key.split(" > ")
            check(len(stops)==len(set(stops))==int(r["stops"])+2 and stops[0]=="Republic Square"
                  and stops[-1]=="Slavija","invalid route")
            times[key] = [sum(matrix[a,b] for a,b in zip(stops,stops[1:])) for matrix in matrices]
            for x,t in zip(raw,times[key]):
                distribution.append(dict(split=split,route=key,scenario_seed=x["scenario_seed"],
                                         duration_s=t if math.isfinite(t) else "",missing=int(not math.isfinite(t))))
        for (stops,criterion,lam),items in chosen.items():
            initial, = [r["route"] for r in items if r["method"]=="baseline"]
            exact, = [float(r["objective_s"]) for r in items if r["method"]=="exact"]
            for r in items:
                key = r["route"]
                check(set(key.split(" > "))==set(initial.split(" > ")),"locations changed")
                x = times[key]
                miss = sum(not math.isfinite(t) for t in x)
                z = dict(split=split,stops=stops,criterion=criterion,weight=lam,method=r["method"],route=key,n=len(x),
                         missing=miss,sim_incomplete=sum(a["completed"]!="1" for a in raw),
                         train_solver_ms=r["runtime_ms"],train_evaluations=r["evaluations"],
                         train_gap_pct=100*(float(r["objective_s"])-exact)/exact)
                stats = {k:"" for k in ("mean_s","sd_s","p_late","expected_excess_s","var95_s","cvar95_s",
                                       "objective_s","worst_s","paired_delta_s","paired_se_s")}
                if miss==0:
                    stats.update(risk(x))
                    stats["worst_s"]=max(x)
                    stats["objective_s"]=stats["mean_s"]+float(lam)*stats["sd_s" if criterion=="sd" else "cvar95_s"]
                    if split=="train":
                        near(stats["objective_s"],r["objective_s"],"training score")
                        check(z["train_gap_pct"]>=-1e-6,"invalid optimality gap")
                    diff = [t-b for t,b in zip(x,times[initial])]
                    if all(map(math.isfinite,diff)):
                        stats["paired_delta_s"]=mean(diff)
                        stats["paired_se_s"]=stdev(diff)/math.sqrt(len(x))
                table.append(dict(**z,**stats))
    # Compare each frozen choice with the mean-only optimum on the same scenarios.
    for row in table:
        baseline, = [r for r in table if r["split"]==row["split"] and r["stops"]==row["stops"]
                     and r["method"]=="exact" and r["criterion"]=="sd" and float(r["weight"])==0]
        row["changed_from_mean_optimum"] = int(row["route"]!=baseline["route"])
        original, = [r for r in table if r["split"]=="train" and all(r[k]==row[k]
                      for k in ("criterion","method","weight","stops"))]
        for field in ("mean_s","cvar95_s"):
            row["change_from_train_"+field] = (row[field]-original[field]
                if row[field]!="" and original[field]!="" else "")
    write(out/"route_scores.csv",table)
    write(out/"route_distributions.csv",distribution)


def combined(paths,out,c,audit,g):
    if "K_1_A" not in paths:
        return
    rows = []
    eps = c["pilots"][0][1]
    selected = [x for x in g if x["series"]==f"G_{c['pilots'][0][0]}_{eps}" and
                x["method"]=="antithetic" and x["sampling_policy"]=="adaptive"]
    for r in selected:
        n,i = int(r["total_simulations"]),int(r["replication"])
        for suffix in ("A","B","CDE"):
            path = paths[f"K_{i}_{suffix}"]
            fixed = audit.compare(path,[n],1,suffix!="CDE",suffix=="CDE")
            for x in fixed:
                code = suffix[METHODS.index(x["method"])]
                rows.append(dict(code=code,rep=i,n=n,method=x["method"],threads=x["threads"],
                                 runtime_s=x["runtime_s"],mean_s=x["mean_s"],se_s=x["se_s"],pilot_n=0))
        rows.append(dict(code="F",rep=i,n=n,method="antithetic_adaptive",threads=r["threads"],
                         runtime_s=r["total_runtime_s"],mean_s=r["mean_s"],se_s=r["standard_error_s"],pilot_n=r["pilot_n"]))
    summary = []
    for code in "ABCDEF":
        records = [r for r in rows if r["code"]==code]
        check(len(records)==c["adaptive_reps"],"K missing")
        t = avg(records,"runtime_s")
        v = variance(float(r["mean_s"]) for r in records) if len(records)>1 and all(r["mean_s"] for r in records) else ""
        if code=="A":
            t0,v0 = t,v
        summary.append(dict(code=code,method=records[0]["method"],threads=records[0]["threads"],
                            reps=len(records),avg_calls=avg(records,"n"),time_s=t,time_ratio_to_A=t0/t,
                            mean_se_s=avg(records,"se_s"),variance=v,re=v0*t0/(v*t) if v and v0 else "",
                            epsilon_s=eps,hits=sum(bool(x["se_s"]) and 1.96*float(x["se_s"])<=eps for x in records)))
    write(out/"combined_replications.csv",rows)
    write(out/"combined.csv",summary)


def main(out):
    index = json.loads((out/"index.json").read_text())
    root = out.parent
    paths = {k:root/v for k,v in index["paths"].items()}
    c = json.loads((root/"environment.json").read_text(encoding="utf8"))["identity"]["config"]
    audit = Audit()
    scaling(paths,out,c,audit)
    mc(paths,out,c,audit)
    route_data(paths,out,c,audit)
    g = adaptive(paths,out,c,audit)
    combined(paths,out,c,audit,g)
    maximum = sum(int(x["max_calls"]) for x in load(out/"plan.csv"))
    check(audit.calls<=maximum,"over budget")
    summary = dict(mode=index["mode"],threads=index["threads"],jobs=len(paths),actual_calls=audit.calls,
                   max_calls=maximum,incomplete=audit.missing,independent_streams=len(audit.inputs))
    print(summary)
    (out/"checks.json").write_text(json.dumps(summary,indent=2),encoding="utf8")
    from plot_final import plot
    plot(out,index["mode"])


if __name__=="__main__":
    main(Path(sys.argv[1]))
