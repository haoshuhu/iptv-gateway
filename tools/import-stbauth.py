#!/usr/bin/env python3
"""Create a private user.conf from this household's existing stbauth config.

Only the fields used by the challenge exchange are copied.  Session files,
cookies, submit URLs and replay blobs are never read into the destination.
No value is printed.  The destination must be outside the Git work tree and is
written atomically with mode 0600.
"""
import argparse
import os
import tempfile
from pathlib import Path

FIELDS = (
    "user_id", "stbid", "mac", "lan_ip", "stb_ip", "easip", "networkid",
    "serterminalno", "des_key",
)
REPO = Path(__file__).resolve().parents[1]


def parse(path):
    found = {}
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition("=")
        if sep and key.strip() in FIELDS:
            key, value = key.strip(), value.strip()
            if key in found and found[key] != value:
                raise SystemExit(f"duplicate field {key} in source")
            found[key] = value
    missing = [name for name in FIELDS if not found.get(name)]
    if missing:
        raise SystemExit("source is missing required fields: " + ", ".join(missing))
    return found


def render(example, values):
    out = []
    used = set()
    for line in example.splitlines():
        if not line or line.startswith("#"):
            out.append(line)
            continue
        key, sep, _ = line.partition("=")
        if not sep or key not in values or key in used:
            raise SystemExit(f"unexpected template field: {key}")
        out.append(f"{key}={values[key]}")
        used.add(key)
    if used != set(FIELDS):
        raise SystemExit("template field set does not match the challenge field set")
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", required=True, help="existing stbauth/config path")
    ap.add_argument("-C", "--config-dir", required=True,
                    help="private gateway config directory outside this Git checkout")
    args = ap.parse_args()
    outdir = Path(args.config_dir).expanduser().resolve()
    if REPO == outdir or REPO in outdir.parents:
        raise SystemExit("refusing to write real credentials inside the Git work tree")
    values = parse(Path(args.source).expanduser())
    template = REPO / "config/user.conf.example"
    data = render(template.read_text(), values)
    if outdir.exists() and (outdir.is_symlink() or not outdir.is_dir()):
        raise SystemExit("config directory must not be a symlink or file")
    outdir.mkdir(parents=True, exist_ok=True, mode=0o700)
    if outdir.stat().st_uid != os.getuid():
        raise SystemExit("config directory must be owned by this user")
    if outdir.stat().st_mode & 0o077:
        raise SystemExit("config directory must be private (mode 0700)")
    fd, temp = tempfile.mkstemp(prefix=".user.conf.", dir=outdir)
    try:
        os.fchmod(fd, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temp, outdir / "user.conf")
    except BaseException:
        try:
            os.unlink(temp)
        except FileNotFoundError:
            pass
        raise
    print("imported", len(values), "challenge fields into", outdir / "user.conf")
    print("values were not printed; update defaults.conf for ports before starting")


if __name__ == "__main__":
    main()
