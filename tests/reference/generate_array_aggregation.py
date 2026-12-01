from pathlib import Path

import numpy as np
import pandas as pd

ROOT = Path(__file__).resolve().parents[2]
values = np.array([1.0, 2.0, 3.0])
result = pd.DataFrame({
    "Time": [0.0],
    "values[A]": [values[0]],
    "values[B]": [values[1]],
    "values[C]": [values[2]],
    "prod output": [np.prod(values)],
    "max output": [np.max(values)],
    "min output": [np.min(values)],
    "count output": [len(values)],
})
result.to_csv(ROOT / "tests/data/array-aggregation-output.csv", sep="\t", index=False)
print(result.to_string(index=False))
