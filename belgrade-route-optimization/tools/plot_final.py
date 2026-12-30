"""Plot a single measured campaign. Missing series are skipped, never interpolated."""
from pathlib import Path
from statistics import median
from plot_hpc_results import plt, NAVY, TEAL, RED, rows
from final_checks import groups, METHODS

COLORS = [NAVY,TEAL,RED,"#8061a5","#bd8d16","#537ca6"]
NAMES = ["Obična","Antitetička","Stratifikovana"]


def plot(out,mode,dest=None):
    dest = dest or out/"figures"
    dest.mkdir(exist_ok=False)
    def read(name):
        file = out/(name+".csv")
        return rows(file) if file.exists() else []
    def panel(title,subtitle,count=2):
        fig,axes=plt.subplots(1,count,figsize=(13,5.4),squeeze=False)
        fig.subplots_adjust(left=.077,right=.98,bottom=.20,top=.70,wspace=.31)
        prefix="PROVERA TOKA  /  MALI UZORAK" if mode=="smoke" else mode.upper()
        fig.text(.077,.925,"FINETECH   /   "+prefix,color=TEAL,weight="bold")
        fig.text(.077,.84,title,fontsize=18,weight="bold")
        fig.text(.077,.775,subtitle,fontsize=10)
        for ax in axes[0]:
            ax.set_axisbelow(True)
            ax.grid(axis="y",color="#dce4ea")
        return fig,axes[0]
    def save(fig,name):
        for ext in ("png","svg"):
            file=dest/(name+"."+ext)
            fig.savefig(file,dpi=145,bbox_inches="tight",metadata={"Date":None} if ext=="svg" else None)
            if ext=="svg":
                # Matplotlib adds spaces before newlines inside path coordinates.
                lines=file.read_text(encoding="utf8").splitlines()
                file.write_text("".join(line.rstrip()+"\n" for line in lines),encoding="utf8",newline="\n")
        plt.close(fig)

    scale=read("scaling")
    for (n,),data in groups([r for r in scale if r["series"]=="A"],"n").items():
        data.sort(key=lambda r:int(r["p"]))
        x=[int(r["p"]) for r in data]
        for i,parts in enumerate([("s","speedup"),("efficiency","per_s")]):
            fig,axes=panel("Jako skaliranje na istim scenarijima",
                f"Običan MC   •   N = {n}   •   Ponavljanja po tački {data[0]['reps']}   •   Medijane, raspon min–max za ponovljena vremena")
            for ax,part in zip(axes,parts):
                for k,label,color in [("batch","MC blok",TEAL),("total","Ceo ogled",NAVY)]:
                    ax.plot(x,[float(r[k+"_"+part]) for r in data],marker="o",label=label,color=color)
                    if part=="s" and len(data) and int(data[0]["reps"])>1:
                        ax.fill_between(x,[float(r[k+"_min_s"]) for r in data],
                                          [float(r[k+"_max_s"]) for r in data],color=color,alpha=.15)
                if part=="speedup":
                    ax.plot(x,x,ls="--",label="Idealno",color=RED)
                ax.set(xticks=x,xlabel="Broj niti",ylabel=dict(s="Vreme (s)",speedup="Ubrzanje (×)",
                       efficiency="Efikasnost (1 = 100%)",per_s="Scenariji / s")[part],ylim=(0,None))
                ax.legend(frameon=False,fontsize=9)
            save(fig,f"strong_{n}_{i+1}")
    phases=read("phases")
    strong=[r for r in scale if r["series"]=="A"]
    if phases and strong:
        fig,axes=panel("Koliko vremena zauzima učitavanje mreže?",
            f"Običan MC   •   N po krivoj   •   Medijane {strong[0]['reps']} merenja po tački   •   Senka prikazuje raspon min–max")
        for ((n,),data),color in zip(groups(strong,"n").items(),COLORS):
            data.sort(key=lambda r:int(r["p"]))
            x=[int(r["p"]) for r in data]
            for ax,key in zip(axes,("network","batch")):
                samples=[[float(r["elapsed_time_s"]) for r in phases if r["id"].startswith("A_")
                          and r["n"]==n and int(r["p"])==p and r["phase"]==key] for p in x]
                ax.plot(x,list(map(median,samples)),"o-",color=color,label=f"N = {n}")
                ax.fill_between(x,list(map(min,samples)),list(map(max,samples)),color=color,alpha=.15)
        for ax,title in zip(axes,("Učitavanje mreže (s)","MC blok (s)")):
            ax.set(xlabel="Broj niti",ylabel=title,ylim=(0,None),xticks=sorted({int(r["p"]) for r in strong}))
            ax.legend(frameon=False)
        save(fig,"phases")
    weak=[r for r in scale if r["series"]=="B"]
    if weak:
        fig,axes=panel("Slabo skaliranje",f"Običan MC   •   4 scenarija po niti   •   Ponavljanja {weak[0]['reps']}")
        for ax,metric,label in zip(axes,["efficiency","per_s"],["Efikasnost","Scenariji / s"]):
            for key,color in zip(("batch","total"),COLORS):
                ax.plot([int(r["p"]) for r in weak],[float(r[key+"_"+metric]) for r in weak],"o-",color=color,
                        label="MC blok" if key=="batch" else "Ceo ogled")
                x=[int(r["p"]) for r in weak]
                factors=[float(r["n"]) if metric=="per_s" else float(weak[0][key+"_s"]) for r in weak]
                ax.fill_between(x,[f/float(r[key+"_max_s"]) for f,r in zip(factors,weak)],
                                  [f/float(r[key+"_min_s"]) for f,r in zip(factors,weak)],color=color,alpha=.15)
            ax.set(xlabel="Broj niti",ylabel=label,xticks=[int(r["p"]) for r in weak],ylim=(0,None))
            ax.legend(frameon=False)
        save(fig,"weak")
    controls=[r for r in scale if r["series"]=="C"]
    if controls:
        p=max(int(r["p"]) for r in controls)
        n=controls[0]["n"]
        data=[r for r in scale if r["series"]!="B" and int(r["p"])==p and r["n"]==n]
        labels={"baseline":"Polazna","io":"I/O","storage":"Memorija","static":"Static","optimized":"Zajedno"}
        fig,axes=panel("Promene implementacije pri istom broju niti",
                       f"N = {n}   •   {p} niti   •   Običan MC   •   Broj merenja po varijanti {data[0]['reps']}")
        for ax,metric,title in zip(axes,("batch","total"),("MC blok (s)","Ceo ogled (s)")):
            vals=[float(r[metric+"_s"]) for r in data]
            err=[[v-float(r[metric+"_min_s"]) for r,v in zip(data,vals)],
                 [float(r[metric+"_max_s"])-v for r,v in zip(data,vals)]]
            ax.bar([labels[r["variant"]] for r in data],vals,color=COLORS[:len(data)],yerr=err,capsize=3)
            ax.tick_params(axis="x",labelsize=8)
            ax.set_ylabel(title)
        save(fig,"ablation")
    mc=read("efficiency")
    if mc:
        for key,y1,y2,caption in [("mean_s","average","average_se_s","Sredina i standardna greška"),
                                  ("mean_s","empirical_variance","re","Varijansa i efikasnost procene sredine"),
                                  ("cvar95_s","empirical_variance","re","Varijansa i efikasnost procene CVaR95")]:
            note="Tačke u pozadini su pojedinačne replikacije" if y1=="average" else "Veći RE je povoljniji"
            fig,axes=panel(caption,f"Nezavisne replikacije po metodi {mc[0]['replications']}   •   Prefiksi istog uzorka   •   "+note)
            for ax,field in zip(axes,(y1,y2)):
                for m,color,label in zip(METHODS,COLORS,NAMES):
                    data=[r for r in mc if r["metric"]==key and r["method"]==m and r[field]]
                    if data:
                        ax.plot([int(r["n"]) for r in data],[float(r[field]) for r in data],"o-",label=label,color=color)
                    if y1=="average":
                        raw_key="mean_s" if field=="average" else "se_s"
                        points=[r for r in read("mc_replications") if r["method"]==m and r[raw_key]]
                        ax.scatter([int(r["n"]) for r in points],[float(r[raw_key]) for r in points],
                                   s=9,color=color,alpha=.25)
                if field=="average" and read("reference") and read("reference")[0]["mean_s"]:
                    ax.axhline(float(read("reference")[0]["mean_s"]),color="gray",ls="--",label="MC referenca")
                ax.set(xlabel="Broj scenarija",ylabel={"average":"Trajanje (s)","average_se_s":"Prosečna SE (s)",
                    "empirical_variance":"Varijansa procene (s²)","re":"Relativna efikasnost (RE)"}[field])
                ax.legend(frameon=False,fontsize=8)
            save(fig,key+"_"+y1)
    adapt=read("adaptive")
    for (series,),data in groups(adapt,"series").items():
        a=data[0]
        fig,axes=panel("Adaptivni budžet i ostvarena preciznost",
                      f"Pilot {a['pilot']}   •   Limit {a['limit']}   •   Cilj {a['epsilon_s']} s   •   Broj replikacija {a['reps']}")
        for ax,field,label in zip(axes,("calls","hits"),("Prosečan broj poziva","Ostvareni cilj (%)")):
            for i,(key,title) in enumerate([("fixed","Fiksno"),("adaptive","Adaptivno")]):
                y=[float(r[key+"_hits"])*100/int(r["reps"]) if field=="hits" else
                   float(r["limit" if not i else "adaptive_calls"]) for r in data]
                ax.bar([x+.36*i for x in range(3)],y,width=.36,label=title,color=COLORS[i])
            ax.set_xticks([x+.18 for x in range(3)],NAMES)
            ax.set_ylabel(label)
            ax.set_ylim(0,ax.get_ylim()[1]*1.21)
            ax.legend(ncol=2,frameon=False)
        save(fig,series)
    if len(groups(adapt,"series"))>1:
        samples=read("adaptive_replications")
        series=sorted(groups(adapt,"series"),key=lambda k:tuple(map(int,k[0].split("_")[1:])))
        fig,axes=panel("Cena pilota i dostizanje ciljne preciznosti",
            f"Fiksno N = limit = {adapt[0]['limit']}   •   Po {adapt[0]['reps']} replikacija   •   Ušteda uključuje pilot   •   Tačke su pojedinačni adaptivni budžeti")
        for i,(method,color,label) in enumerate(zip(METHODS,COLORS,NAMES)):
            data=[next(r for r in adapt if r["series"]==key and r["method"]==method) for key, in series]
            x=[j+.26*(i-1) for j in range(len(data))]
            for ax,key in zip(axes,("adaptive_calls","time_saved_pct")):
                ax.bar(x,[float(r[key]) for r in data],width=.24,color=color,label=label)
            for pos,r in zip(x,data):
                ns=[int(v["total_simulations"]) for v in samples if v["series"]==r["series"]
                    and v["method"]==method and v["sampling_policy"]=="adaptive"]
                axes[0].scatter([pos]*len(ns),ns,color="black",edgecolors="white",s=18,zorder=3)
                axes[1].text(pos,max(0,float(r["time_saved_pct"]))+2,f"{r['adaptive_hits']}/{r['reps']}",
                             ha="center",fontsize=8)
        for ax,title in zip(axes,("Prosečan broj poziva","Ušteda vremena (%) · iznad stuba broj pogodaka")):
            ax.set_xticks(range(len(series)),[key[2:].replace("_"," / ") for key, in series])
            ax.set(xlabel="Pilot (pozivi) / ciljna poluširina (s)",ylabel=title)
            ax.axhline(0,color=NAVY,lw=.6)
            ax.margins(y=.27)
            ax.legend(frameon=False,ncol=3,fontsize=8,loc="upper center")
        save(fig,"adaptive_tradeoff")
    routes=read("route_scores")
    distributions=read("route_distributions")
    for (stops,),data in groups(routes,"stops").items():
        fig,axes=panel("Vreme i rizik iz matrica putovanja",
            f"{stops} međustanica   •   N = {data[0]['n']} po skupu   •   CVaR95, λ = 1   •   Iste rute u oba skupa")
        for ax,key,label in zip(axes,("mean_s","cvar95_s"),("Prosečno trajanje (s)","CVaR95 (s)")):
            for i,split in enumerate(("train","validation")):
                matched=[r for r in data if r["criterion"]=="cvar95" and float(r["weight"])==1 and r["split"]==split]
                if matched:
                    ax.bar([x+i*.38 for x in range(4)],[float(r[key] or "nan") for r in matched],width=.38,
                           color=COLORS[i],label=("Trening","Validacija")[i])
            ax.set_xticks([x+.19 for x in range(4)],["Početna","Tačna","Najbliži","2-opt"])
            ax.set_ylabel(label)
            ax.set_ylim(0,ax.get_ylim()[1]*1.22)
            ax.legend(frameon=False,ncol=2)
        save(fig,"routes_"+stops)
        valid=[r for r in data if r["split"]=="validation"]
        if valid and distributions:
            fig,axes=panel("Da li veća težina rizika menja izabranu rutu?",
                f"{stops} međustanica   •   Iscrpna pretraga   •   N = {data[0]['n']} po skupu   •   Validacija na istim matricama za sve redoslede")
            for criterion,color,name,marker in [("sd",NAVY,"SD","o"),("cvar95",TEAL,"CVaR95","x")]:
                exact=sorted([r for r in valid if r["method"]=="exact" and r["criterion"]==criterion],
                             key=lambda r:float(r["weight"]))
                axes[0].plot([float(r["weight"]) for r in exact],[float(r["mean_s"] or "nan")/60 for r in exact],
                             label=name,color=color,marker=marker,markersize=9,markerfacecolor="white")
            axes[0].set(xlabel="Težina rizika λ",ylabel="Prosečno trajanje na validaciji (min)",
                        xticks=sorted({float(r["weight"]) for r in valid}),ylim=(0,None))
            axes[0].legend(frameon=False)
            unique={}
            for r,name in zip(("baseline","nearest_neighbor","two_opt","exact"),("Početna","Najbliži","2-opt","Tačna")):
                entry=next(v for v in valid if v["method"]==r and v["criterion"]=="cvar95" and float(v["weight"])==1)
                unique.setdefault(entry["route"],[]).append(name)
            for (route,names),color in zip(unique.items(),COLORS):
                x=sorted(float(v["duration_s"])/60 for v in distributions if v["split"]=="validation"
                         and v["route"]==route and v["duration_s"])
                if x:
                    axes[1].step(x,[(i+1)/len(x) for i in range(len(x))],where="post",label=" = ".join(names),color=color)
            axes[1].set(xlabel="Trajanje (min) · CVaR95, λ = 1",ylabel="Kumulativni udeo scenarija")
            axes[1].legend(frameon=False,fontsize=8)
            save(fig,"risk_"+stops)
    k=read("combined")
    if k:
        fig,axes=panel("Jednak broj poziva po replikaciji",
            f"Prosek N = {float(k[0]['avg_calls']):g}   •   Broj replikacija {k[0]['reps']}   •   A–C obična, D antitetička, E stratifikovana, F adaptivna antitetička")
        for ax,field,label in zip(axes,("time_s","mean_se_s"),("Računsko vreme (s)","Standardna greška (s)")):
            bars=ax.bar([r["code"] for r in k],[float(r[field] or "nan") for r in k],color=COLORS)
            ax.bar_label(bars,fmt="%.2f",padding=3)
            ax.set_ylabel(label)
            ax.margins(y=.17)
        save(fig,"combined")
        records=read("combined_replications")
        if records and int(k[0]["reps"])>1:
            fig,axes=panel("Računsko vreme i preciznost pri jednakom budžetu",
                f"Prosek N = {float(k[0]['avg_calls']):g}   •   Po {k[0]['reps']} replikacija   •   Svaka tačka predstavlja jedno merenje   •   Pilot ulazi u vreme")
            for ax,subset,caption in zip(axes,(k[:3],k[2:]),("Običan MC","Paralelne metode")):
                for r in subset:
                    code=r["code"]
                    points=[v for v in records if v["code"]==code and v["se_s"]]
                    label=["Polazna, 1 nit","Optimizovana, 1 nit","Obična","Antitetička","Stratifikovana","Adaptivna antitetička"][ord(code)-65]
                    ax.scatter([float(v["runtime_s"]) for v in points],[1.96*float(v["se_s"]) for v in points],
                               label=f"{code} · {label}",color=COLORS[ord(code)-65],s=33)
                ax.axhline(float(k[0]["epsilon_s"]),ls="--",color="gray",label="Cilj")
                ax.set(xlabel=f"{caption} · računsko vreme (s)",ylabel="Poluširina 95% intervala (s)",
                       ylim=(0,ax.dataLim.ymax*1.42))
                ax.legend(frameon=False,fontsize=8,ncol=2,loc="upper center")
            save(fig,"precision_cost")


if __name__=="__main__":
    import argparse
    import json
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tables",type=Path)
    parser.add_argument("destination",type=Path,help="new directory for PNG and SVG files")
    args=parser.parse_args()
    mode=json.loads((args.tables/"checks.json").read_text(encoding="utf8"))["mode"]
    plot(args.tables,mode,args.destination)
