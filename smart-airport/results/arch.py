import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch
INK,INK2="#191919","#666666"; B="#257de0"; O="#a61b1b"; A="#00b894"; Y="#f2a600"
fig,ax=plt.subplots(figsize=(10,5.2)); ax.set_xlim(0,100); ax.set_ylim(0,56); ax.axis("off")
def box(x,y,w,h,title,lines,c):
    ax.add_patch(FancyBboxPatch((x,y),w,h,boxstyle="round,pad=0.4,rounding_size=1.5",fc="white",ec=c,lw=2))
    ax.add_patch(FancyBboxPatch((x,y+h-5),w,5,boxstyle="round,pad=0.4,rounding_size=1.5",fc=c,ec=c,lw=2))
    ax.text(x+w/2,y+h-2.5,title,ha="center",va="center",color="white",fontsize=10,weight="bold")
    for i,l in enumerate(lines): ax.text(x+1.5,y+h-8.5-i*3.6,l,fontsize=8.6,color=INK,va="center")
def arrow(x1,y1,x2,y2,label,dy=1.4):
    ax.annotate("",(x2,y2),(x1,y1),arrowprops=dict(arrowstyle="-|>",color=INK2,lw=1.4))
    ax.text((x1+x2)/2,(y1+y2)/2+dy,label,ha="center",fontsize=8,color=INK2)
box(2,30,22,22,"Nœud A — Vols",["Python, TCP client","Retards, portes HS","Reçoit décisions"],B)
box(2,4,22,20,"Nœud D — Passagers",["Python, TCP client","Longueur files sécurité","Traitement des groupes"],B)
box(36,4,32,48,"Nœud C — Décision (Edge, C)",["T0 Acquisition  sporadique","T1 Flight Monitor  P=D=100 ms","T2 Passenger Mon.  P=D=500 ms","T3 AI Predictor  D=200 ms","T4 Décision/Ress.  D=100 ms","","Moniteurs : files mutex+cond","Portes : sémaphore(3)+mutex","Bus : sémaphore compteur(5)","SCHED_FIFO (pthreads POSIX)"],O)
box(78,30,20,22,"Nœud B — IA",["Python, TCP :5002","Régression logistique","Inférence ≈ 8 µs","→ risque (0–1)"],A)
box(78,4,20,20,"Cloud (simulé)",["Génération données","Entraînement","Export modèle JSON","→ Edge (C)"],Y)
arrow(24,44,36,44,"DELAY, GATE"); arrow(36,38,24,38,"DECISION")
arrow(24,16,36,16,"QUEUE"); arrow(36,10,24,10,"DECISION")
arrow(68,44,78,44,"RISK_REQ"); arrow(78,38,68,38,"RISK")
arrow(88,24,88,30,"modèle",dy=0); ax.text(89,27,"",fontsize=8)
arrow(78,12,68,12,"model_lr.json")
ax.text(50,0.5,"Message : ID | TYPE | ORIGINE | HORODATAGE_µs | clé=valeur,…   (TCP, TCP_NODELAY)",ha="center",fontsize=8.5,color=INK2)
fig.savefig("results/architecture.png",dpi=170,bbox_inches="tight")
