from pathlib import Path
import re

import numpy as np
import pandas as pd
import pysd

ROOT = Path(__file__).resolve().parents[2]
source = ROOT / "3rdparty/test-models/tests/allocate_available"
text = (source / "test_allocate_available.mdl").read_text(encoding="utf-8")
text = re.sub(r"\bsize\b", "element_size", text, flags=re.IGNORECASE)
text = "".join(
    line.replace(",ptype]", ",1]") if "ALLOCATE AVAILABLE" in line else line
    for line in text.splitlines(keepends=True)
)
(ROOT / "tests/data/allocate-available.mdl").write_text(text, encoding="utf-8")
model = pysd.read_vensim(str(source / "test_allocate_available.mdl"))
actual = model.run()
reference = pd.read_csv(source / "output.tab", sep="\t").set_index("Time")
actual.to_csv(ROOT / "tests/data/allocate-available-pysd.csv", sep="\t", index=True, index_label="Time")
max_error = 0.0
for column in reference.columns.intersection(actual.columns):
    expected = reference[column]
    valid = expected.notna()
    if not valid.any():
        continue
    observed = actual.loc[expected.index[valid], column].to_numpy(dtype=float)
    target = expected[valid].to_numpy(dtype=float)
    np.testing.assert_allclose(observed, target, rtol=2e-2, atol=2e-6)
    if observed.size:
        max_error = max(max_error, float(np.max(np.abs(observed - target))))
print(f"Compared {len(reference.columns.intersection(actual.columns))} shared columns; max absolute error={max_error}")
