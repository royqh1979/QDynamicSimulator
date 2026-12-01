"""
Python model 'array-aggregation.py'
Translated using PySD
"""

from pathlib import Path
import numpy as np
import xarray as xr

from pysd.py_backend.functions import vmax, prod, vmin
from pysd import Component

__pysd_version__ = "3.14.2"

__data = {"scope": None, "time": lambda: 0}

_root = Path(__file__).parent


_subscript_dict = {"Dim": ["A", "B", "C"]}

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
    return xr.DataArray([1.0, 2.0, 3.0], {"Dim": _subscript_dict["Dim"]}, ["Dim"])


@component.add(
    name="prod output",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"values": 1},
)
def prod_output():
    return prod(values(), dim=[])


@component.add(
    name="max output",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"values": 1},
)
def max_output():
    return vmax(values(), dim=[])


@component.add(
    name="min output",
    units="dmnl",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"values": 1},
)
def min_output():
    return vmin(values(), dim=[])


@component.add(
    name="count output", units="dmnl", comp_type="Constant", comp_subtype="Normal"
)
def count_output():
    return len(
        xr.DataArray(
            np.arange(1, len(_subscript_dict["Dim"]) + 1),
            {"Dim": _subscript_dict["Dim"]},
            ["Dim"],
        )
    )
