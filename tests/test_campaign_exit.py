"""Black-box tests with synthetic HM2 logs; never start the game."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CLI = Path(__file__).resolve().parents[1] / "tools" / "check_campaign_exit.py"
RUN = "s201"
TARGET = 123


def status(room, players, valid=1, found=1, started=1):
    return (
        "QA",
        f"status room={room} valid={valid} player_found={found} "
        "pos=(0.0,0.0) tut(st=0 down=0 body=0 fx=0) at=(0.0,0.0) "
        f"peers={players} started={started} esync=0 raw(kb=0 mouse=0) "
        "focus=1 fg=1 mblk=0 kblk=0 cur=(0,0) view=(0.0,0.0 480x270 vis=1) "
        "csr=(0.0,0.0 found=1) ghost=(0.0,0.0 found=0)"
    )


def log_text(player_id, events, run=RUN, before=(), after=()):
    login = (
        "Host started on port 48251 nick=Host" if player_id == 0
        else f"Connected to host! Assigned player_id={player_id}"
    )
    lines = [
        ("NET", login), *before, ("QA", f"campaign:{run}:begin"),
        *events, ("QA", f"campaign:{run}:end"), *after,
    ]
    return (
        "=== HM2 Co-op Log Started (11:00:00.000) ===\n"
        + "".join(
            f"[11:00:{i:02d}.000][{mod.partition(':')[2] or 'INF'}][{mod.partition(':')[0]}] {msg}\n"
            for i, (mod, msg) in enumerate(lines, 1)
        )
        + "=== HM2 Co-op Log Closed (11:01:00.000) ===\n"
    )


class CampaignExitTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)

    def write(self, name, body):
        path = self.directory / name
        path.write_text(body, encoding="utf-8")
        return path

    def files(self, count=2):
        seq = [status(15, count), status(TARGET, count)]
        host = self.write("Host.log", log_text(0, seq))
        clients = [
            (f"P{i + 1}", self.write(f"P{i + 1}.log", log_text(i, seq)))
            for i in range(1, count)
        ]
        return host, clients

    def invoke(self, host, clients, target=TARGET):
        args = [sys.executable, str(CLI), "--run", RUN, "--target", str(target),
                "--host", str(host)]
        for label, path in clients:
            args.extend(["--client", f"{label}={path}"])
        return subprocess.run(
            args, capture_output=True, text=True, errors="replace", timeout=5
        )

    def assert_rejected(self, result):
        self.assertIn(result.returncode, (1, 2), result.stdout + result.stderr)
        self.assertNotRegex(result.stdout, r"(?m)^SUCCESS\b")
        self.assertNotIn("Traceback", result.stderr)

    def test_complete_groups(self):
        for count in (2, 3, 4):
            with self.subTest(count=count):
                result = self.invoke(*self.files(count))
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertRegex(result.stdout, r"\bSUCCESS\b")

    def test_unproven_peers(self):
        source, target = status(15, 2), status(TARGET, 2)
        cases = {
            "host arrival only": ([source], RUN, (), ()),
            "stale target before begin": ([source], RUN, (target,), ()),
            "target after end": ([source], RUN, (), (target,)),
            "target before source": ([target, source], RUN, (), ()),
            "different run": ([source, target], "s200", (), ()),
            "different destination": ([source, status(124, 2)], RUN, (), ()),
            "intervening room": ([source, status(96, 2), target], RUN, (), ()),
            "invalid snapshot": ([source, status(TARGET, 2, valid=0)], RUN, (), ()),
            "no player": ([source, status(TARGET, 2, found=0)], RUN, (), ()),
            "wrong population": ([source, status(TARGET, 1)], RUN, (), ()),
            "not started": ([source, status(TARGET, 2, started=0)], RUN, (), ()),
            "truncated status": ([source, ("QA", "status room=123")], RUN, (), ()),
            "deferred packet only": ([source, ("FLOW", "Client deferred RoomFlow: "
                                                "15 -> 123 (seq=5)")], RUN, (), ()),
            "forced room": ([source, ("QA", "room -> 123 (written)"), target],
                            RUN, (), ()),
            "forced flow": ([source, ("FLOW", "Client applying RoomFlow: "
                                      "15 -> 123 (seq=5)"), target], RUN, (), ()),
            "successful warp": ([source, ("QA", "warp -> (100.0,100.0) ok=1"),
                                 target], RUN, (), ()),
        }
        for name, (events, run, before, after) in cases.items():
            with self.subTest(name=name):
                host, clients = self.files()
                clients[0][1].write_text(
                    log_text(1, events, run, before, after), encoding="utf-8"
                )
                self.assert_rejected(self.invoke(host, clients))

    def test_pause_is_not_a_campaign_destination(self):
        seq = [status(15, 2), status(96, 2)]
        host = self.write("Host.log", log_text(0, seq))
        client = self.write("P2.log", log_text(1, seq))
        self.assert_rejected(self.invoke(host, [("P2", client)], target=96))

    def test_duplicate_inputs(self):
        host, clients = self.files(3)
        p2, p3 = clients
        for label, roles in (
            ("same label", [p2, (p2[0], p3[1])]),
            ("same file", [p2, (p3[0], p2[1])]),
        ):
            with self.subTest(label=label):
                self.assert_rejected(self.invoke(host, roles))
        p3[1].write_text(log_text(1, [status(15, 3), status(TARGET, 3)]),
                         encoding="utf-8")
        self.assert_rejected(self.invoke(host, clients))

    def test_verdicts(self):
        source = status(15, 2)
        for events, verdict in (
            ([source], "HOST_ONLY"),
            ([source, status(124, 2)], "MISMATCH"),
        ):
            with self.subTest(verdict=verdict):
                host, clients = self.files()
                clients[0][1].write_text(log_text(1, events), encoding="utf-8")
                result = self.invoke(host, clients)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertEqual(result.stdout.splitlines()[-1], verdict)
        host, clients = self.files()
        host.write_text(log_text(0, [source]), encoding="utf-8")
        clients[0][1].write_text(log_text(1, [source]), encoding="utf-8")
        result = self.invoke(host, clients)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.splitlines()[-1], "PARTIAL")

    def test_membership_change_after_source(self):
        source, target = status(15, 2), status(TARGET, 2)
        for slot, channel, notice in (
            (0, "NET", "Client slot 1 left"),
            (0, "NET", "Client joined slot 1: New (127.0.0.1:48252)"),
            (1, "NET", "Host left the session"),
            (1, "NET", "Client connecting to 127.0.0.1:48251"),
            (0, "NET:WRN", "Control backlog exceeded for slot 1"),
        ):
            with self.subTest(notice=notice):
                host, clients = self.files()
                path = host if slot == 0 else clients[0][1]
                path.write_text(
                    log_text(slot, [source, (channel, notice), target]),
                    encoding="utf-8",
                )
                self.assert_rejected(self.invoke(host, clients))

    def test_game_room_event_cannot_replace_status(self):
        source, target = status(15, 2), status(TARGET, 2)
        def changed(room):
            return ("GAME", f"Room changed -> {room} | View0=(0.0,0.0 0x0 vis=0)")

        for events, verdict in (
            ([source, changed(TARGET)], "HOST_ONLY"),
            ([source, changed(TARGET), target], "SUCCESS"),
            ([source, changed(96), target], "MISMATCH"),
            ([source, changed(TARGET), changed(15), target], "MISMATCH"),
        ):
            with self.subTest(events=events):
                host, clients = self.files()
                clients[0][1].write_text(log_text(1, events), encoding="utf-8")
                result = self.invoke(host, clients)
                self.assertEqual(result.returncode, 0 if verdict == "SUCCESS" else 1)
                self.assertEqual(result.stdout.splitlines()[-1], verdict)

    def test_incomplete_capture(self):
        source, target = status(15, 2), status(TARGET, 2)
        normal = log_text(1, [source, target])
        rows = normal.splitlines()
        for body in (
            "\n".join(rows[:-1]),
            "\n".join(rows[:-2] + [rows[-1], rows[-2]]) + "\n",
            log_text(1, [source, target, ("QA", "Script end")]),
        ):
            host, clients = self.files()
            clients[0][1].write_text(body, encoding="utf-8")
            self.assert_rejected(self.invoke(host, clients))

    def test_log_envelope_is_complete(self):
        for role, verdict in (("Host", "PARTIAL"), ("P2", "HOST_ONLY")):
            host, clients = self.files()
            path = host if role == "Host" else clients[0][1]
            header, *body, footer = path.read_bytes().splitlines()
            self.assertTrue(body[-1].endswith(b"campaign:s201:end"))
            for nl in (b"\n", b"\r\n"):
                records = nl.join(body) + nl
                for why, first, last, ok in (
                    ("closed", header + nl, footer + nl, True),
                    ("no header", b"", footer + nl, False),
                    ("extra header", (header + nl) * 2, footer + nl, False),
                    ("short header", header[:-2] + nl, footer + nl, False),
                    ("missing close", header + nl, b"", False),
                    ("no final newline", header + nl, footer, False),
                    ("CR-only end", header + nl, footer + b"\r", False),
                    ("short footer", header + nl, footer[:30] + nl, False),
                    ("bad timestamp", header + nl, footer.replace(b"11:01:00.000", b"11:01:00") + nl, False),
                    ("duplicate close", header + nl, (footer + nl) * 2, False),
                    ("post-close", header + nl, footer + nl + body[0] + nl, False),
                    ("before close", header + nl, b"[11:00:59.000][INF][QA] Script end" + nl + footer + nl, True),
                ):
                    with self.subTest(role=role, nl=nl, why=why):
                        path.write_bytes(first + records + last)
                        result = self.invoke(host, clients)
                        self.assertEqual(result.returncode, 0 if ok else 1,
                                         result.stdout + result.stderr)
                        self.assertEqual(result.stdout.splitlines()[-1],
                                         "SUCCESS" if ok else verdict)

    def test_missing_file(self):
        host, clients = self.files()
        clients[0][1].unlink()
        result = self.invoke(host, clients)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main()
