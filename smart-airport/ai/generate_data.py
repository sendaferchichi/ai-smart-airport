"""Générateur de données synthétiques : risque de correspondance manquée.
Chaque ligne = un groupe de passagers en correspondance.
Le label est calculé à partir d'un modèle physique simple (temps de transfert
vs temps disponible) + bruit, pour rester cohérent et réaliste."""
import numpy as np, pandas as pd, sys

def generate(n=20000, seed=42):
    rng = np.random.default_rng(seed)
    delay      = np.clip(rng.gamma(1.6, 9, n), 0, 120)          # retard du vol (min)
    n_conn     = rng.integers(1, 80, n)                          # passagers en correspondance
    buffer     = rng.integers(30, 150, n)                        # temps prévu avant vol suivant (min)
    distance   = rng.integers(100, 1500, n)                      # distance entre portes (m)
    sec_wait   = np.clip(rng.normal(10, 6, n), 0, 45)            # attente sécurité (min)
    gate_chg   = rng.binomial(1, 0.15, n)                        # changement de porte (0/1)
    bus        = rng.binomial(1, 0.25, n)                        # transfert en bus nécessaire
    hour       = rng.integers(5, 24, n)                          # heure de la journée

    # modèle "vérité terrain"
    speed      = rng.normal(70, 12, n).clip(40, 110)             # m/min
    deplane    = 4 + 0.06 * n_conn + rng.normal(0, 1.5, n)
    peak       = ((hour >= 7) & (hour <= 10)) | ((hour >= 17) & (hour <= 20))
    transfer   = deplane + distance / speed + sec_wait * (1 + 0.3*peak) + 6*bus + 4*gate_chg
    available  = buffer - delay - 10                             # embarquement fermé 10 min avant
    margin     = available - transfer + rng.normal(0, 4, n)
    missed     = (margin < 0).astype(int)

    return pd.DataFrame(dict(delay_min=delay.round(1), n_connecting=n_conn,
        buffer_min=buffer, gate_distance_m=distance, security_wait_min=sec_wait.round(1),
        gate_changed=gate_chg, bus_transfer=bus, hour=hour, missed=missed))

if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
    df = generate(n)
    df.to_csv("ai/connections.csv", index=False)
    print(df.describe().T[["mean","min","max"]]); print("taux manqué:", df.missed.mean().round(3))
