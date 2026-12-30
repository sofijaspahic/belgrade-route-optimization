"""Task 4 driver. One immutable attempt folder per executable invocation."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import statistics as st
import subprocess
import sys
import time
from benchmark_hpc import hardware, power, command, read, write, setting, fingerprint

BUILD = Path("build-integration")
PROFILES = json.loads(Path("configs/hpc/final_campaign.json").read_text(encoding="utf8"))
BASE = Path("configs/hpc/hpc_profile_smoke.yaml").read_text(encoding="utf8").split("benchmark:")[0]
BOUNDS = "  boundaries: [0, 0.25, 0.75, 1]\n  probabilities: [0.25, 0.5, 0.25]\n"
PROGRAMS = ("profile_hpc","compare_mc","adaptive_mc","optimize_route")


def now():
    return dt.datetime.now().astimezone().isoformat()


def save(path, data):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data,indent=2,ensure_ascii=False),encoding="utf8")
    tmp.replace(path)


def verify(condition, reason):
    if not condition:
        raise ValueError(reason)


def exe(name):
    return BUILD/(name+".exe" if os.name=="nt" else name)


def select(c, experiment):
    if experiment == "all":
        return set("ACDGHIJK") | ({"B"} if c["weak"] else set()) | ({"F"} if c["reference"] else set())
    required = {"E":"D","I":"HI","H":"HI","J":"HIJ","K":"GK"}
    if experiment=="B":
        return {"B"}
    if experiment=="K":
        return {"A","G","K","first_pilot"}
    return {"A"} | set(required.get(experiment,experiment))


def plan(c, selected):
    a = sum(int(n)*len(ps) for n,ps in c["strong"].items())*c["repeat"]
    pilots = c["pilots"][:1] if "first_pilot" in selected else c["pilots"]
    g = len(pilots)*c["adaptive_reps"]*6*c["budget"]
    entries = [
        ("A",a,f"strong {c['strong']} x {c['repeat']}"),
        ("C",int(next(iter(c["strong"])))*5*c["repeat"],"baseline p=1,p* + io,storage,static; reuse A"),
        ("D",3*c["sizes"][-1]*c["replications"],f"MC + E {c['sizes']} x {c['replications']}"),
        ("G",g,f"adaptive profiles {pilots} x {c['adaptive_reps']}"),
        ("H",c["routes"],"train + H/I, 3 and 5 stops, SD/CVaR95, 4 lambdas"),
        ("J",c["routes"],"independent validation of frozen routes"),
        ("K",5*c["budget"]*c["adaptive_reps"],"five fixed controls at the realized adaptive budget"),
        ("B",4*sum(c["weak"] or [1,2,4,8,16,22])*c["repeat"],"weak 4 per thread"),
        ("F",c["reference"] or 1000,"independent fixed-tour reference")]
    return [dict(id=k,max_calls=n,design=d) for k,n,d in entries if k in selected]


def execution(variant="optimized"):
    io = "legacy" if variant in ("baseline","storage") else "export"
    opt = "false" if variant in ("baseline","io") else "true"
    policy, chunk = ("static",0) if variant=="static" else ("dynamic",1)
    return f"execution:\n  optimized: {opt}\n  io: {io}\n  schedule: {policy}\n  chunk: {chunk}\n  profile: true\n"


class Campaign:
    def __init__(self, root, mode, c, resume):
        self.root = root
        self.c = c
        self.data = {}
        cache = (BUILD/"CMakeCache.txt").read_text(encoding="utf8")
        flags = [s for s in cache.splitlines() if s.startswith(("CMAKE_BUILD_TYPE:","CMAKE_CXX_FLAGS_RELEASE:",
                "OpenMP_CXX_FLAGS:","CMAKE_GENERATOR:","WITH_VIEWER:"))]
        verify(any("CMAKE_BUILD_TYPE:" in s and s.endswith("=Release") for s in flags),"Release build required")
        machine = hardware()
        identity = dict(mode=mode,config=c,hardware=machine,flags=flags,
                        executables={p:hashlib.sha256(exe(p).read_bytes()).hexdigest() for p in PROGRAMS},
                        template=hashlib.sha256(BASE.encode()).hexdigest())
        meta = root/"environment.json"
        if resume:
            verify(json.loads(meta.read_text(encoding="utf8"))["identity"]==identity,"different campaign/build/host")
        else:
            root.mkdir(parents=True,exist_ok=False)
            save(meta,dict(identity=identity,started=now(),power=power(),git_commit=command("git","rev-parse","HEAD"),
                           git_status=command("git","status","--short"),python=sys.version))
        self.log = root/"events.jsonl"

    def event(self, **entry):
        with self.log.open("a",encoding="utf8") as out:
            out.write(json.dumps(dict(timestamp=now(),power=power(),**entry))+"\n")

    def run(self, key, program, yaml, report, count, **tags):
        base = self.root/key
        base.mkdir(exist_ok=True)
        done = base/"completed.json"
        if done.exists():
            saved = json.loads(done.read_text())
            folder = base/saved["attempt"]
            verify((folder/"input.yaml").read_text(encoding="utf8")==yaml.replace("__OUTPUT__",(folder/"data").as_posix()) and saved["program"]==program,
                   f"configuration changed for {key}")
            verify(len(read(folder/"data"/report))==count,f"missing rows in {key}")
            print("reuse",key,flush=True)
        else:
            folder = base/str(1+max((int(p.name) for p in base.iterdir() if p.is_dir() and p.name.isdigit()),default=0))
            folder.mkdir()
            cfg = folder/"input.yaml"
            cfg.write_text(yaml.replace("__OUTPUT__",(folder/"data").as_posix()),encoding="utf8")
            output = folder/"data"
            args = [exe(program),cfg]
            if program!="optimize_route":
                args.append(output)
            start = time.monotonic()
            state = dict(id=key,attempt=folder.name,program=program,started=now(),power_before=power(),**tags)
            self.event(status="started",**state)
            print(now()[11:19],key,program,flush=True)
            try:
                with (folder/"run.log").open("wb") as out:
                    subprocess.run(args,stdout=out,stderr=subprocess.STDOUT,check=True)
                verify(len(read(output/report))==count,f"unexpected {report} size in {key}")
                if program=="profile_hpc":
                    obs = read(output/report)[0]
                    verify(obs["build_type"]=="Release" and int(obs["actual_threads"])==tags["threads"],key)
                    verify(len(list((output/"matrices").glob("*.csv")))==tags["n"],key+" missing matrix")
                state.update(finished=now(),elapsed_s=time.monotonic()-start,power_after=power())
                save(done,state)
                self.event(status="completed",**state)
            except BaseException as e:
                self.event(status="failed",error=str(e),**state)
                raise
        self.data[key] = folder/"data"
        return self.data[key]

    def profile(self,key,n,p,variant="optimized",master=12345,first=1001,optimize=True):
        text = setting(BASE,"seed",first)+execution(variant)
        text += f"benchmark:\n  scenarios: {n}\n  threads: {p}\n  master_seed: {master}\n  method: plain\n"
        text += f"  optimize: {str(optimize).lower()}\n"+BOUNDS
        return self.run(key,"profile_hpc",text,"observation.csv",1,n=n,threads=p,variant=variant,master=master)

    def scaling(self,kind):
        c = self.c
        if kind=="A":
            jobs = [(int(n),p) for n,ps in c["strong"].items() for p in ps]
        else:
            jobs = [(4*p,p) for p in c["weak"] or [1,2,4,8,16,22]]
        times, hashes = {}, {}
        for r in range(c["repeat"]):
            for n,p in (jobs[::-1] if r%2 else jobs):
                key = f"{kind}_{n}_{p}_{r+1}"
                path = self.profile(key,n,p)
                code = fingerprint(path)
                verify(hashes.setdefault(n,code)==code,f"results differ at {key}")
                times.setdefault((n,p),[]).append(float(read(path/"observation.csv")[0]["batch_s"]))
        target = jobs[0][0]
        return min((st.median(v),p) for (n,p),v in times.items() if n==target)[1]

    def ablation(self,p):
        n = int(next(iter(self.c["strong"])))
        ref = fingerprint(self.data[f"A_{n}_1_1"])
        jobs = [(1,"baseline"),(p,"baseline"),(p,"io"),(p,"storage"),(p,"static")]
        for r in range(self.c["repeat"]):
            for q,v in dict.fromkeys(jobs[::-1] if r%2 else jobs):
                path = self.profile(f"C_{v}_{q}_{r+1}",n,q,v)
                verify(fingerprint(path)==ref,"ablation result changed")

    def compare(self,key,p,master,sizes,reps,variant="optimized",plain=False):
        cfg = BASE+execution(variant)+f"comparison:\n  master_seed: {master}\n  threads: {p}\n  replications: {reps}\n"
        cfg += f"  plain_only: {str(plain).lower()}\n  sample_sizes: {sizes}\n"+BOUNDS
        return self.run(key,"compare_mc",cfg,"replications.csv",len(sizes)*reps*(1 if plain else 3),
                        master=master,threads=p,n=sizes[-1])

    def adaptive(self,p,k,pilot,eps):
        c = self.c
        cap, reps, master = c["budget"], c["adaptive_reps"], 42001+k
        cfg = BASE+execution()+f"""adaptive:
  master_seed: {master}
  threads: {p}
  replications: {reps}
  pilot_n: {pilot}
  min_main_n: {c['minimum']}
  max_total_n: {cap}
  fixed_n: {cap}
  epsilon_s: {eps}
  confidence: 0.95
  matched: false
"""+BOUNDS
        return self.run(f"G_{pilot}_{eps}","adaptive_mc",cfg,"replications.csv",6*reps,master=master,threads=p)

    def routes(self,p,validate):
        n = self.c["routes"]
        train = self.profile("H_train",n,p,master=45001,first=1000001,optimize=False)
        rows = []
        for count,stops in [(3,"Skadarlija, Tašmajdan, Nikola Tesla Museum"),
                            (5,"Saint Sava Temple, Skadarlija, Kalemegdan, Tašmajdan, Nikola Tesla Museum")]:
            tour = self.root/f"tour{count}.yaml"
            before, itinerary = BASE.split("tourist_itinerary:\n",1)
            text = before+"tourist_itinerary:\n"+setting(itinerary,"attractions","["+stops+"]")
            if not tour.exists():
                tour.write_text(text,encoding="utf8")
            verify(tour.read_text(encoding="utf8")==text,"itinerary changed")
            for criterion in ["sd","cvar95"]:
                key = f"I_{count}_{criterion}"
                # Freeze a separate YAML for every solver run.
                cfg = f"""name: {key}
scenario: {tour.as_posix()}
matrices: {(train/'matrices').as_posix()}
output: __OUTPUT__
monte_carlo:
  criterion: {criterion}
lambdas: [0, 0.5, 1, 2]
exact_max_stops: 5
timing_repetitions: 5
"""
                path = self.run(key,"optimize_route",cfg,"optimization.csv",16)
                rows.extend(read(path/"optimization.csv"))
        lock = self.root/"frozen_routes.csv"
        if not lock.exists():
            write(lock,rows)
        verify(read(lock)==rows,"optimizer results no longer match the frozen routes")
        verify(all(r["feasible"]=="1" for r in rows),"infeasible training route, review before validation")
        if validate:
            valid = self.profile("J_holdout",n,p,master=45002,first=2000001,optimize=False)
            verify(not read(valid/"routes.csv"),"holdout used for optimization")
            for k in ("input_seed","scenario_seed"):
                verify({v[k] for v in read(train/"scenarios.csv")}.isdisjoint(v[k] for v in read(valid/"scenarios.csv")),
                       "training and validation overlap")

    def combined(self,p,adaptive):
        for row in read(adaptive/"replications.csv"):
            if (row["method"],row["sampling_policy"])!=("antithetic","adaptive"):
                continue
            n, r = int(row["total_simulations"]),int(row["replication"])
            verify(n%2==0 and n>=6 and row["status"]!="pilot_incomplete","invalid realized K budget")
            # All three controls use exactly the same plain input and internal seeds.
            jobs = [("A",1,"baseline",True),("B",1,"optimized",True),("CDE",p,"optimized",False)]
            signatures = []
            for suffix,q,variant,plain in (jobs if r%2 else jobs[::-1]):
                path = self.compare(f"K_{r}_{suffix}",q,43000+r,[n],1,variant,plain)
                signatures.append([{k:v for k,v in a.items() if k!="runtime_s"} for a in read(path/"scenarios.csv")
                                   if a["method"]=="plain"])
            verify(signatures[0]==signatures[1]==signatures[2],"K controls differ")

    def execute(self,selected):
        c = self.c
        p = self.scaling("A") if "A" in selected else 1
        print("p* =",p,flush=True)
        if "C" in selected:
            self.ablation(p)
        if "D" in selected:
            self.compare("D",p,41001,c["sizes"],c["replications"])
        if "H" in selected:
            self.routes(p,"J" in selected)
        if "G" in selected:
            for k,(pilot,eps) in enumerate(c["pilots"]):
                if k and "first_pilot" in selected:
                    break
                path = self.adaptive(p,k,pilot,eps)
                if not k and "K" in selected:
                    self.combined(p,path)
        if "B" in selected:
            self.scaling("B")
        if "F" in selected:
            self.profile("F_reference",c["reference"] or 1000,p,master=45003,first=3000001,optimize=False)
        return p


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode",choices=PROFILES,default="smoke")
    parser.add_argument("--experiment",choices=["all",*"ABCDEFGHIJK"],default="all")
    parser.add_argument("--plan",action="store_true")
    parser.add_argument("--collect-only",action="store_true",help="save raw outputs pending analysis")
    parser.add_argument("--resume",type=Path)
    parser.add_argument("--output",type=Path)
    args = parser.parse_args()
    c = PROFILES[args.mode]
    selected = select(c,args.experiment)
    tasks = plan(c,selected)
    print(args.mode, "full mode estimate:",c["duration"].replace("–","-"),flush=True)
    for job in tasks:
        print(job["id"],job["max_calls"],job["design"])
    print("Maximum calls",sum(j["max_calls"] for j in tasks),flush=True)
    if args.plan:
        return
    root = args.resume or args.output or Path("results/outputs")/dt.datetime.now().strftime("final_"+args.mode+"_%Y%m%d_%H%M%S")
    print("Campaign",root,flush=True)
    campaign = Campaign(root,args.mode,c,bool(args.resume))
    step = root/dt.datetime.now().strftime("session_%Y%m%d_%H%M%S_%f")
    step.mkdir()
    write(step/"plan.csv",tasks)
    campaign.event(status="running",selection=args.experiment,session=step.name)
    try:
        p = campaign.execute(selected)
        save(step/"index.json",dict(mode=args.mode,selected=sorted(selected),threads=p,
             scripts={s:hashlib.sha256(Path("tools",s+".py").read_bytes()).hexdigest()
                      for s in ("final_campaign","analyze_final","final_checks","plot_final","benchmark_hpc","plot_hpc_results")},
             paths={k:str(v.resolve().relative_to(root.resolve())) for k,v in campaign.data.items()}))
        if args.collect_only:
            campaign.event(status="pending_analysis",selection=args.experiment,session=step.name)
            print("Collected, analysis pending",step,flush=True)
            return
        print("Auditing",step,flush=True)
        subprocess.run([sys.executable,"tools/analyze_final.py",step],check=True)
        campaign.event(status="passed",selection=args.experiment,session=step.name)
        print("Verified",args.mode,args.experiment,step,flush=True)
    except BaseException as exc:
        campaign.event(status="failed",selection=args.experiment,error=str(exc),session=step.name)
        raise


if __name__=="__main__":
    main()
