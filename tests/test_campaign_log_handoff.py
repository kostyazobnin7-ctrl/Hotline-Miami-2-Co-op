"""Exercise the handoff from live campaign markers to offline evidence."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tools.wait_campaign_logs import wait_for_logs


CHECKER = Path(__file__).resolve().parents[1] / "tools" / "check_campaign_exit.py"
RUN = "handoff_001"
TARGET = 123  # Synthetic destination, not a claim about the native game.
HEADER = b"=== HM2 Co-op Log Started (11:00:00.000) ===\n"
FOOTER = b"=== HM2 Co-op Log Closed (11:00:06.000) ===\n"


def append(path, data):
    with path.open("ab") as stream:
        stream.write(data)


def qa_lines():
    def status(room):
        return (
            f"status room={room} valid=1 player_found=1 pos=(0.0,0.0) "
            "tut(st=0 down=0 body=0 fx=0) at=(0.0,0.0) "
            "peers=2 started=1 esync=0 raw(kb=0 mouse=0)"
        )

    messages = (f"campaign:{RUN}:begin", status(15), status(TARGET),
                f"campaign:{RUN}:end")
    return "".join(f"[11:00:{i:02d}.000][INF][QA] {msg}\n"
                   for i, msg in enumerate(messages, 2)).encode("ascii")


class CampaignLogHandoffTest(unittest.TestCase):
    def test_marker_readiness_is_not_closed_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            host, client = root / "host.log", root / "client.log"
            host.write_bytes(
                HEADER + b"[11:00:01.000][INF][NET] Host started on port 48251 nick=Host\n"
            )
            client.write_bytes(
                HEADER + b"[11:00:01.000][INF][NET] Connected to host! Assigned player_id=1\n"
            )
            qa = qa_lines()

            def poll():
                return now[0]

            def first_poll_delay(seconds):
                self.assertEqual(now[0], 0.0, "client markers should be seen on the next poll")
                now[0] += seconds
                append(client, qa)

            now = [0.0]
            self.assertEqual(
                wait_for_logs({"Host": host, "P2": client}, RUN, timeout=1.0,
                              interval=0.25, clock=poll, sleep=first_poll_delay,
                              on_ready=lambda: append(host, qa)),
                (),
            )
            self.assertEqual(now[0], 0.25)

            def assert_verdict(code, verdict):
                result = subprocess.run(
                    [sys.executable, "-B", str(CHECKER), "--run", RUN,
                     "--target", str(TARGET), "--host", str(host),
                     "--client", f"P2={client}"],
                    capture_output=True, text=True, timeout=5,
                )
                detail = result.stdout + result.stderr
                self.assertEqual(result.returncode, code, detail)
                self.assertEqual(result.stdout.strip().splitlines()[-1:], [verdict], detail)

            assert_verdict(1, "PARTIAL")
            append(host, FOOTER)
            assert_verdict(1, "HOST_ONLY")
            append(client, FOOTER)
            assert_verdict(0, "SUCCESS")


if __name__ == "__main__":
    unittest.main()
