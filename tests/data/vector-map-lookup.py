"""
Python model 'vector-map-lookup.py'
Translated using PySD
"""

from pathlib import Path
import numpy as np
import xarray as xr

from pysd.py_backend.functions import not_implemented_function
from pysd import Component

__pysd_version__ = "3.14.2"

__data = {"scope": None, "time": lambda: 0}

_root = Path(__file__).parent


_subscript_dict = {"Dim": ["A", "B", "C"], "Row": ["A", "B"]}

component = Component()

#######################################################################
#                          CONTROL VARIABLES                          #
#######################################################################

_control_vars = {
    "initial_time": lambda: 0,
    "final_time": lambda: 0,
    "time_step": lambda: 1,
    "saveper": lambda: 1,
}


def _init_outer_references(data):
    for key in data:
        __data[key] = data[key]


@component.add(name="Time")
def time():
    """
    Current time of the model.
    """
    return __data["time"]()


@component.add(
    name="FINAL TIME", units="Month", comp_type="Constant", comp_subtype="Normal"
)
def final_time():
    return __data["time"].final_time()


@component.add(
    name="INITIAL TIME", units="Month", comp_type="Constant", comp_subtype="Normal"
)
def initial_time():
    return __data["time"].initial_time()


@component.add(
    name="SAVEPER", units="Month", comp_type="Constant", comp_subtype="Normal"
)
def saveper():
    return __data["time"].saveper()


@component.add(
    name="TIME STEP", units="Month", comp_type="Constant", comp_subtype="Normal"
)
def time_step():
    return __data["time"].time_step()


#######################################################################
#                           MODEL VARIABLES                           #
#######################################################################


@component.add(
    name="values",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def values():
    return xr.DataArray([10.0, 20.0, 30.0], {"Dim": _subscript_dict["Dim"]}, ["Dim"])


@component.add(
    name="offsets",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def offsets():
    return xr.DataArray([2.0, 0.0, 1.0], {"Dim": _subscript_dict["Dim"]}, ["Dim"])


@component.add(
    name="mapped",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"values": 1, "offsets": 1},
)
def mapped():
    return not_implemented_function(
        "vector_elm_map", float(values().loc["A"]), offsets()
    )


@component.add(
    name="mapped first",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"mapped": 1},
)
def mapped_first():
    return float(mapped().loc["A"])


@component.add(
    name="mapped second",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"mapped": 1},
)
def mapped_second():
    return float(mapped().loc["B"])


@component.add(
    name="mapped third",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"mapped": 1},
)
def mapped_third():
    return float(mapped().loc["C"])


@component.add(
    name="flat source",
    units="dmnl",
    subscripts=["Row", "Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def flat_source():
    return xr.DataArray(
        [[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]],
        {"Row": _subscript_dict["Row"], "Dim": _subscript_dict["Dim"]},
        ["Row", "Dim"],
    )


@component.add(
    name="mapped grid",
    units="dmnl",
    subscripts=["Row", "Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"flat_source": 1},
)
def mapped_grid():
    return not_implemented_function(
        "vector_elm_map",
        float(flat_source().loc["A", "A"]),
        (
            (
                xr.DataArray(
                    np.arange(1, len(_subscript_dict["Row"]) + 1),
                    {"Row": _subscript_dict["Row"]},
                    ["Row"],
                )
                - 1
            )
            * len(
                xr.DataArray(
                    np.arange(1, len(_subscript_dict["Dim"]) + 1),
                    {"Dim": _subscript_dict["Dim"]},
                    ["Dim"],
                )
            )
        )
        + xr.DataArray(
            np.arange(1, len(_subscript_dict["Dim"]) + 1),
            {"Dim": _subscript_dict["Dim"]},
            ["Dim"],
        )
        - 1,
    )


@component.add(
    name="mapped grid last",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"mapped_grid": 1},
)
def mapped_grid_last():
    return float(mapped_grid().loc["B", "C"])


@component.add(
    name="lookup values",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def lookup_values():
    return xr.DataArray([0.0, 10.0, 30.0], {"Dim": _subscript_dict["Dim"]}, ["Dim"])


@component.add(
    name="x values",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def x_values():
    return xr.DataArray([-5.0, 5.0, 50.0], {"Dim": _subscript_dict["Dim"]}, ["Dim"])


@component.add(
    name="normal lookup",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def normal_lookup():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 0
    )


@component.add(
    name="normal first",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"normal_lookup": 1},
)
def normal_first():
    return float(normal_lookup().loc["A"])


@component.add(
    name="normal second",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"normal_lookup": 1},
)
def normal_second():
    return float(normal_lookup().loc["B"])


@component.add(
    name="normal third",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"normal_lookup": 1},
)
def normal_third():
    return float(normal_lookup().loc["C"])


@component.add(
    name="area lookup",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def area_lookup():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 1
    )


@component.add(
    name="area first",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"area_lookup": 1},
)
def area_first():
    return float(area_lookup().loc["A"])


@component.add(
    name="area second",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"area_lookup": 1},
)
def area_second():
    return float(area_lookup().loc["B"])


@component.add(
    name="area third",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"area_lookup": 1},
)
def area_third():
    return float(area_lookup().loc["C"])


@component.add(
    name="backward lookup",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def backward_lookup():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 2
    )


@component.add(
    name="backward second",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"backward_lookup": 1},
)
def backward_second():
    return float(backward_lookup().loc["B"])


@component.add(
    name="extrapolated lookup",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def extrapolated_lookup():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 3
    )


@component.add(
    name="extrapolated first",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"extrapolated_lookup": 1},
)
def extrapolated_first():
    return float(extrapolated_lookup().loc["A"])


@component.add(
    name="extrapolated third",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"extrapolated_lookup": 1},
)
def extrapolated_third():
    return float(extrapolated_lookup().loc["C"])


@component.add(
    name="forward lookup",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def forward_lookup():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 4
    )


@component.add(
    name="forward second",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"forward_lookup": 1},
)
def forward_second():
    return float(forward_lookup().loc["B"])


@component.add(
    name="extrapolated area",
    units="dmnl",
    subscripts=["Dim"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"lookup_values": 1, "x_values": 1},
)
def extrapolated_area():
    return not_implemented_function(
        "vector_lookup", float(lookup_values().loc["A"]), x_values(), 0, 20, 7
    )


@component.add(
    name="extrapolated area first",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"extrapolated_area": 1},
)
def extrapolated_area_first():
    return float(extrapolated_area().loc["A"])


@component.add(
    name="extrapolated area third",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"extrapolated_area": 1},
)
def extrapolated_area_third():
    return float(extrapolated_area().loc["C"])


@component.add(
    name="matrix",
    units="dmnl",
    subscripts=["Row", "Dim"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def matrix():
    return xr.DataArray(
        [[0.0, 10.0, 30.0], [100.0, 200.0, 400.0]],
        {"Row": _subscript_dict["Row"], "Dim": _subscript_dict["Dim"]},
        ["Row", "Dim"],
    )


@component.add(
    name="x slice",
    units="dmnl",
    subscripts=["Row"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix": 1},
)
def x_slice():
    return not_implemented_function(
        "vector_lookup", matrix().loc[:, "A"].reset_coords(drop=True), 5, 0, 20, 0
    )


@component.add(
    name="two dimensional output",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"x_slice": 1},
)
def two_dimensional_output():
    return not_implemented_function(
        "vector_lookup", float(x_slice().loc["A"]), 0.5, 0, 1, 0
    )
