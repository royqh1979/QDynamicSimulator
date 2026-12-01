from pathlib import Path

import numpy as np
import pandas as pd
from scipy.optimize import brentq

ROOT = Path(__file__).resolve().parents[2]
requests = np.array([3.0, 2.0, 4.0])
priorities = np.array([1.0, 2.0, 3.0])
width = 1.0
rows = []
for time in range(13):
    supply = float(time)
    if supply >= requests.sum():
        market = np.min(priorities - width / 2.0)
    elif supply == 0.0:
        market = np.max(priorities + width / 2.0)
    else:
        market = brentq(
            lambda value: np.sum(requests * np.clip((priorities + width / 2.0 - value) / width, 0.0, 1.0)) - supply,
            np.min(priorities - width / 2.0), np.max(priorities + width / 2.0), xtol=1e-14,
        )
    shipments = requests * np.clip((priorities + width / 2.0 - market) / width, 0.0, 1.0)
    row = {"Time": float(time), "market priority": market, "total shipments": shipments.sum()}
    for name, value, direct in zip(("Boston", "Dayton", "Fresno"), shipments, shipments):
        row[f"shipments[{name}]"] = value
        row[f"direct allocation[{name}]"] = direct
    rows.append(row)
result = pd.DataFrame(rows)
result.to_csv(ROOT / "tests/data/alloc-p-marketp-output.csv", sep="\t", index=False)
print(result.to_string(index=False))
