#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Demand forty bounded fresh real-app comparisons and retained evidence.

This test-driver CLI keeps run_campaign's public ordered Result tuple. No
extra helper launch, private capture or artifact filename ordering is used.
Full D03, shrinking, Run, saved files, Unicode and timers remain unqualified.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
import argparse
from dataclasses import replace
import hashlib
from importlib.metadata import version
import json
from pathlib import Path
import platform
import sys
import tempfile
from types import MappingProxyType

from actions import MAX_JSON_BYTES, SOURCE_PIN, export_case, load_case
from app_compare import ComparisonFailure, compare_case, compile_case
from bridge import (MAX_STDERR, MAX_STDOUT, Result, SOURCE_VERSION,
                    unique_object, validate_response)
from campaign_fixture import CAPS, request_bytes
from generated_ascii import (BUDGET, MAX_INITIAL, MAX_WIRE_INPUT,
                             compile_generated_case)
from run_ascii import run_campaign
from run_fixture import RECORDS, SPECS, concrete


def require(condition, detail):
    if not condition:
        raise AssertionError(detail)


def bounded_read(path, maximum):
    with path.open("rb") as stream:
        data = stream.read(maximum + 1)
    require(len(data) <= maximum, f"artifact byte cap: {path}")
    return data


def manifest(directory):
    return json.loads(bounded_read(directory / "metadata.json", MAX_JSON_BYTES),
                      object_pairs_hook=unique_object)


def helper_identity(helper):
    path = Path(helper).resolve()
    maximum, size, digest = path.stat().st_size, 0, hashlib.sha256()
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(min(MAX_STDERR, maximum - size + 1))
            if not chunk:
                break
            size += len(chunk)
            require(size <= maximum, "helper grew during identity measurement")
            digest.update(chunk)
    require(size == maximum, "helper shrank during identity measurement")
    return {"path": str(path), "size": size, "sha256": digest.hexdigest()}


def check_bundle(directory, metadata, result, index, identity):
    require(type(result) is Result, f"launch {index}: exact bridge Result required")
    require(type(metadata) is dict, f"launch {index}: metadata object")
    read_only = metadata["read_only"]
    require(type(read_only) is bool, f"launch {index}: readonly boolean required")
    profile = "borland" if index < 16 or 32 <= index < 36 else "emacs"
    require(metadata["profile"] == profile, f"launch {index}: profile/order")
    require(read_only is (index in (35, 39)), f"launch {index}: readonly/order")
    require(type(metadata["seed"]) is int and metadata["seed"] == 20261004,
            f"launch {index}: fixed campaign seed")
    require(metadata["format"] == "timui-generated-app-evidence-v1", "evidence format")
    require(metadata["source_version"] == SOURCE_VERSION, "bridge source version")
    require(metadata["python_version"] == platform.python_version(), "Python version")
    require(metadata["hypothesis_version"] == version("hypothesis"), "Hypothesis version")
    require(metadata["binding_source_pin"] == SOURCE_PIN, "model binding tag")
    require(metadata["caps"] == dict(CAPS), "reviewed campaign caps")
    require(metadata["helper"] == identity, "measured helper identity")
    require(metadata["failure"] is None, f"launch {index}: failure manifest")
    require(type(result.returncode) is int and result.returncode == 0 and
            type(result.cleanup_ok) is bool and result.cleanup_ok, "bridge outcome")
    require(metadata["result"] == {
        "returncode": result.returncode, "cleanup_ok": result.cleanup_ok,
        "fixture_directory": result.fixture_directory,
        "initial_group_signal": result.initial_group_signal}, "copied Result outcome")
    require(type(metadata["result"]["cleanup_ok"]) is bool and
            type(metadata["result"]["returncode"]) is int, "typed Result outcome")
    require(not Path(result.fixture_directory).exists(), "owned fixture removal")
    require(not directory.is_relative_to(Path(result.fixture_directory)),
            "evidence must be outside the native fixture")

    raw_case = bounded_read(directory / "case.json", MAX_JSON_BYTES)
    case = load_case(raw_case.decode("utf-8"))
    require(case.profile == profile, f"launch {index}: Case profile")
    require(raw_case == export_case(case).encode("utf-8"), "exact concrete Case roundtrip")
    packets = compile_generated_case(case)
    if read_only:
        packets = compile_case(case, read_only=True)
    request_cap = 20 + MAX_INITIAL + 20 * BUDGET.max_actions + MAX_WIRE_INPUT
    raw_request = bounded_read(directory / "request.bin", request_cap)
    require(raw_request == request_bytes(case.initial.text, packets, profile, read_only),
            f"launch {index}: exact independently encoded TUNPv1 request")
    stdout = bounded_read(directory / "stdout.bin", MAX_STDOUT)
    stderr = bounded_read(directory / "stderr.bin", MAX_STDERR)
    require(stdout == result.stdout and stderr == result.stderr, "exact returned raw bytes")
    records = [json.loads(line, object_pairs_hook=unique_object)
               for line in stdout.decode("utf-8").splitlines()]
    decoded = validate_response(records, len(case.actions))
    require(decoded == result.observations, "raw response must reconstruct exact copied observations")
    compare_case(case, decoded, read_only=read_only)

    first = decoded[0]
    require((first.accepted_actions, first.accepted_input) == (0, 0), "fresh input accounting")
    accepted_input, previous_frames = 0, first.frames
    for step, packet in enumerate(packets, 1):
        item = decoded[step]
        accepted_input += len(packet)
        require(item.accepted_actions == step and item.accepted_input == accepted_input,
                f"launch {index}, step {step}: exact accepted packet accounting")
        require(0 <= item.frames - previous_frames <= 32,
                f"launch {index}, step {step}: submitted frame allowance")
        previous_frames = item.frames
    if index >= 32:
        control = (index - 32) % 4
        expected = concrete(*SPECS[control], profile=profile)
        require(export_case(case) == export_case(expected), "literal authored Case/current targets")
        check_authored(case, decoded, control, read_only)
    return case


def check_authored(case, observations, control, read_only):
    rows = RECORDS[control]
    require(len(observations) == len(rows), "literal authored observation count")
    states, reverse_states = {}, {}
    for item, row in zip(observations, rows):
        text, cursor, anchor, revision, state, _, dirty, undo, redo = row
        require((item.primary, item.cursor, item.anchor,
                 item.revision - observations[0].revision, item.dirty,
                 item.can_undo, item.can_redo) ==
                (text, cursor, anchor, revision, dirty, undo, redo),
                f"authored control {control}, step {item.step}: literal semantic outcome")
        if state in states:
            require(item.state_id == states[state], "exact returned Undo/Redo state identity")
        else:
            require(item.state_id not in reverse_states, "distinct new content state identity")
            states[state], reverse_states[item.state_id] = item.state_id, state
    if read_only:
        first, last = observations[0], observations[-1]
        require((last.revision, last.state_id, last.history_bytes) ==
                (first.revision, first.state_id, first.history_bytes), "read-only history unchanged")
        require(all(item.status == 0 for item in observations), "completed read-only routing")

    step, field = ((4, "cursor"), (3, "primary"),
                   (4, "can_redo"), (2, "primary"))[control]
    bad = list(observations)
    item = bad[step]
    if field == "cursor":
        views = tuple(MappingProxyType(dict(view) | {"cursor": 2, "anchor": 2})
                      if view["id"] == item.fields["focus"] else view for view in item.views)
        bad[step] = replace(item, cursor=2, anchor=2, views=views)
    elif field == "can_redo":
        bad[step] = replace(item, can_redo=True)
    else:
        bad[step] = replace(item, primary=b"abX\n" if control == 1 else b"Xbc")
    try:
        compare_case(case, bad, read_only=read_only)
    except ComparisonFailure as failure:
        require((failure.step, failure.field) == (step, field), "intended copied mutation failure")
    else:
        raise AssertionError("independent comparator accepted a wrong copied control")


def check_campaign(helper, directory):
    identity = helper_identity(helper)
    results = run_campaign(helper, directory)
    require(type(results) is tuple and len(results) == 40, "exact forty ordered Results")
    require(all(type(result) is Result for result in results), "typed returned Results")
    fixtures = tuple(result.fixture_directory for result in results)
    require(len(set(fixtures)) == 40, "fresh distinct owned fixture directories")
    children = tuple(directory.iterdir())
    require(len(children) == 40 and all(child.is_dir() for child in children),
            "exact forty retained bundle directories")
    bundles = {}
    for child in children:
        metadata = manifest(child)
        fixture = metadata["result"]["fixture_directory"]
        require(type(fixture) is str and fixture not in bundles, "unique copied bundle fixture key")
        bundles[fixture] = child, metadata
    require(set(bundles) == set(fixtures), "Result/evidence bundle bijection")
    for index, result in enumerate(results):
        child, metadata = bundles[result.fixture_directory]
        check_bundle(child, metadata, result, index, identity)
    require(helper_identity(helper) == identity, "helper binary unchanged during campaign")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", required=True, choices=("real-app",))
    parser.add_argument("--helper", required=True)
    parser.add_argument("--evidence-dir", required=True, help="parent for a fresh retained campaign")
    arguments = parser.parse_args(argv)
    if not Path(arguments.helper).is_absolute() or not arguments.evidence_dir:
        parser.error("absolute helper and nonempty evidence parent required")
    directory = None
    try:
        parent = Path(arguments.evidence_dir).resolve()
        parent.mkdir(parents=True, exist_ok=True)
        directory = Path(tempfile.mkdtemp(prefix="campaign-20261004-", dir=parent))
        print(f"Retained campaign evidence: {directory}", flush=True)
        check_campaign(arguments.helper, directory)
    except Exception as failure:
        print(f"{type(failure).__name__}: {failure}; retained={directory}", file=sys.stderr)
        return 1
    print("PASS: 40 fresh app Results, 40 bundles, 8 authored positive and 8 copied negative controls")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
