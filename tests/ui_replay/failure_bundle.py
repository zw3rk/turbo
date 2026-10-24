# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Two-stage failure-bundle writer and provenance checks (lane A, A02/A03).

Stage 1 persists observed streams, copied state, fixture bytes and the unmet
predicate before any recovery or cleanup runs. Stage 2 appends exit status,
terminal restoration and cleanup evidence afterwards. Completion fields are
never fabricated: a still-running child yields no exit status.
"""
import json
import os
from pathlib import Path

BUNDLE_SCHEMA_VERSION = 1

MANIFEST_NAME = "manifest.json"
TRACE_NAME = "trace.json"
STATE_NAME = "observed_state.json"
STREAMS_DIR = "streams"
FIXTURES_DIR = "fixtures"

_OUTCOME_KEYS = frozenset(["child_state", "exit_status", "cleanup", "termios"])


class BundleError(Exception):
    """Bundle evidence is missing or a bundle write failed visibly."""


def _check_basename(name):
    if not isinstance(name, str) or not name or "/" in name \
            or "\\" in name or name in (".", "..") or "\x00" in name:
        raise BundleError("fixture name cannot escape its directory: %r"
                          % (name,))


def _dump_json(obj, what):
    try:
        return json.dumps(obj, indent=2, sort_keys=True) + "\n"
    except (TypeError, ValueError, RecursionError) as failure:
        raise BundleError("%s is not JSON serializable: %s" % (what, failure))


def _atomic_write_text(path, text):
    path = Path(path)
    tmp_path = path.parent / (path.name + ".tmp")
    try:
        tmp_path.write_text(text)
        os.replace(tmp_path, path)
    except OSError as failure:
        try:
            tmp_path.unlink()
        except OSError:
            pass
        raise BundleError("bundle write failed: %s" % failure)


class BundleWriter:
    """Write one failure bundle in two stages. No recovery hook exists here:
    recovery belongs to later lane stages and must never run before stage 1
    is on disk. One-shot policy: one observe() per writer, and never into a
    root that already holds a bundle manifest."""

    def __init__(self, root, trace, provenance):
        self._root = Path(root)
        self._trace = trace
        self._provenance = provenance
        self._observed = False

    def observe(self, failure_identity, last_accepted_step, unmet_predicate,
                state, stdout, stderr, fixtures):
        """Persist stage-1 observed evidence. Returns the bundle root."""
        if self._observed:
            raise BundleError("observe() may run only once per writer")
        if (self._root / MANIFEST_NAME).exists():
            raise BundleError("bundle root already holds %s: refusing to "
                              "overwrite an existing bundle" % MANIFEST_NAME)
        self._check_identity(failure_identity)
        if last_accepted_step is not None and \
                (type(last_accepted_step) is not int
                 or last_accepted_step < 0):
            raise BundleError("last_accepted_step must be null or a "
                              "non-negative int")
        if not isinstance(unmet_predicate, str) or not unmet_predicate:
            raise BundleError("unmet_predicate must be a non-empty string")
        if not isinstance(state, dict):
            raise BundleError("observed state must be an object")
        for label, stream in (("stdout", stdout), ("stderr", stderr)):
            if not isinstance(stream, bytes):
                raise BundleError("observed %s must be bytes" % label)
        if not isinstance(fixtures, dict):
            raise BundleError("observed fixtures must be a name->bytes map")
        for name, data in fixtures.items():
            if not isinstance(data, bytes):
                raise BundleError("fixture %r must be bytes" % (name,))
            _check_basename(name)
        declared = []
        trace_fixtures = self._trace.get("fixtures") \
            if isinstance(self._trace, dict) else None
        if isinstance(trace_fixtures, list):
            for record in trace_fixtures:
                if isinstance(record, dict) \
                        and isinstance(record.get("name"), str):
                    declared.append(record["name"])
        missing = sorted(name for name in declared if name not in fixtures)
        if missing:
            raise BundleError("missing declared fixtures: %s"
                              % ", ".join(missing))
        manifest = {
            "bundle_schema_version": BUNDLE_SCHEMA_VERSION,
            "stage": "observed",
            "failure_identity": failure_identity,
            "last_accepted_step": last_accepted_step,
            "unmet_predicate": unmet_predicate,
            "provenance": self._provenance,
            "artifacts": {
                "trace": TRACE_NAME,
                "state": STATE_NAME,
                "stdout": STREAMS_DIR + "/stdout.raw",
                "stderr": STREAMS_DIR + "/stderr.raw",
                "fixtures": sorted(fixtures),
            },
        }
        manifest_text = _dump_json(manifest, "stage-1 manifest")
        state_text = _dump_json(state, "observed state")
        trace_text = _dump_json(self._trace, "trace")
        root = self._root
        try:
            (root / STREAMS_DIR).mkdir(parents=True, exist_ok=True)
            (root / STREAMS_DIR / "stdout.raw").write_bytes(stdout)
            (root / STREAMS_DIR / "stderr.raw").write_bytes(stderr)
            fixture_dir = root / FIXTURES_DIR
            fixture_dir.mkdir(parents=True, exist_ok=True)
            for name in sorted(fixtures):
                (fixture_dir / name).write_bytes(fixtures[name])
            (root / STATE_NAME).write_text(state_text)
            (root / TRACE_NAME).write_text(trace_text)
            _atomic_write_text(root / MANIFEST_NAME, manifest_text)
        except OSError as failure:
            raise BundleError("bundle write failed: %s" % failure)
        self._observed = True
        return str(root)

    def finalize(self, outcome):
        """Append stage-2 exit/cleanup evidence. Returns the bundle root."""
        if not self._observed:
            raise BundleError("finalize requires observe() stage-1 evidence "
                              "first")
        if not isinstance(outcome, dict):
            raise BundleError("finalize outcome must be an object")
        for key in outcome:
            if key not in _OUTCOME_KEYS:
                raise BundleError("unknown outcome key: %r" % (key,))
        child_state = outcome.get("child_state")
        if not isinstance(child_state, str) or not child_state:
            raise BundleError("outcome needs a non-empty child_state")
        if "exit_status" in outcome:
            if child_state == "running":
                raise BundleError("exit_status supplied while child_state "
                                  "is running: refusing to fabricate it")
            if type(outcome["exit_status"]) is not int:
                raise BundleError("exit_status must be an int")
        manifest_path = self._root / MANIFEST_NAME
        try:
            manifest = json.loads(manifest_path.read_text())
        except (OSError, ValueError, RecursionError) as failure:
            raise BundleError("bundle manifest unreadable: %s" % failure)
        if not isinstance(manifest, dict):
            raise BundleError("bundle manifest must be an object")
        manifest["stage"] = "final"
        manifest["stage2"] = {key: outcome[key] for key in sorted(outcome)}
        manifest_text = _dump_json(manifest, "stage-2 manifest")
        _atomic_write_text(manifest_path, manifest_text)
        return str(self._root)

    @staticmethod
    def _check_identity(identity):
        if not isinstance(identity, dict):
            raise BundleError("failure_identity must be an object")
        missing = [key for key in ("predicate", "step", "state")
                   if key not in identity]
        if missing:
            raise BundleError("failure_identity is missing: %s"
                              % ", ".join(sorted(missing)))
        if not isinstance(identity["predicate"], str) \
                or not identity["predicate"]:
            raise BundleError("failure_identity predicate must be non-empty")
        if type(identity["step"]) is not int or identity["step"] < 0:
            raise BundleError("failure_identity step must be a "
                              "non-negative int")
        if not isinstance(identity["state"], str) or not identity["state"]:
            raise BundleError("failure_identity state must be non-empty")


def verify_provenance(bundle_dir, current):
    """Compare bundle pins against current replay pins.

    Returns mismatch descriptions; an empty list means the bundle matches.
    K0 checks presence, trace version and the binary pin; byte-level fixture
    content comparison belongs to the A11 fresh-directory replay step.
    """
    mismatches = []
    root = Path(bundle_dir)
    try:
        manifest = json.loads((root / MANIFEST_NAME).read_text())
        trace = json.loads((root / TRACE_NAME).read_text())
    except (OSError, ValueError, RecursionError) as failure:
        return ["bundle unreadable: %s" % failure]
    if not isinstance(manifest, dict):
        return ["bundle manifest must be an object"]
    if not isinstance(trace, dict):
        return ["bundle trace must be an object"]
    if manifest.get("bundle_schema_version") != BUNDLE_SCHEMA_VERSION:
        mismatches.append("bundle schema version %r is not %d"
                          % (manifest.get("bundle_schema_version"),
                             BUNDLE_SCHEMA_VERSION))
    expected_version = current.get("trace_version")
    if expected_version is not None \
            and trace.get("version") != expected_version:
        mismatches.append("incompatible trace version: bundle %r, current %r"
                          % (trace.get("version"), expected_version))
    provenance = manifest.get("provenance")
    if not isinstance(provenance, dict):
        mismatches.append("malformed provenance: must be an object")
        provenance = {}
    expected_binary = current.get("binary_sha256")
    recorded_binary = provenance.get("binary_sha256")
    if expected_binary is not None and recorded_binary != expected_binary:
        mismatches.append("binary mismatch: bundle %.12s, current %.12s"
                          % (recorded_binary, expected_binary))
    for required in (STATE_NAME, STREAMS_DIR + "/stdout.raw",
                     STREAMS_DIR + "/stderr.raw"):
        if not (root / required).is_file():
            mismatches.append("missing required artifact: %s" % required)
    state_path = root / STATE_NAME
    if state_path.is_file():
        try:
            state = json.loads(state_path.read_text())
        except (OSError, ValueError, RecursionError) as failure:
            mismatches.append("observed_state.json unreadable: %s" % failure)
        else:
            if not isinstance(state, dict):
                mismatches.append("observed_state.json must be an object")
    names = set(current.get("fixtures", {}))
    declared = trace.get("fixtures")
    if isinstance(declared, list):
        for record in declared:
            if isinstance(record, dict) and isinstance(record.get("name"),
                                                       str):
                names.add(record["name"])
    for name in sorted(names):
        if not (root / FIXTURES_DIR / name).is_file():
            mismatches.append("missing fixture file: %s" % name)
    return mismatches
