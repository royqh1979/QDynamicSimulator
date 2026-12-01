from pathlib import Path

import numpy as np
import pandas as pd
from scipy.special import erfc

ROOT = Path(__file__).resolve().parents[2]
quantities = np.array([500.0, 300.0])
prices = np.array([1.0, 1.5, 2.0, 2.5, 3.0, 4.0])
profiles = np.array([
    [[0.0, 2.0, 1.0, 2.0], [0.0, 2.0, 1.0, 2.0]],
    [[1.0, 2.0, 1.0, 0.0], [1.0, 2.0, 1.0, 0.0]],
    [[2.0, 2.0, 1.0, 0.0], [2.0, 2.0, 1.0, 0.0]],
    [[3.0, 2.0, 1.0, 0.0], [3.0, 2.0, 1.0, 0.0]],
    [[4.0, 2.0, 1.0, 0.0], [4.0, 2.0, 1.0, 0.0]],
    [[5.0, 2.0, 1.0, 2.0], [5.0, 2.0, 1.0, 2.0]],
])
outputs = np.zeros((6, 2))
for type_index in range(6):
    for demander in range(2):
        q = quantities[demander]
        kind, center, width, extra = profiles[type_index, demander]
        price = prices[type_index]
        if kind == 0:
            value = q
        elif kind == 1:
            value = q * np.clip((center + width / 2.0 - price) / width, 0.0, 1.0)
        elif kind == 2:
            if price <= center - width / 2.0:
                value = q
            elif price < center:
                value = q * (1.0 - 2.0 * (price - center + width / 2.0) ** 2 / width**2)
            elif price < center + width / 2.0:
                value = 2.0 * q * (center + width / 2.0 - price) ** 2 / width**2
            else:
                value = 0.0
        elif kind == 3:
            value = q * 0.5 * (2.0 - erfc((center - price) / (np.sqrt(2.0) * width)))
        elif kind == 4:
            value = q * (1.0 - 0.5 * np.exp((price - center) / width)) if price < center else q * 0.5 * np.exp((center - price) / width)
        else:
            base = price / center if price > width else width / center
            value = q * base ** (-extra) if extra > 0.0 else q
        outputs[type_index, demander] = value

model = """{UTF-8}
quantity[D]=
    500,300
    ~    dmnl
    ~    |

profile[Type,D,P]=
"""
for type_index in range(6):
    for demander in range(2):
        values = ",".join(str(value) for value in profiles[type_index, demander])
        model += f"    {values};"
    model += "\n"
model += """    ~    dmnl
    ~    |

price[Type]=
    1,1.5,2,2.5,3,4
    ~    dmnl
    ~    |

result[Type,D]=
    DEMAND AT PRICE(quantity[D],profile[Type,D,1],price[Type])
    ~    dmnl
    ~    |

Type: T0,T1,T2,T3,T4,T5
    ~    ~
    ~    |

D: D1,D2
    ~    ~
    ~    |

P: ptype,ppriority,pwidth,pextra
    ~    ~
    ~    |

FINAL TIME=0~~|
INITIAL TIME=0~~|
SAVEPER=1~~|
TIME STEP=1~~|
"""
(ROOT / "tests/data/demand-at-price.mdl").write_text(model, encoding="utf-8")
row = {"Time": 0.0}
for type_index in range(6):
    for demander in range(2):
        row[f"result[T{type_index},D{demander + 1}]"] = outputs[type_index, demander]
result = pd.DataFrame([row])
result.to_csv(ROOT / "tests/data/demand-at-price-output.csv", sep="\t", index=False)
print(result.to_string(index=False))
