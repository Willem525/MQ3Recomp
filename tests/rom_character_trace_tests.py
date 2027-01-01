"""Synthetic checks for joining deterministic character animation RAM watches."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_trace import (attributed_writes, dependent_pose_coverage,
                                 observed_transitions, parse_call_trace,
                                 parse_watch_trace, resolved_dependent_transitions)


def trace(address: int, changes: list[tuple[int, int]], path: str = "abcd",
          frame: str = "1234", budget: int = 1000,
          rom: str | None = None, inputs: str | None = None,
          eeprom: str | None = None) -> str:
    lines = [f"Watch 0x{address:x} = 0x{value:x} at PC=0x8000000, step {step}"
             for step, value in changes]
    if rom:
        lines.append(f"Trace ROM SHA-256: {rom}")
    if inputs:
        lines.append(f"Trace stage inputs SHA-256: {inputs}")
    if eeprom:
        lines.append(f"Trace EEPROM SHA-256: {eeprom}")
    lines.extend((f"Mode 0 fingerprint: 0x{frame}",
                  f"Execution path fingerprint: 0x{path}",
                  f"Trace budget reached: {budget} operations, PC=0x8000000, IRQ entries=1"))
    return "\n".join(lines) + "\n"


def calls(changes: list[tuple[int, int, int]], path: str = "abcd",
          inputs: str | None = None, eeprom: str | None = None) -> str:
    lines = [f"Call PC=0x8000100 r0=0x2000000 r1=0x2000020 "
             f"r2=0x{index:x} r4=0x0 lr=0x{caller + 5:x} step {step}"
             for step, index, caller in changes]
    lines.extend(("Trace ROM SHA-256: " + "a" * 64,
                  "Mode 0 fingerprint: 0x1234",
                  f"Execution path fingerprint: 0x{path}",
                  "Trace budget reached: 1000 operations, PC=0x8000000, IRQ entries=1"))
    if inputs:
        lines.append(f"Trace stage inputs SHA-256: {inputs}")
    if eeprom:
        lines.append(f"Trace EEPROM SHA-256: {eeprom}")
    return "\n".join(lines) + "\n"


class CharacterTraceTests(unittest.TestCase):
    def test_joins_only_selected_form_and_ignores_timer_byte(self):
        actor_type = parse_watch_trace(trace(0x2000002, [
            (0, 0), (10, 4), (60, 0), (70, 4)]))
        animation = parse_watch_trace(trace(0x2000012, [
            (0, 0), (11, 0x100), (20, 0x202), (30, 0x102),
            (40, 0x104), (50, 0x304), (61, 0x106), (71, 0x108)]))
        graph = observed_transitions(actor_type, animation, 2, 5)
        self.assertEqual(graph["observed_animations"], [0, 1, 2, 4])
        self.assertEqual(graph["edges"], [
            {"from": 0, "to": 1, "count": 1},
            {"from": 1, "to": 2, "count": 1}])

    def test_rejects_unpaired_replays(self):
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 4)]))
        for changed in (trace(0x2000012, [(0, 0)], path="bcde"),
                        trace(0x2000012, [(0, 0)], frame="2345"),
                        trace(0x2000012, [(0, 0)], budget=999),
                        trace(0x2000012, [(0, 0)], rom="a" * 64),
                        trace(0x2000012, [(0, 0)], inputs="b" * 64),
                        trace(0x2000012, [(0, 0)], eeprom="c" * 64)):
            with self.subTest(changed=changed):
                with self.assertRaisesRegex(ValueError, "same deterministic replay"):
                    observed_transitions(actor_type, parse_watch_trace(changed), 2, 5)

    def test_matching_rom_hash_is_preserved(self):
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 4)], rom="b" * 64))
        animation = parse_watch_trace(trace(0x2000012, [(1, 2)], rom="b" * 64))
        self.assertEqual(observed_transitions(actor_type, animation, 2, 5)
                         ["trace_rom_sha256"], "b" * 64)

    def test_matching_input_hash_is_preserved(self):
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 4)],
                                             inputs="c" * 64))
        animation = parse_watch_trace(trace(0x2000012, [(1, 2)],
                                            inputs="c" * 64))
        self.assertEqual(observed_transitions(actor_type, animation, 2, 5)
                         ["stage_input_sha256"], "c" * 64)

    def test_matching_eeprom_hash_is_preserved(self):
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 4)],
                                             eeprom="d" * 64))
        animation = parse_watch_trace(trace(0x2000012, [(1, 2)],
                                            eeprom="d" * 64))
        self.assertEqual(observed_transitions(actor_type, animation, 2, 5)
                         ["eeprom_sha256"], "d" * 64)

    def test_rejects_incomplete_or_unordered_trace(self):
        with self.assertRaisesRegex(ValueError, "incomplete"):
            parse_watch_trace("Watch 0x2000002 = 0x4 at PC=0x8000000, step 0\n")
        with self.assertRaisesRegex(ValueError, "unordered"):
            parse_watch_trace(trace(0x2000002, [(2, 4), (1, 0)]))

    def test_dependent_pose_coverage_counts_references(self):
        coverage = dependent_pose_coverage(
            [1], [{"animation": 1}, {"animation": 3}, {"animation": 3}])
        self.assertEqual(coverage, {
            "observed_animations": [1], "unobserved_animations": [3],
            "observed_pose_references": 1, "unobserved_pose_references": 2})

    def test_resolves_only_observed_complete_predecessors(self):
        poses = [{"animation": 11, "frame": 0,
                  "complete_groups": [
                      {"predecessors": [9, 10]}, {"predecessors": [14]}],
                  "incomplete_predecessors": [12]}]
        edges = [{"from": source, "to": 11} for source in (10, 12, 13)]
        result = resolved_dependent_transitions(edges, poses)
        self.assertEqual(result["resolved"], [
            {"animation": 11, "frame": 0, "predecessor": 10,
             "complete_group": 0}])
        self.assertEqual(result["unresolved"], [
            {"animation": 11, "frame": 0, "predecessor": 12},
            {"animation": 11, "frame": 0, "predecessor": 13}])

    def test_attributes_only_matching_calls_and_skips_timer_changes(self):
        rom = "a" * 64
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 4)], rom=rom))
        animation = parse_watch_trace(trace(0x2000012, [
            (20, 2), (30, 0x102), (50, 4)], rom=rom))
        call_trace = parse_call_trace(calls([(10, 2, 0x8000200),
                                             (40, 4, 0x8000300)]))
        result = attributed_writes(actor_type, animation, call_trace, 2, 5,
                                   0x2000000)
        self.assertEqual(result["matched_writes"], 2)
        self.assertEqual(result["unmatched_writes"], 0)
        self.assertEqual(result["call_sources"], [
            {"caller_pc": 0x8000200, "animation": 1, "count": 1},
            {"caller_pc": 0x8000300, "animation": 2, "count": 1}])
        with self.assertRaisesRegex(ValueError, "same deterministic replay"):
            attributed_writes(actor_type, animation,
                              parse_call_trace(calls([(10, 2, 0x8000200)],
                                                     path="bcde")),
                              2, 5, 0x2000000)

    def test_form_change_does_not_count_inherited_animation_timer(self):
        rom = "a" * 64
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 6), (15, 10)],
                                             rom=rom))
        animation = parse_watch_trace(trace(0x2000012, [
            (0, 0xc63e), (20, 0xc53e), (30, 0xc540)], rom=rom))
        call_trace = parse_call_trace(calls([(25, 0x40, 0x8000200)]))
        result = attributed_writes(actor_type, animation, call_trace, 5, 60,
                                   0x2000000)
        self.assertEqual(result["matched_writes"], 1)
        self.assertEqual(result["unmatched_writes"], 0)

    def test_selector_slot_can_differ_from_written_animation(self):
        rom = "a" * 64
        actor_type = parse_watch_trace(trace(0x2000002, [(0, 6)], rom=rom))
        animation = parse_watch_trace(trace(0x2000012, [
            (20, 0x2c), (40, 0x2a)], rom=rom))
        call_trace = parse_call_trace(calls([(10, 0x30, 0x8000200),
                                             (30, 0x32, 0x8000300)]))
        values = [0] * 0x34
        values[0x30] = 0x2c
        values[0x33] = 0x2a
        result = attributed_writes(actor_type, animation, call_trace, 3, 33,
                                   0x2000000, values)
        self.assertEqual(result["matched_writes"], 2)
        self.assertEqual(result["unmatched_writes"], 0)
        self.assertEqual(result["call_sources"], [
            {"caller_pc": 0x8000200, "animation": 22, "count": 1},
            {"caller_pc": 0x8000300, "animation": 21, "count": 1}])


if __name__ == "__main__":
    unittest.main()
