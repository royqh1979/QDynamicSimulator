from pathlib import Path

import numpy as np
import pandas as pd
from scipy.special import gammaln

ROOT = Path(__file__).resolve().parents[2]
times = np.arange(0.0, 2.5, 0.5)
result = pd.DataFrame({
    "Time": times,
    "x": times + 0.5,
    "gamma output": gammaln(times + 0.5),
    "factorial output": np.exp(gammaln(times + 1.0)),
})
result.to_csv(ROOT / "tests/data/gamma-ln-output.csv", sep="\t", index=False)
print(result.to_string(index=False))
