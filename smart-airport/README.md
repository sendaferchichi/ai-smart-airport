# AI Smart Airport — Projet Systèmes Temps Réel (INSAT 2026)

Gestion intelligente des correspondances (scénario TU701).

| Dossier | Contenu | Milestone |
|---|---|---|
| `ai/` | générateur de données (20 000 situations), entraînement et comparaison de 3 modèles, export `model_lr.json` | M2 |
| `rt/common.*` | moniteurs (mutex + variable condition), portes (sémaphore + mutex), bus (sémaphore compteur), IA embarquée en C | M3, M4 |
| `rt/race.c` | démonstration de la condition de course avec / sans synchronisation | M4 |
| `rt/airport_rt.c` | nœud décisionnel : threads POSIX T0–T4, ordonnancement fixe ou guidé par l'IA, mode distribué | M3, M6, M7, M8 |
| `sched/sim.py` | simulateur RM / DM / EDF, RTA, Gantt, montée en charge | M5 |
| `dist/` | nœud IA (B), nœuds vols/passagers (A/D), mesure de latence | M7 |
| `results/` | toutes les mesures et figures du rapport | — |

## Compilation et exécution
```bash
pip install scikit-learn pandas matplotlib joblib
make
./run_all.sh            # reproduit toutes les expériences
```
Options de `rt/airport_rt` : `--sched fixed|ai`, `--dist`, `--remote-ai`, `--urgent`, `--burst N`, `--hogs N`, `--rt` (SCHED_FIFO, nécessite root), `--duration S`, `--quiet`.

Ports : 5001 (nœud C), 5002 (nœud B). Protocole : `ID|TYPE|ORIGINE|HORODATAGE_us|clé=valeur,...`
