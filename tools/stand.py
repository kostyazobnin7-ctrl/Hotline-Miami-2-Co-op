"""Isolated multi-instance test stand for Hotline Miami 2 Co-op Mod.

Usage:
  python tools/stand.py setup [--count 2]
  python tools/stand.py run [--clients 1]
  python tools/stand.py stop
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME_DIR = Path(r"E:\SteamLibrary\steamapps\common\Hotline Miami 2")
INSTANCES_DIR = ROOT / "work" / "instances"
PIDS_FILE = ROOT / "work" / "pids.json"
WINMM_DLL = ROOT / "build_x86" / "Release" / "winmm.dll"
EXE_NAME = "HotlineMiami2.exe"


def setup_instances(count: int):
    if not GAME_DIR.exists():
        sys.exit(f"Game directory not found: {GAME_DIR}")
    if not WINMM_DLL.exists():
        sys.exit(f"Built winmm.dll not found: {WINMM_DLL}. Run tools/build.py first.")

    for i in range(1, count + 1):
        inst = INSTANCES_DIR / f"p{i}"
        inst.mkdir(parents=True, exist_ok=True)
        for item in GAME_DIR.iterdir():
            dst = inst / item.name
            if item.is_dir():
                if not dst.exists():
                    shutil.copytree(item, dst)
            else:
                if item.suffix.lower() == ".wad":
                    if not dst.exists():
                        p1_wad = INSTANCES_DIR / "p1" / item.name
                        try:
                            os.symlink(item, dst)
                        except OSError:
                            if i > 1 and p1_wad.exists():
                                try:
                                    os.link(p1_wad, dst)
                                    continue
                                except OSError:
                                    pass
                            print(f"Copying {item.name} to {inst} (symlink unavailable)...")
                            shutil.copy2(item, dst)
                else:
                    shutil.copy2(item, dst)
        shutil.copy2(WINMM_DLL, inst / "winmm.dll")
        # Ensure steam_appid.txt exists for local standalone launch if needed
        appid_file = inst / "steam_appid.txt"
        if not appid_file.exists():
            appid_file.write_text("274170\n", encoding="utf-8")
        print(f"Prepared instance p{i} at {inst}")


def stop_all():
    if PIDS_FILE.exists():
        try:
            procs = json.loads(PIDS_FILE.read_text(encoding="utf-8"))
            for p in procs:
                subprocess.call(["taskkill", "/PID", str(p["pid"]), "/F"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except Exception:
            pass
        PIDS_FILE.unlink(missing_ok=True)

    inst_str = str(INSTANCES_DIR)
    subprocess.call([
        "powershell", "-NoProfile", "-Command",
        f"Get-Process 'HotlineMiami2' -ErrorAction SilentlyContinue | "
        f"Where-Object {{ $_.Path -like '{inst_str}*' }} | Stop-Process -Force"
    ])


def run_instances(clients: int):
    stop_all()
    time.sleep(0.5)
    flags = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP
    procs = []
    for i in range(1, clients + 2):
        inst = INSTANCES_DIR / f"p{i}"
        exe = inst / EXE_NAME
        if not exe.exists():
            sys.exit(f"Instance not set up: {inst}. Run 'python tools/stand.py setup' first.")
        shutil.copy2(WINMM_DLL, inst / "winmm.dll")
        role = ["-coop_host"] if i == 1 else ["-coop_join", "127.0.0.1"]
        args = [str(exe)] + role + ["-coop_port", "47800"]
        p = subprocess.Popen(args, cwd=inst, creationflags=flags)
        procs.append({"pid": p.pid, "inst": str(inst)})
        print(f"Started p{i}: pid={p.pid} {' '.join(role)}")
        time.sleep(1.5)
    PIDS_FILE.parent.mkdir(parents=True, exist_ok=True)
    PIDS_FILE.write_text(json.dumps(procs, indent=1), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    su = sub.add_parser("setup")
    su.add_argument("--count", type=int, default=2)
    rn = sub.add_parser("run")
    rn.add_argument("--clients", type=int, default=1, choices=[1, 2, 3])
    sub.add_parser("stop")
    a = ap.parse_args()
    if a.cmd == "setup":
        setup_instances(a.count)
    elif a.cmd == "run":
        run_instances(a.clients)
    else:
        stop_all()


if __name__ == "__main__":
    main()
