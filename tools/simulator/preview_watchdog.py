#!/usr/bin/env python3
"""Supervise the loopback preview process for the macOS user agent."""

import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
PORT = 8765
STARTUP_GRACE = 300
CHECK_INTERVAL = 10
MAX_FAILURES = 3
HTTP = urllib.request.build_opener(urllib.request.ProxyHandler({}))
stopping = False


def log(message):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), message, flush=True)


def stop_requested(signum, frame):
    global stopping
    stopping = True


def port_busy():
    with socket.socket() as sock:
        sock.settimeout(1)
        return sock.connect_ex(("127.0.0.1", PORT)) == 0


def healthy():
    try:
        with HTTP.open(f"http://127.0.0.1:{PORT}/", timeout=4) as response:
            return response.status == 200 and b"if-ink OS" in response.read(65536)
    except (OSError, urllib.error.URLError):
        return False


def stop_child(child):
    if child.poll() is not None:
        return
    child.terminate()
    try:
        child.wait(timeout=15)
    except subprocess.TimeoutExpired:
        child.kill()
        child.wait()


def main():
    signal.signal(signal.SIGTERM, stop_requested)
    signal.signal(signal.SIGINT, stop_requested)
    child = None
    waiting = False
    try:
        while not stopping:
            if child is None:
                if port_busy():
                    if not waiting:
                        log("Port 8765 is occupied; waiting without stopping its owner")
                        waiting = True
                    time.sleep(CHECK_INTERVAL)
                    continue
                waiting = False
                log("Starting preview")
                child = subprocess.Popen(
                    [sys.executable, "-u", "tools/simulator/server.py", "--port", str(PORT)],
                    cwd=ROOT,
                    start_new_session=True,
                )
                started = time.monotonic()
                failures = 0
            if child.poll() is not None:
                log(f"Preview exited with status {child.returncode}; restarting")
                child = None
                time.sleep(3)
                continue
            if healthy():
                failures = 0
            elif time.monotonic() - started >= STARTUP_GRACE:
                failures += 1
                if failures >= MAX_FAILURES:
                    log("Preview stopped responding; restarting")
                    stop_child(child)
                    child = None
                    time.sleep(3)
                    continue
            time.sleep(CHECK_INTERVAL)
    finally:
        if child is not None:
            stop_child(child)
        log("Watchdog stopped")


if __name__ == "__main__":
    main()
