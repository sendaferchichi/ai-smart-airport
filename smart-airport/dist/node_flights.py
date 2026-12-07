"""Nœud A - vols (et nœud D - passagers avec --role pax). Se connecte au nœud décisionnel C (:5001).
Mode scenario : rejoue le scénario TU701. Mode load : envoie N retards à un débit donné et mesure l'aller-retour."""
import socket, time, sys, threading, json, statistics, argparse
ap = argparse.ArgumentParser(); ap.add_argument("--mode", default="scenario"); ap.add_argument("--n", type=int, default=100)
ap.add_argument("--rate", type=float, default=50); ap.add_argument("--role", default="A"); ap.add_argument("--out", default="")
a = ap.parse_args()
s = socket.create_connection(("127.0.0.1", 5001)); s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
sent, rtt, log = {}, [], []
T0 = time.time()
def now_us(): return time.time_ns() // 1000
def send(mid, typ, payload):
    sent[mid] = now_us(); s.sendall(f"{mid}|{typ}|{a.role}|{sent[mid]}|{payload}\n".encode())
def reader():
    for line in s.makefile("r"):
        mid, typ, orig, ts, payload = line.strip().split("|", 4); mid = int(mid)
        if typ == "DECISION" and mid in sent:
            r = (now_us() - sent[mid]) / 1000; rtt.append(r)
            log.append(f"[{a.role}] t={time.time()-T0:6.3f}s reçu DECISION #{mid} {payload} | aller-retour A->C->B->C->A = {r:.2f} ms")
threading.Thread(target=reader, daemon=True).start()
if a.mode == "scenario":
    time.sleep(0.3)
    if a.role == "A":
        send(1, "GATE_DOWN", "flight=TU701,gate=G12")
        send(2, "DELAY", "flight=TU702,delay=10,conn=20,buffer=46,dist=500,sec=8,gchg=0,bus=0")
        send(3, "DELAY", "flight=TU703,delay=25,conn=28,buffer=60,dist=700,sec=10,gchg=0,bus=0")
        send(4, "DELAY", "flight=TU701,delay=20,conn=35,buffer=55,dist=450,sec=12,gchg=1,bus=0")
    else:
        send(100, "QUEUE", "flight=-,len=120")
    time.sleep(1.5)
else:
    gap = 1 / a.rate
    for i in range(a.n):
        send(1000 + i, "DELAY", f"flight=XX{i%1000:03d},delay={5+i%40},conn={5+i%60},buffer={60+i%80},dist={200+(i*37)%1000},sec=10,gchg=0,bus=0")
        time.sleep(gap)
    time.sleep(1.5)
for l in log: print(l)
if rtt:
    q = sorted(rtt); res = dict(n_sent=len(sent), n_recv=len(rtt), rate=a.rate, mean=statistics.mean(rtt), p50=q[len(q)//2],
        p95=q[int(len(q)*0.95)-1], max=max(rtt))
    print(json.dumps(res))
    if a.out: json.dump(res, open(a.out, "w"))
