#!/usr/bin/env python3
"""Merge private channel data and optional additions without hard-coded stations."""

import argparse
import json
import os
import re
import tempfile
from pathlib import Path

FIELDS = "number name epg enabled aliases multicast alt_nos group display".split()


def valid(test, reason):
    if not test:
        raise SystemExit(reason)


def lines(file, n):
    for i, line in enumerate(file.read_text().splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        cols = line.split("\t")
        valid(len(cols) == n, f"Expected {n} fields on row {i}")
        yield cols


def save(path, data):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        f.write(data.encode())
    os.replace(f.name, path)


def table(rows):
    return "".join("\t".join(r) + "\n" for r in rows)


def main():
    os.umask(0o077)
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="action", required=True)
    imp = sub.add_parser("import")
    imp.add_argument("--channels", type=Path, required=True)
    imp.add_argument("--logos", type=Path)
    imp.add_argument("--output", type=Path, required=True)
    build = sub.add_parser("build")
    build.add_argument("inputs", nargs="+", type=Path)
    build.add_argument("--out-dir", type=Path, required=True)
    build.add_argument("--expected", type=int)
    args = ap.parse_args()
    data = []
    if args.action == "import":
        data = [dict(zip(FIELDS, r)) for r in lines(args.channels, 9)]
        if args.logos:
            logo = {}
            for no, path, kind, name in lines(args.logos, 4):
                valid(no not in logo, "Duplicate logo")
                logo[no] = (path, kind, name)
            for item in data:
                ref = logo.pop(item["number"], None)
                valid(ref and ref[2] == item["name"], "Missing or mismatched logo")
                item.update(logo=ref[0], kind=ref[1])
            valid(not logo, "Orphan logo")
    else:
        for path in args.inputs:
            data.extend(json.loads(path.read_text()))
        valid(
            args.expected is None or len(data) == args.expected, "Unexpected row count"
        )
    valid(0 < len(data) <= 512, "Expected 1 to 512 channels")
    for r in data:
        if "alt_nos" not in r and "replay" in r:
            r["alt_nos"] = r.pop("replay")
        valid(
            all(
                isinstance(r.get(k), str) and not re.search(r"[\t\r\n]", r[k])
                for k in FIELDS + (["logo", "kind"] if "logo" in r else [])
            ),
            "Missing fields or invalid separators",
        )
        valid(
            re.fullmatch(r"[\w.-]{1,15}", r["number"], re.ASCII)
            and re.fullmatch(r"[0-9]{1,15}", r["display"])
            and r["enabled"] in ("0", "1"),
            "Invalid number or enabled flag",
        )
    for k in ("number", "display"):
        valid(len({r[k] for r in data}) == len(data), "Duplicate " + k)
    data.sort(key=lambda r: int(r["display"]))
    if args.action == "import":
        save(args.output, json.dumps(data, ensure_ascii=False, indent=2) + "\n")
    else:
        logos = sorted(
            [
                [r["number"], r["logo"], r["kind"], r["name"]]
                for r in data
                if "logo" in r
            ],
            key=lambda r: (not r[0].isdigit(), int(r[0]) if r[0].isdigit() else r[0]),
        )
        valid(not logos or len(logos) == len(data), "Partial logo mapping")
        if logos:
            save(args.out_dir / "logo-map.tsv", table(logos))
        save(
            args.out_dir / "channels.tsv", table([[r[k] for k in FIELDS] for r in data])
        )
    print(f"Validated {len(data)} channels")


if __name__ == "__main__":
    main()
