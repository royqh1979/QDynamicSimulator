from pathlib import Path

import numpy as np
import pysd

ROOT = Path(__file__).resolve().parents[2]
model_path = ROOT / "tests/data/invert-matrix.mdl"
model = pysd.read_vensim(str(model_path))
result = model.run()
for matrix_name, inverse_name in (("matrix a", "inverse a"), ("matrix b", "inverse b"), ("matrix c", "inverse c")):
    matrix = model.components.__dict__[matrix_name.replace(" ", "_")]()
    expected = np.linalg.inv(matrix.values)
    actual = result.filter(regex=rf"^{inverse_name}\[").to_numpy()
    np.testing.assert_allclose(actual.reshape(expected.shape), expected, rtol=1e-12, atol=1e-12)
result.to_csv(ROOT / "tests/data/invert-matrix-output.csv", sep="\t", index=True, index_label="Time")
print(result.to_string(index=False))
