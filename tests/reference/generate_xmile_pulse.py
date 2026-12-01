from pathlib import Path

import pysd

ROOT = Path(__file__).resolve().parents[2]
model = pysd.read_xmile(str(ROOT / "tests/data/xmile-pulse.xmile"))
result = model.run()
result.to_csv(ROOT / "tests/data/xmile-pulse-output.csv", sep="\t", index=True, index_label="Time")
print(result.to_string(index=False))
