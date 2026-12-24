import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools.wait_campaign_logs import wait_for_logs


RUN = "s201"
HEADER = b"=== HM2 Co-op Log Started (11:00:00.000) ===\n"
NEW_HEADER = b"=== HM2 Co-op Log Started (11:00:02.000) ===\n"
CLOSED = b"=== HM2 Co-op Log Closed (11:00:03.000) ===\n"


def marker(edge, run=RUN):
    return f"[11:00:01.000][INF][QA] campaign:{run}:{edge}\n".encode("ascii")


PAIR = marker("begin") + marker("end")


def append(path, payload):
    with path.open("ab") as out:
        out.write(payload)


class Clock:
    def __init__(self, events):
        self.now = 0.0
        self.events = sorted(events, key=lambda event: event[0])
        self.pauses = []

    def read(self):
        return self.now

    def sleep(self, duration):
        assert duration > 0
        self.pauses.append(duration)
        end = self.now + duration
        while self.events and self.events[0][0] <= end:
            self.now, func = self.events.pop(0)
            func()
        self.now = end


class WaitCampaignLogsTests(unittest.TestCase):
    def setUp(self):
        fixture = tempfile.TemporaryDirectory()
        self.addCleanup(fixture.cleanup)
        self.root = Path(fixture.name)

    def fixture(self, count):
        paths = {role: self.root / (role + ".log")
                 for role in ("Host", "P2", "P3", "P4")[:count]}
        for path in paths.values():
            path.write_bytes(HEADER)
        return paths

    def wait(self, paths, events=(), timeout=6.0, interval=.25):
        clock = Clock(events)
        missing = wait_for_logs(paths, RUN, timeout, interval,
                                clock=clock.read, sleep=clock.sleep)
        return missing, clock

    def test_waits_until_last_of_two_three_or_four_roles(self):
        for count in (2, 3, 4):
            with self.subTest(count=count):
                paths = self.fixture(count)
                events = [(float(index), lambda p=path: append(p, PAIR))
                          for index, path in enumerate(paths.values(), 1)]
                missing, clock = self.wait(paths, events)
                self.assertEqual(missing, ())
                self.assertEqual(clock.now, float(count))
                self.assertTrue(all(p.read_bytes() == HEADER + PAIR for p in paths.values()))

    def test_older_run_markers_do_not_count(self):
        paths = self.fixture(2)
        old = marker("begin", "s200") + marker("end", "s200")
        for path in paths.values():
            append(path, old)
        missing, _ = self.wait(paths, [(1., lambda: append(paths["Host"], PAIR))])
        self.assertEqual(missing, ("P2",))

    def test_reused_tag_is_rejected_at_registration(self):
        paths = self.fixture(2)
        append(paths["Host"], marker("begin"))
        with self.assertRaisesRegex(ValueError, "run tag already present"):
            self.wait(paths)

    def test_no_success_until_terminal_newline_including_crlf(self):
        paths = self.fixture(2)
        def write_partial():
            append(paths["Host"], PAIR)
            append(paths["P2"], PAIR.replace(b"\n", b"\r\n")[:-1])
        missing, clock = self.wait(paths, [(1., write_partial),
                                          (3., lambda: append(paths["P2"], b"\n"))])
        self.assertEqual(missing, ())
        self.assertEqual(clock.now, 3.)

    def test_preexisting_partial_line_does_not_become_fresh(self):
        paths = self.fixture(2)
        append(paths["P2"], marker("begin")[:-1])
        missing, _ = self.wait(paths, [(1., lambda: append(paths["Host"], PAIR)),
                                      (2., lambda: append(paths["P2"], b"\n" + marker("end")))])
        self.assertEqual(missing, ("P2",))

    def test_marker_cannot_span_file_generations(self):
        for atomic in (False, True):
            with self.subTest(atomic=atomic):
                paths = self.fixture(2)
                def replace_client():
                    path = paths["P2"]
                    data = NEW_HEADER + marker("end") + b"unrelated padding\n" * 10
                    if atomic:
                        temp = self.root / "next.log"
                        temp.write_bytes(data)
                        temp.replace(path)
                    else:
                        path.write_bytes(data)
                missing, _ = self.wait(paths, [(1., lambda: append(paths["Host"], PAIR)),
                                                (1., lambda: append(paths["P2"], marker("begin"))),
                                                (2., replace_client)])
                self.assertEqual(missing, ("P2",))

    def test_completion_cannot_survive_replaced_or_rewritten_file(self):
        for head in (NEW_HEADER, HEADER):
            with self.subTest(header=head):
                paths = self.fixture(2)
                events = [(1., lambda: append(paths["Host"], PAIR)),
                          (2., lambda: paths["Host"].write_bytes(head + b"padding\n" * 20)),
                          (3., lambda: append(paths["P2"], PAIR))]
                self.assertEqual(self.wait(paths, events)[0], ("Host",))

    def test_fresh_truncated_log_can_be_first_observed_generation(self):
        paths = self.fixture(2)
        append(paths["P2"], b"old text\n" * 40 + CLOSED)
        events = [(1., lambda: append(paths["Host"], PAIR)),
                  (2., lambda: paths["P2"].write_bytes(NEW_HEADER + PAIR))]
        self.assertEqual(self.wait(paths, events)[0], ())

    def test_close_only_allowed_after_valid_markers(self):
        paths = self.fixture(2)
        events = [(1., lambda: append(paths["Host"], PAIR + CLOSED)),
                  (2., lambda: append(paths["P2"], marker("begin") + CLOSED + marker("end")))]
        self.assertEqual(self.wait(paths, events)[0], ("P2",))

    def test_wrong_module_and_marker_suffix_do_not_pass(self):
        paths = self.fixture(2)
        wrong = marker("end").replace(b"[QA]", b"[OTHER]")
        suffix = marker("end").rstrip(b"\n") + b" trailing\n"
        events = [(1., lambda: append(paths["Host"], PAIR)),
                  (2., lambda: append(paths["P2"], marker("begin") + wrong + suffix))]
        self.assertEqual(self.wait(paths, events)[0], ("P2",))

    def test_interleaving_and_script_end_invalidate_current_marker_pair(self):
        for interrupt in (marker("begin", "s202"), b"[11:00:02.000][INF][QA] Script end\n"):
            with self.subTest(interrupt=interrupt):
                paths = self.fixture(2)
                events = [(1., lambda: append(paths["Host"], PAIR)),
                          (2., lambda: append(paths["P2"], marker("begin") + interrupt + marker("end")))]
                self.assertEqual(self.wait(paths, events)[0], ("P2",))

    @unittest.skipUnless(os.name == "nt", "Windows-only path guard")
    def test_windows_unc_and_device_paths_rejected_before_resolution(self):
        paths = self.fixture(2)
        for unsafe in (r"\\unresolved-host\share\game.log", "//unresolved-host/share/game.log", r"\\?\C:\temp\game.log"):
            with self.subTest(path=unsafe):
                paths["P2"] = unsafe
                with patch("tools.wait_campaign_logs.Path.resolve", side_effect=AssertionError("path resolved")):
                    with self.assertRaisesRegex(ValueError, "UNC or device"):
                        self.wait(paths)

    def test_missing_role_hits_one_bounded_deadline(self):
        paths = self.fixture(3)
        paths["P3"].unlink()
        initial = paths["P2"].read_bytes()
        missing, clock = self.wait(paths, [(1., lambda: append(paths["Host"], PAIR))],
                                   timeout=2.25, interval=1.)
        self.assertEqual(missing, ("P2", "P3"))
        self.assertEqual(clock.now, 2.25)
        self.assertEqual(clock.pauses, [1., 1., .25])
        self.assertFalse(paths["P3"].exists())
        self.assertEqual(paths["P2"].read_bytes(), initial)

    def test_failed_or_quiet_writer_never_completes(self):
        paths = self.fixture(2)
        def write_without_client_end():
            append(paths["Host"], PAIR)
            append(paths["P2"], marker("begin"))
        self.assertEqual(self.wait(paths, [(1., write_without_client_end)])[0], ("P2",))

    def test_duplicate_path_rejected(self):
        paths = self.fixture(2)
        paths["P2"] = paths["Host"]
        with self.assertRaisesRegex(ValueError, "same log path"):
            self.wait(paths)

    def test_invalid_timing_and_ambiguous_baseline_rejected(self):
        paths = self.fixture(2)
        for t in (0., -1., float("inf"), float("nan")):
            with self.subTest(timeout=t), self.assertRaisesRegex(ValueError, "timeout"):
                self.wait(paths, timeout=t)
        paths["P2"].write_bytes(b"unfinished native header")
        with self.assertRaisesRegex(ValueError, "complete native log header"):
            self.wait(paths)


if __name__ == "__main__":
    unittest.main()
