"""
Python model 'invert-matrix.py'
Translated using PySD
"""

from pathlib import Path
import xarray as xr

from pysd.py_backend.functions import invert_matrix
from pysd import Component

__pysd_version__ = "3.14.2"

__data = {"scope": None, "time": lambda: 0}

_root = Path(__file__).parent


_subscript_dict = {
    "D": ["A", "B"],
    "D1": ["A", "B"],
    "Batch": ["First", "Second"],
    "E": ["H", "M", "L"],
    "F": ["H", "M", "L"],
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
    name="matrix a",
    units="dmnl",
    subscripts=["D", "D1"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def matrix_a():
    return xr.DataArray(
        [[4.0, 7.0], [2.0, 6.0]],
        {"D": _subscript_dict["D"], "D1": _subscript_dict["D1"]},
        ["D", "D1"],
    )


@component.add(
    name="inverse a",
    units="dmnl",
    subscripts=["D", "D1"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix_a": 1},
)
def inverse_a():
    return invert_matrix(matrix_a())


@component.add(
    name="matrix b",
    units="dmnl",
    subscripts=["Batch", "D", "D1"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def matrix_b():
    return xr.DataArray(
        [[[3.0, 3.5], [3.2, 3.6]], [[-2.0, 1.0], [1.5, -0.5]]],
        {
            "Batch": _subscript_dict["Batch"],
            "D": _subscript_dict["D"],
            "D1": _subscript_dict["D1"],
        },
        ["Batch", "D", "D1"],
    )


@component.add(
    name="inverse b",
    units="dmnl",
    subscripts=["Batch", "D", "D1"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix_b": 1},
)
def inverse_b():
    return invert_matrix(matrix_b())


@component.add(
    name="matrix c",
    units="dmnl",
    subscripts=["E", "F"],
    comp_type="Constant",
    comp_subtype="Normal",
)
def matrix_c():
    return xr.DataArray(
        [[3.0, 0.0, 2.0], [2.0, 0.0, -2.0], [0.0, 1.0, 1.0]],
        {"E": _subscript_dict["E"], "F": _subscript_dict["F"]},
        ["E", "F"],
    )


@component.add(
    name="inverse c",
    units="dmnl",
    subscripts=["E", "F"],
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"matrix_c": 1},
)
def inverse_c():
    return invert_matrix(matrix_c())
