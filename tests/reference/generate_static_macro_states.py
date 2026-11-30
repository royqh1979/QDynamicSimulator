from pathlib import Path

import pysd

ROOT = Path(__file__).resolve().parents[2]
model = pysd.read_vensim(str(ROOT / "tests/data/static-macro-states.mdl"))
result = model.run()
columns = [
    "first smooth",
    "second smooth",
    "initial output",
    "sample output",
    "nested output",
    "conditional output",
    "array smooth[A]",
    "array smooth[B]",
    "delay reference",
]
result = result[columns]
result.to_csv(ROOT / "tests/data/static-macro-states-output.csv", index=True, index_label="Time")
print(result.to_string(index=False))
