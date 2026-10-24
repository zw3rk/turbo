#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Closed window-controls-v1 scenario schema (lane A, A11 slice 1).

Slice 1 covers document validation and fresh fixture reconstruction
only: one closed scenario_id with pinned profile/dimensions/app enum
and one owned fixture carrying explicit bytes. No provenance, no
consumer, no step execution. Every refusal is a typed ScenarioError
that retains the raw input bytes.
"""
import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from scenario_v1 import ScenarioError, parse_scenario, reconstruct_fixture

ALPHA = b"alpha\r\n"
ALPHA_HEX = "616c7068610d0a"
SCENARIO_ID = "window-controls-v1"
TOP_KEYS = ["app", "dimensions", "fixture", "profile", "scenario_format",
            "scenario_id"]


def golden_document(**overrides):
    document = {
        "scenario_format": 1,
        "scenario_id": SCENARIO_ID,
        "profile": "borland",
        "dimensions": {"cols": 299, "rows": 81},
        "app": "borland_editor",
        "fixture": {"name": "controls.c", "byte_len": 7,
                    "data_hex": ALPHA_HEX},
    }
    document.update(overrides)
    return document


def encode(document):
    return json.dumps(document, sort_keys=True).encode("utf-8")


class ScenarioSchema(unittest.TestCase):
    def test_golden_validates(self):
        scenario = parse_scenario(encode(golden_document()))
        self.assertEqual(sorted(scenario), TOP_KEYS)
        self.assertEqual(scenario["scenario_format"], 1)
        self.assertEqual(scenario["scenario_id"], SCENARIO_ID)
        self.assertEqual(scenario["profile"], "borland")
        self.assertEqual(scenario["dimensions"], {"cols": 299,
                                                  "rows": 81})
        self.assertEqual(scenario["app"], "borland_editor")
        self.assertEqual(scenario["fixture"]["name"], "controls.c")
        self.assertEqual(scenario["fixture"]["byte_len"], 7)
        self.assertEqual(scenario["fixture"]["data_hex"], ALPHA_HEX)

    def test_golden_reconstructs_exact_alpha_bytes(self):
        scenario = parse_scenario(encode(golden_document()))
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            path = Path(reconstruct_fixture(scenario, directory))
            self.assertEqual(path.parent.resolve(),
                             Path(directory).resolve())
            self.assertEqual(path.name, "controls.c")
            self.assertEqual(path.read_bytes(), ALPHA)

    def test_spaces_basename_accepted(self):
        raw = encode(golden_document(
            fixture={"name": "my controls.c", "byte_len": 7,
                     "data_hex": ALPHA_HEX}))
        scenario = parse_scenario(raw)
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            path = Path(reconstruct_fixture(scenario, directory))
            self.assertEqual(path.name, "my controls.c")
            self.assertEqual(path.read_bytes(), ALPHA)

    def test_existing_target_refused_with_old_bytes_unchanged(self):
        scenario = parse_scenario(encode(golden_document()))
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            path = Path(directory) / "controls.c"
            path.write_bytes(b"stale-bytes")
            with self.assertRaises(ScenarioError) as caught:
                reconstruct_fixture(scenario, directory)
            # Reconstruction takes an already-parsed scenario, so no
            # document input exists to retain at this stage.
            self.assertIsNone(caught.exception.raw)
            self.assertEqual(path.read_bytes(), b"stale-bytes")

    def test_turbo_c_app_accepted(self):
        scenario = parse_scenario(
            encode(golden_document(app="turbo_c")))
        self.assertEqual(scenario["app"], "turbo_c")

    def test_max_length_basename_accepted(self):
        name = "a" * 62 + ".c"
        self.assertEqual(len(name), 64)
        scenario = parse_scenario(encode(golden_document(
            fixture={"name": name, "byte_len": 7,
                     "data_hex": ALPHA_HEX})))
        self.assertEqual(scenario["fixture"]["name"], name)

    def test_at_cap_document_accepted(self):
        raw = encode(golden_document())
        padded = b" " * (65536 - len(raw)) + raw
        self.assertEqual(len(padded), 65536)
        scenario = parse_scenario(padded)
        self.assertEqual(scenario["scenario_id"], SCENARIO_ID)


class ScenarioSchemaRefusals(unittest.TestCase):
    def assertRefuses(self, raw):
        with self.assertRaises(ScenarioError) as caught:
            parse_scenario(raw)
        self.assertEqual(caught.exception.raw, raw)

    def test_unknown_top_level_keys_refused(self):
        for key, value in (("argv", ["borland_editor", "x"]),
                           ("trace", {"version": 1}),
                           ("provenance", {"build": {}}),
                           ("extra", 1)):
            with self.subTest(key=key):
                document = golden_document()
                document[key] = value
                self.assertRefuses(encode(document))

    def test_unknown_nested_keys_refused(self):
        with self.subTest(key="dimensions.depth"):
            self.assertRefuses(encode(golden_document(dimensions={
                "cols": 299, "rows": 81, "depth": 1})))
        with self.subTest(key="fixture.sha256"):
            # Hash fields belong to a later slice, not slice 1.
            self.assertRefuses(encode(golden_document(fixture={
                "name": "controls.c", "byte_len": 7,
                "data_hex": ALPHA_HEX, "sha256": "0" * 64})))

    def test_bool_is_not_integer(self):
        with self.subTest(field="scenario_format"):
            self.assertRefuses(
                encode(golden_document(scenario_format=True)))
        with self.subTest(field="dimensions.cols"):
            self.assertRefuses(encode(golden_document(dimensions={
                "cols": True, "rows": 81})))
        with self.subTest(field="dimensions.rows"):
            self.assertRefuses(encode(golden_document(dimensions={
                "cols": 299, "rows": False})))
        with self.subTest(field="fixture.byte_len"):
            self.assertRefuses(encode(golden_document(fixture={
                "name": "controls.c", "byte_len": True,
                "data_hex": ALPHA_HEX})))

    def test_wrong_types_refused(self):
        cases = {"scenario_id": 1, "profile": None,
                 "app": ["borland_editor"],
                 "dimensions": [299, 81], "fixture": "controls.c"}
        for key, value in cases.items():
            with self.subTest(key=key):
                self.assertRefuses(encode(golden_document(
                    **{key: value})))
        for key, value in (("name", 7), ("byte_len", "7"),
                           ("data_hex", 123)):
            with self.subTest(key="fixture." + key):
                fixture = {"name": "controls.c", "byte_len": 7,
                           "data_hex": ALPHA_HEX}
                fixture[key] = value
                self.assertRefuses(
                    encode(golden_document(fixture=fixture)))

    def test_value_mismatches_refused(self):
        cases = [("scenario_format", 2), ("scenario_format", 0),
                 ("scenario_id", "window-controls-v2"),
                 ("profile", "turbo"), ("app", "vim")]
        for key, value in cases:
            with self.subTest(key=key, value=value):
                self.assertRefuses(encode(golden_document(
                    **{key: value})))
        for dims in ({"cols": 300, "rows": 81},
                     {"cols": 299, "rows": 80}):
            with self.subTest(dims=dims):
                self.assertRefuses(
                    encode(golden_document(dimensions=dims)))

    def test_missing_keys_refused(self):
        for key in TOP_KEYS:
            with self.subTest(key=key):
                document = golden_document()
                del document[key]
                self.assertRefuses(encode(document))
        for key in ("cols", "rows"):
            with self.subTest(key="dimensions." + key):
                dims = {"cols": 299, "rows": 81}
                del dims[key]
                self.assertRefuses(
                    encode(golden_document(dimensions=dims)))
        for key in ("name", "byte_len", "data_hex"):
            with self.subTest(key="fixture." + key):
                fixture = {"name": "controls.c", "byte_len": 7,
                           "data_hex": ALPHA_HEX}
                del fixture[key]
                self.assertRefuses(
                    encode(golden_document(fixture=fixture)))

    def test_duplicate_keys_refused(self):
        self.assertRefuses(b'{"a": 1, "a": 2}')
        self.assertRefuses(b'{"a": {"b": 1, "b": 2}}')

    def test_malformed_utf8_refused(self):
        self.assertRefuses(b'{"a": "\xff\xfe"}')
        self.assertRefuses(b"\xff\xfe\x00")
        self.assertRefuses(b'{"scenario_forma')

    def test_deep_nesting_refused(self):
        self.assertRefuses(b"[" * 100 + b"]" * 100)
        self.assertRefuses(b'{"a": ' * 100 + b"1" + b"}" * 100)

    def test_over_cap_refused(self):
        raw = encode(golden_document())
        padded = b" " * (65537 - len(raw)) + raw
        self.assertEqual(len(padded), 65537)
        self.assertRefuses(padded)

    def test_basename_violations_refused(self):
        names = ["", "a/b", "a\\b", ".", "..", ".hidden",
                 "a\x00b", "a\nb", "a\x7fb", "caf\xe9.c",
                 "a" * 63 + ".c"]
        self.assertEqual(len(names[-1]), 65)
        for name in names:
            with self.subTest(name=name):
                self.assertRefuses(encode(golden_document(
                    fixture={"name": name, "byte_len": 7,
                             "data_hex": ALPHA_HEX})))

    def test_data_hex_malformed_refused(self):
        for data_hex in ("616c7068610d0", "zz", "616c7068610d0g",
                         "616C7068610D0A"):
            with self.subTest(data_hex=data_hex):
                self.assertRefuses(encode(golden_document(
                    fixture={"name": "controls.c", "byte_len": 7,
                             "data_hex": data_hex})))

    def test_byte_len_mismatch_refused(self):
        with self.subTest(case="len 8, 7 bytes"):
            self.assertRefuses(encode(golden_document(fixture={
                "name": "controls.c", "byte_len": 8,
                "data_hex": ALPHA_HEX})))
        with self.subTest(case="len 7, 8 bytes"):
            self.assertRefuses(encode(golden_document(fixture={
                "name": "controls.c", "byte_len": 7,
                "data_hex": ALPHA_HEX + "00"})))
        with self.subTest(case="len 0, empty"):
            self.assertRefuses(encode(golden_document(fixture={
                "name": "controls.c", "byte_len": 0,
                "data_hex": ""})))

    def test_wrong_initial_bytes_refused(self):
        # Well-formed 7 bytes, but not the authored alpha CRLF.
        self.assertRefuses(encode(golden_document(fixture={
            "name": "controls.c", "byte_len": 7,
            "data_hex": "626574610d0a78"})))

    def test_top_level_non_object_refused(self):
        for raw in (b"[1, 2]", b'"x"', b"123", b"null", b""):
            with self.subTest(raw=raw):
                self.assertRefuses(raw)

    def test_str_input_raises_type_error(self):
        with self.assertRaises(TypeError):
            parse_scenario(encode(golden_document()).decode("utf-8"))

    def test_mutated_fixture_name_refused_before_io(self):
        scenario = parse_scenario(encode(golden_document()))
        scenario["fixture"]["name"] = "../escape.c"
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            with self.assertRaises(ScenarioError) as caught:
                reconstruct_fixture(scenario, directory)
            self.assertIsNone(caught.exception.raw)
            self.assertEqual(list(Path(directory).iterdir()), [])

    def test_mutated_fixture_data_refused_before_io(self):
        scenario = parse_scenario(encode(golden_document()))
        scenario["fixture"]["data_hex"] = "626574610d0a78"
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            with self.assertRaises(ScenarioError) as caught:
                reconstruct_fixture(scenario, directory)
            self.assertIsNone(caught.exception.raw)
            self.assertEqual(list(Path(directory).iterdir()), [])

    def test_mutated_fixture_length_refused_before_io(self):
        scenario = parse_scenario(encode(golden_document()))
        scenario["fixture"]["byte_len"] = 8
        with tempfile.TemporaryDirectory(
                prefix="timui-scenario-v1-") as directory:
            with self.assertRaises(ScenarioError) as caught:
                reconstruct_fixture(scenario, directory)
            self.assertIsNone(caught.exception.raw)
            self.assertEqual(list(Path(directory).iterdir()), [])


if __name__ == "__main__":
    unittest.main()
