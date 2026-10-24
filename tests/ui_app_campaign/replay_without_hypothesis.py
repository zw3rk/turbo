#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Fresh stdlib replay contract probe; no native helper is launched.

The parent test bounds this interpreter to five seconds. Hypothesis imports
are blocked before any lane module loads. The accepted bridge is replaced by
an authored Result, while the existing compiler and comparator stay active.
"""
import builtins

original_import = builtins.__import__


def no_hypothesis(name, *args, **options):
    if name == "hypothesis" or name.startswith("hypothesis."):
        raise AssertionError("concrete replay must not import Hypothesis")
    return original_import(name, *args, **options)


builtins.__import__ = no_hypothesis

from pathlib import Path
import importlib.metadata
import subprocess
import sys


def no_native_process(*args, **options):
    raise AssertionError("fresh replay probe must not launch a native process")


subprocess.Popen = no_native_process

installed_distribution = importlib.metadata.distribution


def no_hypothesis_distribution(name):
    if name == "hypothesis":
        raise importlib.metadata.PackageNotFoundError(name)
    return installed_distribution(name)


importlib.metadata.distribution = no_hypothesis_distribution

from actions import export_case
from app_compare import compare_case
from campaign_fixture import history_result
import campaign_ascii

helper, case_file, evidence = sys.argv[1:]
result = history_result(Path(evidence).parent / "native-child-removed")
captured = []


def copied_bridge(*args, **options):
    return result


def checked_compare(case, observations, **options):
    captured.append(case)
    return compare_case(case, observations, **options)


campaign_ascii.bridge.run_case = copied_bridge
campaign_ascii.compare_case = checked_compare
returned = campaign_ascii.replay_generated_case(helper, Path(case_file), Path(evidence))
if returned is not result or len(captured) != 1:
    raise AssertionError("concrete replay must retain its Result and compare once")
if export_case(captured[0]) != Path(case_file).read_text():
    raise AssertionError("concrete replay must preserve the serialized Case")
import json
bundles = list(Path(evidence).glob("*/metadata.json"))
if len(bundles) != 1 or json.loads(bundles[0].read_text())["hypothesis_version"] != "unavailable":
    raise AssertionError("absent Hypothesis distribution must have an explicit unavailable version")
print("concrete replay retained result without Hypothesis")
