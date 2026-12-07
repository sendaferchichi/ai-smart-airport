import pandas as pd, numpy as np, time, json, joblib
from sklearn.model_selection import train_test_split
from sklearn.linear_model import LogisticRegression
from sklearn.ensemble import RandomForestClassifier, GradientBoostingClassifier
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.metrics import accuracy_score, roc_auc_score, f1_score, precision_score, recall_score, confusion_matrix

FEATS = ["delay_min","n_connecting","buffer_min","gate_distance_m","security_wait_min","gate_changed","bus_transfer","hour"]
df = pd.read_csv("ai/connections.csv")
X, y = df[FEATS], df["missed"]
Xtr, Xte, ytr, yte = train_test_split(X, y, test_size=0.2, random_state=0, stratify=y)

models = {
 "Régression logistique": make_pipeline(StandardScaler(), LogisticRegression(max_iter=1000)),
 "Random Forest":         RandomForestClassifier(n_estimators=100, max_depth=12, n_jobs=1, random_state=0),
 "Gradient Boosting":     GradientBoostingClassifier(n_estimators=150, max_depth=3, random_state=0),
}
res = {}
one = Xte.iloc[[0]]
for name, m in models.items():
    t = time.perf_counter(); m.fit(Xtr, ytr); ttrain = time.perf_counter()-t
    p = m.predict_proba(Xte)[:,1]; yp = (p>=0.5).astype(int)
    lat = []
    for _ in range(300):
        t = time.perf_counter(); m.predict_proba(one); lat.append((time.perf_counter()-t)*1000)
    lat = np.array(lat)
    res[name] = dict(accuracy=accuracy_score(yte,yp), precision=precision_score(yte,yp),
        recall=recall_score(yte,yp), f1=f1_score(yte,yp), auc=roc_auc_score(yte,p),
        train_s=ttrain, infer_ms_mean=lat.mean(), infer_ms_p99=np.percentile(lat,99),
        cm=confusion_matrix(yte,yp).tolist())
    print(f"{name:24s} acc={res[name]['accuracy']:.3f} f1={res[name]['f1']:.3f} auc={res[name]['auc']:.3f} "
          f"inf={lat.mean():.2f}ms p99={np.percentile(lat,99):.2f}ms train={ttrain:.1f}s")

best = "Régression logistique"
lr = models[best]; joblib.dump(lr, "ai/model.joblib")
sc, clf = lr[0], lr[1]
coef = clf.coef_[0]
imp = {k: float(v) for k, v in sorted(zip(FEATS, coef.round(3)), key=lambda x:-abs(x[1]))}
# export pour inférence C (nœud Edge) : z = b + sum(w_i*(x_i-mu_i)/sd_i)
json.dump(dict(features=FEATS, mean=sc.mean_.tolist(), scale=sc.scale_.tolist(),
    coef=coef.tolist(), intercept=float(clf.intercept_[0])), open("ai/model_lr.json","w"), indent=1)
gb = lr
tu701 = pd.DataFrame([dict(delay_min=20, n_connecting=35, buffer_min=55, gate_distance_m=450,
        security_wait_min=12, gate_changed=1, bus_transfer=0, hour=10)])
risk = float(lr.predict_proba(tu701[FEATS])[0,1])
print("importances:", imp); print("TU701 risk:", round(risk,3))
res = {k:{a:(float(b) if not isinstance(b,list) else b) for a,b in v.items()} for k,v in res.items()}
json.dump(dict(models=res, chosen=best, importances=imp, tu701_risk=risk,
    n_rows=len(df), missed_rate=float(y.mean())), open("results/ai_results.json","w"), indent=2, ensure_ascii=False)
