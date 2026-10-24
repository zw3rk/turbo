#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Trace v1 validator tests (lane A, task A01)."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

from trace_validator import (
    MAX_ACTIONS,
    MAX_DIMENSION,
    MAX_FIXTURE_BYTES,
    MAX_PAYLOAD_BYTES,
    TRACE_VERSION,
    TraceError,
    load_trace_file,
    validate_trace,
)


def chunk(data):
    return {"hex": data.hex(), "byte_len": len(data)}


def valid_trace():
    return {
        "version": 1,
        "profile": "borland",
        "clock_domain": "pty",
        "dimensions": {"cols": 100, "rows": 30},
        "fixtures": [{"name": "main.c", "byte_len": 5, "hex": b"int m".hex()}],
        "driver_chunks": [chunk(b"\x1bOP")],
        "actions": [
            {"op": "key", "t_ms": 0, "byte_len": 3, "hex": b"\x1bOP".hex()},
            {"op": "text", "t_ms": 10, "byte_len": 3, "hex": b"a\x00b".hex()},
            {"op": "resize", "t_ms": 20, "cols": 80, "rows": 25},
            {"op": "expect", "t_ms": 30, "name": "menu-visible"},
        ],
    }


class TraceValidator(unittest.TestCase):
    def test_version_constant_is_one(self):
        self.assertEqual(TRACE_VERSION, 1)

    def test_valid_trace_normalizes(self):
        out = validate_trace(valid_trace())
        self.assertEqual(out["fixtures"], {"main.c": b"int m"})
        self.assertEqual(out["driver_chunks"], [b"\x1bOP"])
        self.assertIsNone(out["observed_reads"])
        self.assertEqual(len(out["actions"]), 4)
        # Explicit lengths carry embedded NUL exactly; no strlen semantics.
        self.assertEqual(out["actions"][1]["bytes"], b"a\x00b")

    def test_emacs_profile_accepted(self):
        trace = valid_trace()
        trace["profile"] = "emacs"
        self.assertEqual(validate_trace(trace)["profile"], "emacs")

    def test_all_ops_validate(self):
        trace = valid_trace()
        trace["actions"] = [
            {"op": "key", "byte_len": 1, "hex": b"q".hex()},
            {"op": "text", "byte_len": 2, "hex": b"hi".hex()},
            {"op": "paste", "byte_len": 2, "hex": b"xy".hex()},
            {"op": "mouse_press", "x": 3, "y": 4},
            {"op": "mouse_move", "x": 5, "y": 6},
            {"op": "mouse_release", "x": 5, "y": 6},
            {"op": "wheel", "x": 1, "y": 1, "delta": -3},
            {"op": "resize", "cols": 80, "rows": 25},
            {"op": "expect", "name": "ready"},
        ]
        self.assertEqual(len(validate_trace(trace)["actions"]), 9)

    def test_expect_only_trace_allows_empty_driver_chunks(self):
        trace = valid_trace()
        trace["driver_chunks"] = []
        trace["actions"] = [{"op": "expect", "name": "ready"}]
        out = validate_trace(trace)
        self.assertEqual(out["driver_chunks"], [])

    def test_observed_reads_preserved_when_given(self):
        trace = valid_trace()
        trace["observed_reads"] = [chunk(b"\x1b"), chunk(b"OP")]
        out = validate_trace(trace)
        self.assertEqual(out["observed_reads"], [b"\x1b", b"OP"])

    def test_absent_reads_never_autofilled_from_driver_chunks(self):
        trace = valid_trace()
        self.assertTrue(trace["driver_chunks"])
        self.assertNotIn("observed_reads", trace)
        # PTY driver writes are not parser-read boundaries: absence stays absent.
        self.assertIsNone(validate_trace(trace)["observed_reads"])

    def test_wrong_version_rejected(self):
        trace = valid_trace()
        trace["version"] = 2
        with self.assertRaises(TraceError) as ctx:
            validate_trace(trace)
        self.assertIn("1", str(ctx.exception))
        self.assertIn("2", str(ctx.exception))

    def test_missing_version_rejected(self):
        trace = valid_trace()
        del trace["version"]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_unknown_op_rejected_not_skipped(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "teleport", "x": 1, "y": 1}]
        with self.assertRaises(TraceError) as ctx:
            validate_trace(trace)
        self.assertIn("teleport", str(ctx.exception))

    def test_missing_required_fields_rejected(self):
        trace = valid_trace()
        del trace["profile"]
        with self.assertRaises(TraceError):
            validate_trace(trace)
        trace = valid_trace()
        trace["actions"] = [{"t_ms": 0}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_bad_dimensions_rejected(self):
        for dims in ({"cols": 0, "rows": 30}, {"cols": 100, "rows": -1},
                     {"cols": MAX_DIMENSION + 1, "rows": 30}):
            with self.subTest(dims=dims):
                trace = valid_trace()
                trace["dimensions"] = dims
                with self.assertRaises(TraceError):
                    validate_trace(trace)

    def test_invalid_byte_encodings_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "byte_len": 1, "hex": "zz"}]
        with self.assertRaises(TraceError):
            validate_trace(trace)
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "byte_len": 1, "hex": "abc"}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_declared_length_mismatch_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "byte_len": 3, "hex": b"ab".hex()}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_action_count_cap_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "expect", "name": "x"}] * (MAX_ACTIONS + 1)
        with self.assertRaises(TraceError) as ctx:
            validate_trace(trace)
        self.assertIn(str(MAX_ACTIONS), str(ctx.exception))

    def test_declared_payload_cap_checked_before_decode(self):
        # Declared length alone must trip the cap; no giant allocation needed.
        trace = valid_trace()
        trace["actions"] = [{"op": "text", "byte_len": MAX_PAYLOAD_BYTES + 1,
                             "hex": b"q".hex()}]
        with self.assertRaises(TraceError) as ctx:
            validate_trace(trace)
        self.assertIn(str(MAX_PAYLOAD_BYTES), str(ctx.exception))

    def test_fixture_total_cap_rejected(self):
        trace = valid_trace()
        big = b"x" * 1024
        count = MAX_FIXTURE_BYTES // 1024 + 1
        trace["fixtures"] = [
            {"name": "f%d.c" % i, "byte_len": len(big), "hex": big.hex()}
            for i in range(count)]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_fixture_names_cannot_escape_directory(self):
        for name in ("../evil.c", "sub/dir.c", ""):
            with self.subTest(name=name):
                trace = valid_trace()
                trace["fixtures"] = [{"name": name, "byte_len": 1,
                                      "hex": b"q".hex()}]
                with self.assertRaises(TraceError):
                    validate_trace(trace)

    def test_timestamp_domain_rejected(self):
        for action in ({"op": "expect", "name": "x", "t_ms": -1},
                       {"op": "expect", "name": "x", "t_ms": "soon"}):
            with self.subTest(action=action):
                trace = valid_trace()
                trace["actions"] = [action]
                with self.assertRaises(TraceError):
                    validate_trace(trace)
        trace = valid_trace()
        trace["actions"] = [{"op": "expect", "name": "a", "t_ms": 50},
                            {"op": "expect", "name": "b", "t_ms": 49}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_controlled_clock_rejected_for_pty_traces(self):
        trace = valid_trace()
        trace["clock_domain"] = "controlled"
        with self.assertRaises(TraceError) as ctx:
            validate_trace(trace)
        self.assertIn("controlled", str(ctx.exception))

    def test_missing_clock_domain_rejected(self):
        trace = valid_trace()
        del trace["clock_domain"]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_truncated_file_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_bytes(b'{"version": 1, "prof')
            with self.assertRaises(TraceError):
                load_trace_file(str(path))

    def test_non_object_json_rejected(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_bytes(b"[1, 2]")
            with self.assertRaises(TraceError):
                load_trace_file(str(path))

    def test_valid_file_loads(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_text(json.dumps(valid_trace()))
            out = load_trace_file(str(path))
            self.assertEqual(out["fixtures"], {"main.c": b"int m"})

    def test_unknown_keys_rejected(self):
        trace = valid_trace()
        trace["future_field"] = 1
        with self.assertRaises(TraceError):
            validate_trace(trace)
        trace = valid_trace()
        trace["actions"] = [{"op": "expect", "name": "x", "mystery": 1}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_empty_actions_rejected(self):
        trace = valid_trace()
        trace["actions"] = []
        with self.assertRaises(TraceError):
            validate_trace(trace)


class TraceValidatorReview(unittest.TestCase):
    """K0 review regressions: strict typing and bounded decoding/loading."""

    def test_bool_and_string_versions_rejected(self):
        for version in (True, "1", 1.5, None):
            with self.subTest(version=version):
                trace = valid_trace()
                trace["version"] = version
                with self.assertRaises(TraceError):
                    validate_trace(trace)

    def test_unhashable_profile_rejected(self):
        trace = valid_trace()
        trace["profile"] = ["borland"]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_unhashable_op_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": {"mouse": 1}}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_encoded_size_capped_before_decode(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "text", "byte_len": 4, "hex": "ab" * 20}]
        with mock.patch("trace_validator.MAX_PAYLOAD_BYTES", 16):
            with self.assertRaises(TraceError) as ctx:
                validate_trace(trace)
        self.assertIn("32", str(ctx.exception))

    def test_cumulative_decode_capped(self):
        trace = valid_trace()
        trace["fixtures"] = []
        trace["driver_chunks"] = []
        trace["actions"] = [
            {"op": "text", "t_ms": 0, "byte_len": 20, "hex": "ab" * 20},
            {"op": "text", "t_ms": 1, "byte_len": 20, "hex": "cd" * 20},
        ]
        with mock.patch("trace_validator.MAX_DECODED_BYTES", 32):
            with self.assertRaises(TraceError) as ctx:
                validate_trace(trace)
        self.assertIn("32", str(ctx.exception))

    def test_chunk_count_capped(self):
        trace = valid_trace()
        trace["driver_chunks"] = [chunk(b"a"), chunk(b"b"), chunk(b"c")]
        with mock.patch("trace_validator.MAX_CHUNKS", 2):
            with self.assertRaises(TraceError) as ctx:
                validate_trace(trace)
        self.assertIn("2", str(ctx.exception))

    def test_trace_file_size_capped(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_text(json.dumps(valid_trace()))
            with mock.patch("trace_validator.MAX_TRACE_FILE_BYTES", 64):
                with self.assertRaises(TraceError) as ctx:
                    load_trace_file(str(path))
        self.assertIn("64", str(ctx.exception))

    def test_dot_and_nul_fixture_names_rejected(self):
        for name in (".", "a\x00b"):
            with self.subTest(name=name):
                trace = valid_trace()
                trace["fixtures"] = [{"name": name, "byte_len": 1,
                                      "hex": b"q".hex()}]
                with self.assertRaises(TraceError):
                    validate_trace(trace)

    def test_missing_file_raises_trace_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            with self.assertRaises(TraceError):
                load_trace_file(str(Path(directory) / "absent.json"))

    def test_key_name_accepted(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "name": "f1"}]
        out = validate_trace(trace)
        self.assertEqual(out["actions"][0]["name"], "f1")
        self.assertNotIn("bytes", out["actions"][0])

    def test_key_name_and_hex_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "name": "f1", "byte_len": 3,
                             "hex": b"\x1bOP".hex()}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_key_missing_both_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key"}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_key_name_shape_checked(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "key", "name": ""}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_mouse_target_accepted(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "mouse_press",
                             "target": {"control": "close",
                                        "which": "last"}}]
        out = validate_trace(trace)
        self.assertEqual(out["actions"][0]["target"]["control"], "close")

    def test_mouse_target_and_coords_rejected(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "mouse_press", "x": 1, "y": 2,
                             "target": {"control": "close",
                                        "which": "last"}}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_mouse_target_shape_checked(self):
        trace = valid_trace()
        trace["actions"] = [{"op": "mouse_press",
                             "target": {"which": "last"}}]
        with self.assertRaises(TraceError):
            validate_trace(trace)

    def test_shallow_nested_file_loads(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_text(json.dumps(valid_trace()))
            out = load_trace_file(str(path))
        self.assertEqual(len(out["actions"]), 4)

    def test_deeply_nested_file_is_typed_error(self):
        payload = '{"a":' * 10000 + '1' + '}' * 10000
        self.assertLess(len(payload.encode("utf-8")), 1 << 20)
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_text(payload)
            with self.assertRaises(TraceError):
                load_trace_file(str(path))

    def test_recursion_error_at_load_is_typed_error(self):
        with tempfile.TemporaryDirectory(prefix="timui-trace-") as directory:
            path = Path(directory) / "trace.json"
            path.write_text(json.dumps(valid_trace()))
            with mock.patch("trace_validator.json.loads",
                            side_effect=RecursionError("depth")):
                with self.assertRaises(TraceError):
                    load_trace_file(str(path))


if __name__ == "__main__":
    unittest.main()
