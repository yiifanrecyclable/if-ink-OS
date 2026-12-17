#!/usr/bin/env python3
"""Install, inspect or remove the macOS user preview service."""

import argparse
import os
from pathlib import Path
import plistlib
import signal
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
LABEL = "top.revcloud.pico-preview"
DOMAIN = f"gui/{os.getuid()}"
AGENT = Path.home() / "Library/LaunchAgents" / f"{LABEL}.plist"
LOGS = Path.home() / "Library/Logs/PicoPreview"
SUPPORT = Path.home() / "Library/Application Support/PicoPreview"
APP = SUPPORT / "Pico Preview.app"
APP_EXEC = APP / "Contents/MacOS/PicoPreview"


def launchctl(*args, check=True):
    return subprocess.run(["/bin/launchctl", *args], check=check)


def build_launcher():
    """Build a local app so macOS can associate external-volume access with it."""
    APP_EXEC.parent.mkdir(parents=True, exist_ok=True)
    info = {
        "CFBundleIdentifier": LABEL,
        "CFBundleName": "Pico Preview",
        "CFBundleExecutable": APP_EXEC.name,
        "CFBundlePackageType": "APPL",
        "CFBundleVersion": "1",
        "LSUIElement": True,
        "NSRemovableVolumesUsageDescription": "Pico Preview needs the project on your external disk.",
        "NSNetworkVolumesUsageDescription": "Pico Preview needs the project on your mounted disk.",
        "PicoWatchdogPath": str(ROOT / "tools/simulator/preview_watchdog.py"),
        "PicoPythonPath": sys.executable,
        "PicoLogPath": str(LOGS / "preview.log"),
    }
    (LOGS / "preview.log").touch(exist_ok=True)
    with (APP / "Contents/Info.plist").open("wb") as stream:
        plistlib.dump(info, stream)
    subprocess.run([
        "/usr/bin/clang", "-fobjc-arc", "-framework", "AppKit", "-framework", "Foundation",
        str(ROOT / "tools/simulator/preview_launcher.m"), "-o", str(APP_EXEC),
    ], check=True)
    subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", str(APP)], check=True)


def stop_launcher():
    """Stop only the installed preview app, if it is running."""
    listing = subprocess.run(
        ["/bin/ps", "-axo", "pid=,uid=,command="], capture_output=True, text=True,
    ).stdout
    for line in listing.splitlines():
        fields = line.strip().split(maxsplit=2)
        if len(fields) == 3 and fields[1] == str(os.getuid()) and fields[2] == str(APP_EXEC):
            os.kill(int(fields[0]), signal.SIGTERM)


def take_over_preview():
    """Stop only a matching manually started server in this checkout."""
    result = subprocess.run(
        ["/usr/sbin/lsof", "-nP", "-t", "-iTCP:8765", "-sTCP:LISTEN"],
        capture_output=True, text=True,
    )
    for pid in result.stdout.split():
        command = subprocess.run(
            ["/bin/ps", "-p", pid, "-o", "uid=,command="], capture_output=True, text=True,
        ).stdout.strip().split(maxsplit=1)
        cwd = subprocess.run(
            ["/usr/sbin/lsof", "-a", "-p", pid, "-d", "cwd", "-Fn"],
            capture_output=True, text=True,
        ).stdout.splitlines()
        if (len(command) == 2 and command[0] == str(os.getuid())
                and command[1].endswith("tools/simulator/server.py --port 8765")
                and f"n{ROOT}" in cwd):
            print(f"Stopping the matching manual preview (PID {pid})", flush=True)
            os.kill(int(pid), signal.SIGTERM)
        else:
            print(f"Leaving unrelated listener PID {pid} untouched", flush=True)


def install(take_over):
    AGENT.parent.mkdir(parents=True, exist_ok=True)
    LOGS.mkdir(parents=True, exist_ok=True)
    launchctl("bootout", f"{DOMAIN}/{LABEL}", check=False)
    stop_launcher()
    build_launcher()
    config = {
        "Label": LABEL,
        "ProgramArguments": ["/usr/bin/open", "-g", "-j", "-W", "-a", str(APP)],
        "WorkingDirectory": str(SUPPORT),
        "RunAtLoad": True,
        "KeepAlive": True,
        "ThrottleInterval": 10,
        "StandardOutPath": str(LOGS / "preview.log"),
        "StandardErrorPath": str(LOGS / "preview-error.log"),
    }
    temporary = AGENT.with_suffix(".plist.tmp")
    with temporary.open("wb") as stream:
        plistlib.dump(config, stream)
    temporary.replace(AGENT)
    launchctl("bootstrap", DOMAIN, str(AGENT))
    if take_over:
        take_over_preview()
    print(f"Installed {AGENT}\nLogs: {LOGS}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("install", "status", "uninstall"))
    parser.add_argument("--take-over", action="store_true", help="Stop a matching manually started preview")
    args = parser.parse_args()
    if args.action == "install":
        install(args.take_over)
    elif args.action == "status":
        launchctl("print", f"{DOMAIN}/{LABEL}")
    else:
        launchctl("bootout", f"{DOMAIN}/{LABEL}", check=False)
        stop_launcher()
        AGENT.unlink(missing_ok=True)
        print("Preview service removed")


if __name__ == "__main__":
    main()
