#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed window-controls-v1 scenario schema (lane A, A11 slice 1).

Validates one closed scenario document and reconstructs its single
owned fixture into a fresh directory. No provenance, no consumer, no
step execution.
"""

import json
from pathlib import Path

SCENARIO_ID = "window-controls-v1"
ALPHA = b"alpha\r\n"
APPS = ("borland_editor", "turbo_c")
COLUMNS, ROWS = 299, 81
MAX_DOCUMENT_BYTES = 65536
MAX_DEPTH = 8
MAX_NAME_BYTES = 64
_TOP_KEYS = frozenset(("app", "dimensions", "fixture", "profile",
                       "scenario_format", "scenario_id"))
_HEX_DIGITS = frozenset("0123456789abcdef")


class ScenarioError(Exception):
    """A scenario document or reconstruction was refused visibly."""

    def __init__(self, message, raw=None):
        super().__init__(message)
        self.raw = raw


def _no_duplicates(pairs):
    seen = {}
    for key, value in pairs:
        if key in seen:
            raise ScenarioError("duplicate object key: %r" % (key,))
        seen[key] = value
    return seen


def _check_depth(document, raw):
    stack = [(document, 1)]
    while stack:
        value, depth = stack.pop()
        if depth > MAX_DEPTH:
            raise ScenarioError("scenario nests beyond 8 levels", raw)
        if isinstance(value, dict):
            stack.extend((item, depth + 1)
                         for item in value.values())
        elif isinstance(value, list):
            stack.extend((item, depth + 1) for item in value)


def _check_name(name, raw):
    if not isinstance(name, str):
        raise ScenarioError("fixture name must be a string", raw)
    try:
        encoded = name.encode("utf-8")
    except UnicodeError:
        raise ScenarioError("fixture name is not encodable: %r"
                            % (name,), raw)
    if not 1 <= len(encoded) <= MAX_NAME_BYTES:
        raise ScenarioError("fixture name must be 1-64 bytes", raw)
    if any(not 0x20 <= ord(char) <= 0x7E for char in name):
        raise ScenarioError("fixture name must be ASCII printable: %r"
                            % (name,), raw)
    if "/" in name or "\\" in name:
        raise ScenarioError("fixture name cannot hold separators: %r"
                            % (name,), raw)
    if name in (".", "..") or name.startswith("."):
        raise ScenarioError("fixture name cannot be a dot name: %r"
                            % (name,), raw)


def _check_data(fixture, raw):
    byte_len = fixture["byte_len"]
    data_hex = fixture["data_hex"]
    if type(byte_len) is not int:
        raise ScenarioError("fixture byte_len must be an integer",
                            raw)
    if not isinstance(data_hex, str):
        raise ScenarioError("fixture data_hex must be a string", raw)
    if any(char not in _HEX_DIGITS for char in data_hex):
        raise ScenarioError("fixture data_hex must be lowercase hex",
                            raw)
    try:
        data = bytes.fromhex(data_hex)
    except ValueError:
        raise ScenarioError("fixture data_hex has an odd length",
                            raw)
    if len(data) != byte_len or data != ALPHA:
        raise ScenarioError("fixture is not the authored alpha CRLF "
                            "bytes", raw)
    return data


def _check_scenario(scenario, raw):
    if not isinstance(scenario, dict) \
            or set(scenario) != _TOP_KEYS:
        raise ScenarioError("scenario needs exactly the slice-1 keys",
                            raw)
    if type(scenario["scenario_format"]) is not int \
            or scenario["scenario_format"] != 1:
        raise ScenarioError("scenario_format must be int 1", raw)
    if scenario["scenario_id"] != SCENARIO_ID:
        raise ScenarioError("scenario_id must be %r" % (SCENARIO_ID,),
                            raw)
    if scenario["profile"] != "borland":
        raise ScenarioError("profile must be borland", raw)
    dimensions = scenario["dimensions"]
    if not isinstance(dimensions, dict) \
            or set(dimensions) != {"cols", "rows"} \
            or type(dimensions["cols"]) is not int \
            or type(dimensions["rows"]) is not int \
            or dimensions["cols"] != COLUMNS \
            or dimensions["rows"] != ROWS:
        raise ScenarioError("dimensions must be exactly 299x81", raw)
    if scenario["app"] not in APPS:
        raise ScenarioError("app must be borland_editor or turbo_c",
                            raw)
    fixture = scenario["fixture"]
    if not isinstance(fixture, dict) \
            or set(fixture) != {"name", "byte_len", "data_hex"}:
        raise ScenarioError("fixture needs name, byte_len, data_hex",
                            raw)
    _check_name(fixture["name"], raw)
    return _check_data(fixture, raw)


def parse_scenario(raw):
    """Validate one closed scenario document, returning its mapping."""
    if not isinstance(raw, bytes):
        raise TypeError("scenario input must be bytes")
    if len(raw) > MAX_DOCUMENT_BYTES:
        raise ScenarioError("scenario exceeds 65536 bytes", raw)
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as failure:
        raise ScenarioError("scenario is not UTF-8: %s" % (failure,),
                            raw)
    try:
        document = json.loads(text, object_pairs_hook=_no_duplicates)
    except ScenarioError as failure:
        failure.raw = raw
        raise
    except RecursionError as failure:
        raise ScenarioError("scenario JSON decoding exceeded nesting "
                            "capacity: %s" % (failure,), raw)
    except ValueError as failure:
        raise ScenarioError("scenario is not JSON: %s" % (failure,),
                            raw)
    _check_depth(document, raw)
    _check_scenario(document, raw)
    return document


def reconstruct_fixture(scenario, directory):
    """Write the validated fixture bytes without overwriting members.

    The scenario mapping is re-validated before any file I/O, so a
    caller-mutated dict never reaches the filesystem unchecked. The
    target is created exclusively: an existing member refuses with
    ScenarioError and keeps its exact bytes.
    """
    data = _check_scenario(scenario, None)
    target = Path(directory) / scenario["fixture"]["name"]
    try:
        with open(target, "xb") as handle:
            handle.write(data)
    except FileExistsError:
        raise ScenarioError("fixture target already exists: %s"
                            % (target.name,))
    return target
