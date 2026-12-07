#!/bin/bash
# Reproduit toutes les expériences du rapport (Linux, gcc, python3 + scikit-learn, matplotlib)
set -e; cd "$(dirname "$0")"; make
python3 ai/generate_data.py && python3 ai/train.py                 # M2 : données + modèle
(cd rt && ./race 1000 50 && ./race 10000 0)                         # M4 : concurrence
(cd rt && ./airport_rt --sched fixed --duration 3 && ./airport_rt --sched ai --duration 3)   # M3, M6
(cd rt && sudo ./airport_rt --sched ai --hogs 8 --rt --duration 3 --quiet || true)          # SCHED_FIFO
python3 sched/sim.py                                                # M5 : RM / DM / EDF
python3 dist/ai_node.py & AI=$!; sleep 2                            # M7 : nœud IA (B)
(cd rt && ./airport_rt --dist --remote-ai --sched ai --urgent --duration 4) & sleep 0.5
python3 dist/node_flights.py --role A                               # M8 : scénario de bout en bout
sleep 4; kill $AI
