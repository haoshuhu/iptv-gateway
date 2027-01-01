"""Offline regression checks for the acceptance tools, without gateway credentials."""

import contextlib
import datetime as dt
import gzip
import io
import json
import runpy
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

from router import process_pss

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import verify


class MacUpgrade(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        service = Path(__file__).resolve().parents[1] / "deploy/macos/service.py"
        with patch.object(sys, "argv", [str(service), "preflight"]), patch.object(
            Path, "home", return_value=root
        ):
            self.ns = runpy.run_path(str(service))["main"].__globals__
        self.ns["source"] = root / "source"
        self.stage = root / "stage"
        for directory in (self.stage, self.ns["install"], self.ns["source"], self.ns["config"]):
            directory.mkdir(parents=True)
        for name in self.ns["names"]:
            (self.ns["source"] / name).write_bytes(b"new")
            (self.ns["install"] / name).write_bytes(b"old")

    def test_changed_adhoc_stops_before_service_operations(self):
        with patch.dict(self.ns, verify=lambda *_: None, requirement=lambda _: "cdhash H"):
            with self.assertRaisesRegex(SystemExit, "临时签名"):
                self.ns["prepare"](self.stage)
        self.assertEqual(self.ns["exe"].read_bytes(), b"old")

    def test_enrollment_then_reuse_for_both_binaries(self):
        pin = "AB" * 20
        self.ns["options"].enroll = pin
        rule = f'identifier "local.iptv-gateway.iptv-gateway" and certificate leaf = H"{pin}"'
        with patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0)) as run, \
                patch.dict(self.ns, loaded=lambda: True, stop=lambda: None, start=lambda: None,
                           requirement=lambda _: rule), contextlib.redirect_stdout(io.StringIO()):
            self.ns["prepare"](self.stage)
            self.ns["install_staged"](self.stage, "install")
            self.assertEqual(self.ns["signer"].read_text().strip(), pin)
            self.ns["options"].enroll = None
            run.reset_mock()
            self.ns["prepare"](self.stage)
            commands = [call.args[0] for call in run.call_args_list]
            signs = [cmd for cmd in commands if "--sign" in cmd]
            self.assertEqual(len(signs), 2)
            self.assertTrue(all(pin in cmd for cmd in signs))
            self.assertIn("-r=designated => " + rule, signs[0])
            self.assertTrue(any("-R=" + rule in cmd and cmd[-1] == self.ns["exe"]
                                for cmd in commands))
            (self.stage / "iptv-gateway").write_bytes(b"next")
            self.ns["install_staged"](self.stage, "preflight")
            self.assertEqual(self.ns["exe"].read_bytes(), b"new")

    def test_mismatched_requirement_is_rejected(self):
        def fake_run(cmd, **kwargs):
            return subprocess.CompletedProcess(cmd, int("-R=old-rule" in cmd))
        with patch("subprocess.run", side_effect=fake_run), patch.dict(
            self.ns, requirement=lambda _: "old-rule"
        ), self.assertRaisesRegex(SystemExit, "不匹配"):
            self.ns["prepare"](self.stage)
        self.assertEqual(self.ns["exe"].read_bytes(), b"old")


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
