#!/usr/bin/env python3
"""Offline E2E suite using disposable loopback ports and an authorized test feed."""

import base64
import gzip
import http.client
import http.server
import json
import os
import re
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import xml.etree.ElementTree as ET
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from forward import LoopbackServer, forward

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from verify import get, settings

PACKET = b"\x47\x1f\xff\x10" + b"\xff" * 184
AUTH_FIELDS = (
    "user_id", "stbid", "stbtype", "stb_ua", "mac", "lan_ip", "stb_ip",
    "easip", "networkid", "serterminalno", "des_key",
)
AUTH_DEFAULT = {
    "user_id": "TEST-USER-47",
    "stbid": "TEST-BOX-47",
    "stbtype": "TEST-BOX 47",
    "stb_ua": "TestTV/1.0 (Linux; Android 7.1; TEST-BOX 47 Build/TEST) TestBrowser/1.0",
    "mac": "020000000047",
    "lan_ip": "192.0.2.8",
    "stb_ip": "192.0.2.18",
    "easip": "192.0.2.80",
    "networkid": "TEST-NET-47",
    "serterminalno": "TEST-SERIAL-47",
    "des_key": "TESTKEY1",
}
POLICY_FIELDS = {"playlist", "xmltv", "channels"}


def wait_for(fn, seconds=12):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        try:
            val = fn()
            if val:
                return val
        except (
            OSError,
            ValueError,
            subprocess.CalledProcessError,
            http.client.HTTPException,
        ):
            pass
        time.sleep(0.08)
    raise AssertionError(f"timeout waiting at line {fn.__code__.co_firstlineno}")


class Fixture(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        path = urlsplit(self.path).path
        code = 200
        if path == "/feed":
            self.server.n += 1
            code = self.server.code
            body = (
                f'#EXTM3U\n#EXTINF:-1 tvg-id="001" tvg-name="Sample" '
                f'tvg-logo="{base}/logo" catchup="append" group-title="Demo",Sample\n'
                f"{base}/media?ch=7&marker=private-demo-text\n"
            ).encode()
        elif path.startswith("/day/"):
            day = path.split("/")[-1]
            self.server.day_calls += 1
            body = json.dumps({"programs": [{
                "starttime": day + " 00:00:00",
                "endtime": day + " 23:59:59",
                "text": "Calibrated",
            }]}).encode()
            if self.server.day_calls == 1 or self.server.day_error:
                body = body[:-4]  # truncated response must not replace an intact day
        elif path == "/xml":
            body = gzip.compress(
                # Split the channel opener across the 32767-byte input blocks.
                b"<tv>" + b" " * 32760 +
                b'<channel id="001"><display-name>Sample</display-name><icon src="old"/></channel>\n'
                b'<programme channel="001" start="20260101010000 +0000" stop="20260101020000 +0000"><title>Demo</title></programme>\n</tv>\n'
            )
            if getattr(self.server, "updated", False):
                body = gzip.compress(gzip.decompress(body).replace(b"Demo", b"Updated"))
            if self.server.partial:
                body = b"<tv></tv>"
            if getattr(self.server, "bad_crc", False):
                # The first member already contains </tv>. The next fails CRC.
                body += gzip.compress(b"\n")[:-8] + b"\xff" * 8
        elif path == "/logo":
            self.server.logo_requests += 1
            body = b"\x89PNG\r\n\x1a\n".ljust(159348, b"\x00")
        elif path == "/media":
            self.server.params = parse_qs(urlsplit(self.path).query)
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            try:
                # Test a first TS packet that straddles two HTTP chunks.
                self.wfile.write(
                    b"1\r\n" + PACKET[:1] + b"\r\nbb\r\n" + PACKET[1:] + b"\r\n"
                )
                while not self.server.done.wait(0.008):
                    self.wfile.write(b"1780\r\n" + PACKET * 32 + b"\r\n")
            except OSError:
                pass
            return
        else:
            body = b""
            code = 404
        self.send_response(code)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def port(family):
    with socket.socket(family, socket.SOCK_STREAM) as s:
        s.bind(("::1" if family == socket.AF_INET6 else "127.0.0.1", 0))
        return s.getsockname()[1]


def configure(exe, root, opts, private):
    cmd = lambda op: subprocess.run(
        [exe, op, "-C", root], capture_output=True, check=True
    )
    cmd("init")
    opts.setdefault("catalogue", "custom")
    private = dict(private or {})
    for key in list(private):
        if key in POLICY_FIELDS:
            opts[key] = private.pop(key)
    for key, value in AUTH_DEFAULT.items():
        private.setdefault(key, value)
    for name, changes in [("defaults.conf", opts), ("user.conf", private)]:
        path = root / name
        assert (path.stat().st_mode & 0o777) == 0o600
        cfg = settings(path)
        if name == "user.conf":
            assert set(cfg) == set(AUTH_FIELDS)
            assert set(changes) <= set(AUTH_FIELDS)
        else:
            assert set(changes) <= set(cfg)
        cfg.update(changes)
        path.write_text("".join(f"{k}={v}\n" for k, v in cfg.items()))
        expected = path.read_bytes()
        cmd("init")
        assert path.read_bytes() == expected
    cmd("check")
    return cmd


@contextmanager
def running(exe, root, bypass=True, extra_env=None):
    env = dict(os.environ)
    if bypass:
        env["GW_TEST_AUTH_BYPASS"] = "1"
    if extra_env:
        env.update(extra_env)
    with (root / "service.log").open("ab") as log:
        p = subprocess.Popen([exe, "run", "-C", root], stdout=log, stderr=log, env=env)
        try:
            yield p
        finally:
            if p.poll() is None:
                p.terminate()
            p.wait(timeout=12)
            if p.returncode:
                raise RuntimeError(f"gateway exit {p.returncode}")


def main():
    global base
    exe = Path(sys.argv[1]).resolve()
    production = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None
    if production:
        assert b"GW_TEST_AUTH_BYPASS" not in production.read_bytes()
        assert b"GW_TEST_AUTH_FAIL" not in production.read_bytes()
        with tempfile.TemporaryDirectory(dir="/tmp") as d:
            bare = Path(d)
            subprocess.run([production, "init", "-C", bare], check=True, capture_output=True)
            for op in ("check", "start"):
                result = subprocess.run(
                    [production, op, "-C", bare], capture_output=True
                )
                assert result.returncode != 0
            visible = settings(bare / "user.conf")
            assert list(visible) == [
                "user_id", "stbid", "stbtype", "stb_ua", "lan_ip", "mac",
                "stb_ip", "serterminalno", "easip", "networkid", "des_key",
            ]
            assert not any(visible.values())
            sample = (ROOT / "config/user.conf.example").read_text()
            (bare / "user.conf").write_text(sample)
            (bare / "user.conf").chmod(0o600)
            result = subprocess.run([production, "check", "-C", bare], capture_output=True)
            assert result.returncode != 0
            assert settings(ROOT / "config/user.conf.example")["user_id"].encode() not in result.stdout + result.stderr
            (bare / "user.conf").write_text("".join(f"{k}={AUTH_DEFAULT[k]}\n" for k in visible if k != "networkid"))
            incomplete = subprocess.run([production, "check", "-C", bare], capture_output=True)
            assert incomplete.returncode and "用户配置缺项".encode() in incomplete.stderr
            (bare / "user.conf").write_text(
                "".join(
                    f"{k}={AUTH_DEFAULT[k]}\n"
                    for k in AUTH_FIELDS
                    if k not in {"stbtype", "stb_ua"}
                )
            )
            old_profile = subprocess.run(
                [production, "check", "-C", bare], capture_output=True
            )
            assert old_profile.returncode and "用户配置缺项".encode() in old_profile.stderr
            cfg_path = bare / "defaults.conf"
            stock = settings(cfg_path)
            assert stock["access4"] == stock["access6"] == "open"
            assert not ({"catalogue", "playlist", "xmltv", "channels", "source_retry"} & stock.keys())
            assert stock["runtime"] == "auto" and stock["channel_numbers"] == "builtin"
            (bare / "user.conf").write_text("".join(f"{k}={v}\n" for k, v in AUTH_DEFAULT.items()))
            original = cfg_path.read_text()
            for setting, valid in [
                ("", True), ("channel_numbers=301:801", True),
                ("channel_numbers=658:9001,301:000", True),
                ("channel_numbers=301:002", False),
                ("diagnostics=public", False), ("diagnostics=", False),
                ("access4=invalid", False), ("access6=", False),
                ("public_base4=http://tv.example.org:45190", True),
                ("public_base6=http://[2001:db8::47]:35443", True),
                ("public_base4=https://203.0.113.18:35443", True),
                ("public_base4=https://tv.example.org:35443", True),
                ("public_base6=https://[2001:db8::47]:35443", True),
                ("public_base6=https://[2001:db8::47]/path", False),
                ("public_base6=https://[2001:db8::47]:65536", False),
                ("public_base6=https://[invalid]", False),
                ("catalogue=tianjin\nplaylist=\nxmltv=\nchannels=\nsource_retry=900\nruntime=", True),
                ("catalogue=custom", False), ("playlist=/tmp/feed", False),
                ("xmltv=/tmp/guide", False), ("channels=/tmp/table", False),
            ]:
                cfg_path.write_text(original + "\n" + setting + "\n")
                result = subprocess.run([production, "check", "-C", bare], capture_output=True)
                assert (result.returncode == 0) == valid, setting
            assert (bare / "run").is_dir()
            print("PASS: official source only, display numbers, legacy stock defaults and runtime")
        print("PASS: production build has no auth test switch and requires user.conf")
    os.environ["GW_TEST_AUTH_BYPASS"] = "1"
    LoopbackServer.request_queue_size = 256
    with (
        LoopbackServer(("127.0.0.1", 0), Fixture) as srv,
        tempfile.TemporaryDirectory(dir="/tmp") as temp,
    ):
        srv.n = 0
        srv.logo_requests = 0
        srv.code = 200
        srv.partial = False
        srv.done = threading.Event()
        base = f"http://127.0.0.1:{srv.server_port}"
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        root = Path(temp)
        v4, v6 = port(socket.AF_INET), port(socket.AF_INET6)
        cmd = configure(
            exe,
            root,
            dict(
                port4=v4,
                port6=v6,
                refresh=3,
                net_retry=2,
                operator_retry=4,
                epg_retry=2,
                clients=80,
                access6="token",
            ),
            dict(playlist=base + "/feed", xmltv=base + "/xml"),
        )

        def health():
            return json.loads(get("127.0.0.1", v4, "/health"))

        info = root / "user.conf"
        clean = info.read_text()
        profile = {
            "user_id": "LOCAL-READER-47",
            "stbid": "LOCAL-BOX-47",
            "stbtype": "LOCAL-BOX 47",
            "stb_ua": "LocalTV/1.0 (Linux; Android 7.1; LOCAL-BOX 47 Build/LOCAL) LocalBrowser/1.0",
            "mac": "020000000047",
            "lan_ip": "192.0.2.47",
            "stb_ip": "192.0.2.48",
            "easip": "192.0.2.80",
            "networkid": "LOCAL-NET-47",
            "serterminalno": "LOCAL-SERIAL-47",
            "des_key": "LOCALKEY",
        }

        def fill_profile(values):
            info.write_text(
                "".join(
                    k + "=" + values.get(k, v) + "\n"
                    for line in clean.splitlines()
                    for k, v in [line.split("=", 1)]
                )
            )

        for key, invalid in [
            ("mac", "00-00:00-00-00-00"),
            ("stb_ip", "bad-address"),
            ("lan_ip", "999.0.0.1"),
            ("user_id", "x" * 129),
            ("stbid", "invalid value"),
            ("stbtype", "bad\tmodel"),
            ("stb_ua", "LocalTV/1.0\r\nInjected: marker"),
            ("stb_ua", "x" * 512),
        ]:
            fill_profile({key: invalid})
            result = subprocess.run([exe, "check", "-C", root], capture_output=True)
            assert (
                result.returncode
                and invalid.encode() not in result.stdout + result.stderr
            )
        info.write_text(clean + "user_id=DUPLICATE-TEST\n")
        result = subprocess.run([exe, "check", "-C", root], capture_output=True)
        assert result.returncode and b"DUPLICATE-TEST" not in result.stdout + result.stderr
        for field in (
            "auth_replay",
            "user_token",
            "sid",
            "cookie_path",
            "access_token",
        ):
            info.write_text(clean + field + "=invalid-test-marker\n")
            result = subprocess.run([exe, "check", "-C", root], capture_output=True)
            assert (
                result.returncode
                and b"invalid-test-marker" not in result.stdout + result.stderr
            )
        fill_profile(profile)
        checked = cmd("check")
        assert "挑战鉴权字段格式检查通过" in checked.stdout.decode()
        assert all(
            v.encode() not in checked.stdout + checked.stderr for v in profile.values()
        )

        with running(exe, root) as p:
            wait_for(lambda: health()["ok"])
            assert health()["image_count"] == 0
            assert health()["archive_status"] == "listed"
            for url in ("/health", "/playlist.m3u", "/epgiptv.xml"):
                data = get("127.0.0.1", v4, url)
                assert all(value.encode() not in data for value in profile.values())

            def guide_version():
                header = get("127.0.0.1", v4, "/playlist.m3u").decode().splitlines()[0]
                links = re.findall(r'(?:url-tvg|x-tvg-url)="([^"]+)"', header)
                assert len(links) == 2 and links[0] == links[1]
                url = urlsplit(links[0])
                assert url.path == "/epgiptv.gz"
                values = parse_qs(url.query).get("v", [])
                assert len(values) == 1 and values[0]
                return values[0]

            first_version = guide_version()
            assert first_version != "2"
            assert guide_version() == first_version
            print("PASS: challenge profile validates without disclosure")
            token = (root / "viewer.token").read_text().strip()

            def guide(via6):
                host, portnum, query = (
                    ("::1", v6, "?token=" + token) if via6 else ("127.0.0.1", v4, "")
                )
                return gzip.decompress(get(host, portnum, "/epgiptv.gz" + query))

            with ThreadPoolExecutor(8) as pool:
                guides = list(pool.map(guide, [False, True] * 8))
            for via6 in (False, True):
                sample = guides[int(via6)]
                assert b"<title>Demo</title>" in sample
                assert (token.encode() in sample) == via6
                assert all(item == sample for item in guides[int(via6)::2])
            assert guides[0] == get("127.0.0.1", v4, "/epgiptv.xml")
            print("PASS: concurrent gzip responses isolate IPv4 and IPv6")

            def conditional(via6, tag=None, authorized=True, resource="/epgiptv.gz"):
                c = http.client.HTTPConnection("::1" if via6 else "127.0.0.1",
                                               v6 if via6 else v4, timeout=5)
                path = resource + ("?token=" + token if via6 and authorized else "")
                headers = {"If-None-Match": tag} if tag else {}
                try:
                    c.request("GET", path, headers=headers)
                    reply = c.getresponse()
                    return reply.status, reply.getheader("ETag"), reply.read()
                finally:
                    c.close()

            status, tag, body = conditional(False)
            assert status == 200 and tag and gzip.decompress(body) == guides[0]
            assert conditional(False, tag) == (304, tag, b"")
            assert conditional(False, '"other", ' + tag[2:]) == (304, tag, b"")
            status, tag6, body = conditional(True, tag)
            assert status == 200 and tag6 != tag and gzip.decompress(body) == guides[1]
            assert conditional(True, tag6) == (304, tag6, b"")
            assert conditional(True, tag6, authorized=False)[0] == 401

            icon = "/logo/7"
            status, logo_tag, image = conditional(False, resource=icon)
            assert status == 200 and logo_tag and len(image) == 159348
            assert conditional(False, logo_tag, resource=icon) == (304, logo_tag, b"")
            assert conditional(True, logo_tag, False, icon)[0] == 401
            assert conditional(True, logo_tag, True, icon) == (304, logo_tag, b"")
            assert conditional(False, '"other"', resource=icon) == (200, logo_tag, image)

            subprocess.run(
                [
                    sys.executable,
                    "-B",
                    ROOT / "tools/verify.py",
                    "-C",
                    root,
                    "--full",
                    "--expected",
                    "1",
                    "--catchup",
                    "1",
                ],
                check=True,
            )
            assert srv.logo_requests == 1 and health()["logo_ready"] == 1
            assert health()["image_count"] == 1 and not list(
                (root / "run").glob("*.img")
            )
            get("127.0.0.1", v4, "/tv?ch=7&b=broken", expect=400)
            get("127.0.0.1", v4, "/tv?ch=8", expect=404)
            wait_for(lambda: not health()["active"])
            clients = []
            try:
                for n in (1, 8, 32, 64, 80):
                    while len(clients) < n:
                        c = http.client.HTTPConnection("127.0.0.1", v4, timeout=10)
                        c.request("GET", "/tv?ch=7")
                        r = c.getresponse()
                        assert r.status == 200 and r.read(188) == PACKET
                        clients.append((c, r))
                    assert health()["active"] == n
                get("127.0.0.1", v4, "/tv?ch=7", expect=503)
                if os.getenv("GW_EXPECT_HEADLESS"):
                    get("127.0.0.1", v4, "/diagnostics", expect=404)
                else:
                    page = get("127.0.0.1", v4, "/diagnostics").decode()
                    assert "总路数已满 <b>1</b>" in page and "正在播放" in page
                    assert "token=" not in page and "TEST-USER" not in page
                get("::1", v6, "/diagnostics", expect=403)
                print("PASS: 1, 8, 32, 64, 80 held streams, 81st rejected")
            finally:
                for c, r in clients:
                    r.close()
                    c.close()
            wait_for(lambda: not health()["active"])
            last = srv.n
            wait_for(lambda: srv.n > last, 7)
            print("PASS: refresh without viewer traffic")
            srv.code = 403
            srv.partial = True
            cmd("refresh")
            wait_for(lambda: health()["source_error"] == 403 and health()["epg_fail"])
            assert health()["archive_status"] == "rejected"
            assert health()["epg_progs"] == 1 and health()["channels"] == 1
            n = srv.n
            for _ in range(20):
                health()
            assert srv.n == n
            srv.code = 200
            assert b"<title>Demo</title>" in guide(False)
            srv.bad_crc = True
            srv.partial = False
            failures = health()["epg_fail"]
            cmd("refresh")
            wait_for(lambda: health()["epg_fail"] > failures)
            assert guide_version() == first_version and guide(False) == guides[0]
            srv.updated = True
            srv.bad_crc = False
            wait_for(lambda: not health()["source_error"] and not health()["epg_fail"])
            assert json.loads(cmd("status").stdout)["ok"]
            for via6 in (False, True):
                assert b"<title>Updated</title>" in guide(via6)
            updated_version = guide_version()
            assert updated_version != first_version
            assert guide_version() == updated_version
            status, new_tag, body = conditional(False, tag)
            assert status == 200 and new_tag != tag and b"<title>Updated</title>" in gzip.decompress(body)
            srv.updated = False
            print("PASS: failed refresh keeps last catalog and guide, retries recover")
            sock = root / "run/media.sock"
            old = sock.stat().st_ino
            if sys.platform == "darwin":
                out = subprocess.check_output(["pgrep", "-P", str(p.pid)]).split()
                assert len(out) == 1
                os.kill(int(out[0]), signal.SIGTERM)
                wait_for(lambda: sock.stat().st_ino != old and health()["media_up"])
                print("PASS: private media backend restart")
            cmd("stop")
            p.wait(timeout=10)
        srv.code = 503
        with running(exe, root):
            wait_for(lambda: health()["source_error"] == 503 and health()["media_up"])
            assert guide_version() == updated_version
            assert health()["ok"] and health()["epg_progs"] == 1
            assert health()["archive_status"] == "source_error"
        srv.code = 200
        private = root / "defaults.conf"
        default = private.read_text()
        for rate, resource in [(64, "/epgiptv.xml"), (1, "/epgiptv.gz")]:
            private.write_text(default + f"epg_rate_kib={rate}\n")
            with running(exe, root):
                wait_for(lambda: health()["ok"])
                def download(_):
                    return get("127.0.0.1", v4, resource)
                start = time.monotonic()
                with ThreadPoolExecutor(2) as pool:
                    downloads = list(pool.map(download, range(2)))
                elapsed = time.monotonic() - start
                assert downloads[0] == downloads[1]
                payload = gzip.decompress(downloads[0]) if rate == 1 else downloads[0]
                assert ET.fromstring(payload).tag == "tv"
                target = sum(map(len, downloads)) / (rate * 1024)
                assert target > 0.2 and target - 0.06 <= elapsed < target + 2, (elapsed, target)
                assert health()["active"] == 0
                print(f"PASS: {resource} two downloads in {elapsed:.2f}s, budget {target:.2f}s")
        for mode in ("off", "lan"):
            private.write_text(default + f"diagnostics={mode}\n")
            with running(exe, root):
                wait_for(lambda: health()["ok"])
                disabled = mode == "off" or os.getenv("GW_EXPECT_HEADLESS")
                get("127.0.0.1", v4, "/diagnostics", expect=404 if disabled else 200)
                assert bool(json.loads(cmd("status").stdout)["diagnostics_url"]) == (not disabled)
                c = http.client.HTTPConnection("127.0.0.1", v4, timeout=5)
                c.request("GET", "/diagnostics", headers={"Host": "outside.example.org"})
                assert c.getresponse().status == (404 if mode == "off" else 403)
                c.close()
        # Old profiles must not silently open IPv6 on upgrade.
        legacy = re.sub(r"(?m)^access[46]=.*\n", "", default)
        private.write_text(legacy)
        with running(exe, root):
            wait_for(lambda: health()["ok"])
            get("::1", v6, "/playlist.m3u", expect=401)
        private.write_text(legacy + "access4=wan_token\naccess6=open\n"
                           "public_base4=http://outside.example.org:45190\n"
                           "public_base6=http://[2001:db8::1]:45196\n")
        with running(exe, root):
            wait_for(lambda: health()["ok"])
            local = get("127.0.0.1", v4, "/playlist.m3u")
            assert b"outside.example.org" not in local and b"token=" not in local
            assert f"http://127.0.0.1:{v4}/tv?".encode() in local
            six = get("::1", v6, "/playlist.m3u")
            assert b"http://[2001:db8::1]:45196/tv6?" in six and b"token=" not in six
            get("::1", v6, "/diagnostics", expect=403)
            for host, portnum in [("127.0.0.1", v4), ("::1", v6)]:
                assert b"token=" not in gzip.decompress(get(host, portnum, "/epgiptv.gz"))
        private.write_text(re.sub(r"(?m)^logo_max_bytes=\d+$", "logo_max_bytes=65536", default))
        with running(exe, root):
            wait_for(lambda: health()["ok"])
            assert len(get("127.0.0.1", v4, "/logo/7")) == 159348
            assert health()["image_bytes"] == 0
            print("PASS: an image larger than the cache budget is served without eviction")
        for bad in [
            "https://x.invalid/path",
            "https://x.invalid:65536",
            "https://a@b.invalid",
            "ftp://demo.invalid",
            "https://demo.invalid?x=y",
        ]:
            private.write_text(default + "public_base4=" + bad + "\n")
            assert subprocess.run(
                [exe, "check", "-C", root], capture_output=True
            ).returncode
        with (
            forward(root, 4, v4) as (base4, check4),
            forward(root, 6, v6) as (base6, check6),
        ):
            private.write_text(
                default + f"access4=token\npublic_base4={base4}\npublic_base6={base6}\n"
            )
            cmd("check")
            with running(exe, root):
                wait_for(lambda: json.loads(cmd("status").stdout)["ok"])
                subprocess.run(
                    [
                        sys.executable,
                        "-B",
                        ROOT / "tools/verify.py",
                        "-C",
                        root,
                        "--full",
                        "--expected",
                        "1",
                        "--catchup",
                        "1",
                    ],
                    check=True,
                )
                token = (root / "viewer.token").read_text().strip()
                check4(token, PACKET)
                check6(token, PACKET)
                print(
                    "PASS: IPv4 and IPv6 loopback TLS proxies with distinct DNS names and mapped ports"
                )
        private.write_text(default.replace("logo_mode=cache", "logo_mode=direct"))
        before = srv.logo_requests
        with running(exe, root):
            wait_for(lambda: health()["ok"])
            m3u = get("127.0.0.1", v4, "/playlist.m3u").decode()
            assert f'tvg-logo="{base}/logo"' in m3u
            guide = ET.fromstring(get("127.0.0.1", v4, "/epgiptv.xml"))
            assert guide.find("channel/icon").get("src") == base + "/logo"
            get("127.0.0.1", v4, "/logo/7", expect=404)
            assert not health()["image_bytes"] and before == srv.logo_requests
            subprocess.run(
                [
                    sys.executable,
                    "-B",
                    ROOT / "tools/verify.py",
                    "-C",
                    root,
                    "--expected-logos",
                    "1",
                ],
                check=True,
            )
            assert before == srv.logo_requests
            print("PASS: direct logo URLs, no gateway download or cache")
        # The retired setting must be rejected, never silently treated as cache.
        private.write_text(default.replace("logo_mode=cache", "logo_mode=proxy"))
        invalid_mode = subprocess.run([exe, "check", "-C", root], capture_output=True)
        assert invalid_mode.returncode and b"logo_mode" in invalid_mode.stderr
        private.write_text(default)
        print("PASS: only cache and direct logo modes accepted")
        # A fresh profile with no old gateway, no cached guide, and no multicast.
        demo = root / "standalone"
        demo.mkdir()
        tool = [sys.executable, "-B", ROOT / "tools/channels.py"]
        (demo / "source.tsv").write_text("7\tDemo\tmissing\t1\tAlias\t\t\tGroup\t001\n")
        (demo / "logos.tsv").write_text("7\ticon.png\t1\tDemo\n")
        manifest = demo / "base.private.json"
        subprocess.run(
            tool
            + [
                "import",
                "--channels",
                demo / "source.tsv",
                "--logos",
                demo / "logos.tsv",
                "--output",
                manifest,
            ],
            check=True,
        )
        subprocess.run(
            tool + ["build", manifest, "--expected", "1", "--out-dir", demo], check=True
        )
        assert (demo / "channels.tsv").read_bytes() == (
            demo / "source.tsv"
        ).read_bytes()
        assert (demo / "logo-map.tsv").read_bytes() == (demo / "logos.tsv").read_bytes()
        assert (demo / "channels.tsv").stat().st_mode & 0o777 == 0o600
        (demo / "input.m3u").write_text(
            f'#EXTM3U\n#EXTINF:-1 tvg-id="001" catchup="append",Demo\n{base}/media?ch=7\n'
        )
        configure(
            exe,
            demo,
            dict(
                port4=v4,
                port6=v6,
                channels=demo / "channels.tsv",
                epg_days_back=0,
                epg_days_ahead=0,
            ),
            dict(
                playlist=demo / "input.m3u",
                xmltv=base + "/xml",
            ),
        )
        with running(exe, demo):
            wait_for(lambda: health()["ok"])
            assert b"Demo" in get("127.0.0.1", v4, "/playlist.m3u")
            assert get("127.0.0.1", v4, "/tv?ch=7", 188) == PACKET
            assert srv.params["d"] == ["3600"] and len(srv.params["b"][0]) == 14
            assert (
                get("127.0.0.1", v4, "/tv?ch=7&b=20260101120000&d=900", 188) == PACKET
            )
            assert srv.params["e"] == ["20260101121500"]
            print("PASS: standalone catalogue, XMLTV and fallback playback")
        days = root / "daily"
        days.mkdir()
        srv.day_calls, srv.day_error = 0, False
        refresh = configure(
            exe, days,
            dict(port4=v4, port6=v6, channels=demo / "channels.tsv",
                 epg_days_back=2, epg_days_ahead=0),
            dict(playlist=demo / "input.m3u", xmltv=base + "/day/{date}"),
        )
        with running(exe, days):
            wait_for(lambda: health()["epg_progs"] == 3)
            assert health()["epg_retries"] == 1 and srv.day_calls == 4
            before = get("127.0.0.1", v4, "/epgiptv.xml")
            assert before.count(b"Calibrated") == 3
            srv.day_error = True
            refresh("refresh")
            wait_for(lambda: health()["epg_fallback"] >= 2)
            result = health()
            assert result["epg_reused"] == 3 and result["epg_missing"] == 0
            assert result["epg_requests"] == 2 * result["epg_fallback"]
            assert get("127.0.0.1", v4, "/epgiptv.xml") == before
            print("PASS: incremental guide retries and preserves an intact day")
        # Force the desktop gzip cache to switch to streaming mid-response.
        large = root / "large"
        large.mkdir()
        doc = (
            b'<tv>\n<channel id="001"></channel>\n<programme channel="001"><title>'
            + base64.b64encode(os.urandom(2400000))
            + b"</title></programme>\n</tv>"
        )
        (large / "guide.xml").write_bytes(doc)
        configure(
            exe, large, dict(port4=v4, port6=v6),
            dict(playlist=demo / "input.m3u", xmltv=large / "guide.xml"),
        )
        with running(exe, large):
            wait_for(lambda: health()["ok"])
            status, large_tag, body = conditional(False, tag)
            assert status == 200 and large_tag is None
            assert len(body) > 2 * 1024 * 1024 and gzip.decompress(body) == doc
            print("PASS: oversized gzip streams without dropping bytes")

        before = [settings(demo / name) for name in ("defaults.conf", "user.conf")]
        profile_bytes = (demo / "user.conf").read_bytes()
        demo.chmod(0o700)
        subprocess.run(
            [sys.executable, "-B", ROOT / "tools/migrate.py", "--exe", exe, "-C", demo],
            check=True,
        )
        assert before == [
            settings(demo / name) for name in ("defaults.conf", "user.conf")
        ]
        assert (demo / "user.conf").read_bytes() == profile_bytes
        assert len(list(demo.glob("backup-*/user.conf"))) == 1
        profile_path = demo / "user.conf"
        legacy = b"".join(
            line for line in profile_bytes.splitlines(keepends=True)
            if not line.startswith((b"stbtype=", b"stb_ua="))
        )
        profile_path.write_bytes(legacy)
        migration = [sys.executable, "-B", ROOT / "tools/migrate.py", "--exe", exe, "-C", demo]
        failed = subprocess.run(migration, input=b"MODEL\n\n", capture_output=True)
        assert failed.returncode and profile_path.read_bytes() == legacy
        assert len(list(demo.glob("backup-*/user.conf"))) == 1
        device = before[1]
        subprocess.run(
            migration, input=f"{device['stbtype']}\n{device['stb_ua']}\n", text=True, check=True
        )
        assert settings(profile_path) == device
        assert profile_path.stat().st_mode & 0o077 == 0
        assert any(f.read_bytes() == legacy for f in demo.glob("backup-*/user.conf"))
        original_feed = (demo / "input.m3u").read_text()
        (demo / "input.m3u").write_text(original_feed.replace(' catchup="append"', ""))
        with running(exe, demo):
            wait_for(lambda: health()["archive_status"] == "unmatched")
            assert not health()["catchup"]
        (demo / "input.m3u").write_text(original_feed)
        for _ in range(2):
            subprocess.run([exe, "start", "-C", demo], check=True)
            try:
                wait_for(lambda: health()["ok"])
            finally:
                subprocess.run([exe, "stop", "-C", demo], check=True)
        print("PASS: profile migration and immediate restart")
        gate = root / "gate"
        gate.mkdir()
        g4, g6 = port(socket.AF_INET), port(socket.AF_INET6)
        configure(
            exe, gate, dict(port4=g4, port6=g6, catalogue="tianjin"), {}
        )
        no_bypass = dict(os.environ)
        no_bypass.pop("GW_TEST_AUTH_BYPASS", None)
        no_bypass["GW_TEST_AUTH_FAIL"] = "reject"
        subprocess.run([exe, "start", "-C", gate], env=no_bypass, check=True)
        try:
            wait_for(
                lambda: json.loads(
                    subprocess.run(
                        [exe, "status", "-C", gate],
                        env=no_bypass,
                        capture_output=True,
                        check=True,
                    ).stdout
                )["auth"]
                == "rejected"
            )
            for family, pn in [(socket.AF_INET, g4), (socket.AF_INET6, g6)]:
                with socket.socket(family) as s:
                    s.settimeout(0.3)
                    assert s.connect_ex(("127.0.0.1" if family == socket.AF_INET else "::1", pn)) != 0
            print("PASS: rejected challenge keeps both player ports closed")
        finally:
            subprocess.run([exe, "stop", "-C", gate], env=no_bypass, check=True)
        # Simulate an IPv4-only host: IPv4 must still serve, and the status
        # must not advertise IPv6.
        no6 = root / "no6"
        no6.mkdir()
        configure(
            exe,
            no6,
            dict(port4=v4, port6=v6),
            dict(playlist=base + "/feed", xmltv=base + "/xml"),
        )
        with running(exe, no6, extra_env={"GW_TEST_NO_IPV6": "1"}):
            wait_for(lambda: health()["ok"])
            assert health()["v6_ready"] is False
            assert b"Sample" in get("127.0.0.1", v4, "/playlist.m3u")
        assert "listening on IPv4 only" in (no6 / "service.log").read_text()
        print("PASS: unavailable IPv6 listener falls back to IPv4-only")
        srv.done.set()
        srv.shutdown()
        logs = (root / "service.log").read_text()
        assert (
            (root / "viewer.token").read_text().strip() not in logs
            and "private-demo-text" not in logs
        )
        assert all(v not in logs for v in profile.values())
        print("PASS: cold cache recovery, service stop and private log check")


if __name__ == "__main__":
    main()
