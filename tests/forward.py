"""A real loopback TLS hop with different frontend names and backend ports."""

import gzip
import http.client
import http.server
import re
import socket
import socketserver
import ssl
import subprocess
import threading
import xml.etree.ElementTree as ET
from contextlib import contextmanager
from urllib.parse import urlsplit


class Proxy(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        h, p = self.server.target
        c = http.client.HTTPConnection(h, p, timeout=8)
        try:
            c.request(
                "GET",
                self.path,
                headers={
                    "Host": "unused.invalid",
                    "X-Forwarded-Host": "unused.invalid",
                },
            )
            r = c.getresponse()
            self.send_response(r.status)
            self.end_headers()
            while buf := r.read(4096):
                self.wfile.write(buf)
        except OSError:
            pass
        finally:
            c.close()


class LoopbackServer(http.server.ThreadingHTTPServer):
    def server_bind(self):
        # HTTPServer.server_bind resolves the address with getfqdn().
        # This fixture only binds numeric loopback addresses.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


class LoopbackServer6(LoopbackServer):
    address_family = socket.AF_INET6


@contextmanager
def forward(root, ver, port):
    host = "::1" if ver == 6 else "127.0.0.1"
    name = f"tv{ver}.example.org"
    key = root / f"key{ver}"
    cert = root / f"crt{ver}"
    conf = root / f"ssl{ver}"
    conf.write_text(
        f"[req]\ndistinguished_name=dn\nprompt=no\nx509_extensions=ext\n[dn]\nCN={name}\n[ext]\nsubjectAltName=DNS:{name}\n"
    )
    subprocess.run(
        [
            "openssl",
            "req",
            "-x509",
            "-newkey",
            "rsa:2048",
            "-nodes",
            "-days",
            "1",
            "-config",
            conf,
            "-keyout",
            key,
            "-out",
            cert,
        ],
        capture_output=True,
        check=True,
    )
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    client = ssl.create_default_context(cafile=str(cert))
    server = LoopbackServer6 if ver == 6 else LoopbackServer
    with server((host, 0), Proxy) as srv:
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
        srv.target = (host, port)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        base = f"https://{name}:{srv.server_port}"

        def get(url, length=None, expect=200):
            u = urlsplit(url)
            assert u.scheme + "://" + u.netloc == base
            conn = http.client.HTTPSConnection(name, u.port, context=client, timeout=8)
            # Keep SNI and certificate validation while avoiding real DNS and WAN traffic.
            conn._create_connection = lambda addr, *args, **kwargs: (
                socket.create_connection((host, addr[1]), timeout=8)
            )
            try:
                conn.request("GET", u.path + "?" + u.query)
                r = conn.getresponse()
                assert r.status == expect
                return r.read(length)
            finally:
                conn.close()

        def check(token, packet):
            get(base + "/playlist.m3u", expect=401)
            m3u = get(base + "/playlist.m3u?token=" + token).decode().splitlines()
            guide = re.search(r'url-tvg="([^"]+)"', m3u[0])[1]
            tv = ET.fromstring(gzip.decompress(get(guide)))
            icon = tv.find("channel/icon").get("src")
            assert get(icon).startswith(b"\x89PNG")
            assert get(re.search(r'tvg-logo="([^"]+)"', m3u[1])[1]) == get(icon)
            for suffix in ("", "&b=20260101120000&d=3600"):
                assert get(m3u[2] + suffix, 188 * 10) == packet * 10

        try:
            yield base, check
        finally:
            srv.shutdown()
