#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""First bounded generated ASCII/LF app campaign, with shrinking deferred.

Collect every generated Case before executing any app: native comparison
failures must not enter Hypothesis replay handling. One accepted Campaign
owns launch/time limits and retained evidence for both profiles and controls.
See docs/research/turbo-c-testing/REVIEW.md, 2026-10-04 reconciliation.
"""
import argparse
import sys

from hypothesis import Phase, given, seed, settings

from actions import Action, Case, Target, apply_action, binding_inventory
from campaign_ascii import CAPS, Campaign, CampaignFailure
from generated_ascii import BUDGET, compile_generated_case, generated_cases
from model_ascii import Document, ModelRefusal


SEED = 20261004
PROFILES = ("borland", "emacs")


def authored_cases(profile):
    """Fresh writable history controls and a separate final read-only edit."""
    binding_inventory(profile)
    specs = (
        (b"a\nb", (("select", (0, 1)), ("insert", (b"X\nY",)),
                    ("navigate", ("document_end", False, 1)), ("undo", ()), ("redo", ()))),
        (b"", (("insert", (b"ab",)), ("insert", (b"X\n",)),
                ("undo", ()), ("undo", ()), ("redo", ()), ("redo", ()))),
        (b"ab", (("insert", (b"X",)), ("insert", (b"Y",)),
                  ("undo", ()), ("insert", (b"Z",)))),
        (b"abc", (("select", (0, 2)), ("insert", (b"X",)))),
    )
    controls = []
    for index, (text, steps) in enumerate(specs):
        initial = Document.create(text, max_bytes=BUDGET.max_document_bytes)
        document, actions = initial, []
        for kind, parameters in steps:
            action = Action(kind, Target.current(document), parameters)
            document = apply_action(document, action, BUDGET)
            actions.append(action)
        controls.append((Case(initial, tuple(actions), BUDGET, profile), index == 3))
    return tuple(controls)


def _collect(profile):
    cases = []
    maximum = CAPS["examples_per_profile"]

    @seed(SEED)
    @settings(max_examples=maximum, database=None, deadline=None, phases=(Phase.generate,))
    @given(generated_cases(profile=profile))
    def collect(case):
        if type(case) is not Case or case.profile != profile or len(cases) >= maximum:
            raise ModelRefusal("generated campaign count or profile mismatch")
        compile_generated_case(case)
        cases.append(case)

    collect()
    if len(cases) != maximum:
        raise ModelRefusal("generated campaign requires exactly sixteen cases per profile")
    return tuple(cases)


def run_campaign(helper, evidence_root):
    """Return forty Results; propagate the first failure without app reruns."""
    owner = Campaign(helper, evidence_root, seed=SEED)
    # Construct the owner first so its real deadline includes generation.
    generated = tuple((case, False) for profile in PROFILES for case in _collect(profile))
    controls = tuple(control for profile in PROFILES for control in authored_cases(profile))
    return tuple(owner.run(case, read_only=read_only)
                 for case, read_only in generated + controls)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", required=True, choices=("real-app",))
    parser.add_argument("--helper", required=True, help="absolute native helper executable")
    parser.add_argument("--evidence-dir", required=True, help="caller-owned retained evidence directory")
    arguments = parser.parse_args(argv)
    try:
        run_campaign(arguments.helper, arguments.evidence_dir)
    except (CampaignFailure, ModelRefusal, TimeoutError, OSError) as failure:
        print(str(failure), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
