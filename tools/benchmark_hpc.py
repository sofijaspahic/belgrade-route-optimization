"""Release benchmark driver. Run from the repository root. No third party packages."""
import argparse
import csv
import ctypes as ct
import datetime as dt
import hashlib
import itertools
import json
import os
from pathlib import Path
import platform
import re
import statistics as st
import subprocess
import sys
from collections import Counter, defaultdict


def command(*args):
    try:
        return subprocess.check_output(args, stderr=subprocess.DEVNULL).decode(errors="replace").strip()
    except (OSError, subprocess.CalledProcessError):
        return None


def hardware():
    info = dict(cpu=platform.processor(), logical=os.cpu_count(), os=platform.platform(), physical=None)
    if os.name == "nt":
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
            info["cpu"] = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
        k = ct.windll.kernel32
        size = ct.c_ulong()
        k.GetLogicalProcessorInformationEx(0, None, ct.byref(size))
        buf = ct.create_string_buffer(size.value)
        if k.GetLogicalProcessorInformationEx(0, buf, ct.byref(size)):
            classes = Counter()
            pos = 0
            while pos < size.value:
                # One PROCESSOR_RELATIONSHIP per core. Flags bit 0 = SMT.
                length = ct.c_uint.from_buffer(buf, pos+4).value
                if length < 32:
                    raise ValueError("invalid Windows topology")
                classes[f"efficiency_class_{buf.raw[pos+9]}_smt_{buf.raw[pos+8]&1}"] += 1
                pos += length
            info.update(physical=sum(classes.values()), core_classes=classes)
        mem = (ct.c_ulonglong * 8)()
        mem[0] = ct.sizeof(mem)
        if k.GlobalMemoryStatusEx(ct.byref(mem)):
            info["ram_gib"] = round(mem[1]/2**30, 2)
        info["power_plan"] = command("powercfg", "/getactivescheme")
    elif Path("/proc/cpuinfo").exists():
        records = Path("/proc/cpuinfo").read_text().split("\n\n")
        cpu = [dict(re.findall(r"^([^:\t]+)\s*:\s*([^\n]+)", row, re.M)) for row in records]
        cores = {(x.get("physical id"), x["core id"]) for x in cpu if "core id" in x}
        info.update(physical=len(cores) or None, cpu=cpu[0].get("model name"))
        info["ram_gib"] = round(os.sysconf("SC_PHYS_PAGES")*os.sysconf("SC_PAGE_SIZE")/2**30, 2)
    return info


def power():
    status = (ct.c_ubyte * 12)()
    if os.name == "nt" and ct.windll.kernel32.GetSystemPowerStatus(ct.byref(status)):
        return {0: "battery", 1: "AC"}.get(status[0], "unknown")
    return "unknown"


def read(path):
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))


def write(path, rows):
    with path.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def fingerprint(folder):
    digest = hashlib.sha256()
    for file in ["matrix.checksum", "statistics.csv", "routes.csv", "tourists.csv"]:
        digest.update((folder/file).read_bytes())
    for row in read(folder/"scenarios.csv"):
        del row["runtime_s"], row["matrix"]
        digest.update(json.dumps(row, sort_keys=True).encode())
    return digest.hexdigest()


def setting(text, key, value=None):
    # Only edit unique scalar fields of our templates. C++ parses the full YAML.
    pattern = rf"^  {key}: *([^#\n]+)"
    matches = re.findall(pattern, text, re.M)
    if len(matches) != 1:
        raise ValueError(f"expected one {key} in template")
    if value is None:
        return matches[0].strip()
    return re.sub(pattern, f"  {key}: {value}", text, flags=re.M)


def variants(args):
    if args.mode == "schedule":
        for policy, chunk in [("static", 0), ("dynamic", 1), ("dynamic", 2), ("dynamic", 4), ("guided", 1)]:
            yield f"{policy}{chunk}", policy, chunk, "legacy", False, True
    elif args.mode == "ablation":
        yield "baseline", "dynamic", 1, "legacy", False, True
        yield "io", "dynamic", 1, "export", False, True
        yield "schedule", args.schedule, args.chunk, "legacy", False, True
        yield "storage", "dynamic", 1, "legacy", True, True
        yield "combined", args.schedule, args.chunk, "export", True, True
        yield "no_export", args.schedule, args.chunk, "memory", True, True
    elif args.mode == "overhead":
        for enabled in (False, True):
            yield "on" if enabled else "off", "dynamic", 1, "legacy", False, enabled
    else:
        yield args.variant, args.schedule, args.chunk, args.io, args.variant == "optimized", not args.no_profile


def summarize(root, rows):
    groups = defaultdict(list)
    for row in rows:
        groups[(row["optimization_variant"],row["requested_threads"],row["scenario_count"])].append(row)
    summary = []
    for group in groups.values():
        r = group[0]
        x = [float(v["total_wall_time_s"]) for v in group]
        b = [float(v["batch_s"]) for v in group]
        p = r["requested_threads"]
        n = r["scenario_count"]
        fields = ("mode","optimization_variant","scheduling_policy","chunk_size","io_mode","sampling_method",
                  "scenario_count","tourist_count","location_count","requested_threads","actual_threads","master_seed")
        s = {key: r[key] for key in fields}
        s.update(repetitions=len(group), median_s=st.median(x), mean_s=st.mean(x),
                 sd_s=st.stdev(x) if len(x)>1 else "", min_s=min(x), max_s=max(x), iqr_s="",
                 batch_median_s=st.median(b), batch_min_s=min(b), batch_max_s=max(b),
                 throughput=n/st.median(x), batch_throughput=n/st.median(b),
                 imbalance=st.median(float(v["imbalance"]) for v in group),
                 speedup="", parallel_efficiency="", batch_speedup="", batch_efficiency="",
                 weak_efficiency="", batch_weak_efficiency="", optimization_speedup="",
                 improvement_pct="", batch_improvement_pct="", result_checksum=r["result_checksum"])
        if len(x) >= 4:
            q = st.quantiles(x, n=4, method="inclusive")
            s["iqr_s"] = q[2]-q[0]
        weak = r["mode"] == "weak"
        base = groups.get((r["optimization_variant"],1,n//p if weak else n))
        if base:
            for prefix, key, values in [("", "total_wall_time_s", x), ("batch_", "batch_s", b)]:
                ratio = st.median(float(v[key]) for v in base)/st.median(values)
                if weak:
                    s[prefix+"weak_efficiency"] = ratio
                else:
                    s[prefix+"speedup"] = ratio
                    s[prefix+"efficiency" if prefix else "parallel_efficiency"] = ratio/p
        ref = groups.get(("baseline",p,n))
        if ref and r["mode"] == "ablation":
            s["optimization_speedup"] = st.median(float(v["total_wall_time_s"]) for v in ref)/st.median(x)
            s["improvement_pct"] = 100*(1-1/s["optimization_speedup"])
            s["batch_improvement_pct"] = 100*(1-st.median(b)/st.median(float(v["batch_s"]) for v in ref))
        summary.append(s)
        for record in group:
            for key in ("speedup","parallel_efficiency","weak_efficiency"):
                record[key] = s[key]
        print(f"{s['optimization_variant']:12} p={p:2} N={n:3} total={s['median_s']:.4f} batch={s['batch_median_s']:.4f} imbalance={s['imbalance']:.3f}")
    write(root/"summary.csv", summary)
    write(root/"benchmark.csv", rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=["smoke","small","strong","weak","schedule","ablation","overhead","size"], default="smoke")
    parser.add_argument("--threads", type=int, nargs="+")
    parser.add_argument("--scenarios", type=int, nargs="+")
    parser.add_argument("--warmups", type=int)
    parser.add_argument("--repetitions", type=int)
    parser.add_argument("--master-seed", type=int)
    parser.add_argument("--tourists", type=int)
    parser.add_argument("--demand", type=float)
    parser.add_argument("--stops", type=int, choices=range(1,4))
    parser.add_argument("--schedule", choices=["static","dynamic","guided"])
    parser.add_argument("--chunk", type=int)
    parser.add_argument("--variant", choices=["baseline","optimized"])
    parser.add_argument("--io", choices=["legacy","export","memory"])
    parser.add_argument("--method", choices=["plain","antithetic","stratified"])
    parser.add_argument("--output", type=Path)
    parser.add_argument("--build", type=Path, default=Path("build-integration"))
    parser.add_argument("--no-profile", action="store_true")
    args = parser.parse_args()
    if args.scenarios and len(args.scenarios)>1 and args.mode!="size":
        parser.error("use --mode size to vary scenario count")
    if args.mode in ("ablation","schedule","overhead") and (args.io or args.variant or args.no_profile):
        parser.error("this comparison defines its own I/O, optimization and profiling settings")
    if args.mode in ("schedule","overhead") and (args.schedule or args.chunk is not None):
        parser.error("this comparison defines its own scheduling settings")
    config = dict(smoke="profile_smoke", small="profile_small", strong="strong_scaling", weak="weak_scaling",
                  size="profile_smoke").get(args.mode, "ablation")
    template = Path(f"configs/hpc/hpc_{config}.yaml").read_text(encoding="utf-8")
    hw = hardware()
    args.schedule = args.schedule or ("static" if args.mode=="ablation" else setting(template,"schedule"))
    if args.chunk is None:
        args.chunk = 0 if args.schedule=="static" else int(setting(template,"chunk"))
    if (args.schedule=="static" and args.chunk!=0) or (args.schedule!="static" and args.chunk<1):
        parser.error("static uses chunk 0, dynamic and guided require a positive chunk")
    args.variant = args.variant or ("optimized" if setting(template,"optimized")=="true" else "baseline")
    args.io = args.io or setting(template,"io")
    args.method = args.method or setting(template,"method")
    for key in ("repetitions","warmups","master_seed"):
        if getattr(args,key) is None:
            setattr(args,key,int(setting(template,key)))
    tokens = setting(template,"thread_counts").strip("[]").replace(" ","").split(",")
    threads = args.threads or [int(k) if k.isdigit() else hw[k] for k in tokens if k.isdigit() or hw.get(k)]
    sizes = args.scenarios or ([8,28] if args.mode=="size" else [int(setting(template,"scenarios"))])
    if min(*threads,*sizes,args.master_seed,args.repetitions)<1 or args.warmups<0:
        parser.error("positive counts and a nonnegative warm-up count required")
    if (args.tourists is not None and args.tourists<1) or (args.demand is not None and not 0 < args.demand < float("inf")):
        parser.error("invalid population override")
    if args.tourists:
        template = setting(template,"tourists",args.tourists)
    if args.demand:
        template = template.replace("population:\n",f"population:\n  demand_multiplier: {args.demand}\n")
    if args.stops:
        stops = setting(template,"attractions").strip("[]").split(", ")
        template = setting(template,"attractions","["+", ".join(stops[:args.stops])+"]")
    root = args.output or Path("results/outputs")/dt.datetime.now().strftime("hpc_"+args.mode+"_%Y%m%d_%H%M%S_%f")
    root.mkdir(parents=True,exist_ok=False)
    exe = (args.build/("profile_hpc.exe" if os.name=="nt" else "profile_hpc")).resolve()
    cache = (args.build/"CMakeCache.txt").read_text(encoding="utf-8",errors="replace")
    flags = [line for line in cache.splitlines() if re.match(r"(CMAKE_(BUILD_TYPE|GENERATOR|CXX_FLAGS(_RELEASE)?)|OpenMP_CXX_FLAGS|WITH_VIEWER):",line)]
    if "CMAKE_BUILD_TYPE:STRING=Release" not in flags and "CMAKE_BUILD_TYPE:UNINITIALIZED=Release" not in flags:
        raise ValueError("use a Release build")
    git = command("git","rev-parse","HEAD") or "unknown"
    hardware_id = hashlib.sha256(json.dumps({k:hw[k] for k in ("cpu","logical","physical","os")},sort_keys=True).encode()).hexdigest()[:12]
    metadata = dict(hardware=hw,hardware_id=hardware_id,flags=flags,git_commit=git,
                    git_status=command("git","status","--short"),exe_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                    args=vars(args),command=sys.argv,started=dt.datetime.now().astimezone().isoformat(),
                    openmp_env={k:v for k,v in os.environ.items() if k.startswith("OMP_")})
    (root/"environment.json").write_text(json.dumps(metadata,indent=2,default=str),encoding="utf-8")
    (root/"template.yaml").write_text(template,encoding="utf-8")
    jobs = list(itertools.product(dict.fromkeys(threads),dict.fromkeys(sizes),variants(args)))
    data, warm, signatures = [], [], {}
    details = defaultdict(list)
    print(root,hw,flush=True)
    for rep in range(1-args.warmups,args.repetitions+1):
        order = jobs if rep%2 else jobs[::-1]
        for p,size,(variant,policy,chunk,io,storage,profile) in order:
            n = size*p if args.mode=="weak" else size
            index = len(data)+len(warm)+1
            ident = f"run{index:04d}"
            folder = root/ident
            text = template
            for key,value in dict(scenarios=n,threads=p,master_seed=args.master_seed,method=args.method,
                                  profile=str(profile).lower(),schedule=policy,chunk=chunk,io=io,
                                  optimized=str(storage).lower()).items():
                text = setting(text,key,value)
            path = root/(ident+".yaml")
            path.write_text(text,encoding="utf-8")
            started = dt.datetime.now().astimezone().isoformat()
            supply = power()
            subprocess.run([exe,path,folder],check=True)
            obs = read(folder/"observation.csv")[0]
            if obs["build_type"]!="Release" or int(obs["actual_threads"])!=p:
                raise RuntimeError(f"wrong build/team in {ident}")
            checksum = fingerprint(folder)
            paths = list((folder/"matrices").glob("*.csv"))
            if len(paths) != (0 if io=="memory" else n):
                raise RuntimeError(f"matrix export mismatch in {ident}")
            if checksum != signatures.setdefault(n,checksum):
                raise RuntimeError(f"result mismatch in {ident}")
            row = dict(benchmark_id=ident,git_commit=git,hardware_id=hardware_id,started=started,power=supply,
                       mode=args.mode,optimization_variant=variant,scheduling_policy=policy,chunk_size=chunk,
                       io_mode=io,optimized=storage,profile=profile,sampling_method=args.method,scenario_count=n,
                       requested_threads=p,repetition=rep,master_seed=args.master_seed,result_checksum=checksum,
                       throughput=n/float(obs["total_wall_time_s"]),**obs)
            if power()!=supply:
                row["power"] = "changed"
            print(ident,variant,n,p,obs["batch_s"],obs["status"],flush=True)
            if rep<=0:
                warm.append(row)
                write(root/"warmup.csv",warm)
                continue
            data.append(row)
            for src,dst in [("workers","threads"),("timing","phases"),("tasks","scenarios")]:
                details[dst].extend(dict(benchmark_id=ident,**v) for v in read(folder/(src+".csv")))
    for name,rows in details.items():
        write(root/(name+".csv"),rows)
    summarize(root,data)


if __name__ == "__main__":
    main()
