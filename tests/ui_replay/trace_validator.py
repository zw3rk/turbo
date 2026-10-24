# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Trace v1 validation (lane A, task A01).

Version-gated: unknown versions, actions and record keys are rejected, never
skipped. PTY traces carry diagnostic wall-clock stamps only; controlled
logical time belongs to the E/C harnesses. Driver write chunks are recorded
as sent; absent parser-read observations are never auto-filled from them.
"""
import json

TRACE_VERSION = 1
MAX_ACTIONS = 4096
MAX_PAYLOAD_BYTES = 1 << 20
MAX_FIXTURE_BYTES = 4 << 20
MAX_DIMENSION = 512
MAX_CHUNKS = 65536
MAX_DECODED_BYTES = 8 << 20
MAX_TRACE_FILE_BYTES = 16 << 20

OPS = frozenset([
    "key", "text", "paste", "mouse_press", "mouse_move", "mouse_release",
    "wheel", "resize", "expect",
])
PROFILES = frozenset(["borland", "emacs"])

_TOP_KEYS = frozenset([
    "version", "profile", "clock_domain", "dimensions", "fixtures",
    "driver_chunks", "observed_reads", "actions",
])
_BYTE_OP_KEYS = frozenset(["op", "t_ms", "hex", "byte_len", "name"])


class TraceError(ValueError):
    """A trace record is malformed, truncated, oversized or mis-versioned."""


def _is_int(value):
    return type(value) is int


def _reject_unknown(mapping, allowed, what):
    for key in mapping:
        if key not in allowed:
            raise TraceError("unknown %s key: %r" % (what, key))


def _decode_chunk(record, what, cap, extra_keys=frozenset(), account=None):
    if not isinstance(record, dict):
        raise TraceError("%s must be an object" % what)
    _reject_unknown(record, frozenset(["hex", "byte_len"]) | extra_keys, what)
    try:
        declared = record["byte_len"]
        encoded = record["hex"]
    except KeyError as missing:
        raise TraceError("%s is missing %s" % (what, missing))
    if not _is_int(declared) or declared < 0:
        raise TraceError("%s has invalid byte_len: %r" % (what, declared))
    if declared > cap:
        raise TraceError("%s declares %d bytes, above cap %d"
                          % (what, declared, cap))
    if not isinstance(encoded, str):
        raise TraceError("%s hex must be a string" % what)
    if len(encoded) > cap * 2:
        raise TraceError("%s hex length %d exceeds encoded cap %d"
                         % (what, len(encoded), cap * 2))
    try:
        data = bytes.fromhex(encoded)
    except ValueError:
        raise TraceError("%s has invalid hex encoding" % what)
    if len(data) != declared:
        raise TraceError("%s declares %d bytes but carries %d"
                          % (what, declared, len(data)))
    if account is not None:
        account(len(data))
    return data


def _check_point(action, op):
    for axis in ("x", "y"):
        value = action.get(axis)
        if not _is_int(value) or value < 0:
            raise TraceError("%s needs non-negative int %s, got %r"
                             % (op, axis, value))
    return action["x"], action["y"]


def _validate_action(action, account):
    if not isinstance(action, dict):
        raise TraceError("each action must be an object")
    op = action.get("op")
    if not isinstance(op, str) or op not in OPS:
        raise TraceError("unknown action op: %r" % (op,))
    stamp = action.get("t_ms")
    if stamp is not None and (not _is_int(stamp) or stamp < 0):
        raise TraceError("action t_ms must be a non-negative int, got %r"
                         % (stamp,))
    if op in ("key", "text", "paste"):
        _reject_unknown(action, _BYTE_OP_KEYS, "action")
        if op == "key" and "name" in action:
            if "hex" in action or "byte_len" in action:
                raise TraceError("key takes a name or hex/byte_len, not both")
            name = action["name"]
            if not isinstance(name, str) or not name:
                raise TraceError("key name must be a non-empty string")
            return {"op": op, "t_ms": stamp, "name": name}
        data = _decode_chunk(action, "%s payload" % op, MAX_PAYLOAD_BYTES,
                             frozenset(["op", "t_ms"]), account)
        return {"op": op, "t_ms": stamp, "bytes": data}
    if op in ("mouse_press", "mouse_move", "mouse_release"):
        _reject_unknown(action, frozenset(["op", "t_ms", "x", "y", "target"]),
                        "action")
        if "target" in action:
            if "x" in action or "y" in action:
                raise TraceError("%s takes a target or x/y, not both" % op)
            return {"op": op, "t_ms": stamp,
                    "target": _validate_target(action["target"])}
        x, y = _check_point(action, op)
        return {"op": op, "t_ms": stamp, "x": x, "y": y}
    if op == "wheel":
        _reject_unknown(action, frozenset(["op", "t_ms", "x", "y", "delta"]),
                        "action")
        x, y = _check_point(action, op)
        delta = action.get("delta")
        if not _is_int(delta):
            raise TraceError("wheel needs int delta, got %r" % (delta,))
        return {"op": op, "t_ms": stamp, "x": x, "y": y, "delta": delta}
    if op == "resize":
        _reject_unknown(action, frozenset(["op", "t_ms", "cols", "rows"]),
                        "action")
        dims = _validate_dimensions(action, "resize action")
        return {"op": op, "t_ms": stamp, "cols": dims[0], "rows": dims[1]}
    _reject_unknown(action, frozenset(["op", "t_ms", "name"]), "action")
    name = action.get("name")
    if not isinstance(name, str) or not name:
        raise TraceError("expect needs a non-empty name")
    return {"op": op, "t_ms": stamp, "name": name}


def _validate_target(target):
    if not isinstance(target, dict):
        raise TraceError("target must be an object")
    _reject_unknown(target, frozenset(["control", "which", "text"]), "target")
    control = target.get("control")
    if not isinstance(control, str) or not control:
        raise TraceError("target needs a non-empty control")
    which = target.get("which")
    if which is not None and (not isinstance(which, str)
                              or which not in ("first", "last")):
        raise TraceError("target which must be first or last")
    text = target.get("text")
    if text is not None and (not isinstance(text, str) or not text):
        raise TraceError("target text must be a non-empty string")
    out = {"control": control}
    if which is not None:
        out["which"] = which
    if text is not None:
        out["text"] = text
    return out


def _validate_dimensions(mapping, what):
    try:
        cols = mapping["cols"]
        rows = mapping["rows"]
    except KeyError as missing:
        raise TraceError("%s is missing %s" % (what, missing))
    for label, value in (("cols", cols), ("rows", rows)):
        if not _is_int(value) or value < 1 or value > MAX_DIMENSION:
            raise TraceError("%s has invalid %s: %r" % (what, label, value))
    return cols, rows


def _validate_fixture(record, account):
    if not isinstance(record, dict):
        raise TraceError("each fixture must be an object")
    _reject_unknown(record, frozenset(["name", "hex", "byte_len"]), "fixture")
    name = record.get("name")
    if not isinstance(name, str) or not name or "/" in name \
            or "\\" in name or name in (".", "..") or "\x00" in name:
        raise TraceError("fixture name cannot escape its directory: %r"
                         % (name,))
    data = _decode_chunk(record, "fixture %r" % name, MAX_FIXTURE_BYTES,
                        frozenset(["name"]), account)
    return name, data


def validate_trace(obj):
    """Validate a trace v1 object; return the normalized trace."""
    if not isinstance(obj, dict):
        raise TraceError("trace must be a JSON object")
    _reject_unknown(obj, _TOP_KEYS, "trace")
    version = obj.get("version")
    if type(version) is not int or version != TRACE_VERSION:
        raise TraceError("unsupported trace version %r (expected %d)"
                         % (version, TRACE_VERSION))
    profile = obj.get("profile")
    if not isinstance(profile, str) or profile not in PROFILES:
        raise TraceError("unknown keyboard profile: %r" % (profile,))
    domain = obj.get("clock_domain")
    if domain == "controlled":
        raise TraceError("clock_domain 'controlled' is only valid for the "
                         "explicit-clock parser/native harnesses (lanes E/C)")
    if domain != "pty":
        raise TraceError("PTY traces need clock_domain 'pty', got %r"
                         % (domain,))
    dimensions = obj.get("dimensions")
    if not isinstance(dimensions, dict):
        raise TraceError("trace needs a dimensions object")
    _reject_unknown(dimensions, frozenset(["cols", "rows"]), "dimensions")
    cols, rows = _validate_dimensions(dimensions, "dimensions")
    fixtures = obj.get("fixtures")
    if not isinstance(fixtures, list):
        raise TraceError("trace needs a fixtures list")
    decoded_total = [0]

    def _account(count):
        decoded_total[0] += count
        if decoded_total[0] > MAX_DECODED_BYTES:
            raise TraceError("trace decodes to %d bytes, above cumulative "
                             "cap %d" % (decoded_total[0], MAX_DECODED_BYTES))

    decoded_fixtures = {}
    fixture_total = 0
    for record in fixtures:
        name, data = _validate_fixture(record, _account)
        if name in decoded_fixtures:
            raise TraceError("duplicate fixture name: %r" % (name,))
        decoded_fixtures[name] = data
        fixture_total += len(data)
    if fixture_total > MAX_FIXTURE_BYTES:
        raise TraceError("fixtures total %d bytes, above cap %d"
                         % (fixture_total, MAX_FIXTURE_BYTES))
    driver_chunks = obj.get("driver_chunks")
    if not isinstance(driver_chunks, list):
        raise TraceError("trace needs a driver_chunks list")
    if len(driver_chunks) > MAX_CHUNKS:
        raise TraceError("driver_chunks has %d records, above cap %d"
                         % (len(driver_chunks), MAX_CHUNKS))
    decoded_chunks = [_decode_chunk(record, "driver chunk %d" % index,
                                    MAX_PAYLOAD_BYTES,
                                    frozenset(), _account)
                      for index, record in enumerate(driver_chunks)]
    observed = obj.get("observed_reads")
    if observed is None:
        decoded_reads = None
    else:
        if not isinstance(observed, list):
            raise TraceError("observed_reads must be a list")
        if len(observed) > MAX_CHUNKS:
            raise TraceError("observed_reads has %d records, above cap %d"
                             % (len(observed), MAX_CHUNKS))
        decoded_reads = [_decode_chunk(record, "observed read %d" % index,
                                       MAX_PAYLOAD_BYTES,
                                       frozenset(), _account)
                         for index, record in enumerate(observed)]
    actions = obj.get("actions")
    if not isinstance(actions, list) or not actions:
        raise TraceError("trace needs at least one action")
    if len(actions) > MAX_ACTIONS:
        raise TraceError("trace has %d actions, above cap %d"
                         % (len(actions), MAX_ACTIONS))
    normalized = [_validate_action(action, _account) for action in actions]
    last_stamp = None
    for action in normalized:
        stamp = action["t_ms"]
        if stamp is None:
            continue
        if last_stamp is not None and stamp < last_stamp:
            raise TraceError("action t_ms must be non-decreasing")
        last_stamp = stamp
    return {
        "version": TRACE_VERSION,
        "profile": profile,
        "clock_domain": domain,
        "dimensions": {"cols": cols, "rows": rows},
        "fixtures": decoded_fixtures,
        "driver_chunks": decoded_chunks,
        "observed_reads": decoded_reads,
        "actions": normalized,
    }


def load_trace_file(path):
    """Read, parse and validate a trace file."""
    try:
        with open(path, "rb") as handle:
            raw = handle.read(MAX_TRACE_FILE_BYTES + 1)
    except OSError as failure:
        raise TraceError("cannot read trace file %r: %s" % (path, failure))
    if len(raw) > MAX_TRACE_FILE_BYTES:
        raise TraceError("trace file exceeds %d bytes" % MAX_TRACE_FILE_BYTES)
    try:
        obj = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, ValueError, RecursionError) as failure:
        raise TraceError("truncated or invalid trace JSON: %s" % failure)
    return validate_trace(obj)
