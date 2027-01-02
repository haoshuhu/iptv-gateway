#!/usr/bin/env python3
"""Manage just this gateway's LaunchAgent in the current GUI session."""

import argparse
import json
import os
import platform
import plistlib
import re
import subprocess
import tempfile
import time
from pathlib import Path

home = Path.home()
ap = argparse.ArgumentParser()
ap.add_argument(
    "action", choices=["preflight", "install", "start", "stop", "restart", "status", "uninstall"]
)
ap.add_argument("--profile", choices=["default", "tj"], default="default")
ap.add_argument(
    "--enroll", metavar="SHA1",
    help="首次绑定或更换本机钥匙串中的代码签名证书指纹，仅限有人值守的 install",
)
options = ap.parse_args()
if options.enroll and (options.action != "install" or not re.fullmatch("[0-9a-fA-F]{40}", options.enroll)):
    ap.error("--enroll 仅用于 install，需提供 40 位证书指纹")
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


names = ("iptv-gateway", "rtp2httpd")
signer = home / ".local/share" / name_root / "signing.sha1"


def requirement(path):
    result = subprocess.run(
        ["/usr/bin/codesign", "-d", "-r-", path], capture_output=True, text=True, check=True
    )
    for line in (result.stdout + result.stderr).splitlines():
        if line.startswith(("designated => ", "# designated => ")):
            return line.split("=> ", 1)[1]
    raise SystemExit(f"无法读取 {path.name} 的签名要求，保留现有服务。")


def verify(path, rule=None):
    cmd = ["/usr/bin/codesign", "--verify", "--strict"]
    if rule:
        cmd.append("-R=" + rule)
    if subprocess.run([*cmd, path], capture_output=True).returncode:
        raise SystemExit(f"{path.name} 签名或升级身份不匹配，未停止服务。")


def prepare(stage):
    # Only sign private staging copies. The public release and local build stay intact.
    fingerprint = options.enroll
    if not fingerprint and signer.exists():
        fingerprint = signer.read_text().strip()
        if not re.fullmatch("[0-9a-fA-F]{40}", fingerprint):
            raise SystemExit("已保存的签名指纹无效，未停止服务。")
    for name in names:
        candidate = stage / name
        candidate.write_bytes((source / name).read_bytes())
        candidate.chmod(0o755)
        current = install / name
        if current.is_symlink():
            raise SystemExit(f"拒绝替换符号链接 {name}。")
        if fingerprint:
            identifier = f"{label}.{name}"
            rule = f'identifier "{identifier}" and certificate leaf = H"{fingerprint.upper()}"'
            subprocess.run([
                "/usr/bin/codesign", "--force", "--sign", fingerprint,
                "--identifier", identifier, "-r=designated => " + rule, candidate,
            ], check=True)
            verify(candidate, rule)
        if name == "iptv-gateway" and current.exists() and not options.enroll:
            # The gateway owns both public listeners. The media worker only binds a Unix socket.
            verify(current)
            previous = requirement(current)
            if previous.startswith("cdhash ") and current.read_bytes() != candidate.read_bytes():
                raise SystemExit(
                    "现网使用临时签名，不能确认新版继承入站许可。服务未停止。"
                    "请在电脑旁用 install --enroll <代码签名证书指纹> 首次绑定。"
                )
            verify(candidate, previous)
            verify(current, requirement(candidate))
    if options.enroll:
        print("首次绑定或更换签名，macOS 可能要求确认钥匙串访问及入站连接。", flush=True)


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
    if action not in ("install", "preflight") and not plist.exists():
        raise SystemExit("Install this LaunchAgent first.")
    if action in ("install", "preflight"):
        with tempfile.TemporaryDirectory(prefix="iptv-sign-") as tmp:
            stage = Path(tmp)
            prepare(stage)
            install_staged(stage, action)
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
            for name in names:
                (install / name).unlink(missing_ok=True)
            print("Removed the LaunchAgent and its executables. Private data retained.")


def install_staged(stage, action):
    subprocess.run([stage / "iptv-gateway", "check", "-C", config], check=True)
    if (
        not loaded()
        and not subprocess.run(
            [stage / "iptv-gateway", "status", "-C", config], capture_output=True
        ).returncode
    ):
        raise SystemExit("Stop the manually started gateway before installing.")
    if action == "preflight":
        print("候选程序检查通过，未替换文件或重启服务。")
        return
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
    if options.enroll:
        signer.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    stop()
    for name in names:
        replace(install / name, (stage / name).read_bytes(), 0o755)
    replace(plist, plistlib.dumps(doc), 0o600)
    if options.enroll:
        replace(signer, (options.enroll.upper() + "\n").encode(), 0o600)
    start()


if __name__ == "__main__":
    main()
