import json, matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
COL=["#257de0","#a61b1b"]; INK,INK2,GRID="#191919","#666666","#e6e6e6"
plt.rcParams.update({"font.family":"DejaVu Sans","font.size":10,"axes.edgecolor":INK2,"xtick.color":INK2,"ytick.color":INK2})
def style(ax,title):
    ax.grid(color=GRID,lw=.6); ax.set_axisbelow(True)
    for s in ("top","right"): ax.spines[s].set_visible(False)
    ax.set_title(title,loc="left",fontsize=11,color=INK)
# 1. TU701 sous charge
rows=[l.split() for l in open("results/tu701_under_load.txt")]
b=[int(r[0]) for r in rows if r[1]=="fixed"]
fx=[float(r[3]) for r in rows if r[1]=="fixed"]; ai=[float(r[3]) for r in rows if r[1]=="ai"]
gfx=[r[2] for r in rows if r[1]=="fixed"]; gai=[r[2] for r in rows if r[1]=="ai"]
fig,ax=plt.subplots(figsize=(7.5,3.6)); import numpy as np; x=np.arange(len(b)); w=.38
ax.bar(x-w/2-.01,fx,w,color=COL[0],label="Priorité fixe (FIFO)")
ax.bar(x+w/2+.01,ai,w,color=COL[1],label="Priorité guidée par l'IA")
for i in range(len(b)):
    ax.text(x[i]-w/2,fx[i]+1.5,gfx[i],ha="center",fontsize=8,color=INK2)
    ax.text(x[i]+w/2,ai[i]+1.5,gai[i],ha="center",fontsize=8,color=INK2)
ax.set_xticks(x); ax.set_xticklabels([f"+{v}" for v in b]); ax.set_xlabel("Événements supplémentaires simultanés (rafale)")
ax.set_ylabel("TU701 : événement → décision (ms)"); ax.set_ylim(0,62); ax.legend(frameon=False,loc="upper left",ncol=2)
style(ax,"TU701 (risque 81 %) : délai de décision et porte obtenue"); fig.tight_layout(); fig.savefig("results/ai_sched_tu701.png",dpi=160)
# 2. débit de messages
rates=[10,25,50,100,150,200]; d=[json.load(open(f"results/load_A_{r}.json")) for r in rates]
fig,ax=plt.subplots(figsize=(7.5,3.4))
ax.plot(rates,[v["mean"] for v in d],marker="o",ms=6,lw=2,color=COL[0],label="moyenne")
ax.plot(rates,[v["p95"] for v in d],marker="o",ms=6,lw=2,color=COL[1],label="95e percentile")
ax.set_yscale("log"); ax.set_xlabel("Débit de messages envoyés par le nœud A (msg/s)"); ax.set_ylabel("Aller-retour A→C→B→C→A (ms, log)")
ax.axhline(100,color=INK2,ls="--",lw=1); ax.text(12,112,"échéance T4 = 100 ms",color=INK2,fontsize=9)
ax.legend(frameon=False,loc="upper left"); style(ax,"Temps de réponse distribué en fonction du nombre de messages")
fig.tight_layout(); fig.savefig("results/dist_load.png",dpi=160)
