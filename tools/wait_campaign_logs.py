"""Wait for evidence-capture markers in independent local HM2 Co-op logs."""
import argparse
import hashlib
import math
import os
from pathlib import Path
import re
import stat
import sys
import time
from typing import NamedTuple


ROLES = ("Host", "P2", "P3", "P4")
MAX_LOG_BYTES = 16 * 1024 * 1024
TIMESTAMP = rb"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}"
OPEN_LINE = re.compile(rb"=== HM2 Co-op Log Started \(" + TIMESTAMP + rb"\) ===\r?\n")
QA_PREFIX = rb"\[" + TIMESTAMP + rb"\]\[INF\]\[QA\] "
SCRIPT_END = re.compile(QA_PREFIX + rb"Script end\r?\n")
QA_LINE = re.compile(QA_PREFIX + rb"(campaign:[A-Za-z0-9_-]{1,64}:(?:begin|end))\r?\n")
OPEN_PREFIX = b"=== HM2 Co-op Log Started ("
CLOSE_PREFIX = b"=== HM2 Co-op Log Closed ("


class Log(NamedTuple):
    identity: tuple
    header: bytes
    data: bytes


class Baseline(NamedTuple):
    identity: tuple
    header: bytes
    length: int
    digest: bytes


def _digest(data):
    return hashlib.sha256(data).digest()


def _read_log(path):
    try:
        # A non-regular path must never block the observation loop.
        if not stat.S_ISREG(path.stat().st_mode):
            raise ValueError(f"{path}: expected a regular local log file")
        with path.open("rb") as stream:
            info = os.fstat(stream.fileno())
            if not stat.S_ISREG(info.st_mode):
                raise ValueError(f"{path}: expected a regular local log file")
            data = stream.read(MAX_LOG_BYTES + 1)
    except FileNotFoundError:
        return None
    if len(data) > MAX_LOG_BYTES:
        raise ValueError(f"{path}: log exceeds {MAX_LOG_BYTES} bytes")
    header = OPEN_LINE.match(data)
    return Log((info.st_dev, info.st_ino), header[0] if header else b"", data)


def _records(data):
    # Split only on LF. A line still being written is not evidence.
    start = 0
    while True:
        stop = data.find(b"\n", start)
        if stop < 0:
            return
        yield start, data[start:stop + 1]
        start = stop + 1


def _scan(log, cutoff, start_mark, end_mark):
    """Return whether a fresh begin exists and the complete pair is unambiguous."""
    begin = end = closed = invalid = False
    if log is None or not log.header:
        return begin, end
    for offset, line in _records(log.data):
        if line.startswith(OPEN_PREFIX) and offset:
            invalid = True
        if line.startswith(CLOSE_PREFIX):
            if closed or not end:
                invalid = True
            closed = True
        if begin and not end and SCRIPT_END.fullmatch(line):
            invalid = True
        marker = QA_LINE.fullmatch(line)
        if not marker:
            continue
        if marker[1] not in (start_mark, end_mark):
            if begin and not end:
                invalid = True
            continue
        if offset < cutoff or closed:
            invalid = True
        elif marker[1] == start_mark:
            if begin or end:
                invalid = True
            begin = True
        else:
            if not begin or end:
                invalid = True
            end = True
    return begin, begin and end and not invalid


def _snapshot(paths):
    logs = {}
    seen = set()
    for role, path in paths.items():
        log = _read_log(path)
        if log is not None and log.identity[1]:
            if log.identity in seen:
                raise ValueError("the same log file cannot represent two roles")
            seen.add(log.identity)
        logs[role] = log
    return logs


def _validate(paths, run, timeout, interval):
    if not isinstance(run, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", run):
        raise ValueError("run tag must be 1..64 ASCII letters, digits, hyphens or underscores")
    if len(paths) not in (2, 3, 4) or set(paths) != set(ROLES[:len(paths)]):
        raise ValueError("supply Host and contiguous P2 through P4 logs (2–4 total)")
    if not math.isfinite(timeout) or timeout <= 0 or timeout > 86400:
        raise ValueError("timeout must be positive, finite, and at most 86400 seconds")
    if not math.isfinite(interval) or interval < .01 or interval > 10:
        raise ValueError("interval must be between 0.01 and 10 seconds")
    supplied = {role: os.fspath(paths[role]) for role in ROLES[:len(paths)]}
    if os.name == "nt" and any(path.replace("/", "\\").startswith("\\\\") for path in supplied.values()):
        raise ValueError("supply ordinary local log paths, not a UNC or device path")
    resolved = {role: Path(path).resolve() for role, path in supplied.items()}
    if len(set(resolved.values())) != len(resolved):
        raise ValueError("the same log path cannot represent two roles")
    if os.name == "nt" and any(path.drive.startswith("\\\\") for path in resolved.values()):
        raise ValueError("supply local log files, not a UNC share")
    return resolved


def wait_for_logs(paths, run, timeout, interval=.1, *,
                  clock=time.monotonic, sleep=time.sleep, on_ready=None):
    """Return remaining role names after a single shared deadline, () if all ready.

    Start with a new run token before writing any QA markers. A role is ready
    only while its current log contains one complete ordered fresh marker pair.
    """
    started = clock()
    paths = _validate(paths, run, timeout, interval)
    deadline = started + timeout
    token = b"campaign:" + run.encode("ascii") + b":"
    start_mark, end_mark = token + b"begin", token + b"end"
    initial = {}
    claimed = {}
    lost = set()
    for role, log in _snapshot(paths).items():
        if log is None:
            continue
        if log.data and not log.header:
            raise ValueError(f"{role}: expected a complete native log header before monitoring")
        for _, line in _records(log.data):
            marker = QA_LINE.fullmatch(line)
            if marker and marker[1] in (start_mark, end_mark):
                raise ValueError(f"{role}: run tag already present before monitoring; use a new tag")
        initial[role] = Baseline(log.identity, log.header, len(log.data), _digest(log.data))
    if on_ready is not None:
        on_ready()
    pending = tuple(paths)
    while clock() <= deadline:
        logs = _snapshot(paths)
        still_pending = []
        for role, log in logs.items():
            previous = claimed.get(role)
            if previous is not None and (
                log is None or log.identity != previous.identity or log.header != previous.header
                or len(log.data) < previous.length
                or _digest(log.data[:previous.length]) != previous.digest
            ):
                lost.add(role)
            if log is None or role in lost:
                still_pending.append(role)
                continue
            base = initial.get(role)
            cutoff = 0
            if base is not None and base.identity == log.identity and base.header == log.header:
                cutoff = base.length
                if len(log.data) < cutoff or _digest(log.data[:cutoff]) != base.digest:
                    still_pending.append(role)
                    continue
            begun, ready = _scan(log, cutoff, start_mark, end_mark)
            if begun:
                claimed[role] = Baseline(log.identity, log.header, len(log.data), _digest(log.data))
            if not ready:
                still_pending.append(role)
        remaining = deadline - clock()
        if remaining < 0:
            return pending
        pending = tuple(still_pending)
        if not pending or remaining == 0:
            return pending
        sleep(min(interval, remaining))
    return pending


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", required=True, help="new shared run token used by QA scripts")
    parser.add_argument("--timeout", type=float, required=True, help="shared deadline in seconds")
    parser.add_argument("--interval", type=float, default=.1, help="poll interval in seconds")
    parser.add_argument("--log", action="append", required=True, metavar="ROLE=PATH")
    args = parser.parse_args(argv)
    paths = {}
    for value in args.log:
        role, sep, path = value.partition("=")
        if not sep or not role or not path or role in paths:
            parser.error("each --log must be a distinct ROLE=PATH")
        paths[role] = path
    try:
        pending = wait_for_logs(
            paths, args.run, args.timeout, args.interval,
            on_ready=lambda: print("Monitoring registered; begin the new attempt now.", flush=True),
        )
    except (OSError, RuntimeError, ValueError) as exc:
        print(f"Input error: {exc}", file=sys.stderr)
        return 2
    if pending:
        print("Timeout; no complete fresh marker pair: " + ", ".join(pending), file=sys.stderr)
        return 1
    print("All requested roles have fresh QA marker pairs. This is not a gameplay verdict.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
