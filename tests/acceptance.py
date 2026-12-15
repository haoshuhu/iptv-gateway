"""Offline regression checks for the acceptance tools, without gateway credentials."""

import contextlib
import datetime as dt
import gzip
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

from router import process_pss

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import verify


class Acceptance(unittest.TestCase):
    def test_only_completed_intervals(self):
        now = dt.datetime.fromisoformat("2026-12-15T10:24:00+08:00")

        def at(hour, minute):
            return now.replace(hour=hour, minute=minute)

        unfinished = (at(7, 33), at(10, 33))
        earlier = (at(7, 0), at(7, 33))
        invalid = [unfinished, earlier[::-1], (now, now), (at(1, 0), now)]
        self.assertIsNone(verify.catchup_query(invalid, now, 21600))
        self.assertEqual(
            verify.catchup_query([*invalid, earlier], now, 21600),
            "&b=20261215070000&e=20261215073300&d=1980",
        )
        self.assertEqual(
            verify.catchup_query([earlier, (at(8, 0), at(9, 0))], now, 21600),
            "&b=20261215080000&e=20261215090000&d=3600",
        )

    def test_missing_epg_never_requests_replay(self):
        hits = []

        def respond(host, port, path, limit=None, expect=200):
            if expect != 200:
                return b""
            loc = urlsplit(path)
            if loc.path == "/health":
                return json.dumps(
                    dict(
                        channels=1,
                        catchup=1,
                        epg_progs=0,
                        ok=True,
                        source_error=0,
                        epg_fail=0,
                        image_count=0,
                        image_bytes=0,
                    )
                ).encode()
            if loc.path.startswith("/playlist"):
                base = (
                    f"http://{host}:{port}"
                    if host == "127.0.0.1"
                    else f"http://[{host}]:{port}"
                )
                suffix = "" if host == "127.0.0.1" else "&token=FAKE"
                return (
                    f'#EXTM3U url-tvg="{base}/epgiptv.gz?v=2{suffix}"\n'
                    '#EXTINF:-1 tvg-id="001" tvg-name="demo" catchup="append",demo\n'
                    f"{base}/tv?ch=301{suffix}\n"
                ).encode()
            if loc.path.startswith("/epgiptv"):
                xml = b'<tv><channel id="001"/></tv>'
                return gzip.compress(xml) if loc.path.endswith("gz") else xml
            if loc.path == "/tv":
                hits.append((host, "b" in parse_qs(loc.query)))
                return (b"\x47" + bytes(187)) * 1000
            raise AssertionError("unexpected URL")

        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "defaults.conf").write_text(
                "port4=31090\nport6=31096\nutc_offset=480\nmax_duration=21600\n"
            )
            (root / "viewer.token").write_text("FAKE")
            log = io.StringIO()
            with (
                patch.object(verify, "get", respond),
                patch.object(
                    sys, "argv", ["verify", "-C", d, "--full", "--catchup", "1"]
                ),
                contextlib.redirect_stdout(log),
                self.assertRaisesRegex(AssertionError, "incomplete replay"),
            ):
                verify.main()
            self.assertEqual(hits, [("127.0.0.1", False), ("::1", False)])
            self.assertEqual(log.getvalue().count("replay 0/1 failed=0 untested=1"), 2)
            self.assertNotIn("PASS", log.getvalue())

    def test_pss_by_parent_not_process_name(self):
        with tempfile.TemporaryDirectory() as d:
            proc = Path(d)
            for pid, parent, name, kib in [
                (10, 1, "iptv-gateway-te", 2000),
                (11, 10, "rtp2httpd", 500),
                (12, 11, "worker", 250),
                (20, 1, "rtp2httpd", 9000),
            ]:
                path = proc / str(pid)
                path.mkdir()
                (path / "status").write_text(f"Name:\t{name}\nPPid:\t{parent}\n")
                (path / "smaps_rollup").write_text(f"Pss: {kib} kB\n")
            self.assertEqual(process_pss(10, proc), (2000, 750))
            with self.assertRaises(RuntimeError):
                process_pss(20, proc)
            (proc / "10/smaps_rollup").unlink()
            with self.assertRaises(FileNotFoundError):
                process_pss(10, proc)


if __name__ == "__main__":
    unittest.main()
