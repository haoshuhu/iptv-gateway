"""Offline desktop regression and A/B harness. No installed config or external IPs."""
import argparse
import gzip
import http.client
import json
import os
import socket
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from integration import PACKET, configure, get, port, running, wait_for
from router import Stream, HOST


class MediaServer(socketserver.ThreadingTCPServer):
    request_queue_size = 128


def cpu(pid):
    # Sum gateway, media supervisor and worker CPU only. Exclude mock and players.
    rows = {}
    if sys.platform.startswith("linux"):
        ticks = os.sysconf("SC_CLK_TCK")
        for p in Path("/proc").glob("[0-9]*/stat"):
            try:
                fields = p.read_text().rsplit(")", 1)[1].split()
                rows[int(p.parent.name)] = (int(fields[1]), (int(fields[11]) + int(fields[12])) / ticks)
            except FileNotFoundError:
                pass
    else:
        for row in subprocess.check_output(["ps", "-axo", "pid=,ppid=,time="], text=True).splitlines():
            child, parent, stamp = row.split()
            seconds = 0
            for part in stamp.split(":"):
                seconds = seconds * 60 + float(part)
            rows[int(child)] = (int(parent), seconds)
    group = {pid}
    for _ in range(2):
        group.update(k for k, (parent, _) in rows.items() if parent in group)
    return sum(rows[k][1] for k in group)


def measure(args, exe, root, server):
    playlist, xml = root / "feed", root / "tv.gz"
    playlist.write_text("#EXTM3U\n" + "".join(
        f'#EXTINF:-1 tvg-id="{i}" tvg-chno="{i}",Demo{i}\nrtsp://{HOST}:{server.server_address[1]}/stream/{i}\n'
        for i in range(1, 134)))
    with gzip.open(xml, "wt") as guide:
        guide.write('<tv>\n<channel id="1"><display-name>Demo</display-name></channel>\n'
                    '<programme channel="1" start="20260101000000 +0800"><title>A</title></programme>\n</tv>\n')
    v4 = port(socket.AF_INET)
    configure(exe, root, dict(port4=v4, port6=port(socket.AF_INET6), buffers=args.buffers,
                              workers=args.workers, clients=max(8, args.viewers)),
              dict(playlist=playlist, xmltv=xml))
    health = lambda: json.loads(get(HOST, v4, "/health"))
    with running(exe, root) as proc, ThreadPoolExecutor(max_workers=max(16, args.viewers)) as pool:
        wait_for(lambda: health()["media_up"] and health()["channels"] == 133)
        report = dict(binary=str(exe.parent), buffers=args.buffers, workers=args.workers)
        if args.requests:
            before = cpu(proc.pid)
            start = time.monotonic()
            assert all(pool.map(lambda _: health()["channels"] == 133, range(args.requests)))
            report["http_rps"] = round(args.requests / (time.monotonic() - start))
            report["http_us"] = round((cpu(proc.pid) - before) * 1e6 / args.requests)
        stop = threading.Event()
        counts = [0] * args.viewers

        def play(index):
            conn = http.client.HTTPConnection(HOST, v4, timeout=5)
            try:
                conn.request("GET", f"/tv?ch={index + 1}")
                with conn.getresponse() as r:
                    assert r.status == 200, r.status
                    seq = 0
                    while not stop.is_set():
                        data = r.read(len(server.period))
                        assert data == server.period, (index, seq, len(data), data[:12])
                        counts[index] += len(data)
                        seq += 1
            finally:
                conn.close()

        jobs = [pool.submit(play, i) for i in range(args.viewers)]
        try:
            wait_for(lambda: all(counts) or any(j.done() for j in jobs))
            for job in jobs:
                if job.done():
                    job.result()
            assert health()["active"] == args.viewers
            before, initial = cpu(proc.pid), sum(counts)
            start = time.monotonic()
            time.sleep(args.seconds)
            elapsed = time.monotonic() - start
            report["cpu_pct"] = round(100 * (cpu(proc.pid) - before) / elapsed, 2)
            report["mbps"] = round(8 * (sum(counts) - initial) / elapsed / 1e6, 2)
        finally:
            stop.set()
            for job in jobs:
                job.result()
        wait_for(lambda: health()["active"] == 0)
        report["handoffs"] = (root / "service.log").read_text().count("media handoff acknowledged")
        print(json.dumps(report), flush=True)
        if args.direct:
            assert report["handoffs"] == args.viewers


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("--viewers", type=int, default=8)
    parser.add_argument("--requests", type=int, default=0)
    parser.add_argument("--seconds", type=float, default=3)
    parser.add_argument("--workers", type=int, default=1)
    parser.add_argument("--buffers", type=int, default=65536)
    parser.add_argument("--direct", action="store_true")
    parser.add_argument("--uhd", action="store_true", help="pace each viewer at 40 Mbps")
    args = parser.parse_args()
    with MediaServer((HOST, 0), Stream) as server, tempfile.TemporaryDirectory(dir="/tmp") as temp:
        server.seen_user_agents = set()
        # Number every TS packet to detect gaps, duplicates and reordering at handoff.
        blocks = [b"".join(PACKET[:4] + struct.pack("!I", i * 7 + k) + PACKET[8:]
                           for k in range(7)) for i in range(128)]
        server.period = b"".join(blocks)
        server.frames = [b"$" + struct.pack("!BH", 0, len(b)) + b for b in blocks]
        if args.uhd:
            server.frames = [b"".join(server.frames[i:i + 16]) for i in range(0, len(blocks), 16)]
            server.interval = 16 * 1316 * 8 / 40_000_000
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            measure(args, args.exe.resolve(), Path(temp), server)
        except Exception:
            log = Path(temp) / "service.log"
            if log.exists():
                print(log.read_text()[-4500:], file=sys.stderr)
            raise
        finally:
            server.shutdown()
