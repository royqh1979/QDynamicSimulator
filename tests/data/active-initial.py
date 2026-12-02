"""
Python model 'test_active_initial.py'
Translated using PySD
"""

from pathlib import Path
import numpy as np

from pysd.py_backend.functions import active_initial
from pysd.py_backend.statefuls import Integ
from pysd import Component

__pysd_version__ = "3.14.2"

__data = {"scope": None, "time": lambda: 0}

_root = Path(__file__).parent


component = Component()

#######################################################################
#                          CONTROL VARIABLES                          #
#######################################################################

_control_vars = {
    "initial_time": lambda: 0,
    "final_time": lambda: 10,
    "time_step": lambda: 1,
    "saveper": lambda: time_step(),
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
    """
    The final time for the simulation.
    """
    return __data["time"].final_time()


@component.add(
    name="INITIAL TIME", units="Month", comp_type="Constant", comp_subtype="Normal"
)
def initial_time():
    """
    The initial time for the simulation.
    """
    return __data["time"].initial_time()


@component.add(
    name="SAVEPER",
    units="Month",
    limits=(0.0, np.nan),
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"time_step": 1},
)
def saveper():
    """
    The frequency with which output is stored.
    """
    return __data["time"].saveper()


@component.add(
    name="TIME STEP",
    units="Month",
    limits=(0.0, np.nan),
    comp_type="Constant",
    comp_subtype="Normal",
)
def time_step():
    """
    The time step for the simulation.
    """
    return __data["time"].time_step()


#######################################################################
#                           MODEL VARIABLES                           #
#######################################################################


@component.add(name="Flow A", comp_type="Constant", comp_subtype="Normal")
def flow_a():
    return 1


@component.add(
    name="Stock A",
    comp_type="Stateful",
    comp_subtype="Integ",
    depends_on={"_integ_stock_a": 1},
    other_deps={"_integ_stock_a": {"initial": {"value_a": 1}, "step": {"flow_a": 1}}},
)
def stock_a():
    return _integ_stock_a()


_integ_stock_a = Integ(lambda: flow_a(), lambda: value_a(), "_integ_stock_a")


@component.add(
    name="Value A",
    comp_type="Auxiliary",
    comp_subtype="Normal",
    depends_on={"_active_initial_value_a": 1},
    other_deps={"_active_initial_value_a": {"initial": {}, "step": {"time": 1}}},
)
def value_a():
    """
    This is sortof a silly way to test active initial, as you'd never use it this way in an actual model. It is, however, very simple.
    """
    return active_initial(__data["time"].stage, lambda: time(), 45)
