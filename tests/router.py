"""Offline memory regression for 64 and 128 MiB containers, not a hardware benchmark."""

from concurrent.futures import ThreadPoolExecutor
import gzip
import http.client
import http.server
import json
import platform
import re
import socket
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from auth_protocol import Portal
from integration import AUTH_DEFAULT, PACKET, configure, get, running, settings, wait_for

HOST = "127.0.0.1"
RUN = Path("/tmp/iptv-gateway")
CG = Path("/sys/fs/cgroup")
IMAGE = b"\x89PNG\r\n\x1a\n" + bytes(12770)


def emulated(executable):
    """Cross-architecture targets use qemu, whose own memory breaks the PSS cap."""
    head = Path(executable).read_bytes()[:20]
    machine = int.from_bytes(head[18:20], "little")
    host = {"x86_64": 62, "aarch64": 183}.get(platform.machine())
    return head[:4] == b"\x7fELF" and host is not None and machine != host


class Pictures(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(len(IMAGE)))
        self.end_headers()
        self.wfile.write(IMAGE)


class Stream(socketserver.StreamRequestHandler):
    def handle(self):
        try:
            while line := self.rfile.readline():
                method = line.split()[0]
                headers = http.client.parse_headers(self.rfile)
                user_agent = headers.get("User-Agent")
                if user_agent:
                    self.server.seen_user_agents.add(user_agent)
                body = b""
                extra = "Session: 12345\r\n"
                if method == b"DESCRIBE":
                    body = b"v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\ns=Demo\r\nt=0 0\r\na=control:*\r\nm=video 0 RTP/AVP 33\r\na=rtpmap:33 MP2T/90000\r\na=control:trackID=0\r\n"
                    extra = "Content-Type: application/sdp\r\n"
                if method == b"SETUP":
                    extra += "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n"
                if method == b"OPTIONS":
                    extra = "Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN\r\n"
                self.wfile.write(
                    (
                        f"RTSP/1.0 200 OK\r\nCSeq: {headers['CSeq']}\r\n"
                        + extra
                        + f"Content-Length: {len(body)}\r\n\r\n"
                    ).encode()
                    + body
                )
                if method == b"PLAY":
                    frame = b"$" + struct.pack("!BH", 0, 7 * 188) + PACKET * 7
                    frames = getattr(self.server, "frames", (frame,))
                    interval = getattr(self.server, "interval", 0)
                    due = time.monotonic()
                    while True:
                        for payload in frames:
                            self.wfile.write(payload)
                            if interval:
                                due += interval
                                time.sleep(max(0, due - time.monotonic()))
                            else:
                                time.sleep(0.001)
        except OSError:
            pass


def process_pss(pid, proc=Path("/proc")):
    """Follow parent PIDs, including media workers, irrespective of comm truncation."""
    children = {}
    for status in proc.glob("[0-9]*/status"):
        try:
            parent = int(re.search(r"^PPid:\s+(\d+)", status.read_text(), re.M)[1])
        except (FileNotFoundError, ProcessLookupError):
            continue
        children.setdefault(parent, []).append(int(status.parent.name))
    pending = [pid]
    seen = set()
    main = descendants = 0
    while pending:
        current = pending.pop()
        if current in seen:
            continue
        seen.add(current)
        pending.extend(children.get(current, []))
        try:
            rollup = (proc / str(current) / "smaps_rollup").read_text()
        except (FileNotFoundError, ProcessLookupError):
            if current == pid:
                raise
            continue  # A short-lived worker exited during the scan.
        kib = int(re.search(r"^Pss:\s+(\d+)", rollup, re.M)[1])
        if current == pid:
            main = kib
        else:
            descendants += kib
    if not main or not descendants:
        raise RuntimeError("gateway or media PSS missing")
    return main, descendants


def sample(pid):
    main, descendants = process_pss(pid)
    pss = main + descendants
    tmp = 0
    for f in RUN.glob("*"):
        try:
            tmp += f.stat().st_blocks // 2
        except FileNotFoundError:
            pass
    sock = (
        int(re.search(r"^sock (\d+)", (CG / "memory.stat").read_text(), re.M)[1])
        // 1024
    )
    return (
        pss,
        tmp,
        sock,
        pss + tmp + sock,
        int((CG / "memory.current").read_text()) // 1024,
        main,
        descendants,
    )


def check_multicast(worker, root):
    """A late join must not drop or repeat TS at the shared batch handoff."""
    group = "239.255.0.1"
    address = str(root / "multicast.sock")
    conf = root / "multicast.ini"
    conf.write_text(
        "[global]\nworkers = 1\nmaxclients = 2\nverbosity = 4\n"
        f"upstream-interface = lo\n[bind]\n{address}\n[services]\n"
    )
    log = root / "multicast.log"
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender, log.open("wb") as output:
        sender.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(HOST))
        sender.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 0)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("", 0))
            port = probe.getsockname()[1]

        def join(client, count):
            client.settimeout(3)
            client.connect(address)
            client.sendall(
                f"GET /rtp/{group}:{port} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n".encode()
            )

            def attached():
                messages = log.read_bytes()
                return messages.count(b"Subscriber attached") == count or b"join failed:" in messages

            wait_for(attached)
            messages = log.read_bytes()
            if b"join failed:" in messages:
                if count == 1 and emulated(worker) and b"join failed: Protocol not available" in messages:
                    # qemu-user does not translate MCAST_JOIN_GROUP on some hosts.
                    print("SKIP multicast: emulated MCAST_JOIN_GROUP returned ENOPROTOOPT")
                    return False
                raise AssertionError(messages[-1000:])
            return True

        def burst(start, stop):
            # Include a sequence wrap, one out-of-order pair and a duplicate.
            order = list(range(start, stop))
            order[2:4] = [start + 3, start + 2]
            order.insert(12, start + 10)
            for i in order:
                header = struct.pack("!BBHII", 128, 33, (65520 + i) & 65535, 90 * i, 42)
                sender.sendto(header + payload(i), (group, port))
                time.sleep(0.001)
            return b"".join(payload(i) for i in range(start, stop))

        def payload(index):
            return (PACKET[:4] + struct.pack("!I", index) + PACKET[8:]) * 7

        with subprocess.Popen([worker, "--config", conf], stdout=output, stderr=output) as proc:
            try:
                wait_for(lambda: Path(address).exists())
                with socket.socket(socket.AF_UNIX) as first, socket.socket(socket.AF_UNIX) as second:
                    if not join(first, 1):
                        return
                    one = burst(0, 64)
                    with http.client.HTTPResponse(first) as a:
                        a.begin()
                        assert a.status == 200 and a.read(len(one)) == one
                        join(second, 2)
                        both = burst(64, 192)
                        with http.client.HTTPResponse(second) as b:
                            b.begin()
                            assert b.status == 200 and b.read(len(both)) == both
                            assert a.read(len(both)) == both
                        assert log.read_bytes().count(b"Subscriber joined shared payload batches") == 2
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    proc.kill()
    print("PASS multicast shared handoff, late join, reorder, duplicate and sequence wrap")


def check_media_pages(port):
    # The public diagnostics belong to the gateway, not its private backend.
    assert json.loads(get(HOST, port, "/status"))["ok"]
    assert "正在播放" in get(HOST, port, "/diagnostics").decode()
    for path in ("/player", "/status", "/status/sse", "/assets/icon-192.png", "/player.webmanifest"):
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(3)
            sock.connect(str(RUN / "media.sock"))
            sock.sendall(f"GET {path} HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n".encode())
            with http.client.HTTPResponse(sock) as reply:
                reply.begin()
                assert reply.status == 404, (path, reply.status)


def exercise(root, rtsp, logos):
    feed = root / "feed"
    guide = root / "xml.gz"
    with feed.open("w") as m, gzip.open(guide, "wt") as g:
        m.write("#EXTM3U\n")
        g.write("<tv>\n")
        for i in range(1, 119):
            quality = " 4K" if i in (1, 3) else ""
            m.write(
                f'#EXTINF:-1 tvg-id="{i}" tvg-chno="{i}" tvg-logo="http://{HOST}:{logos}/{i % 116}",Demo{i}{quality}\nrtsp://{HOST}:{rtsp}/stream/{i}\n'
            )
            g.write(
                f'<channel id="{i}"><display-name>Demo{i}</display-name></channel>\n'
            )
        for i in range(56426):
            g.write(
                f'<programme channel="{1 + i % 118}" start="{i:014d} +0800"><title>Demo {i}</title></programme>\n'
            )
        g.write("</tv>\n")
    cmd = configure(
        Path(sys.argv[1]), root, {}, dict(playlist=str(feed), xmltv=str(guide))
    )
    cfg = settings(root / "defaults.conf")
    memory = int((CG / "memory.max").read_text()) // 1024**2
    assert [
        int(cfg[k])
        for k in ("clients", "buffers", "epg_days_back", "epg_days_ahead", "logo_max_bytes")
    ] == {64: [2, 1024, 7, 1, 524288], 128: [2, 2048, 7, 2, 2097152]}[memory]
    port = int(cfg["port4"])
    logo_budget = int(cfg["logo_max_bytes"])

    def health():
        return json.loads(get(HOST, port, "/health"))

    stop = threading.Event()
    counts = [0, 0]

    def client(idx):
        c = http.client.HTTPConnection(HOST, port, timeout=5)
        try:
            c.request("GET", f"/tv?ch={idx + 1}")
            r = c.getresponse()
            assert r.status == 200, r.status
            while not stop.is_set():
                chunk = r.read(188 * 70)
                assert chunk == PACKET * 70
                counts[idx] += len(chunk)
        finally:
            c.close()

    samples = []

    errors = []

    def monitor():
        try:
            while not stop.wait(0.025):
                samples.append(sample(gateway.pid))
        except Exception as exc:
            errors.append(exc)

    portal = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Portal)
    portal.token_calls = portal.auth_calls = portal.login_calls = portal.tvod_calls = 0
    portal.redirect_calls = 0
    portal.login_replies = []
    portal.empty_once = False
    portal.expire_next = False
    portal.replay_queries = []
    portal.replies = {
        no: (200, b'{"playUrl":"rtsp://127.0.0.1:554/fake"}') for no in ("6", "306")
    }
    portal_errors = []
    portal.handle_error = lambda request, address: portal_errors.append(sys.exc_info()[1])
    threading.Thread(target=portal.serve_forever, daemon=True).start()
    auth_env = {
        "GW_TEST_AUTH_PORTAL": f"127.0.0.1:{portal.server_port}",
        "GW_TEST_AUTH_EPG": f"127.0.0.1:{portal.server_port}",
        "GW_TEST_AUTH_CHECK_SECONDS": "3600",
        "GW_TEST_AUTH_ROTATE_SECONDS": "21600",
    }
    try:
      with running(Path(sys.argv[1]), root, bypass=False, extra_env=auth_env) as gateway:
        wait_for(lambda: health()["ok"])
        assert health()["epg_progs"] == 56426
        check_media_pages(port)
        threads = [
            threading.Thread(target=client, args=(i,), daemon=True) for i in range(2)
        ] + [threading.Thread(target=monitor, daemon=True)]
        threads[0].start()
        try:
            wait_for(lambda: counts[0] > 188000)
            get(HOST, port, "/tv?ch=3", expect=503)
            assert health()["active"] == 1
            for t in threads[1:]:
                t.start()
            wait_for(lambda: min(counts) > 188000)
            get(HOST, port, "/tv?ch=4", expect=503)
            for _ in range(3):
                last = (RUN / "guide.gz").stat().st_ino
                cmd("refresh")
                for i in range(1, 119):
                    assert get(HOST, port, f"/logo/{i}") == IMAGE
                    time.sleep(0.01)
                wait_for(lambda: (RUN / "guide.gz").stat().st_ino != last)
                if memory == 128:
                    with ThreadPoolExecutor(4) as pool:
                        replies = list(pool.map(
                            lambda _: get(HOST, port, "/epgiptv.gz"), range(4)
                        ))
                    assert all(body == replies[0] for body in replies)
                    assert gzip.decompress(replies[0]) == get(HOST, port, "/epgiptv.xml")
                h = health()
                assert h["image_count"] > 0
                assert h["image_bytes"] <= logo_budget
                assert h["image_count"] <= logo_budget // len(IMAGE)
                assert h["active"] == 2 and h["ok"] and not h["epg_fail"]
            if errors:
                raise errors[0]
            assert all(t.is_alive() for t in threads) and min(counts) > 2000000
        finally:
            stop.set()
            for t in threads:
                if t.ident is not None:
                    t.join(6)
        if errors:
            raise errors[0]
        assert len(samples) > 40
        if portal_errors:
            raise portal_errors[0]
        assert portal.login_calls >= 1 and portal.tvod_calls >= 1
        peaks = list(map(max, zip(*samples)))
        print(
            "KiB peaks [application PSS, runtime files, cgroup socket, combined estimate, cgroup including fixture, main, children]",
            peaks,
            flush=True,
        )
        assert 0 < peaks[0]
        if emulated(sys.argv[1]):
            print("SKIP PSS cap: qemu adds interpreter memory", flush=True)
        else:
            assert peaks[3] < 24 * 1024
        print(
            "PASS RTSP bytes",
            counts,
            "images",
            h["image_bytes"],
            "samples",
            len(samples),
            "refreshes 3",
        )
    finally:
        portal.shutdown()
        portal.server_close()


if __name__ == "__main__":
    assert int((CG / "memory.max").read_text()) in (64 * 1024**2, 128 * 1024**2)
    with (
        tempfile.TemporaryDirectory(dir="/tmp") as d,
        socketserver.ThreadingTCPServer((HOST, 0), Stream) as media,
        http.server.ThreadingHTTPServer((HOST, 0), Pictures) as pictures,
    ):
        media.daemon_threads = True
        media.seen_user_agents = set()
        for server in (media, pictures):
            threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            check_multicast(Path(sys.argv[1]).with_name("rtp2httpd"), Path(d))
            exercise(Path(d), media.server_address[1], pictures.server_address[1])
            assert media.seen_user_agents == {AUTH_DEFAULT["stb_ua"]}
        except Exception:
            log = Path(d) / "service.log"
            if log.exists():
                print(log.read_text()[-1200:])
            raise
