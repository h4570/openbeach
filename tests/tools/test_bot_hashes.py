#!/usr/bin/env python3
"""Unit tests for bot world-hash checkpoint parsing, recording and comparison in tools/bot_runs.py."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "tools"))

import bot_runs  # noqa: E402


class BotHashesTest(unittest.TestCase):
    def test_parse_hashes(self) -> None:
        out = (
            "obl-sim: sample tick=0 day=1 hour=8 cash=1000 guests=0 rating=50\n"
            "obl-sim: hash tick=0 day=1 hour=8 hash=aaaa1111bbbb2222\n"
            "obl-sim: hash tick=1800 day=1 hour=14 hash=cccc3333dddd4444\n"
            "obl-sim: end ticks=2400 outcome=won day=1 hour=16.00 cash=1500 guests=10 rating=60 hash=eeee5555ffff6666\n"
        )
        checkpoints = bot_runs.parse_hashes(out)
        self.assertEqual(
            checkpoints,
            [
                {"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"},
                {"tick": 1800, "day": 1, "hour": 14, "hash": "cccc3333dddd4444"},
            ],
        )

    def test_record_dump_load_and_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            run_path = Path(tmp) / "build_tree.bot"
            run = bot_runs.Run(run_path, "build-tree-s1", "s1", "won", 1)
            outcome = bot_runs.Outcome(
                run=run,
                passed=True,
                outcome="won",
                seconds=0.5,
                detail="ok",
                seed=1,
                end={"ticks": 2400, "outcome": "won", "day": 1, "hour": 16.0, "cash": 1500.0, "guests": 10, "rating": 60, "hash": "eeee5555ffff6666"},
                hashes=[
                    {"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"},
                    {"tick": 1800, "day": 1, "hour": 14, "hash": "cccc3333dddd4444"},
                ],
            )
            recorded = bot_runs.record_hashes(run, outcome, 6)
            run.hashes_path.write_text(bot_runs.dump_hashes(recorded), encoding="utf-8")
            loaded = bot_runs.load_hashes(run)
            self.assertEqual(loaded, recorded)
            self.assertEqual(bot_runs.check_hashes(loaded, outcome.end, outcome.hashes), [])

    def test_first_differing_checkpoint_reported(self) -> None:
        expected = {
            "schema_version": bot_runs.HASHES_SCHEMA,
            "run": "build_tree.bot",
            "seed": 1,
            "every_hours": 6,
            "checkpoints": [
                {"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"},
                {"tick": 1800, "day": 1, "hour": 14, "hash": "cccc3333dddd4444"},
                {"tick": 3600, "day": 1, "hour": 20, "hash": "1111222233334444"},
            ],
            "end": {"tick": 4000, "day": 1, "hour": 21.5, "hash": "eeee5555ffff6666"},
        }
        actual_checkpoints = [
            {"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"},
            {"tick": 1800, "day": 1, "hour": 14, "hash": "deadbeef00000001"},
            {"tick": 3600, "day": 1, "hour": 20, "hash": "deadbeef00000002"},
        ]
        actual_end = {"ticks": 4000, "day": 1, "hour": 21.5, "hash": "deadbeef00000003"}
        problems = bot_runs.check_hashes(expected, actual_end, actual_checkpoints)
        self.assertEqual(len(problems), 1)
        self.assertIn("checkpoint #1", problems[0])
        self.assertIn("day 1 14:00", problems[0])
        self.assertIn("deadbeef00000001", problems[0])
        self.assertIn("cccc3333dddd4444", problems[0])

    def test_end_hash_mismatch_reported(self) -> None:
        expected = {
            "schema_version": bot_runs.HASHES_SCHEMA,
            "run": "build_tree.bot",
            "seed": 1,
            "every_hours": 6,
            "checkpoints": [
                {"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"},
            ],
            "end": {"tick": 4000, "day": 1, "hour": 21.5, "hash": "eeee5555ffff6666"},
        }
        actual_checkpoints = [{"tick": 0, "day": 1, "hour": 8, "hash": "aaaa1111bbbb2222"}]
        actual_end = {"ticks": 4000, "day": 1, "hour": 21.5, "hash": "0000000000000000"}
        problems = bot_runs.check_hashes(expected, actual_end, actual_checkpoints)
        self.assertEqual(len(problems), 1)
        self.assertIn("end hash mismatch", problems[0])
        self.assertIn("0000000000000000", problems[0])
        self.assertIn("eeee5555ffff6666", problems[0])


if __name__ == "__main__":
    unittest.main()
