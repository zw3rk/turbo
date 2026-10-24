# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Retained evidence for the first bounded D03 model/app slice.

The accepted bridge owns native processes and fixtures. This caller retains
its Result before comparison and stores copied evidence outside that fixture.
Capture is after bridge cleanup, not proof of complete descendant cleanup.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
import hashlib
from importlib.metadata import PackageNotFoundError, version
import json
import os
from pathlib import Path
import platform
import tempfile
import time
from types import MappingProxyType

from actions import MAX_JSON_BYTES, SOURCE_PIN, export_case, load_case
from app_compare import compare_case, compile_case
import bridge
from generated_ascii import (BUDGET, MAX_INITIAL, MAX_PACKET, MAX_WIRE_INPUT,
                             compile_generated_case)
from model_ascii import ModelRefusal


CAPS = MappingProxyType({
    "examples_per_profile": 16, "actions": BUDGET.max_actions,
    "initial_bytes": MAX_INITIAL, "result_bytes": BUDGET.max_document_bytes,
    "insert_bytes": BUDGET.max_payload_bytes, "inserted_bytes": BUDGET.max_input_bytes,
    "navigation_count": BUDGET.max_navigation, "packet_bytes": MAX_PACKET,
    "wire_input_bytes": MAX_WIRE_INPUT, "frames_per_action": 32,
    "max_launches": 64, "process_timeout_s": 5, "campaign_timeout_s": 300})


class CampaignFailure(AssertionError):
    """Visible primary/evidence failure with the exact returned Result, if any."""

    def __init__(self, result, failure, evidence_error, directory):
        self.result, self.failure = result, failure
        self.evidence_error, self.evidence_directory = evidence_error, str(directory)
        message = f"{failure}; evidence={directory}"
        if evidence_error is not None and evidence_error is not failure:
            message += f"; evidence write failed: {evidence_error}"
        super().__init__(message)


def _helper_identity(helper):
    path = Path(helper).resolve()
    data = path.read_bytes()
    return {"path": str(path), "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest()}


def _hypothesis_version():
    # Distribution metadata does not import the package. Concrete replay also
    # works when Hypothesis is absent; it never calls the strategy factory.
    try:
        return version("hypothesis")
    except PackageNotFoundError:
        return "unavailable"


def _write_evidence(directory, case, request, identity, seed, read_only, result, failure):
    captured = result if result is not None else failure
    stdout, stderr = getattr(captured, "stdout", b""), getattr(captured, "stderr", b"")
    problem = None
    if failure is not None:
        problem = {"type": type(failure).__name__, "message": str(failure),
                   "step": getattr(failure, "step", None),
                   "field": getattr(failure, "field", None)}
        if isinstance(failure, bridge.BridgeFailure):
            problem["kind"] = failure.kind
        cleanup_error = getattr(failure, "fixture_cleanup_error", None)
        if isinstance(cleanup_error, OSError):
            problem["fixture_cleanup_error"] = {
                "type": type(cleanup_error).__name__, "message": str(cleanup_error)}
    returned = None
    if result is not None:
        returned = {"returncode": result.returncode, "cleanup_ok": result.cleanup_ok,
                    "fixture_directory": result.fixture_directory,
                    "initial_group_signal": result.initial_group_signal}
    elif isinstance(failure, bridge.BridgeFailure):
        # Preserve the failed bridge's report without inventing a cleanup
        # verdict or a successful Result that the bridge did not return.
        returned = {"returncode": failure.returncode, "cleanup_ok": None,
                    "fixture_directory": failure.fixture_directory,
                    "initial_group_signal": failure.initial_group_signal}
    metadata = {"format": "timui-generated-app-evidence-v1", "seed": seed,
                "profile": case.profile, "read_only": read_only,
                "source_version": bridge.SOURCE_VERSION,
                "python_version": platform.python_version(),
                "hypothesis_version": _hypothesis_version(),
                "binding_source_pin": SOURCE_PIN, "caps": dict(CAPS),
                "helper": identity, "result": returned, "failure": problem}
    (directory / "case.json").write_text(export_case(case), encoding="utf-8")
    (directory / "request.bin").write_bytes(request)
    (directory / "stdout.bin").write_bytes(stdout)
    (directory / "stderr.bin").write_bytes(stderr)
    # Write the manifest last; a partial bundle cannot appear complete.
    (directory / "metadata.json").write_text(
        json.dumps(metadata, sort_keys=True, separators=(",", ":")) + "\n", encoding="utf-8")


class Campaign:
    """One caller-owned launch/time budget, shared by every profile and rerun."""

    def __init__(self, helper, evidence_root, seed=20261004):
        if (type(helper) is not str or not helper or len(helper) > 4096 or
                "\0" in helper or not os.path.isabs(helper)):
            raise ModelRefusal("explicit absolute helper executable required")
        if type(seed) is not int or seed < 0:
            raise ModelRefusal("nonnegative integer campaign seed required")
        self.helper, self.evidence_root, self.seed = helper, Path(evidence_root), seed
        self._launches = 0
        self._deadline = time.monotonic() + CAPS["campaign_timeout_s"]

    def _remaining(self):
        remaining = self._deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("generated campaign time budget exhausted")
        return remaining

    def run(self, case, read_only=False):
        if self._launches >= CAPS["max_launches"]:
            raise ModelRefusal("generated campaign launch budget exhausted")
        self._remaining()
        if type(read_only) is not bool:
            raise ModelRefusal("readonly boolean required")
        packets = compile_generated_case(case)
        if read_only:
            # Writable revision targets cannot silently become readonly ones.
            # The existing compiler checks those targets against refused edits.
            packets = compile_case(case, read_only=True)
        actions = tuple(bridge.Action(0, packet, frames=CAPS["frames_per_action"])
                        for packet in packets)
        profile = int(case.profile == "emacs")
        request = bridge.encode_case(case.initial.text, actions,
                                     profile=profile, read_only=read_only)
        identity = _helper_identity(self.helper)  # Measure anew before every launch.
        self.evidence_root.mkdir(parents=True, exist_ok=True)
        directory = Path(tempfile.mkdtemp(prefix="case-", dir=self.evidence_root))
        timeout = min(CAPS["process_timeout_s"], self._remaining())
        # Count the attempt before entering the bridge, including failed runs.
        self._launches += 1
        result, failure = None, None
        try:
            result = bridge.run_case(self.helper, case.initial.text, actions,
                                     profile=profile, read_only=read_only, timeout=timeout)
        except Exception as error:
            failure = error
        if result is None and failure is None:
            failure = RuntimeError("native bridge returned no Result")
        if result is not None:
            # Keep Result in this owner before a comparator can raise.
            try:
                compare_case(case, result.observations, read_only=read_only)
                self._remaining()
            except Exception as error:
                failure = error
        evidence_error = None
        try:
            _write_evidence(directory, case, request, identity, self.seed,
                            read_only, result, failure)
        except Exception as error:
            evidence_error = error
        if failure is None and evidence_error is None:
            try:
                self._remaining()
            except TimeoutError as error:
                failure = error
                try:
                    # A late writer cannot leave a successful manifest behind.
                    (directory / "metadata.json").unlink()
                    _write_evidence(directory, case, request, identity, self.seed,
                                    read_only, result, failure)
                except Exception as error:
                    evidence_error = error
        if failure is not None or evidence_error is not None:
            primary = failure if failure is not None else evidence_error
            raise CampaignFailure(result, primary, evidence_error, directory) from primary
        return result


def replay_generated_case(helper, case_file, evidence_root):
    """Load concrete existing JSON and run it without any strategy dependency."""
    with Path(case_file).open("rb") as stream:
        raw = stream.read(MAX_JSON_BYTES + 1)
    case = load_case(raw.decode("utf-8"))
    return Campaign(helper, evidence_root).run(case)
