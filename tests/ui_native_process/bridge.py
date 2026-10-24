# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Bounded one-shot native helper prototype, with real parser/sample clocks.

Wire v1 is private to this lane, not the shared trace/observation contract.
The parent owns the fixture subtree and removes it only after child reap.
COMPLETED reports input/debt completion, not semantic edit acceptance.
See docs/handoff/2026-10-03-turbo-testing-native-process.md.
"""
from dataclasses import dataclass
import errno
import json
import math
import os
import selectors
import shutil
import signal
import struct
import subprocess
import tempfile
import time
from types import MappingProxyType, SimpleNamespace

import capture_owner

MAX_ACTIONS = 64
MAX_DOCUMENT = MAX_PAYLOAD = 4096
MAX_INPUT = 65536
MAX_STDOUT = 2 * 1024 * 1024
MAX_STDERR = 65536
SOURCE_VERSION = "0.4.0"
NUMBER_DEBT = {"unwritten_input", "retained_output", "maintenance_delay_ms",
               "wakeup_deadline_ms"}
FLAG_DEBT = {"pipe_readable", "input_queued", "maintenance", "physical_output",
             "redraw", "paste_active", "paste_draining", "proposal",
             "paste_receipt", "retry", "search_request", "search_ack",
             "barrier", "capture", "wakeup"}


def number(value, maximum=(1 << 64) - 1, minimum=0):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError("integer outside protocol bounds")
    return value


def flag(value):
    if type(value) is not bool:
        raise ValueError("boolean required")
    return value


def hex_bytes(value, maximum):
    if type(value) is not str or len(value) > maximum * 2 or len(value) % 2:
        raise ValueError("hex span bound")
    data = bytes.fromhex(value)
    if data.hex() != value:
        raise ValueError("canonical hex required")
    return data


@dataclass(frozen=True)
class Action:
    kind: int
    payload: bytes = b""
    frames: int = 32
    columns: int = 0
    rows: int = 0


def encode_case(initial, actions, *, profile=0, read_only=False):
    if type(initial) is not bytes or len(initial) > MAX_DOCUMENT:
        raise ValueError("initial bytes outside budget")
    if any(byte != 10 and not 32 <= byte <= 126 for byte in initial):
        raise ValueError("initial source outside ASCII/LF")
    if type(actions) not in (list, tuple) or len(actions) > MAX_ACTIONS:
        raise ValueError("bounded action sequence required")
    number(profile, 1)
    flag(read_only)
    result = bytearray(struct.pack("<4sIIII", b"TUNP", 1,
                                   profile | (2 if read_only else 0),
                                   len(actions), len(initial)))
    result.extend(initial)
    total = 0
    for action in actions:
        if type(action) is not Action or type(action.payload) is not bytes:
            raise ValueError("owned action/span required")
        number(action.kind, 3)
        number(action.frames, 32, 1)
        number(action.columns, 400)
        number(action.rows, 200)
        if action.kind == 2:
            number(action.columns, 400, 12)
            number(action.rows, 200, 8)
        elif action.columns or action.rows:
            raise ValueError("geometry only in resize")
        if len(action.payload) > MAX_PAYLOAD or (action.kind != 0 and action.payload):
            raise ValueError("action payload")
        total += len(action.payload)
        if total > MAX_INPUT:
            raise ValueError("total input budget")
        result.extend(struct.pack("<IIIII", action.kind, len(action.payload),
                                  action.frames, action.columns, action.rows))
        result.extend(action.payload)
    return bytes(result)


@dataclass(frozen=True)
class Observation:
    step: int
    status: int
    primary: bytes
    document_id: int
    generation: int
    revision: int
    state_id: int
    history_bytes: int
    dirty: bool
    can_undo: bool
    can_redo: bool
    views: tuple
    cursor: int | None
    anchor: int | None
    clipboard: bytes
    debt: object
    capture: int
    menu_available: bool
    intended_available: bool
    frontend_refusal_available: bool
    run_supported: bool
    accepted_actions: int
    accepted_input: int
    frames: int
    fields: object


def observation(record, step):
    keys = {"type", "version", "source_version", "step", "status", "primary",
            "document_count", "views", "active_view", "active_window", "focus",
            "columns", "rows", "capture", "barrier", "modal", "help", "done",
            "failed", "run_supported", "menu_available", "intended_available",
            "frontend_refusal_available", "clipboard_hex", "accepted_actions",
            "accepted_input", "frames", "debt", "status_hex", "refusal_hex"}
    if type(record) is not dict or set(record) != keys:
        raise ValueError("observation fields")
    if record["type"] != "observation" or number(record["version"], 1) != 1:
        raise ValueError("observation type/version")
    if record["source_version"] != SOURCE_VERSION or number(record["step"], MAX_ACTIONS) != step:
        raise ValueError("source version/order")
    status = number(record["status"], 6)
    primary = record["primary"]
    primary_keys = {"hex", "id", "generation", "revision", "state_id",
                    "history_bytes", "dirty", "can_undo", "can_redo"}
    if type(primary) is not dict or set(primary) != primary_keys:
        raise ValueError("primary fields")
    text = hex_bytes(primary["hex"], MAX_DOCUMENT)
    document_id = number(primary["id"], minimum=1)
    generation = number(primary["generation"], minimum=1)
    for key in ("revision", "state_id", "history_bytes"):
        number(primary[key])
    for key in ("dirty", "can_undo", "can_redo"):
        flag(primary[key])
    number(record["document_count"], 9, 1)
    if type(record["views"]) is not list or len(record["views"]) > 17:
        raise ValueError("views bound")
    views, identities = [], set()
    view_keys = {"id", "generation", "document_id", "document_generation",
                 "revision", "cursor", "anchor", "scroll_x", "scroll_y", "overwrite"}
    for view in record["views"]:
        if type(view) is not dict or set(view) != view_keys:
            raise ValueError("view fields")
        for key in view_keys - {"overwrite"}:
            number(view[key], minimum=1 if key in
                   {"id", "generation", "document_id", "document_generation"} else 0)
        flag(view["overwrite"])
        identity = view["id"], view["generation"]
        if identity in identities:
            raise ValueError("duplicate view identity")
        identities.add(identity)
        if (view["document_id"], view["document_generation"]) == (document_id, generation):
            number(view["cursor"], len(text))
            number(view["anchor"], len(text))
            if view["revision"] != primary["revision"]:
                raise ValueError("view revision mismatch")
        views.append(MappingProxyType(dict(view)))
    active = record["active_view"]
    cursor = anchor = None
    if active is not None:
        if type(active) is not dict or set(active) != {"id", "generation"}:
            raise ValueError("active view identity")
        identity = number(active["id"], minimum=1), number(active["generation"], minimum=1)
        selected = [view for view in views if (view["id"], view["generation"]) == identity]
        if len(selected) != 1:
            raise ValueError("active view absent")
        if (selected[0]["document_id"], selected[0]["document_generation"]) == (document_id, generation):
            cursor, anchor = selected[0]["cursor"], selected[0]["anchor"]
    for key in ("active_window", "focus", "capture", "barrier"):
        number(record[key])
    number(record["columns"], 400, 12)
    number(record["rows"], 200, 8)
    for key in ("modal", "help", "done", "failed", "run_supported", "menu_available",
                "intended_available", "frontend_refusal_available"):
        flag(record[key])
    if any(record[key] for key in ("run_supported", "menu_available", "intended_available",
                                   "frontend_refusal_available")):
        raise ValueError("unsupported capability claim")
    number(record["accepted_actions"], step)
    number(record["accepted_input"], MAX_INPUT)
    number(record["frames"], 2049)
    debt = record["debt"]
    if type(debt) is not dict or set(debt) != NUMBER_DEBT | FLAG_DEBT:
        raise ValueError("debt fields")
    for key in NUMBER_DEBT:
        number(debt[key])
    for key in FLAG_DEBT:
        flag(debt[key])
    status_text = hex_bytes(record["status_hex"], 256)
    refusal_text = hex_bytes(record["refusal_hex"], 256)
    fields = {key: record[key] for key in ("active_window", "focus", "columns", "rows",
                                         "barrier", "modal", "help", "done", "failed")}
    fields.update(status_text=status_text, refusal_text=refusal_text)
    return Observation(step, status, text, document_id, generation, primary["revision"],
                       primary["state_id"], primary["history_bytes"], primary["dirty"],
                       primary["can_undo"], primary["can_redo"], tuple(views), cursor, anchor,
                       hex_bytes(record["clipboard_hex"], MAX_DOCUMENT), MappingProxyType(dict(debt)),
                       record["capture"], record["menu_available"], record["intended_available"],
                       record["frontend_refusal_available"], record["run_supported"],
                       record["accepted_actions"], record["accepted_input"], record["frames"],
                       MappingProxyType(fields))


def validate_response(records, action_count):
    number(action_count, MAX_ACTIONS)
    if type(records) is not list or len(records) != action_count + 2:
        raise ValueError("observation/cleanup count")
    observations = tuple(observation(record, step) for step, record in enumerate(records[:-1]))
    cleanup = records[-1]
    keys = {"type", "version", "allocator_blocks", "allocator_bytes", "open_fds",
            "app_clean", "fixture_removed", "ok"}
    if type(cleanup) is not dict or set(cleanup) != keys or cleanup["type"] != "cleanup":
        raise ValueError("cleanup record")
    if number(cleanup["version"], 1) != 1:
        raise ValueError("cleanup version")
    for key in ("allocator_blocks", "allocator_bytes", "open_fds"):
        if number(cleanup[key]) != 0:
            raise ValueError("cleanup debt")
    for key in ("app_clean", "fixture_removed", "ok"):
        if not flag(cleanup[key]):
            raise ValueError("cleanup failed")
    previous = (0, 0, 0)
    for item in observations:
        counters = item.accepted_actions, item.accepted_input, item.frames
        if any(new < old for old, new in zip(previous, counters)):
            raise ValueError("counter reversal")
        if item.step:
            if item.accepted_actions - previous[0] > 1 or item.frames - previous[2] > 32:
                raise ValueError("per-record action/frame accounting")
            if item.status == 0:
                if item.accepted_actions != previous[0] + 1:
                    raise ValueError("completed action not accepted")
                if (any(item.debt[key] for key in FLAG_DEBT) or
                        item.debt["unwritten_input"] or item.debt["retained_output"]):
                    raise ValueError("completed action retains debt")
        previous = counters
    return observations


@dataclass(frozen=True)
class Result:
    observations: tuple
    cleanup_ok: bool
    stdout: bytes
    stderr: bytes
    returncode: int
    fixture_directory: str
    initial_group_signal: str


class BridgeFailure(RuntimeError):
    def __init__(self, kind, stdout, stderr, returncode, fixture_directory,
                 initial_group_signal="not_attempted"):
        super().__init__(f"native process {kind}; exit={returncode}")
        self.kind, self.stdout, self.stderr = kind, stdout, stderr
        self.returncode, self.fixture_directory = returncode, fixture_directory
        self.initial_group_signal = initial_group_signal


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate JSON key")
        result[key] = value
    return result


def pump(command, request, directory, timeout):
    environment = os.environ.copy()
    environment.pop("TIMUI_TRACE", None)
    result = capture_owner.capture(
        [*command, directory], stdin=request, cwd=None, env=environment,
        timeout=timeout, stdout_cap=MAX_STDOUT, stderr_cap=MAX_STDERR,
        cleanup=capture_owner.CleanupPolicy(attempts=2, seconds=2, total=False),
        dependencies=SimpleNamespace(subprocess=subprocess, os=os, selectors=selectors,
                                     time=time, cleanup_time=capture_owner.time))
    return result.legacy_tuple()


def run_case(helper, initial, actions, *, profile=0, read_only=False, timeout=5):
    request = encode_case(initial, actions, profile=profile, read_only=read_only)
    if type(timeout) not in (int, float) or not math.isfinite(timeout) or not 0 < timeout <= 30:
        raise ValueError("wall limit must be positive and at most 30 seconds")
    if type(helper) not in (str, list, tuple):
        raise ValueError("bounded helper command required")
    command = (helper,) if type(helper) is str else tuple(helper)
    if (not 1 <= len(command) <= 8 or
            any(type(item) is not str or not item or len(item) > 4096 for item in command) or
            not os.path.isabs(command[0])):
        raise ValueError("explicit absolute helper executable required")
    for item in command:
        if "\0" in item:
            raise ValueError("NUL in helper command")
        os.fsencode(item)
    stdout = stderr = b""
    returncode, group_outcome, remove_directory = None, "not_attempted", False
    try:
        directory = tempfile.mkdtemp(prefix="timui-native-process-")
    except OSError as error:
        raise BridgeFailure("directory", b"", str(error).encode(), None, "") from error
    primary = None
    try:
        try:
            stdout, stderr, returncode, failed, group_outcome = pump(command, request, directory, timeout)
        except OSError as error:
            # Popen did not create a child. There is no outstanding reap.
            remove_directory = True
            raise BridgeFailure("launch", b"", str(error).encode(), None, directory) from error
        remove_directory = returncode is not None
        if returncode is None:
            raise BridgeFailure("reap", stdout, stderr, None, directory, group_outcome)
        if failed or returncode:
            raise BridgeFailure(failed or "process", stdout, stderr, returncode, directory, group_outcome)
        try:
            records = [json.loads(line, object_pairs_hook=unique_object)
                       for line in stdout.decode("utf-8").splitlines()]
            observations = validate_response(records, len(actions))
            if os.listdir(directory):
                raise ValueError("fixture remains after reported cleanup")
            previous_input = previous_actions = previous_frames = 0
            for step, item in enumerate(observations):
                expected = 0
                if step:
                    action = actions[step - 1]
                    if item.frames - previous_frames > action.frames:
                        raise ValueError("frames exceed submitted action allowance")
                    if item.accepted_actions == previous_actions + 1:
                        expected = len(action.payload) if action.kind == 0 else 0
                if item.accepted_input - previous_input != expected:
                    raise ValueError("accepted input does not match known action")
                previous_input, previous_actions = item.accepted_input, item.accepted_actions
                previous_frames = item.frames
        except (ValueError, UnicodeError, RecursionError, TypeError) as error:
            raise BridgeFailure("observation", stdout, stderr, returncode, directory, group_outcome) from error
        result = Result(observations, True, stdout, stderr, returncode, directory, group_outcome)
    except BridgeFailure as error:
        primary = error
        raise
    finally:
        # Unknown reap keeps this exact owned subtree for explicit owner
        # follow-up. Never delete it while the child may still use its files.
        if remove_directory:
            try:
                shutil.rmtree(directory)
            except OSError as error:
                if primary is not None:
                    primary.fixture_cleanup_error = error
                else:
                    raise BridgeFailure("fixture_cleanup", stdout, stderr, returncode,
                                        directory, group_outcome) from error
    return result
