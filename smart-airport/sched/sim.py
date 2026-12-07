"""Milestone 5 : simulation de l'ordonnancement RM / DM / EDF (préemptif, monoprocesseur).
- analyse théorique : U, borne de Liu & Layland, temps de réponse (RTA) pour RM/DM
- simulation au pas de 1 ms sur l'hyperpériode, diagrammes de Gantt
- montée en charge : facteur multiplicatif sur les C_i + événements sporadiques
"""
import math, json, sys
from functools import reduce
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

COL = ["#257de0", "#a61b1b", "#00a37a", "#e0a100"]   # palette catégorielle validée (slots 1-4)
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "axes.edgecolor": INK2,
                     "axes.labelcolor": INK, "xtick.color": INK2, "ytick.color": INK2})

# (nom, C, P, D)
SET_A = [("T1 Surveillance événements", 5, 20, 20),
         ("T2 Files passagers", 10, 50, 50),
         ("T3 Analyse IA", 20, 100, 100)]
SET_B = [("T1 Surveillance pistes", 5, 20, 20),
         ("T2 Files passagers", 10, 50, 50),
         ("T3 Analyse IA", 20, 100, 100),
         ("T4 Alerte critique", 4, 80, 15)]      # sporadique, inter-arrivée min 80, D=15

def lcm(a, b): return a * b // math.gcd(a, b)
def U(ts): return sum(c / p for _, c, p, _ in ts)
def ll_bound(n): return n * (2 ** (1 / n) - 1)

def prio_order(ts, pol):
    idx = list(range(len(ts)))
    if pol == "RM": return sorted(idx, key=lambda i: ts[i][2])
    if pol == "DM": return sorted(idx, key=lambda i: ts[i][3])
    return idx

def rta(ts, pol):
    """Analyse du temps de réponse (priorités fixes) : R = C + sum ceil(R/Pj) Cj"""
    order = prio_order(ts, pol); res = {}
    for k, i in enumerate(order):
        _, C, P, D = ts[i]; hp = order[:k]; R = C
        for _ in range(1000):
            Rn = C + sum(math.ceil(R / ts[j][2]) * ts[j][1] for j in hp)
            if Rn == R or Rn > 10 * D: break
            R = Rn
        res[i] = (Rn, Rn <= D)
    return res

def simulate(ts, pol, horizon=None, scale=1.0, extra=()):
    """extra : liste de (t_arrivée, C, D_rel) d'événements apériodiques (montée en charge)."""
    H = horizon or reduce(lcm, [p for _, _, p, _ in ts])
    jobs = []   # dict: task, rel, C_rem, absD, done
    timeline = []; misses = {i: 0 for i in range(len(ts) + 1)}; resp = {i: [] for i in range(len(ts) + 1)}
    fixed = {i: r for r, i in enumerate(prio_order(ts, pol))}
    for t in range(H):
        for i, (_, C, P, D) in enumerate(ts):
            if t % P == 0:
                jobs.append(dict(task=i, rel=t, rem=max(1, round(C * scale)), absD=t + D, missed=False))
        for (ta, C, D) in extra:
            if ta == t: jobs.append(dict(task=len(ts), rel=t, rem=C, absD=t + D, missed=False))
        for j in jobs:
            if not j["missed"] and t >= j["absD"] and j["rem"] > 0:
                j["missed"] = True; misses[j["task"]] += 1
        ready = [j for j in jobs if j["rem"] > 0]
        if not ready: timeline.append(None); continue
        if pol == "EDF": cur = min(ready, key=lambda j: (j["absD"], j["rel"]))
        else: cur = min(ready, key=lambda j: (fixed.get(j["task"], -1) if j["task"] < len(ts) else -1, j["rel"]))
        cur["rem"] -= 1; timeline.append(cur["task"])
        if cur["rem"] == 0: resp[cur["task"]].append(t + 1 - cur["rel"])
    for j in jobs:      # travaux non terminés en fin d'horizon dont l'échéance est passée
        if j["rem"] > 0 and not j["missed"] and j["absD"] <= H: misses[j["task"]] += 1
    return timeline, misses, resp

def gantt(ts, results, fname, title, H):
    fig, axes = plt.subplots(len(results), 1, figsize=(10, 1.25 * len(ts) * len(results) / 2 + 1.2), sharex=True)
    for ax, (pol, (tl, miss, _)) in zip(axes, results.items()):
        for i in range(len(ts)):
            segs, start = [], None
            for t in range(H + 1):
                on = t < H and tl[t] == i
                if on and start is None: start = t
                if not on and start is not None: segs.append((start, t - start)); start = None
            ax.broken_barh(segs, (len(ts) - 1 - i - 0.32, 0.64), facecolors=COL[i], edgecolor="white", linewidth=1)
            _, C, P, D = ts[i]
            for r in range(0, H, P):
                ax.plot([r, r], [len(ts) - 1 - i - 0.45, len(ts) - 1 - i + 0.45], color=INK2, lw=0.8)       # activation
                ax.plot(r + D, len(ts) - 1 - i + 0.42, marker="v", color=INK, ms=4)                       # échéance
        ax.set_yticks(range(len(ts))); ax.set_yticklabels([n.split(" ")[0] for n, *_ in ts][::-1])
        tot = sum(miss[i] for i in range(len(ts)))
        ax.set_title(f"{pol} — dépassements : {tot}", loc="left", fontsize=10, color=INK)
        ax.grid(axis="x", color=GRID, lw=0.6); ax.set_axisbelow(True)
        for s in ("top", "right"): ax.spines[s].set_visible(False)
    axes[-1].set_xlabel("temps (ms)   |  trait = activation, ▼ = échéance")
    handles = [plt.Rectangle((0, 0), 1, 1, color=COL[i]) for i in range(len(ts))]
    fig.legend(handles, [n for n, *_ in ts], loc="upper center", ncol=len(ts), frameon=False, fontsize=9, bbox_to_anchor=(0.5, 1.0))
    fig.suptitle(title, y=1.05, fontsize=11, color=INK)
    fig.tight_layout(); fig.savefig(fname, dpi=160, bbox_inches="tight"); plt.close(fig)

out = {}
# ---------- Jeu A (exemple de l'énoncé) ----------
HA = 100
out["A"] = dict(U=U(SET_A), bound=ll_bound(3), rta_RM={SET_A[i][0]: v for i, v in rta(SET_A, "RM").items()})
resA = {p: simulate(SET_A, p, HA) for p in ("RM", "DM", "EDF")}
gantt(SET_A, resA, "results/gantt_setA.png", "Jeu A : U = 0,65 (≤ borne RM 0,780) — ordonnançable par les trois politiques", HA)
out["A"]["sim"] = {p: dict(misses=sum(m.values()), resp_max={SET_A[i][0]: max(r[i]) for i in range(3)}) for p, (_, m, r) in resA.items()}

# ---------- Jeu B (échéances contraintes : DM ≠ RM) ----------
HB = 400
out["B"] = dict(U=U(SET_B), bound=ll_bound(4),
                rta_RM={SET_B[i][0]: v for i, v in rta(SET_B, "RM").items()},
                rta_DM={SET_B[i][0]: v for i, v in rta(SET_B, "DM").items()})
resB = {p: simulate(SET_B, p, HB) for p in ("RM", "DM", "EDF")}
gantt(SET_B, {p: v for p, v in resB.items()}, "results/gantt_setB_full.png", "Jeu B", HB)
resB100 = {p: simulate(SET_B, p, 100) for p in ("RM", "DM", "EDF")}
gantt(SET_B, resB100, "results/gantt_setB.png", "Jeu B (0–100 ms) : l'alerte critique T4 (D = 15 ms) manque son échéance sous RM", 100)
out["B"]["sim"] = {p: dict(misses={SET_B[i][0]: m[i] for i in range(4)}, resp_max={SET_B[i][0]: max(r[i]) if r[i] else None for i in range(4)}) for p, (_, m, r) in resB.items()}

# ---------- Montée en charge ----------
scales = [1.0, 1.2, 1.4, 1.5, 1.6, 1.8, 2.0]
load = {p: [] for p in ("RM", "DM", "EDF")}; per_task = {}
for s in scales:
    for p in load:
        _, m, _ = simulate(SET_B, p, 400, scale=s)
        load[p].append(sum(m.values()))
        per_task[(p, s)] = {SET_B[i][0].split(" ")[0]: m[i] for i in range(4)}
Us = [sum(max(1, round(c * s)) / pp for _, c, pp, _ in SET_B) for s in scales]
out["load"] = dict(scales=scales, U=Us, misses=load, per_task={f"{p}@{s}": v for (p, s), v in per_task.items()})

fig, ax = plt.subplots(figsize=(7.5, 3.6))
for k, p in enumerate(load):
    ax.plot(Us, load[p], marker="o", ms=6, lw=2, color=COL[k], label=p)
    ax.annotate(p, (Us[-1], load[p][-1]), xytext=(6, 0), textcoords="offset points", va="center", color=INK, fontsize=9)
ax.axvline(1.0, color=INK2, lw=1, ls="--"); ax.text(1.0, ax.get_ylim()[1] * 0.92, "  U = 1", color=INK2, fontsize=9)
ax.set_xlabel("Facteur d'utilisation U (C_i multipliés par 1,0 → 2,0)"); ax.set_ylabel("Échéances manquées / 400 ms")
ax.grid(color=GRID, lw=0.6); ax.set_axisbelow(True); ax.legend(frameon=False)
for s in ("top", "right"): ax.spines[s].set_visible(False)
ax.set_title("Jeu B : dépassements en fonction de la charge", loc="left", fontsize=11, color=INK)
fig.tight_layout(); fig.savefig("results/load_misses.png", dpi=160); plt.close(fig)

# ---------- rafale d'événements sporadiques (10 alertes simultanées à t=40) ----------
burst = [(40, 3, 30)] * 10
out["burst"] = {}
for p in ("RM", "DM", "EDF"):
    _, m, r = simulate(SET_B, p, 200, extra=burst)
    out["burst"][p] = {**{SET_B[i][0].split(" ")[0]: m[i] for i in range(4)}, "Rafale": m[4]}

json.dump(out, open("results/sched_results.json", "w"), indent=1, ensure_ascii=False, default=str)
print(json.dumps(out, indent=1, ensure_ascii=False, default=str))
