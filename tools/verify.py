#!/usr/bin/env python3
"""Local checks only. Never print source URLs, private settings or request headers."""

import argparse
import datetime as dt
import gzip
import http.client
import json
import re
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path
from urllib.parse import parse_qs, urlsplit


def settings(path):
    return dict(
        line.strip().split("=", 1)
        for line in path.read_text().splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    )


def require(ok, label):
    if not ok:
        raise AssertionError(label)


def get(host, port, path, limit=None, expect=200):
    c = http.client.HTTPConnection(host, port, timeout=20)
    try:
        c.request("GET", path)
        r = c.getresponse()
        require(r.status == expect, f"HTTP {r.status}, expected {expect}")
        return r.read(limit)
    finally:
        c.close()


def inspect_video(host, port, path):
    """Wait for stream headers if the first burst starts inside a GOP."""
    c = http.client.HTTPConnection(host, port, timeout=20)
    try:
        c.request("GET", path)
        r = c.getresponse()
        require(r.status == 200, f"HTTP {r.status}, expected 200")
        data = bytearray()
        codecs = []
        for packets in (25000, 75000, 100000, 100000):
            chunk = r.read(188 * packets)
            if not chunk:
                break
            data.extend(chunk)
            cmd = [
                "ffprobe",
                "-v",
                "quiet",
                "-f",
                "mpegts",
                "-probesize",
                str(len(data)),
                "-analyzeduration",
                "30000000",
                "-show_entries",
                "stream=codec_name,width,height",
                "-of",
                "json",
                "pipe:0",
            ]
            result = subprocess.run(
                cmd, input=bytes(data), capture_output=True, timeout=15, check=False
            )
            if result.returncode:
                continue
            codecs = json.loads(result.stdout).get("streams", [])
            if any(stream.get("width") and stream.get("height") for stream in codecs):
                return data, codecs
        raise AssertionError("video dimensions unavailable in sample")
    finally:
        c.close()


def catchup_query(choices, now, max_duration):
    """Pick a finished XMLTV interval, never a live fallback."""
    target = now - dt.timedelta(hours=2)
    finished = [
        (a, b) for a, b in choices
        if a < b <= now and (b - a).total_seconds() <= max_duration
    ]
    if not finished:
        return None
    # Prefer the programme at the target, then the closest earlier one.
    start, stop = max(finished, key=lambda pair: (
        pair[0] <= target < pair[1], pair[1] <= target, pair[1]
    ))
    local = "%Y%m%d%H%M%S"
    return "&b=%s&e=%s&d=%d" % (
        start.astimezone(now.tzinfo).strftime(local),
        stop.astimezone(now.tzinfo).strftime(local),
        int((stop - start).total_seconds()),
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-C", type=Path, default=Path.home() / ".config/iptv-gateway")
    ap.add_argument(
        "--full", action="store_true", help="exercise every advertised stream"
    )
    ap.add_argument(
        "--probe", default="", help="comma-separated platform numbers for ffprobe"
    )
    ap.add_argument("--expected", type=int)
    ap.add_argument("--catchup", type=int)
    ap.add_argument("--expected-logos", type=int)
    ap.add_argument(
        "--advertised",
        action="store_true",
        help="connect to advertised local addresses as well as loopback",
    )
    args = ap.parse_args()
    cfg = settings(args.C / "defaults.conf")
    tok = (args.C / "viewer.token").read_text().strip()
    direct = cfg.get("logo_mode") == "direct"
    probes = [n for n in args.probe.split(",") if n]
    now = dt.datetime.now(dt.timezone(dt.timedelta(minutes=int(cfg["utc_offset"]))))
    issues = []
    skipped = 0
    reference = None
    for ver, addr in [(4, "127.0.0.1"), (6, "::1")]:
        port = int(cfg["port" + str(ver)])
        external = cfg.get(f"public_base{ver}")
        mode = cfg.get(f"access{ver}")
        gated = mode in ("token", "lan_token") if mode else ver == 6 or bool(external)
        if mode == "wan_token":
            external = ""  # Probes connect via loopback.
        suffix = "?token=" + tok if gated else ""
        if gated:
            for path in ("/playlist-v6.m3u", "/health", "/epgiptv.gz", "/tv6?ch=1"):
                get(addr, port, path, expect=401)
                get(
                    addr,
                    port,
                    path + ("&" if "?" in path else "?") + "token=invalid",
                    expect=401,
                )
        health = json.loads(get(addr, port, "/health" + suffix))
        require(
            health["ok"] and not health["source_error"] and not health["epg_fail"],
            "health",
        )
        if args.expected:
            require(health["channels"] == args.expected, "channel count")
        if args.catchup is not None:
            require(health["catchup"] == args.catchup, "replay count")
        lines = get(addr, port, f"/playlist-v{ver}.m3u" + suffix).decode().splitlines()
        require(len(lines) == 1 + health["channels"] * 2, "playlist length")
        guide = re.search(r'url-tvg="([^"]+)"', lines[0])[1]
        advertised = urlsplit(guide).hostname
        if args.advertised and not external:
            addr = advertised

        def path(url):
            u = urlsplit(url)
            if external:
                require(
                    u.scheme + "://" + u.netloc == external, "unexpected external URL"
                )
            else:
                require(
                    u.scheme == "http" and u.port == port and u.hostname == advertised,
                    "unexpected URL",
                )
                require((":" in u.hostname) == (ver == 6), "wrong address family")
            require(
                parse_qs(u.query).get("token") == ([tok] if gated else None),
                "wrong access parameters",
            )
            return u.path + ("?" + u.query if u.query else "")

        xml = gzip.decompress(get(addr, port, path(guide)))
        require(
            xml == get(addr, port, "/epgiptv.xml" + suffix), "XML and gzip mismatch"
        )
        root = ET.fromstring(xml)
        xmlids = {r.get("id") for r in root.findall("channel")}
        programmes = root.findall("programme")
        require(len(programmes) == health["epg_progs"], "programme count")
        boundaries = {}
        for programme in programmes:
            try:
                start = dt.datetime.strptime(programme.get("start"), "%Y%m%d%H%M%S %z")
                stop = dt.datetime.strptime(programme.get("stop"), "%Y%m%d%H%M%S %z")
            except (TypeError, ValueError):
                continue
            boundaries.setdefault(programme.get("channel"), []).append((start, stop))
        icons = {
            c.get("id"): c.find("icon").get("src")
            for c in root.findall("channel")
            if c.find("icon") is not None
        }
        for url in icons.values():
            if direct:
                require(
                    urlsplit(url).scheme == "http" and tok not in url,
                    "invalid direct XML icon",
                )
            else:
                path(url)
        rows = {}
        logos = 0
        for tag, raw in zip(lines[1::2], lines[2::2]):
            attrs = dict(re.findall(r'([\w-]+)="([^"]*)"', tag))
            no = parse_qs(urlsplit(raw).query)["ch"][0]
            require(no not in rows and attrs["tvg-id"] in xmlids, "channel id mismatch")
            rows[no] = (
                path(raw),
                attrs["tvg-id"],
                attrs["tvg-name"],
                "catchup" in attrs,
            )
            if "tvg-logo" in attrs:
                url = attrs["tvg-logo"]
                if (
                    cfg.get("catalogue", "tianjin") == "tianjin"
                    and not cfg.get("xmltv")
                    or attrs["tvg-id"] in icons
                ):
                    require(icons.get(attrs["tvg-id"]) == url, "XML/M3U icon mismatch")
                if direct:
                    require(
                        urlsplit(url).scheme == "http"
                        and urlsplit(url).hostname
                        and tok not in url,
                        "invalid direct logo",
                    )
                else:
                    logo = get(addr, port, path(url))
                    require(
                        logo.startswith((b"\x89PNG", b"\xff\xd8\xff")), "logo signature"
                    )
                logos += 1
        after = json.loads(get(addr, port, "/health" + suffix))
        if args.expected_logos is not None:
            require(logos == args.expected_logos, "logo count")
        if direct:
            require(
                not after["image_count"] and not after["image_bytes"],
                "unexpected direct cache",
            )
        print(
            "direct links only" if direct else "verified images",
            after["image_count"],
            "cached,",
            after["image_bytes"],
            "bytes",
        )
        require(set(probes) <= set(rows), "unknown probe channel")
        compact = {k: v[1:] for k, v in rows.items()}
        if reference is not None:
            require(compact == reference, "v4/v6 catalogue differs")
        reference = compact
        print(
            f"v{ver}: channels={len(rows)} logos={logos} guide={len(xmlids)} programmes={len(programmes)}",
            flush=True,
        )
        for replay in (False, True):
            selected = [k for k, v in rows.items() if not replay or v[-1]]
            if replay:
                require(len(selected) == health["catchup"], "missing catchup tags")
                if not selected:
                    print(f"v{ver} replay SKIP (no archive source)", flush=True)
                    continue
            if not args.full:
                selected = list(
                    dict.fromkeys(selected[:1] + [n for n in probes if n in selected])
                )
            ok = untested = 0
            for no in selected:
                try:
                    probe = no in probes and ver == 4
                    target, channel_id = rows[no][:2]
                    if replay:
                        query = catchup_query(
                            boundaries.get(channel_id, ()), now, int(cfg["max_duration"])
                        )
                        if query is None:
                            print(f"v{ver} replay SKIP {no}: no completed programme", flush=True)
                            untested += 1
                            continue
                        target += query
                    if probe:
                        data, codecs = inspect_video(addr, port, target)
                        print(no, "replay" if replay else "live", codecs, flush=True)
                    else:
                        data = get(addr, port, target, 188 * 1000)
                    require(
                        len(data) >= 188000 and all(x == 71 for x in data[::188]),
                        "TS sync",
                    )
                    ok += 1
                except Exception as exc:
                    result = (
                        str(exc)
                        if isinstance(exc, AssertionError)
                        else type(exc).__name__
                    )
                    issues.append((ver, no, replay, result))
                    print("FAILED", issues[-1], flush=True)
                time.sleep(0.12)
            skipped += untested
            print(
                f"v{ver} {'replay' if replay else 'live'} {ok}/{len(selected)}"
                f" failed={len(selected) - ok - untested} untested={untested}",
                flush=True,
            )
    require(not issues, "playback errors")
    require(not skipped, "incomplete replay coverage")
    print("PASS")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(
            "FAIL",
            str(exc) if isinstance(exc, AssertionError) else type(exc).__name__,
            file=sys.stderr,
        )
        sys.exit(1)
