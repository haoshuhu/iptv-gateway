#!/usr/bin/env python3
"""Check project history, index, tracked files and release packages without printing matches."""

import hashlib
import io
import os
import re
import subprocess
import tarfile
from pathlib import Path

os.chdir(Path(__file__).resolve().parents[1])


def git(*args):
    return subprocess.check_output(["git", *args])


# Only the reviewed platform origin and the exact curated mapping are public.
table = Path("src/platform/stations.inc").read_bytes()
origin = re.search(
    rb'^#define ORIGIN "([^"]+)"', Path("src/platform/tianjin.c").read_bytes(), re.M
)[1]
if (
    hashlib.sha256(table).hexdigest()
    != "53781c7ff4f81d1e011b3a5082d06d5fcfb8d82caa95d40fe4d7b9516d7e6687"
    or hashlib.sha256(origin).hexdigest()
    != "39f3e863f0f2cc31b75c0b6952d20ca9c535d7d280244337bc554d1bbffb46ef"
):
    raise SystemExit("Review platform metadata before updating its fingerprints")
public_groups = set(re.findall(rb'"(2[23]\d(?:\.\d+){3}:\d+)"', table))
if len(public_groups) != 133:
    raise SystemExit("Unexpected station data")
for file in ("config/defaults.conf", "config/user.conf.example"):
    raw = Path(file).read_bytes()
    if origin in raw or any(group in raw for group in public_groups):
        raise SystemExit("Platform data in config")
private = set()
devices = set()
# Only these historical blobs contained the previously hardcoded device defaults.
# The index, worktree, packages and all other profile fields are checked independently.
legacy_device_blobs = {
    b"f7e5739e321f1c3e15c6e331ccefccfcf0d2c3f6",
    b"f169d2a8ca0341b0fe367ebb158af1bd5e1a7de5",
    b"69f91e73a93d6210c1097375e076d8c3be0d6a83",
    b"9d0ca11ce1da48f5b71635ffe82b413e217c9ae1",
    b"83f9f9493618672d429756035ab7954afe327b37",
}
legacy_device_defaults = {
    "a1bf67e69c02e4068dddf553f4c0cf1fa99a0f19ac5b939a7429899d8d0259ac",
    "9288c0fc5d477733d8e3ae9217abb1af23101e6542d8db465d120a209e8b1373",
}
home = Path.home()
if len(home.name) >= 6 and home.name not in ("runner", "developer", "ubuntu"):
    private.add(home.name.encode())
# Read the values this machine actually uses, including the legacy stbauth
# source used to fill the private profile.  The audit only prints hit counts.
configs = list(home.glob(".config/iptv-gateway*/user.conf"))
legacy = home / "iptv-tj/etc/stbauth/config"
if legacy.is_file():
    configs.append(legacy)
secret_fields = {
    "access_token", "viewer_token", "user_id", "stbid", "mac", "lan_ip",
    "stb_ip", "easip", "networkid", "serterminalno", "des_key", "suffix6",
    "host4", "host6", "playlist", "index_url", "day_url", "xmltv", "channels",
    "public_base4", "public_base6",
}
for cfg in configs:
    for line in cfg.read_text().splitlines():
        k, _, v = line.partition("=")
        k = k.strip()
        v = v.strip()
        if k in {"stbtype", "stb_ua"} and v:
            devices.add(v.encode())
        if k in secret_fields and len(v) >= 4 and v not in {
            "127.0.0.1", "https://tv.example.org", "https://tv.example.org:35443",
            "10.2.36.20", "61.181.151.85", "61.240.8.81", "61.240.8.80",
        }:
            if k not in {"index_url", "day_url"} or not v.encode().startswith(
                origin + b"/pub/"
            ):
                private.add(v.encode())
for token_file in home.glob(".config/iptv-gateway*/viewer.token"):
    value = token_file.read_text().strip()
    if value:
        private.add(value.encode())

rules = {
    "home path": rb"/Users/[a-zA-Z0-9_.-]+/",
    "private IPv4": rb"(?<![\d.])(?:192\.168|10\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}\b",
    "hardware address": rb"(?<![\da-f])(?:[\da-f]{2}:){5}[\da-f]{2}(?![\da-f])",
    "embedded credential": rb"(?:token|password|jsessionid|authenticator|cookie)[ \t]*[=:][ \t]*[a-z0-9_.-]{16,}",
    "private key": rb"-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----",
    "multicast source": rb"\b(?:23[2-9]|22[4-9])(?:\.\d{1,3}){3}:\d+",
}
patterns = {name: re.compile(expr, re.I) for name, expr in rules.items()}
bad = 0


def scan(label, data, *, legacy_device=False):
    global bad
    redacted = data.replace(origin, b"<platform>")
    for allowed in (b"10.2.36.20", b"61.181.151.85", b"61.240.8.81", b"61.240.8.80"):
        redacted = redacted.replace(allowed, b"<operator>")
    # Allow only the published examples with their literal documentation
    # context. The independent comparison against local data still uses data.
    for public_example in (
        r"家庭网段示例为 192\.168\.18\.x。",
        r"家庭网段例子是 192\.168\.18\.x，机顶盒地址示例 lan_ip=192\.168\.18\.47。",
        r"家庭地址示例是 §192\.168\.18\.47§，".replace("§", chr(96)),
        r"lan_ip=192\.168\.18\.47(?=\n\n# 【机顶盒网卡地址】)",
        r"模板中的机顶盒地址示例为 192\.168\.18\.10。",
        r"网段中的地址，示例 192\.168\.18\.10(?= \|)",
        r"算例为 192\.168\.18\.10。这里填机顶盒自己的地址",
        r"lan_ip=192\.168\.18\.10(?=\n\n# 【机顶盒网卡地址】)",
        r'    lan_ip="192\.168\.18\.10",',
        r"MAC 带冒号，如 00:11:22:33:44:55",
        r"算例为 001122334455，程序组装签名原文时转为 00:11:22:33:44:55。",
        r"12345678\$@@000000020261204120000123456789\$000000000000\$"
        r"CC0000000000000000000000000000AB\$192\.168\.18\.10\$00[:]11[:]22[:]33[:]44[:]55\$\$CTC",
        r"Set-Cookie: JSESSIONID=0123456789ABCDEF0123456789ABCDEF; Path=/iptvepg; HttpOnly",
        r"示例 host4=192\.168\.18\.200。",
        r"填 lan=192\.168\.18\.0/24。",
        r"# 示例，下面两行替换原有配置\nhost4=192\.168\.18\.200\nlan=192\.168\.18\.0/24\n```",
        r"电视用 `http://192\.168\.18\.200:31090/playlist\.m3u`，",
    ):
        redacted = re.sub(public_example.encode(), b"<documented example>", redacted)
    hits = [
        name
        for name, rule in patterns.items()
        if any(
            name != "multicast source" or m.group() not in public_groups
            for m in rule.finditer(redacted)
        )
    ]
    if any(s in data for s in private):
        hits.append("local profile")
    if any(
        value in data and not (legacy_device and hashlib.sha256(value).hexdigest() in legacy_device_defaults)
        for value in devices
    ):
        hits.append("local device")
    if hits:
        bad += 1
        print("REVIEW", label, ",".join(hits))


def archive(data, label):
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tf:
        for entry in tf:
            scan(label, entry.name.encode() + entry.linkname.encode())
            if not entry.isfile():
                continue
            raw = tf.extractfile(entry).read()
            if entry.name.endswith(".tar.gz"):
                archive(raw, label)
            else:
                scan(label, raw)


objects = set()
for row in git("rev-list", "--objects", "--all").splitlines():
    objects.add(row.split()[0])
for entry in git("ls-files", "-sz").split(b"\0"):
    if not entry:
        continue
    meta, name = entry.split(b"\t", 1)
    mode, oid, _ = meta.split()
    if mode == b"160000":
        continue
    objects.add(oid)
    if oid in legacy_device_blobs:
        scan("index " + os.fsdecode(name), git("cat-file", "-p", oid))
    file = Path(os.fsdecode(name))
    if file.is_file():
        scan("working file " + str(file), file.read_bytes())
    if (
        file.suffix in (".tsv", ".m3u", ".pcap", ".ipk", ".gz", ".plist")
        or file.name in ("user.conf", "viewer.token", "cookie", "sids", "usertoken")
        or (file.name == "config" and file.parent.name == "stbauth")
        or file.name.endswith(".private.json")
    ):
        raise SystemExit("Private or generated file in the index")
# Three reviewed unit-test blobs contain a synthetic RTP destination passed
# to a local socketpair. Keep scanning all other bytes and all new revisions.
cold_worker_fixtures = {
    b"ee75ec6d22c8e71cbf16db36b84884c35a44af31",
    b"fede19a97de502127721aa4309263f1bd4d85e5c",
    b"48e5fcd76be826b72fe668ee5ec026780d1b0531",
}

for oid in objects:
    data = git("cat-file", "-p", oid)
    if oid in cold_worker_fixtures:
        data = re.sub(rb"rtp://239\.0\.0\.1:1234", b"<mock stream>", data, count=1)
    scan(
        "object " + oid.decode()[:10],
        data,
        legacy_device=oid in legacy_device_blobs,
    )
count = 0
for f in Path("dist").rglob("*"):
    if not f.is_file():
        continue
    count += 1
    if f.suffix == ".ipk" or f.name.endswith(".tar.gz"):
        archive(f.read_bytes(), str(f))
    else:
        scan(str(f), f.read_bytes())
if bad:
    raise SystemExit("Review indicated objects before sharing")
print(
    f"PASS: {len(objects)} Git objects, tracked files and {count} release files (including nested IPK contents)"
)
