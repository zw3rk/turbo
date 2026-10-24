# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Authored model cases, copied observations and independent TUNP vectors.

These are synthetic bridge controls, not native protocol acceptance evidence.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
from types import MappingProxyType
import struct

from actions import Action, Budget, Case, Target, apply_action
from bridge import FLAG_DEBT, NUMBER_DEBT, Observation, Result
from model_ascii import Document


BUDGET = Budget(max_actions=12, max_document_bytes=48, max_payload_bytes=8,
                max_input_bytes=32, max_navigation=3)
CAPS = {"examples_per_profile": 16, "actions": 12, "initial_bytes": 16,
        "result_bytes": 48, "insert_bytes": 8, "inserted_bytes": 32,
        "navigation_count": 3, "packet_bytes": 1024, "wire_input_bytes": 8192,
        "frames_per_action": 32, "max_launches": 64, "process_timeout_s": 5,
        "campaign_timeout_s": 300}
HISTORY_PACKETS = (b"\x1b[200~X\x1b[201~", b"\x1b[200~Y\x1b[201~",
                   b"\x1b[23~", b"\x1b[24~")


def authored(text, steps, profile="borland"):
    initial = Document.create(text, document_id=7, generation=3,
                              revision=11, state_id=23, max_bytes=48)
    document, actions = initial, []
    for kind, parameters in steps:
        action = Action(kind, Target.current(document), parameters)
        document = apply_action(document, action, BUDGET)
        actions.append(action)
    return Case(initial, tuple(actions), BUDGET, profile)


def history_case(profile="borland"):
    return authored(b"abc", (("insert", (b"X",)), ("insert", (b"Y",)),
                              ("undo", ()), ("redo", ())), profile)


def readonly_case(profile="borland"):
    # Select does not advance revision, and the refused insert is last.
    return authored(b"abc", (("select", (0, 2)), ("insert", (b"X",))), profile)


def copied(step, text=b"abc", cursor=0, anchor=None, *, revision=41,
           state=17, history=0, dirty=False, undo=False, redo=False, accepted_input=0):
    anchor = cursor if anchor is None else anchor
    views = tuple(MappingProxyType({"id": identity, "generation": 12,
                  "document_id": 100001, "document_generation": 9,
                  "revision": revision, "cursor": cursor if identity == 200002 else 0,
                  "anchor": anchor if identity == 200002 else 0,
                  "scroll_x": 0, "scroll_y": 0, "overwrite": False})
                  for identity in (200001, 200002))
    debt = {key: False for key in FLAG_DEBT} | {key: 0 for key in NUMBER_DEBT}
    fields = MappingProxyType({"focus": 200002, "modal": False,
                               "help": False, "done": False, "failed": False})
    return Observation(step=step, status=0, primary=text, document_id=100001,
                       generation=9, revision=revision, state_id=state,
                       history_bytes=history, dirty=dirty, can_undo=undo,
                       can_redo=redo, views=views, cursor=cursor, anchor=anchor,
                       clipboard=b"", debt=MappingProxyType(debt), capture=0,
                       menu_available=False, intended_available=False,
                       frontend_refusal_available=False, run_supported=False,
                       accepted_actions=step, accepted_input=accepted_input, frames=step,
                       fields=fields)


def history_result(directory):
    observations = (copied(0),
        copied(1, b"Xabc", 1, revision=42, state=801, history=100,
               dirty=True, undo=True, accepted_input=13),
        copied(2, b"XYabc", 2, revision=43, state=2501, history=200,
               dirty=True, undo=True, accepted_input=26),
        copied(3, b"Xabc", 2, revision=44, state=801, history=200,
               dirty=True, undo=True, redo=True, accepted_input=31),
        copied(4, b"XYabc", 2, revision=45, state=2501, history=200,
               dirty=True, undo=True, accepted_input=36))
    return Result(observations, True, b'{"synthetic":"raw response"}\n',
                  b"owned diagnostic\x00\xff", 0, str(directory), "sent")


def readonly_result(directory):
    return Result((copied(0), copied(1, cursor=2, anchor=0, accepted_input=18),
                   copied(2, cursor=2, anchor=0, accepted_input=31)), True,
                  b'{"synthetic":"completed refusal"}\n', b"", 0,
                  str(directory), "permission_refused")


def request_bytes(initial, packets, profile="borland", read_only=False):
    """Author v1 bytes independently of bridge.encode_case."""
    flags = (1 if profile == "emacs" else 0) | (2 if read_only else 0)
    return (struct.pack("<4sIIII", b"TUNP", 1, flags, len(packets), len(initial)) + initial +
            b"".join(struct.pack("<IIIII", 0, len(packet), 32, 0, 0) + packet
                     for packet in packets))
