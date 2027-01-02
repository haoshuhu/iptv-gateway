#!/usr/bin/env python3
"""Refresh a stopped installation's two configuration files, with a private backup."""

import argparse
import getpass
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from verify import settings

FILES = ("defaults.conf", "user.conf")


def migrate_profile(source, target):
    expected = set(settings(target))
    device = {"stbtype", "stb_ua"}
    try:
        present = set(settings(source))
    except ValueError:
        raise SystemExit("user.conf 格式错误，请检查每行是否为 键=值。") from None
    shutil.copyfile(source, target)
    if expected - present != device or present - expected:
        return
    print("检测到九项配置，请按同一台已授权机顶盒的资料补齐两项。")
    with target.open("a", encoding="utf-8") as profile:
        for key, label in (("stbtype", "机顶盒型号"), ("stb_ua", "完整 User-Agent")):
            if sys.stdin.isatty():
                value = getpass.getpass(f"{label}（{key}，输入时隐藏）：")
            else:
                value = sys.stdin.readline().rstrip("\r\n")
            if not value.strip() or not value.isascii() or not value.isprintable():
                raise SystemExit(f"缺少或无法读取 {key}，请在终端重新运行迁移工具。")
            profile.write(f"\n# {label}\n{key}={value.strip()}\n")


def upgrade(exe, root):
    if (
        not root.is_absolute()
        or root.is_symlink()
        or root.stat().st_mode & 0o077
        or root.stat().st_uid != os.getuid()
    ):
        raise SystemExit("配置目录必须由当前用户持有，使用绝对路径、权限 0700。")
    prior = {}
    for name in FILES:
        f = root / name
        if (
            f.is_symlink()
            or not f.is_file()
            or f.stat().st_uid != os.getuid()
            or (name == "user.conf" and f.stat().st_mode & 0o077)
        ):
            raise SystemExit("请检查配置文件属主及私有文件权限。")
        if name == "defaults.conf":
            prior.update(settings(f))
    runtime = prior.get("runtime")
    if runtime in ("auto", "", None):
        runtime = Path("/tmp/iptv-gateway") if root == Path("/etc/iptv-gateway") else root / "run"
        prior["runtime"] = "auto"
    if (Path(runtime) / "ctl.sock").exists():
        raise SystemExit("请先停止这个配置目录对应的实例。")
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        work = Path(tmp)

        def call(op):
            subprocess.run([exe, op, "-C", work], check=True)

        call("init")
        accepted = set(settings(work / "defaults.conf"))
        prior.pop("source_retry", None)
        if "access4" in accepted:
            prior.setdefault("access4", "lan_token" if prior.get("public_base4") else "lan")
            prior.setdefault("access6", "token")
        if "catalogue" not in accepted:
            if prior.get("catalogue", "tianjin") != "tianjin" or any(
                prior.get(k) for k in ("playlist", "xmltv", "channels")
            ):
                raise SystemExit("只支持天津联通官方源。自定义源未迁移，原文件未修改。")
            for key in ("catalogue", "playlist", "xmltv", "channels"):
                prior.pop(key, None)
        if prior.keys() - accepted - {"index_url", "day_url"}:
            raise SystemExit(
                "检测到不支持的字段，已保留原文件。请对照技术说明第八章，请按配置模板核对填写项。"
            )
        migrate_profile(root / "user.conf", work / "user.conf")
        file = work / "defaults.conf"
        lines = []
        for line in file.read_text().splitlines():
            key, sep, _ = line.partition("=")
            if sep and key in prior and not line.startswith("#"):
                line = f"{key}={prior[key]}"
            lines.append(line)
        file.write_text("\n".join(lines) + "\n")
        call("check")
        backup = Path(tempfile.mkdtemp(prefix="backup-", dir=root))
        for name in FILES:
            shutil.copyfile(root / name, backup / name)
            (backup / name).chmod(0o600)
        print("原配置已保存在配置目录下的", backup.name)
        try:
            for name in FILES:
                os.replace(work / name, root / name)
        except OSError:
            for name in FILES:
                shutil.copyfile(backup / name, root / name)
            raise


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("-C", required=True, type=Path)
    ap.add_argument("--exe", type=Path, default=Path("build/release/iptv-gateway"))
    args = ap.parse_args()
    os.umask(0o077)
    upgrade(args.exe.resolve(), args.C)
