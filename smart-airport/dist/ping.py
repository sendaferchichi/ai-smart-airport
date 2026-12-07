"""Mesure du coût de communication pur : aller-retour TCP local vers le nœud IA (B)."""
import socket, time, statistics, json
s = socket.create_connection(("127.0.0.1", 5002)); s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1); f = s.makefile("r")
r, inf = [], []
for i in range(1000):
    t = time.perf_counter_ns()
    s.sendall(f"{i}|RISK_REQ|P|0|flight=TU701,delay=20,conn=35,buffer=55,dist=450,sec=12,gchg=1,bus=0,hour=10\n".encode())
    line = f.readline(); r.append((time.perf_counter_ns()-t)/1e6); inf.append(float(line.split("infer_us=")[1])/1000)
q = sorted(r); res = dict(rtt_mean=statistics.mean(r), rtt_p50=q[500], rtt_p99=q[989], infer_mean=statistics.mean(inf),
    comm_mean=statistics.mean(r)-statistics.mean(inf))
print(json.dumps(res)); json.dump(res, open("results/ping_ai.json","w"))
