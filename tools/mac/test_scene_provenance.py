"""Fixture tests for selecting a boot scene transition from a log.

The boot is a real scene transition (intro package, then the playable level)
but it happens before the verifier can issue a warp. These tests use the
synthetic shape of a real run so a `same-level warp ignored` refusal can never
be mistaken for a boot pass.
"""

import unittest

from scene_provenance import select_boot_transition

BOOT_LOG = """\
  [WARP] native level switcher ready: 39 levels across 4 chapters
  [WARP] map request -> pa1_intro (req 1) frame 386
  [WARP] scene ready -> pa1_intro (req 1) frame 391
  [WARP] map request -> pa1_thedream (req 2) frame 937
  [WARP] scene ready -> pa1_thedream (req 2) frame 950
  [WARP] same-level warp ignored -> Pa1_TheDream
"""


class SelectBootTransitionTest(unittest.TestCase):
    def test_selects_the_last_boot_ready_for_the_level(self):
        request_id, line = select_boot_transition(BOOT_LOG, "Pa1_TheDream")
        self.assertEqual(request_id, "2")
        self.assertIn("scene ready -> pa1_thedream (req 2)", line)

    def test_selects_an_earlier_boot_package_too(self):
        request_id, line = select_boot_transition(BOOT_LOG, "pa1_intro")
        self.assertEqual(request_id, "1")
        self.assertIn("scene ready -> pa1_intro (req 1)", line)

    def test_same_level_refusal_is_not_a_pass(self):
        # A refusal with no boot transition before it proves nothing, even if a
        # later (impossible without a request) ready line is present.
        log = ("  [WARP] same-level warp ignored -> Pa1_TheDream\n"
               "  [WARP] scene ready -> pa1_thedream (req 9) frame 10\n")
        self.assertEqual(select_boot_transition(log, "Pa1_TheDream"),
                         (None, None))

    def test_boot_ready_before_refusal_still_counts(self):
        # The refusal does not erase the genuine boot transition that preceded
        # it, but it is never what the selector returns.
        request_id, line = select_boot_transition(BOOT_LOG, "pa1_thedream")
        self.assertEqual(request_id, "2")
        self.assertNotIn("ignored", line)

    def test_host_warp_ends_the_boot_stretch(self):
        log = BOOT_LOG + """\
  [WARP] queued -> Pa1_Arrival (Landing Bay / Arrival) [deferredscript "..."]
  [WARP] map request -> Pa1_Arrival (req 3) frame 1901
  [WARP] scene ready -> Pa1_Arrival (req 3) frame 1910
"""
        # Pa1_Arrival was never reached by the boot; only a host warp got there.
        self.assertEqual(select_boot_transition(log, "Pa1_Arrival"), (None, None))
        # The tutorial still has its boot transition before the queued warp.
        request_id, _ = select_boot_transition(log, "Pa1_TheDream")
        self.assertEqual(request_id, "2")

    def test_case_insensitive_match(self):
        request_id, _ = select_boot_transition(BOOT_LOG, "PA1_THEDREAM")
        self.assertEqual(request_id, "2")


if __name__ == "__main__":
    unittest.main()
