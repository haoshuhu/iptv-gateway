#!/usr/bin/env python3
"""Exercise the challenge login and independent renewal against a local portal."""

from concurrent.futures import ThreadPoolExecutor
import http.server
import socket
import socketserver
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
from datetime import date, timedelta
from contextlib import contextmanager
from pathlib import Path
from urllib.parse import parse_qs, quote, urlsplit

from forward import LoopbackServer
from integration import configure, get, port, wait_for

SID = "0123456789abcdef0123456789abcdef"
PROFILE = {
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


class Portal(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def _send(self, body=b"", cookie=None, status=200):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        if cookie:
            self.send_header("Set-Cookie", f"JSESSIONID={cookie}; Path=/")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = urlsplit(self.path).path
        if path.endswith("/getencrypttoken.jsp"):
            self.server.token_calls += 1
            self.server.challenge_ua = self.headers.get("User-Agent")
            self.server.challenge_stbtype = parse_qs(urlsplit(self.path).query).get(
                "stbtype"
            )
            self._send("GetAuthInfo('VALIDCHALLENGE')".encode())
        elif path.endswith("/heartbeat.jsp"):
            self.server.heartbeats = getattr(self.server, "heartbeats", 0) + 1
            if self.server.heartbeats == 1:
                # Record ordering here. A slow status subprocess may not return
                # until after the next scheduled login on a loaded runner.
                self.server.logins_at_first_heartbeat = self.server.login_calls
            self.server.heartbeat_path = self.path
            self.server.heartbeat_cookie_ok = self.headers.get("Cookie") == f"JSESSIONID={SID}"
            self.server.heartbeat_ua = self.headers.get("User-Agent")
            probe = getattr(self.server, "probe", None)
            self.server.probe = None
            if probe == "busy":
                self._send(b"busy", status=503)
            elif probe == "expired":
                self._send(b"SessionExpired")
            else:
                self._send(b'\n{"returncode": "0", "errormsg":""}\n')
        elif path.endswith("/TVOD_URLS.jsp"):
            self.server.tvod_calls += 1
            self.server.tvod_ua = self.headers.get("User-Agent")
            query = parse_qs(urlsplit(self.path).query)
            if query.get("channelNum") == ["1"] and self.server.login_replies:
                self._send(self.server.login_replies.pop(0))
                return
            if query.get("channelNum") == ["1"] and self.server.empty_once:
                self.server.empty_once = False
                self.server.sample_window = query["startTime"]
                self._send(b"[]")
                return
            if query.get("channelNum") == ["1"] and not hasattr(self.server, "fallback_window"):
                self.server.fallback_window = query["startTime"]
            if query.get("channelNum") == ["7"] and not hasattr(self.server, "scan_window"):
                self.server.scan_window = query["startTime"]
            if query.get("channelNum") in (["306"], ["6"]):
                no = query["channelNum"][0]
                self.server.replay_queries.append(no)
                status, body = self.server.replies[no]
                self._send(body, status=status)
                return
            if query.get("channelNum") == ["7"] and getattr(self.server, "delay", False):
                self.server.delay = False
                self.server.pending.set()
                self.server.release.wait(6)
                self._send(b"SessionExpired")
                return
            if query.get("channelNum") == ["7"] and getattr(self.server, "expire_scan", False):
                self.server.expire_scan = False
                self._send(b"SessionExpired")
                return
            if self.server.expire_next:
                self.server.expire_next = False
                self._send(b"SessionExpired")
            else:
                self._send(b'{"playUrl": "rtsp://127.0.0.1:554/fake"}')
        elif path.endswith("/frame1030/index.jsp"):
            self.server.redirect_calls += 1
            self.server.redirect_ua = self.headers.get("User-Agent")
            self._send(b"ok", cookie=SID)
        else:
            self._send(status=404)

    def do_POST(self):
        path = urlsplit(self.path).path
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        if path.endswith("/auth.jsp"):
            self.server.auth_calls += 1
            self.server.auth_ua = self.headers.get("User-Agent")
            if getattr(self.server, "auth_error", None):
                self._send(self.server.auth_error, cookie=SID)
                return
            self._send(
                b"UserID=000000000000&amp;AuthFinish "
                b"<script>jsSetConfig('UserToken','FAKE-TOKEN');</script>"
                b"<script>window.location='/iptvepg/frame1030/index.jsp';</script>"
                b"</html>",
                cookie=SID,
            )
        elif path.endswith("/funcportalauth.jsp"):
            self.server.login_calls += 1
            self.server.login_ua = self.headers.get("User-Agent")
            self.server.login_forms = parse_qs(
                body.decode("ascii"), keep_blank_values=True
            )
            self._send(b"ok", cookie=SID)
        else:
            self._send(status=404)


@contextmanager
def gateway(exe, root, environment):
    with (root / "service.log").open("ab") as log:
        p = subprocess.Popen([exe, "run", "-C", root], stdout=log, stderr=log, env=environment)
        try:
            yield p
        finally:
            if p.poll() is None:
                p.terminate()
            p.wait(timeout=15)


class ReplayProbe(socketserver.StreamRequestHandler):
    """Record the actual media target and stop before any video is sent."""
    def handle(self):
        self.request.settimeout(3)
        line = self.rfile.readline().decode("ascii")
        if line:
            self.server.targets.append(urlsplit(line.split()[1]))
            self.wfile.write(b"RTSP/1.0 404 Not Found\r\nCSeq: 1\r\n\r\n")


def replay_primary(exe, root, env, srv):
    table = root / "channels.tsv"
    table.write_text("306\tSports HD\t001\t1\t\t127.0.0.1:5002\t6\tDemo\t006\n")
    guide = root / "guide.xml"
    guide.write_text('<tv><channel id="006"><display-name>Sports HD</display-name></channel></tv>')
    v4 = port(socket.AF_INET)
    configure(exe, root, dict(port4=v4, port6=port(socket.AF_INET6),
                              channels=table, xmltv=guide, log_level=3), PROFILE)
    first_path = "/live/primary-a.mpg"
    renamed_path = "/live/primary-b.mpg"
    alternate_path = "/live/alternate.mpg"
    path = "/tv?ch=306&b=20261226095200&e=20261226102800&d=3600"
    srv.replay_queries = []
    with socketserver.ThreadingTCPServer(("127.0.0.1", 0), ReplayProbe) as probe:
        probe.targets = []
        threading.Thread(target=probe.serve_forever, daemon=True).start()

        def reply(media, marker):
            url = f"rtsp://127.0.0.1:{probe.server_address[1]}{media}?test={marker}"
            return 200, json.dumps([{"playUrl": url}]).encode()

        def count():
            return json.loads(get("127.0.0.1", v4, "/health"))["catchup"]

        def play(marker, expected_path):
            probe.targets.clear()
            # A probe rejection and a gateway refusal both return 503. Check
            # the RTSP request itself to tell the two cases apart.
            get("127.0.0.1", v4, path, expect=503)
            assert probe.targets and all(t.path == expected_path for t in probe.targets)
            params = parse_qs(probe.targets[0].query)
            assert params["test"] == [marker]
            assert "utcprogrambegin" in params and "utcprogramend" in params

        try:
            srv.replies = {"306": reply(first_path, "cached"), "6": reply(alternate_path, "sd")}
            with gateway(exe, root, env):
                wait_for(lambda: count() == 1)
                srv.replies["306"] = reply(first_path, "fresh")
                play("fresh", first_path)
                srv.replies["306"] = reply(renamed_path, "renamed")
                play("renamed", renamed_path)
                srv.replies["306"] = (200, b"")
                play("cached", first_path)
                assert "6" not in srv.replay_queries
                probe.targets.clear()
                for error in [(503, b"busy"), (200, b'{"playUrl":42}')]:
                    srv.replies["306"] = error
                    get("127.0.0.1", v4, path, expect=503)
                    assert not probe.targets
            logs = (root / "service.log").read_text()
            assert "fresh=0 source=archive" in logs and "fresh=-3 source=none" in logs
            assert "test=cached" not in logs and SID not in logs
            srv.replies["306"] = (200, b"")
            with gateway(exe, root, env):
                wait_for(lambda: json.loads(get("127.0.0.1", v4, "/health"))["archive_status"]
                         in ("listed", "unmatched"))
                assert count() == 0 and "6" not in srv.replay_queries
            configure(exe, root, dict(port4=v4, port6=port(socket.AF_INET6),
                                        channels=table, xmltv=guide, refresh=2), PROFILE)
            srv.replies["306"] = reply(first_path, "cached")
            with gateway(exe, root, env):
                wait_for(lambda: count() == 1)
                requests = len(srv.replay_queries)
                srv.replies["306"] = (503, b"busy")
                wait_for(lambda: len(srv.replay_queries) >= requests + 2)
                time.sleep(0.25)
                assert count() == 1
                srv.replies["306"] = (200, b"[]")
                wait_for(lambda: count() == 0)
            print("PASS: transient scan failure preserves a same-session entry until confirmed empty")
            print("PASS: replay uses the primary station only and accepts a changed media path")
        finally:
            probe.shutdown()


def main():
    exe = Path(sys.argv[1]).resolve()
    with LoopbackServer(("127.0.0.1", 0), Portal) as srv, \
         tempfile.TemporaryDirectory(dir="/tmp") as tmp:
        srv.token_calls = srv.auth_calls = srv.login_calls = srv.tvod_calls = 0
        srv.redirect_calls = 0
        srv.empty_once = True
        srv.login_replies = []
        srv.expire_next = False
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        root = Path(tmp)
        feed = root / "feed.m3u"
        guide = root / "guide.xml"
        feed.write_text(
            '#EXTM3U\n#EXTINF:-1 tvg-id="001" tvg-chno="7",Demo\n'
            "rtsp://127.0.0.1:554/demo\n"
        )
        guide.write_text(
            '<tv><channel id="001"><display-name>Demo</display-name></channel>'
            '<programme channel="001"><title>Demo</title></programme></tv>'
        )
        v4, v6 = port(socket.AF_INET), port(socket.AF_INET6)
        configure(
            exe,
            root,
            dict(port4=v4, port6=v6, catalogue="custom", playlist=str(feed), xmltv=str(guide),
                 iptv_interface="lo0" if sys.platform == "darwin" else ""),
            PROFILE,
        )
        env = dict(os.environ)
        env.pop("GW_TEST_AUTH_BYPASS", None)
        env.pop("GW_TEST_AUTH_FAIL", None)
        env["GW_TEST_AUTH_PORTAL"] = f"127.0.0.1:{srv.server_port}"
        env["GW_TEST_AUTH_EPG"] = f"127.0.0.1:{srv.server_port}"
        env["GW_TEST_AUTH_CHECK_SECONDS"] = "1"
        env["GW_TEST_AUTH_ROTATE_SECONDS"] = "5"
        with gateway(exe, root, env):
            def status():
                result = subprocess.run(
                    [exe, "status", "-C", root], env=env, capture_output=True
                )
                return json.loads(result.stdout) if result.returncode == 0 else {}

            wait_for(lambda: status().get("auth") == "ready", 15)
            assert srv.login_calls >= 1
            first = date.fromisoformat(srv.sample_window[0][:10])
            assert date.fromisoformat(srv.fallback_window[0][:10]) == first - timedelta(days=1)
            wait_for(lambda: hasattr(srv, "scan_window"))
            assert srv.scan_window == srv.fallback_window
            assert srv.redirect_calls >= 1
            assert srv.challenge_ua == PROFILE["stb_ua"]
            assert srv.auth_ua == PROFILE["stb_ua"]
            assert srv.redirect_ua == PROFILE["stb_ua"]
            assert srv.login_ua == PROFILE["stb_ua"]
            assert srv.tvod_ua == PROFILE["stb_ua"]
            assert srv.challenge_stbtype == [PROFILE["stbtype"]]
            assert srv.login_forms["stbtype"] == [PROFILE["stbtype"]]
            wait_for(lambda: (root / "run/media.ini").is_file())
            media_ini = (root / "run/media.ini").read_text()
            assert f"rtsp-user-agent = {PROFILE['stb_ua']}\n" in media_ini
            assert ("upstream-interface = lo0\n" in media_ini) == (sys.platform == "darwin")
            # No player request is made while waiting.  Renewal has to be
            # scheduled by the auth thread alone.
            wait_for(lambda: status().get("epg_heartbeats", 0) >= 1, 5)
            assert srv.logins_at_first_heartbeat == 1
            assert srv.heartbeat_path == "/iptvepg/datasource/heartbeat.jsp?playingigmp="
            assert srv.heartbeat_cookie_ok and srv.heartbeat_ua == PROFILE["stb_ua"]
            wait_for(lambda: srv.auth_calls >= 2, 8)
            assert srv.heartbeats >= 2
            wait_for(
                lambda: json.loads(get("127.0.0.1", v4, "/health"))["catchup"] == 1, 8
            )
            assert srv.tvod_ua == PROFILE["stb_ua"]
            assert srv.login_forms["stbtype"] == [PROFILE["stbtype"]]
            m3u = get("127.0.0.1", v4, "/playlist.m3u")
            assert b"catchup=\"append\"" in m3u and b"catchup-source" in m3u
            # Player listeners exist only after authentication, and a new token is
            # not needed in a log, health object or playlist.
            status_log = status()
            assert status_log["auth_ready"] is True
            assert status_log["auth_error_code"] == ""
            assert status_log["diagnostics_url"] == ("" if os.getenv("GW_EXPECT_HEADLESS") else f"http://127.0.0.1:{v4}/diagnostics")
            logs = (root / "service.log").read_text()
            body = json.dumps(status_log)
            for value in PROFILE.values():
                assert value not in logs and value not in body
            assert SID not in logs and SID not in body
            assert "FAKE-TOKEN" not in logs
            print("PASS: local challenge login, independent renewal and no value disclosure")
        # The real operator returns HTTP 200 with a JavaScript redirect and
        # GBK percent-encoded tips. Never forward its query or HTML to users.
        for code, tip, expected in [
            ("70116206", quote("您的用户帐号或密码不正确", encoding="gbk"), "您的用户帐号或密码不正确"),
            ("99999999", quote('模拟提示 "A" & <B>'), '模拟提示 "A" & <B>'),
            ("99999998", "%0A" + PROFILE["user_id"], "平台拒绝登录"),
            ("99999997", PROFILE["des_key"], "平台拒绝登录"),
            ("70116206<script>", "invalid", "鉴权未通过"),
        ]:
            srv.auth_error = (
                f'<script>window.location="/iptvepg/initframe/epg/qrcodeerror.jsp?errorcode={code}'
                f'&stbtype=" + getStbType() + "&userid={PROFILE["user_id"]}" '
                f'+ "&tips={tip}&nextpage=FAKE-TOKEN";</script>'
            ).encode()
            with gateway(exe, root, env):
                wait_for(lambda: status().get("auth") == "rejected")
                data = status()
                assert data["auth_error_code"] == (code if code.isdigit() else "")
                assert expected in data["auth_error_message"]
                if os.getenv("GW_EXPECT_HEADLESS"):
                    assert data["diagnostics_url"] == ""
                    page = ""
                else:
                    url = urlsplit(data["diagnostics_url"])
                    assert url.hostname == "127.0.0.1" and url.port not in (v4, v6)
                    page = get(url.hostname, url.port, url.path).decode()
                    if code == "99999999":
                        assert "模拟提示 &quot;A&quot; &amp; &lt;B&gt;" in page
                    else:
                        assert expected in page
                    assert (code in page) == code.isdigit()
                    if code == "70116206":
                        assert "user_id" in page and "des_key" in page
                    get(url.hostname, url.port, "/playlist.m3u", expect=403)
                logs = (root / "service.log").read_text()
                if code.isdigit() and expected != "平台拒绝登录":
                    assert f"errorcode={code} {expected}" in logs
                for secret in (PROFILE["user_id"], PROFILE["des_key"], SID, "FAKE-TOKEN"):
                    assert secret not in logs + page + json.dumps(data)
        srv.auth_error = None
        print("PASS: login error code, safe diagnostics and closed player routes")
        for replies in ([b"[]", b"{}"], [b"SessionExpired"]):
            srv.login_replies = list(replies)
            before = srv.tvod_calls
            with gateway(exe, root, env):
                wait_for(lambda: status().get("auth") == "rejected", 5)
                assert not status()["auth_ready"] and not srv.login_replies
                assert status()["auth_error_code"] == ""
                assert srv.tvod_calls == before + len(replies)
        print("PASS: bounded retry for empty samples, no retry for expired sessions")
        # With a long normal check interval, an external invalidation during a
        # catchup URL lookup must wake the worker for an immediate re-login.
        env["GW_TEST_AUTH_CHECK_SECONDS"] = "600"
        env["GW_TEST_AUTH_ROTATE_SECONDS"] = "3600"
        with gateway(exe, root, env):
            def health():
                return json.loads(get("127.0.0.1", v4, "/health"))

            wait_for(lambda: health().get("auth") == "ready", 15)
            wait_for(lambda: health().get("catchup") == 1, 8)
            logins = srv.login_calls
            srv.expire_next = True
            get("127.0.0.1", v4, "/tv?ch=7&b=20260101120000&d=900", expect=503)
            wait_for(lambda: srv.login_calls > logins, 5)
            wait_for(lambda: health().get("auth") == "ready", 5)
            wait_for(lambda: health().get("catchup") == 1, 5)
            print("PASS: invalidated session re-authenticates without waiting for the check interval")
            srv.pending = threading.Event()
            srv.release = threading.Event()
            srv.delay = True
            logins = srv.login_calls

            def request_replay():
                get("127.0.0.1", v4, "/tv?ch=7&b=20260101120000&d=900", expect=503)

            with ThreadPoolExecutor(1) as pool:
                old = pool.submit(request_replay)
                assert srv.pending.wait(4)
                srv.expire_next = True
                request_replay()
                wait_for(lambda: srv.login_calls > logins and health()["ok"], 5)
                srv.release.set()
                old.result()
                time.sleep(0.3)
                assert srv.login_calls == logins + 1 and health()["ok"]
            print("PASS: delayed response cannot revoke a replacement session")

        srv.expire_scan = True
        logins = srv.login_calls
        with gateway(exe, root, env):
            wait_for(lambda: srv.login_calls >= logins + 2 and health()["catchup"] == 1, 8)
            print("PASS: interrupted archive scan resumes with a new session")

        env["GW_TEST_AUTH_CHECK_SECONDS"] = "1"
        with gateway(exe, root, env):
            wait_for(lambda: health()["catchup"] == 1)
            logins = srv.login_calls
            wait_for(lambda: health()["epg_heartbeats"] >= 1, 5)
            srv.probe = "busy"
            wait_for(lambda: srv.probe is None, 5)
            before = health()["epg_heartbeats"]
            wait_for(lambda: health()["epg_heartbeats"] > before, 5)
            assert health()["ok"] and srv.login_calls == logins
            srv.probe = "expired"
            wait_for(lambda: srv.login_calls > logins and health()["catchup"] == 1, 5)
            assert health()["ok"] and srv.login_calls == logins + 1
            print("PASS: EPG heartbeat preserves session on 503 and restores it on expiry")
        env["GW_TEST_AUTH_CHECK_SECONDS"] = "600"
        with tempfile.TemporaryDirectory(dir="/tmp") as replay_root:
            replay_primary(exe, Path(replay_root), env, srv)
        srv.shutdown()


if __name__ == "__main__":
    main()
