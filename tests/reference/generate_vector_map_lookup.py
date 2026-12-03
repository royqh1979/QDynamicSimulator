from pathlib import Path

import numpy as np
import pandas as pd

ROOT = Path(__file__).resolve().parents[2]
values = np.array([10.0, 20.0, 30.0])
offsets = np.array([2, 0, 1])
mapped = values[offsets]
flat_source = np.arange(1.0, 7.0).reshape(2, 3)
lookup_values = np.array([0.0, 10.0, 30.0])
x_values = np.array([-5.0, 5.0, 50.0])
x_grid = np.linspace(0.0, 20.0, len(lookup_values))
normal = np.interp(x_values, x_grid, lookup_values)
extrapolated = np.interp(x_values, x_grid, lookup_values)
extrapolated[x_values < 0.0] = x_values[x_values < 0.0]
extrapolated[x_values > 20.0] = 30.0 + 2.0 * (x_values[x_values > 20.0] - 20.0)


def area(x, extrapolate=False):
    interior = x_grid[(x_grid > min(0.0, x)) & (x_grid < max(0.0, x))]
    integration_grid = np.concatenate(([0.0], interior, [x]))
    integration_grid = np.sort(integration_grid)
    y_grid = np.interp(integration_grid, x_grid, lookup_values)
    if extrapolate:
        below = integration_grid < 0.0
        above = integration_grid > 20.0
        y_grid[below] = integration_grid[below]
        y_grid[above] = 30.0 + 2.0 * (integration_grid[above] - 20.0)
    result = np.trapezoid(y_grid, integration_grid)
    return -result if x < 0.0 else result


area_values = np.array([area(x) for x in x_values])
extrapolated_area = np.array([area(x, True) for x in x_values])
matrix = np.array([[0.0, 10.0, 30.0], [100.0, 200.0, 400.0]])
x_slice = np.array([np.interp(5.0, x_grid, row) for row in matrix])
two_dimensional = np.interp(0.5, np.linspace(0.0, 1.0, 2), x_slice)
result = pd.DataFrame({
    "Time": [0.0],
    "mapped first": [mapped[0]],
    "mapped second": [mapped[1]],
    "mapped third": [mapped[2]],
    "mapped grid last": [flat_source[1, 2]],
    "normal first": [normal[0]],
    "normal second": [normal[1]],
    "normal third": [normal[2]],
    "area first": [area_values[0]],
    "area second": [area_values[1]],
    "area third": [area_values[2]],
    "backward second": [lookup_values[np.searchsorted(x_grid, x_values[1], side="right") - 1]],
    "extrapolated first": [extrapolated[0]],
    "extrapolated third": [extrapolated[2]],
    "forward second": [lookup_values[np.searchsorted(x_grid, x_values[1], side="left")]],
    "extrapolated area first": [extrapolated_area[0]],
    "extrapolated area third": [extrapolated_area[2]],
    "inverse lookup": [12.5],
    "slope lookup": [1.0],
    "inverse missing": [np.nan],
    "inverse extrapolated": [25.0],
    "slope missing": [np.nan],
    "slope extrapolated": [1.0],
    "two dimensional output": [two_dimensional],
})
result.to_csv(ROOT / "tests/data/vector-map-lookup-output.csv", sep="\t", index=False)
print(result.to_string(index=False))
