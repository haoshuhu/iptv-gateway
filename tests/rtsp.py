"""Check the patched media worker with both variants of ZX framing."""

import socket
import struct
import sys
import tempfile
import time
from pathlib import Path

from integration import ROOT, configure, get, port, running, wait_for

sys.path.insert(0, str(ROOT / "build/e2e/e2e"))
from helpers.mock_rtsp import MockRTSPServer
from helpers.rtp import TS_NULL_PACKET, make_rtp_packet


class ZX(MockRTSPServer):
    def _after_play(self, conn, addr):
        try:
            for i in range(200):
                raw = b"ZX" + bytes(6) + TS_NULL_PACKET * 7
                payload = (
                    make_rtp_packet(i, i * 3600, payload=raw)
                    if self._encapsulate_rtp
                    else raw
                )
                conn.sendall(b"\x24" + struct.pack("!BH", 0, len(payload)) + payload)
                time.sleep(0.002)
        except OSError:
            pass


def test(exe, rtp):
    source = ZX(encapsulate_rtp=rtp)
    source.start()
    try:
        with tempfile.TemporaryDirectory(dir="/tmp") as d:
            root = Path(d)
            (root / "feed").write_text(
                f'#EXTM3U\n#EXTINF:-1 tvg-id="001" tvg-chno="7",Demo\nrtsp://127.0.0.1:{source.port}/stream\n'
            )
            (root / "guide").write_text(
                '<tv>\n<channel id="001"><display-name>Demo</display-name></channel>\n<programme channel="001"><title>Demo</title></programme>\n</tv>\n'
            )
            v4 = port(socket.AF_INET)
            configure(
                exe,
                root,
                dict(port4=v4, port6=port(socket.AF_INET6)),
                dict(playlist=str(root / "feed"), xmltv=str(root / "guide")),
            )
            with running(exe, root):
                wait_for(lambda: b'"ok":true' in get("127.0.0.1", v4, "/health"))
                assert get("127.0.0.1", v4, "/tv?ch=7", 188 * 70) == TS_NULL_PACKET * 70
                print("PASS: RTSP /", "RTP /" if rtp else "", "ZX / MPEG-TS")
    finally:
        source.stop()


if __name__ == "__main__":
    for mode in (True, False):
        test(Path(sys.argv[1]).resolve(), mode)
