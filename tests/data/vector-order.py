"""
Python model 'vector-order.py'
Translated using PySD
"""

from pathlib import Path
import xarray as xr

from pysd.py_backend.functions import vector_reorder, vector_sort_order, vector_rank
from pysd import Component

__pysd_version__ = "3.14.2"

__data = {"scope": None, "time": lambda: 0}

_root = Path(__file__).parent


_subscript_dict = {
    "Company": ["C1", "C2", "C3", "C4", "C5"],
    "Sort": ["S1", "S2", "S3", "S4", "S5"],
    "Region": ["R1", "R2"],
}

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
    name="revenue",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def revenue():
    return xr.DataArray(
        [5000.0, 3000.0, 8000.0, 2500.0, 6000.0],
        {"Company": _subscript_dict["Company"]},
        ["Company"],
    )


@component.add(
    name="ascending order",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1},
)
def ascending_order():
    return vector_sort_order(revenue(), 1)


@component.add(
    name="descending order",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1},
)
def descending_order():
    return vector_sort_order(revenue(), 0)


@component.add(
    name="ascending rank",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1},
)
def ascending_rank():
    return vector_rank(revenue(), 1)


@component.add(
    name="descending rank",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1},
)
def descending_rank():
    return vector_rank(revenue(), 0)


@component.add(
    name="ascending revenue",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1, "ascending_order": 1},
)
def ascending_revenue():
    return vector_reorder(revenue(), ascending_order())


@component.add(
    name="descending revenue",
    units="dmnl",
    subscripts=["Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"revenue": 1, "descending_order": 1},
)
def descending_revenue():
    return vector_reorder(revenue(), descending_order())


@component.add(
    name="matrix",
    units="dmnl",
    subscripts=["Region", "Company"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def matrix():
    return xr.DataArray(
        [[100.0, 300.0, 200.0, 450.0, 50.0], [50.0, 20.0, 40.0, 10.0, 30.0]],
        {"Region": _subscript_dict["Region"], "Company": _subscript_dict["Company"]},
        ["Region", "Company"],
    )


@component.add(
    name="matrix order",
    units="dmnl",
    subscripts=["Region", "Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix": 1},
)
def matrix_order():
    return vector_sort_order(matrix(), 1)


@component.add(
    name="matrix rank",
    units="dmnl",
    subscripts=["Region", "Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix": 1},
)
def matrix_rank():
    return vector_rank(matrix(), 1)


@component.add(
    name="matrix reordered",
    units="dmnl",
    subscripts=["Region", "Company"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix": 1, "matrix_order": 1},
)
def matrix_reordered():
    return vector_reorder(matrix(), matrix_order())
