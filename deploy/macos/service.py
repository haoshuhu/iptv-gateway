#!/usr/bin/env python3
"""Manage just this gateway's LaunchAgent in the current GUI session."""

import argparse
import json
import os
import platform
import plistlib
import subprocess
import tempfile
import time
from pathlib import Path

home = Path.home()
ap = argparse.ArgumentParser()
ap.add_argument(
    "action", choices=["install", "start", "stop", "restart", "status", "uninstall"]
)
ap.add_argument("--profile", choices=["default", "tj"], default="default")
options = ap.parse_args()
name_root = "iptv-gateway-tj" if options.profile == "tj" else "iptv-gateway"
label = "local." + name_root
domain = f"gui/{os.getuid()}"
job = f"{domain}/{label}"
plist = home / "Library/LaunchAgents" / (label + ".plist")
install = home / ".local/lib" / name_root
config = home / ".config" / name_root
exe = install / "iptv-gateway"
arch = "arm64" if platform.machine() == "arm64" else "amd64"
source = Path(__file__).resolve().parents[2] / "dist" / ("macos-" + arch) / "bin"
args = [str(exe), "run", "-C", str(config)]


def loaded():
    return (
        subprocess.run(["launchctl", "print", job], capture_output=True).returncode == 0
    )


def stop():
    if loaded():
        subprocess.run(["launchctl", "bootout", job], check=True)
        for _ in range(150):
            if not loaded() and not (config / "run/ctl.sock").exists():
                break
            time.sleep(0.1)


def start():
    if not loaded():
        subprocess.run(["launchctl", "bootstrap", domain, plist], check=True)
    for _ in range(240):
        result = subprocess.run(
            [exe, "status", "-C", config], capture_output=True
        )
        if result.returncode == 0:
            try:
                ready = json.loads(result.stdout)
            except ValueError:
                ready = {}
            if ready.get("ok") and ready.get("auth") == "ready":
                print("LaunchAgent running; challenge authentication is ready")
                return
        time.sleep(0.25)
    raise SystemExit(
        "LaunchAgent started but the gateway is not ready. Check auth in status, "
        "the private launch.log and port availability."
    )


def replace(path, content, mode):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temp:
        temp.write(content)
        os.fchmod(temp.fileno(), mode)
    os.replace(temp.name, path)


def main():
    action = options.action
    if platform.system() != "Darwin" or os.getuid() == 0:
        raise SystemExit("Run as a signed-in macOS user.")
    os.umask(0o077)
    if plist.is_symlink() or (
        plist.exists()
        and plistlib.loads(plist.read_bytes()).get("ProgramArguments") != args
    ):
        raise SystemExit("LaunchAgent path is already in use.")
    if not plist.exists() and loaded():
        raise SystemExit("LaunchAgent name is already in use.")
    if action != "install" and not plist.exists():
        raise SystemExit("Install this LaunchAgent first.")
    if action == "install":
        subprocess.run([source / "iptv-gateway", "check", "-C", config], check=True)
        if (
            not loaded()
            and not subprocess.run(
                [source / "iptv-gateway", "status", "-C", config], capture_output=True
            ).returncode
        ):
            raise SystemExit("Stop the manually started gateway before installing.")
        install.mkdir(mode=0o700, parents=True, exist_ok=True)
        plist.parent.mkdir(parents=True, exist_ok=True)
        log = config / "launch.log"
        log.touch(mode=0o600, exist_ok=True)
        log.chmod(0o600)
        doc = dict(
            Label=label,
            ProgramArguments=args,
            KeepAlive=True,
            RunAtLoad=True,
            StandardOutPath=str(log),
            StandardErrorPath=str(log),
            Umask=0o077,
            ThrottleInterval=10,
            ExitTimeOut=30,
        )
        stop()
        for name in ("iptv-gateway", "rtp2httpd"):
            replace(install / name, (source / name).read_bytes(), 0o755)
        replace(plist, plistlib.dumps(doc), 0o600)
        start()
    elif action == "status":
        if not loaded():
            raise SystemExit("LaunchAgent stopped")
        subprocess.run([exe, "status", "-C", config], check=True)
    else:
        if action in ("stop", "restart", "uninstall"):
            stop()
        if action in ("start", "restart"):
            start()
        if action == "uninstall":
            plist.unlink()
            for name in ("iptv-gateway", "rtp2httpd"):
                (install / name).unlink(missing_ok=True)
            print("Removed the LaunchAgent and its executables. Private data retained.")


if __name__ == "__main__":
    main()
