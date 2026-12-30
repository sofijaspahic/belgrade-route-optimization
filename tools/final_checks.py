"""Integrity checks independent of the C++ estimators. No simulation or model fitting."""
from collections import defaultdict
import math
import statistics as st
from benchmark_hpc import read

METHODS = ("plain","antithetic","stratified")


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def near(x,y,name):
    check(math.isclose(float(x),float(y),rel_tol=2e-9,abs_tol=1e-8),f"{name}: {x} != {y}")


def groups(rows,*keys):
    result = defaultdict(list)
    for r in rows:
        result[tuple(r[k] for k in keys)].append(r)
    return result


def load(path):
    rows = read(path)
    for r in rows:
        check(None not in r and None not in r.values(),str(path))
        check(not any(v.lower() in {"nan","-nan","inf","-inf","+inf"} for v in r.values()),str(path))
    return rows


def risk(x,w=None):
    w = w or [1/len(x)]*len(x)
    near(sum(w),1,"probability")
    mu = sum(t*a for t,a in zip(x,w))
    ordered = sorted(zip(x,w))
    acc = 0
    for var,a in ordered:
        acc += a
        if acc >= .95-1e-12:
            break
    tail, remaining = 0,.05
    for t,a in reversed(ordered):
        take = min(a,remaining)
        tail += take*t
        remaining -= take
        if remaining <= 0:
            break
    return dict(mean_s=mu,sd_s=math.sqrt(sum(a*(t-mu)**2 for a,t in zip(w,x))),
                p_late=sum(a for a,t in zip(w,x) if t>3000),
                expected_excess_s=sum(a*max(t-3000,0) for a,t in zip(w,x)),var95_s=var,cvar95_s=tail/.05)


def moments(rows):
    m = rows[0]["method"]
    x = [float(r["travel_s"]) for r in rows]
    buckets = groups(rows,"stratum_id")
    probs = {k:float(v[0]["stratum_probability"]) for k,v in buckets.items()}
    near(sum(probs.values()),1,"stratum coverage")
    weights = [probs[(r["stratum_id"],)]/len(buckets[(r["stratum_id"],)]) for r in rows]
    units = {k:[float(a["travel_s"]) for a in v] for k,v in buckets.items()}
    if m=="antithetic":
        check(len(x)%2==0,"broken pair")
        units = {("0",):[(a+b)/2 for a,b in zip(x[::2],x[1::2])]}
    se2 = sum(probs[k]**2*st.variance(v)/len(v) for k,v in units.items())
    return risk(x,weights),math.sqrt(se2),weights,units


class Audit:
    def __init__(self):
        self.inputs = set()
        self.internal = set()
        self.calls = self.missing = 0

    def raw(self,path,independent=True):
        data = load(path/"scenarios.csv")
        persons = groups(load(path/"tourists.csv"),"method","rep","scenario_id")
        check(len(persons)==len(data),"tourist/scenario mismatch")
        self.calls += len(data)
        streams = groups(data,"method","rep")
        for (method,rep),rows in streams.items():
            check([int(r["scenario_id"]) for r in rows]==list(range(len(rows))),"ID/order")
            seeds = {r["input_seed"] for r in rows}
            internal = {r["scenario_seed"] for r in rows}
            check(len(seeds)==1 and len(internal)==len(rows),"stream duplicate")
            if independent:
                check(not self.inputs.intersection(seeds) and not self.internal.intersection(internal),
                      f"unplanned stream reuse {path}")
                self.inputs.update(seeds)
                self.internal.update(internal)
            if method=="antithetic":
                check(len(rows)%2==0,"odd number of calls")
                for a,b in zip(rows[::2],rows[1::2]):
                    coords = [k for k in a if k.startswith("u_")]
                    check(len(coords)==9,"wrong input dimension")
                    for k in coords:
                        near(float(a[k])+float(b[k]),1,"pair")
            for i,r in enumerate(rows):
                check(int(r["scenario_seed"])==int(rows[0]["scenario_seed"])+i,"internal sequence")
                if method=="stratified":
                    h = int(r["stratum_id"])
                    lo,hi = [(0,.25),(.25,.75),(.75,1)][h]
                    check(lo<=float(r["u_demand_level"])<hi,"stratum membership")
                    near(r["stratum_probability"],hi-lo,"stratum mass")
                check((path/r["matrix"]).is_file(),"missing matrix")
                near(r["deadline_s"],3000,"deadline")
                people = persons[method,rep,r["scenario_id"]]
                check(len(people)==len({t["agent_id"] for t in people})==int(r["tourists"])==6,"tourist count")
                done = [t for t in people if t["completed"]=="1"]
                check(len(done)==int(r["completed_tourists"]) and (len(done)==6)==(r["completed"]=="1"),"completion")
                r["person_late"] = sum(float(t["travel_s"])>3000 for t in done)/6
                if len(done)==6:
                    near(r["travel_s"],st.mean(float(t["travel_s"]) for t in people),"travel")
                    near(r["late"],int(float(r["travel_s"])>3000),"late")
                else:
                    self.missing += 1
                    check(not r["travel_s"],"imputed travel time")
            near(sum(float(r["scenario_weight"]) for r in rows),1,"total mass")
            for bucket in groups(rows,"stratum_id").values():
                for item in bucket:
                    near(item["scenario_weight"],float(item["stratum_probability"])/len(bucket),"scenario weight")
        return streams

    def estimate(self,rows,r,adaptive=False):
        if any(x["completed"]!="1" for x in rows):
            check(not r["mean_s"] and float(r["p_incomplete"])>0,"incomplete outcome")
            return
        metrics,se,w,_ = moments(rows)
        for k,v in metrics.items():
            if k in r:
                near(r[k],v,k)
        near(r["variance_s2"],metrics["sd_s"]**2,"variance")
        near(r["estimator_variance_s2"],se*se,"mean variance")
        near(r["standard_error_s" if adaptive else "se_s"],se,"SE")
        near(r["individual_p_late"],sum(a*x["person_late"] for a,x in zip(w,rows)),"individual p")
        near(r["ci_lower_s" if adaptive else "ci95_low_s"],metrics["mean_s"]-1.96*se,"lower")
        near(r["ci_upper_s" if adaptive else "ci95_high_s"],metrics["mean_s"]+1.96*se,"upper")
        if adaptive:
            near(r["achieved_half_width_s"],1.96*se,"achieved width")
            check(int(r["target_achieved"])==int(1.96*se<=float(r["epsilon_s"])),"hit")
            near(r["tail_mass"],.05,"tail mass")

    def compare(self,path,sizes,reps,plain=False,independent=True):
        streams = self.raw(path,independent)
        records = load(path/"replications.csv")
        methods = METHODS[:1] if plain else METHODS
        keys = {(m,str(i),str(n)) for m in methods for i in range(1,reps+1) for n in sizes}
        check(len(records)==len(keys) and set(groups(records,"method","rep","n"))==keys,"missing or duplicate replication")
        check(set(streams)=={(m,r) for m,r,n in keys},"stream count")
        for r in records:
            rows = streams[r["method"],r["rep"]]
            check(len(rows)==max(sizes),"prefix size")
            self.estimate(rows[:int(r["n"])],r)
            near(r["runtime_s"],sum(float(r[k]) for k in ("generation_s","simulation_matrix_s","statistics_s")),"time")
        return records

    def adaptive(self,path,pilot,eps,c):
        records = load(path/"replications.csv")
        stored = groups(load(path/"units.csv"),"method","rep","phase","stratum_id")
        keys = {(m,p,str(i)) for m in METHODS for p in ("fixed","adaptive") for i in range(1,c["adaptive_reps"]+1)}
        check(len(records)==len(keys) and set(groups(records,"method","sampling_policy","replication"))==keys,"G incomplete")
        for r in records:
            m,i = r["method"],r["replication"]
            sub = path/m/i
            adapt = r["sampling_policy"]=="adaptive"
            n = int(r["actual_main_n"])
            check(int(r["pilot_n"])==(pilot if adapt else 0) and int(r["total_simulations"])==n+int(r["pilot_n"])
                  and int(r["total_simulations"])<=c["budget"] and float(r["epsilon_s"])==eps,"budget")
            near(r["total_runtime_s"],float(r["pilot_runtime_s"])+float(r["main_runtime_s"]),"pilot cost")
            if adapt:
                a = self.raw(sub/"pilot")[m,i]
                check(len(a)==pilot and a[0]["input_seed"]==r["pilot_seed"],"pilot")
                if not n:
                    check(r["status"]=="pilot_incomplete" and not r["mean_s"],"pilot failed")
                    continue
                check(n>=c["minimum"],"minimum")
                units = moments(a)[3]
                for (h,),sample in units.items():
                    saved, = stored[m,i,"pilot",h]
                    near(saved["unit_variance_s2"],st.variance(sample),"stored pilot variance")
                    check(len(sample)==int(saved["independent_units"]),"pilot unit count")
            else:
                check(n==c["budget"],"fixed budget")
            b = self.raw(sub/("main" if adapt else "fixed"))[m,i]
            check(len(b)==n and b[0]["input_seed"]==r["main_seed"],"main")
            self.estimate(b,r,True)
            if adapt:
                var = 0
                for k,bucket in groups(b,"stratum_id").items():
                    count = len(bucket)//2 if m=="antithetic" else len(bucket)
                    var += float(bucket[0]["stratum_probability"])**2*st.variance(units[k])/count
                near(r["predicted_half_width_s"],1.96*math.sqrt(var),"pilot prediction")
        return records
