"""Nœud B - service IA (port 5002). Reçoit RISK_REQ, renvoie RISK.
Message : ID|TYPE|ORIGINE|HORODATAGE_us|clé=valeur,..."""
import socket, time, joblib, pandas as pd, numpy as np, sys, threading
FEATS = ["delay_min","n_connecting","buffer_min","gate_distance_m","security_wait_min","gate_changed","bus_transfer","hour"]
model = joblib.load("ai/model.joblib")
sc, clf = model[0], model[1]
mu, sd, w, b = sc.mean_, sc.scale_, clf.coef_[0], clf.intercept_[0]
def predict(x):                       # inférence vectorielle numpy (équivalente à predict_proba)
    z = b + np.dot(w, (np.asarray(x) - mu) / sd); return 1 / (1 + np.exp(-z))

def kv(p): return dict(s.split("=", 1) for s in p.split(","))
def handle(c):
    f = c.makefile("r")
    for line in f:
        mid, typ, orig, ts, payload = line.strip().split("|", 4); d = kv(payload)
        t0 = time.perf_counter_ns()
        x = [float(d["delay"]), float(d["conn"]), float(d["buffer"]), float(d["dist"]), float(d["sec"]),
             float(d["gchg"]), float(d["bus"]), float(d["hour"])]
        r = predict(x); inf = (time.perf_counter_ns() - t0) / 1000
        c.sendall(f"{mid}|RISK|B|{time.time_ns()//1000}|flight={d['flight']},risk={r:.4f},infer_us={inf:.1f}\n".encode())
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("127.0.0.1", 5002)); s.listen(4); print("[B] nœud IA prêt :5002", flush=True)
while True:
    c, _ = s.accept(); c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    threading.Thread(target=handle, args=(c,), daemon=True).start()
