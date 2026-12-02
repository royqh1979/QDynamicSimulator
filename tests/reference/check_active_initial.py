from pathlib import Path

import numpy as np
import pandas as pd
import pysd

ROOT = Path(__file__).resolve().parents[2]
for directory, output in (("active_initial", "active-initial-pysd.csv"),
                          ("active_initial_circular", "active-initial-circular-pysd.csv")):
    source = ROOT / "3rdparty/test-models/tests" / directory
    model_path = next(source.glob("*.mdl"))
    model = pysd.read_vensim(str(model_path))
    actual = model.run()
    reference = pd.read_csv(source / "output.tab", sep="\t").set_index("Time")
    actual.to_csv(ROOT / "tests/data" / output, sep="\t", index=True, index_label="Time")
    for column in reference.columns.intersection(actual.columns):
        expected = reference[column]
        valid = expected.notna()
        if valid.any():
            np.testing.assert_allclose(
                actual.loc[expected.index[valid], column].to_numpy(dtype=float),
                expected[valid].to_numpy(dtype=float), rtol=2e-4, atol=2e-6,
            )
    print(f"{directory}: {len(reference.columns.intersection(actual.columns))} shared columns passed")
