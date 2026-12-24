"""Check paired local HM2 QA snapshots; never open a game, save, or socket."""
import argparse
import os
import re
import stat
import sys

ENTRY = re.compile(r"^\[\d{2}:\d{2}:\d{2}\.\d{3}\]\[(INF|WRN|ERR|DBG)\]\[([A-Z]+)\] (.*)$")
STATUS = re.compile(r"status room=(-?\d{1,10}) valid=([01]) player_found=([01]) pos=\([^()]*\) tut\([^()]*\) at=\([^()]*\) peers=(\d{1,2}) started=([01]) esync=\d+ raw\([^()]*\)(?: .*)?")
HOST = re.compile(r"Host started on port \d{1,5} nick=.*")
JOIN = re.compile(r"Connected to host! Assigned player_id=([1-3])")
MEMBERSHIP = re.compile(r"Host left the session|Client slot [1-3] left|Client joined slot [1-3]: .*")
ROOM_CHANGED = re.compile(r"Room changed -> (-?\d{1,10}) \| View0=\([^()]*\)")
STAMP = r"[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}"
OPEN = re.compile(r"=== HM2 Co-op Log Started \(" + STAMP + r"\) ===\r?\n")
CLOSE = re.compile(r"=== HM2 Co-op Log Closed \(" + STAMP + r"\) ===\r?\n")
MENU = {0, 2, 7, 8, 15, 82, 96, 118, 265, 384, 386}


def inspect(stream, role, count, tag, target):
    start, stop = ('campaign:' + tag + ':' + x for x in ('begin', 'end'))
    phase = 0  # 0: before marker, 1: sample window, 2: closed
    identity = None
    seen_close = origin = arrival = target_seen = False
    forced_mode = False
    problem = ''
    wrong = None
    for number, line in enumerate(stream, 1):
        if seen_close:
            return 'PARTIAL', 'data after log close on line %d' % number, identity
        if number == 1:
            if not OPEN.fullmatch(line):
                return 'PARTIAL', 'missing or malformed log header', identity
            continue
        if line.startswith('=== HM2 Co-op Log Started ('):
            return 'PARTIAL', 'multiple log sessions', identity
        if line.startswith('=== HM2 Co-op Log Closed ('):
            if not CLOSE.fullmatch(line):
                return 'PARTIAL', 'malformed or truncated log close on line %d' % number, identity
            seen_close = True
            if phase != 2:
                problem = 'log closed before the complete sample window'
        match = ENTRY.fullmatch(line.rstrip('\r\n'))
        if not match:
            continue
        level, module, msg = match.groups()
        if module == 'NET' and level == 'INF' and phase != 2:
            joined = JOIN.fullmatch(msg)
            if joined or HOST.fullmatch(msg):
                slot = int(joined[1]) if joined else 0
                if identity is not None or phase == 1:
                    problem = 'ambiguous network identity or reconnect'
                identity = slot
        if module == 'QA' and level == 'INF':
            mask = re.fullmatch(r'syncmask=(\d{1,10})', msg)
            if mask:
                forced_mode = bool(int(mask[1]) & 32)
                if phase == 1 and forced_mode:
                    problem = 'forced room overrides enabled'
            if msg == start:
                if phase != 0:
                    problem = 'repeated or misordered start marker'
                if identity is None or (role == 'Host') != (identity == 0):
                    problem = 'missing or incorrect network identity at start'
                if forced_mode:
                    problem = 'forced room overrides enabled at start'
                phase = 1
                continue
            if msg == stop:
                if phase != 1:
                    problem = 'repeated or misordered end marker'
                if not line.endswith('\n'):
                    problem = 'truncated end marker'
                phase = 2
                continue
        if phase != 1:
            continue
        if module == 'NET':
            if level in ('WRN', 'ERR') and (
                'timed out' in msg.lower() or msg.startswith('Control backlog exceeded for slot ')
            ):
                problem = 'network timeout or peer drop in sample window'
            if level == 'INF' and (MEMBERSHIP.fullmatch(msg) or msg.startswith('Client connecting to ')):
                problem = 'network membership changed in sample window'
        if module == 'GAME' and level == 'INF' and origin and msg.startswith('Room changed -> '):
            changed = ROOM_CHANGED.fullmatch(msg)
            if not changed:
                problem = 'unrecognized room change on line %d' % number
            else:
                room = int(changed[1])
                if room == target:
                    target_seen = True  # Never sufficient to set arrival.
                elif (room != 15 or target_seen) and wrong is None:
                    wrong = room
        if module == 'FLOW' and msg.startswith(('Client applying RoomFlow:', 'Client applying StoryEvent::LevelRestart', 'Host restarting team')):
            problem = 'room override or restart in sample window'
        if module != 'QA' or level != 'INF':
            continue
        if msg == 'Script end':
            problem = 'QA script ended before the end marker'
        if msg.startswith(('warp ->', 'room ->', 'campaign:')) or 'TIMEOUT' in msg:
            problem = 'forced move, overlapping marker, or timed-out QA step'
        if not msg.startswith('status '):
            continue
        sample = STATUS.fullmatch(msg)
        if not sample:
            problem = 'unrecognized status on line %d' % number
            continue
        room, valid, player, peers, started = map(int, sample.groups())
        if (valid, player, peers, started) != (1, 1, count, 1):
            problem = 'incomplete player/session/roster status on line %d' % number
        elif not origin:
            if room != 15:
                problem = 'first playable sample is not room 15'
            else:
                origin = True
        elif room == target:
            arrival = target_seen = True
        elif (room != 15 or target_seen) and wrong is None:
            wrong = room
    if phase != 2 or problem:
        return 'PARTIAL', problem or 'missing complete marker pair', identity
    if not seen_close:
        return 'PARTIAL', 'missing complete log close after end marker', identity
    if wrong is not None:
        return 'MISMATCH', 'unexpected observed room %d' % wrong, identity
    if origin and arrival:
        return 'OBSERVED', 'local snapshots 15 -> %d' % target, identity
    return 'PARTIAL', 'missing source or target local snapshot', identity


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--run', required=True, help='unique shared QA marker tag')
    p.add_argument('--target', type=int, required=True, help='independently identified destination room')
    p.add_argument('--host', required=True, metavar='LOG')
    p.add_argument('--client', required=True, action='append', metavar='P2=LOG', help='repeat for P3, P4 as needed')
    a = p.parse_args(argv)
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', a.run):
        p.error('run tag must be 1..64 ASCII letters, digits, underscores or hyphens')
    if not 1 <= a.target <= 2147483647 or a.target in MENU:
        p.error('target must be a positive campaign destination, not a known source, menu, tutorial or pause room')
    files = {'Host': a.host}
    for value in a.client:
        role, sep, path = value.partition('=')
        if not sep or not path or role not in ('P2', 'P3', 'P4') or role in files:
            p.error('each --client must be a distinct P2=LOG, P3=LOG or P4=LOG')
        files[role] = path
    if set(files) != set(('Host', 'P2', 'P3', 'P4')[:len(files)]):
        p.error('client labels must start at P2 and be contiguous')
    results, identities = {}, set()
    try:
        for role, path in files.items():
            if not stat.S_ISREG(os.stat(path).st_mode):
                p.error('input is not a regular file: ' + path)
            # Split only on LF; a torn Windows CRLF is not a complete record.
            with open(path, encoding='utf-8-sig', errors='replace', newline='\n') as stream:
                info = os.fstat(stream.fileno())
                key = (info.st_dev, info.st_ino)
                if key in identities:
                    p.error('the same log file cannot represent two participants')
                identities.add(key)
                results[role] = inspect(stream, role, len(files), a.run, a.target)
    except (OSError, ValueError) as exc:
        p.exit(2, 'input error: %s\n' % exc)
    slots = [value[2] for value in results.values() if value[2] is not None]
    for role, (state, reason, slot) in sorted(results.items()):
        print('%s: %s (%s; slot=%s)' % (role, state, reason, slot))
    states = [value[0] for value in results.values()]
    if len(set(slots)) != len(slots):
        print('duplicate network slot across input logs')
        verdict = 'PARTIAL'
    elif 'MISMATCH' in states:
        verdict = 'MISMATCH'
    elif all(state == 'OBSERVED' for state in states):
        verdict = 'SUCCESS'
    elif results['Host'][0] == 'OBSERVED' and states.count('OBSERVED') == 1:
        verdict = 'HOST_ONLY'
    else:
        verdict = 'PARTIAL'
    print(verdict)
    return 0 if verdict == 'SUCCESS' else 1


if __name__ == '__main__':
    sys.exit(main())
