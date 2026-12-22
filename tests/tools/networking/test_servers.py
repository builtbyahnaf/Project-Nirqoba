"""Controlled local HTTP/HTTPS test servers for Phase 7 integration tests.

The servers bind only to 127.0.0.1. They never contact the public network.
TLS certificates are the committed test fixtures under
tests/integration/fixtures/networking/certs.
"""

from __future__ import annotations

import argparse
import os
import signal
import socket
import socketserver
import ssl
import sys
import threading
import time
import urllib.parse


LARGE_CHUNK = b"0123456789ABCDEF"


def ssl_context(cert_dir: str, mode: str) -> ssl.SSLContext:
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    if mode == "old":
        try:
            context.minimum_version = ssl.TLSVersion.TLSv1
            context.maximum_version = ssl.TLSVersion.TLSv1_1
            context.set_ciphers("ALL:@SECLEVEL=0")
        except Exception:
            pass
        key = "server"
    elif mode == "wrong":
        key = "wrong_host"
    elif mode == "expired":
        key = "expired"
    elif mode == "untrusted":
        key = "untrusted"
    else:
        key = "server"
    if mode == "tls12":
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        context.maximum_version = ssl.TLSVersion.TLSv1_2
    cert = os.path.join(cert_dir, key + ".pem")
    keyfile = os.path.join(cert_dir, key + ".key")
    context.load_cert_chain(certfile=cert, keyfile=keyfile)
    return context


class QuietMixin:
    def handle_error(self, request, client_address):
        pass


class ThreadingServer(QuietMixin, socketserver.ThreadingMixIn,
                      socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 128


class QuietSslServer(QuietMixin, socketserver.ThreadingMixIn,
                     socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 128


class Handler(socketserver.StreamRequestHandler):
    timeout = 10

    def handle(self):
        try:
            self.process()
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError,
                TimeoutError, OSError):
            pass

    def write_raw(self, data: bytes):
        try:
            self.wfile.write(data)
            self.wfile.flush()
        except OSError:
            pass

    def process(self):
        raw_line = self.rfile.readline(65537)
        if not raw_line or len(raw_line) > 65536:
            return
        try:
            line = raw_line.decode("latin-1").rstrip("\r\n")
            method, target, version = line.split(" ", 2)
        except ValueError:
            self.write_raw(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n")
            return
        headers: list[tuple[str, str]] = []
        header_bytes = 0
        while True:
            header_line = self.rfile.readline(65537)
            if not header_line:
                return
            header_bytes += len(header_line)
            if header_bytes > 1024 * 1024:
                return
            text = header_line.decode("latin-1")
            if text in ("\r\n", "\n"):
                break
            if ":" not in text:
                continue
            name, value = text.split(":", 1)
            headers.append((name.strip(), value.strip()))

        def header(name: str, default: str = "") -> str:
            lowered = name.lower()
            for key, value in headers:
                if key.lower() == lowered:
                    return value
            return default

        body = b""
        declared = header("Content-Length")
        if declared:
            try:
                length = int(declared)
            except ValueError:
                length = 0
            if length > 16 * 1024 * 1024:
                return
            if length > 0:
                body = self.rfile.read(length)

        parsed = urllib.parse.urlsplit(target)
        path = parsed.path or "/"
        query = parsed.query
        self.route(method, target, path, query, headers, body, header)

    def route(self, method, target, path, query, headers, body, header):
        if path == "/hello":
            self.reply(200, "OK", [("Content-Type", "text/plain"),
                                   ("X-Test", "alpha"),
                                   ("X-Dup", "one"),
                                   ("X-Dup", "two")], b"hello world",
                       method)
            return
        if path == "/head":
            self.reply(200, "OK", [("Content-Type", "text/plain"),
                                   ("X-Meta", "head-value")],
                       b"this body must not be transferred for HEAD", method)
            return
        if path == "/sink":
            self.reply(200, "OK", [("Content-Type", "text/plain")],
                       b"sunk", method)
            return
        if path == "/status404":
            self.reply(404, "Not Found", [("Content-Type", "text/plain")],
                       b"not found here", method)
            return
        if path == "/status500":
            self.reply(500, "Internal Server Error",
                       [("Content-Type", "text/plain")],
                       b"server failure", method)
            return
        if path == "/empty":
            self.write_raw(b"HTTP/1.1 204 No Content\r\nX-Empty: yes\r\n"
                           b"Connection: close\r\n\r\n")
            return
        if path == "/empty200":
            self.reply(200, "OK", [("X-Empty", "zero")], b"", method)
            return
        if path == "/method" or path == "/echo":
            parts = [method.encode("latin-1"), b"|", target.encode("latin-1"),
                     b"|", header("X-Custom").encode("latin-1"), b"|",
                     header("Content-Type").encode("latin-1"), b"|"]
            response = b"".join(parts) + body
            self.reply(200, "OK",
                       [("Content-Type", "application/octet-stream"),
                        ("X-Request-Method", method)],
                       response, method)
            return
        if path == "/chunked":
            data = (b"HTTP/1.1 200 OK\r\n"
                    b"Transfer-Encoding: chunked\r\n"
                    b"Content-Type: text/plain\r\n"
                    b"X-Chunked: yes\r\n"
                    b"Connection: close\r\n\r\n"
                    b"6;ext=1\r\nhello \r\n"
                    b"7\r\nchunked\r\n"
                    b"6\r\n world\r\n"
                    b"0\r\nX-Trailer: done\r\n\r\n")
            self.write_raw(data)
            return
        if path == "/chunked-empty":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\n0\r\n\r\n")
            return
        if path == "/close":
            self.write_raw(b"HTTP/1.1 200 OK\r\nConnection: close\r\n"
                           b"Content-Type: text/plain\r\n\r\n"
                           b"close-delimited-body")
            return
        if path == "/redirect1":
            self.reply(302, "Found", [("Location", "/redirect2")], b"", method)
            return
        if path == "/redirect2":
            self.reply(302, "Found", [("Location", "/hello")], b"", method)
            return
        if path == "/redirect-abs":
            host = header("Host", "127.0.0.1")
            self.reply(301, "Moved Permanently",
                       [("Location", "http://" + host + "/hello")], b"",
                       method)
            return
        if path == "/redirect-loop":
            self.reply(302, "Found", [("Location", "/redirect-loop")], b"",
                       method)
            return
        if path == "/header-echo":
            echo_fields = [header("Authorization"), header("Cookie"),
                           header("Host"), header("X-Keep")]
            self.reply(200, "OK", [("Content-Type", "text/plain")],
                       "|".join(echo_fields).encode("latin-1"), method)
            return
        if path == "/redirect-echo":
            self.reply(302, "Found", [("Location", "/header-echo")], b"",
                       method)
            return
        if path == "/redirect-cross":
            self.reply(302, "Found",
                       [("Location", "http://127.0.0.1:19181/header-echo")],
                       b"", method)
            return
        if path == "/redirect-downgrade":
            self.reply(302, "Found",
                       [("Location", "http://127.0.0.1:19180/hello")], b"",
                       method)
            return
        if path == "/redirect-file":
            self.reply(302, "Found", [("Location", "file:///etc/passwd")],
                       b"", method)
            return
        if path == "/redirect303":
            self.reply(303, "See Other", [("Location", "/method")], b"",
                       method)
            return
        if path == "/redirect307":
            self.reply(307, "Temporary Redirect", [("Location", "/echo")],
                       b"", method)
            return
        if path == "/redirect308":
            self.reply(308, "Permanent Redirect", [("Location", "/echo")],
                       b"", method)
            return
        if path == "/binary":
            self.reply(200, "OK",
                       [("Content-Type", "application/octet-stream")],
                       bytes(range(256)) * 4, method)
            return
        if path == "/unicode":
            self.reply(200, "OK",
                       [("Content-Type", "text/plain; charset=utf-8")],
                       "héllo 日本語 🚀\n".encode("utf-8"), method)
            return
        if path == "/large" or path == "/large-chunked":
            try:
                size = int(urllib.parse.parse_qs(query).get("size", ["65536"])[0])
            except ValueError:
                size = 65536
            size = max(0, min(size, 8 * 1024 * 1024))
            payload = (LARGE_CHUNK * ((size // len(LARGE_CHUNK)) + 1))[:size]
            if method == "HEAD":
                self.reply(200, "OK",
                           [("Content-Type", "application/octet-stream")],
                           payload, method)
                return
            if path == "/large-chunked":
                head = (b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                        b"Content-Type: application/octet-stream\r\n"
                        b"Connection: close\r\n\r\n")
                self.write_raw(head)
                offset = 0
                while offset < len(payload):
                    chunk = payload[offset:offset + 8192]
                    self.write_raw(("%x\r\n" % len(chunk)).encode("ascii") +
                                   chunk + b"\r\n")
                    offset += len(chunk)
                self.write_raw(b"0\r\n\r\n")
            else:
                self.reply(200, "OK",
                           [("Content-Type", "application/octet-stream")],
                           payload, method)
            return
        if path == "/slow":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"
                           b"Connection: close\r\n\r\n")
            self.wfile.flush()
            time.sleep(2.0)
            self.write_raw(b"later")
            return
        if path == "/slow-headers":
            time.sleep(2.0)
            self.reply(200, "OK", [], b"late", method)
            return
        if path == "/close-early":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n"
                           b"Connection: close\r\n\r\nshort")
            return
        if path == "/huge-header":
            self.write_raw(b"HTTP/1.1 200 OK\r\nX-Huge: " +
                           b"a" * 200000 + b"\r\nContent-Length: 0\r\n\r\n")
            return
        if path == "/huge-body":
            self.reply(200, "OK", [("Content-Type", "text/plain")],
                       b"x" * 4096, method)
            return
        if path == "/malformed-status":
            self.write_raw(b"HTTP/1.1 20x Bad\r\nContent-Length: 0\r\n\r\n")
            return
        if path == "/malformed-status-line":
            self.write_raw(b"NOTHTTP 200 OK\r\nContent-Length: 0\r\n\r\n")
            return
        if path == "/malformed-header":
            self.write_raw(b"HTTP/1.1 200 OK\r\nBrokenHeaderLine\r\n"
                           b"Content-Length: 0\r\n\r\n")
            return
        if path == "/invalid-cl":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: abc\r\n\r\n")
            return
        if path == "/negative-cl":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: -5\r\n\r\n")
            return
        if path == "/conflicting-cl":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"
                           b"Content-Length: 7\r\n\r\nhello")
            return
        if path == "/same-cl":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"
                           b"Content-Length: 5\r\nConnection: close\r\n\r\n"
                           b"hello")
            return
        if path == "/conflicting-framing":
            self.write_raw(b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"
                           b"Transfer-Encoding: chunked\r\n\r\n"
                           b"5\r\nhello\r\n0\r\n\r\n")
            return
        if path == "/invalid-te":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\n"
                           b"\r\n")
            return
        if path == "/duplicate-te":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Transfer-Encoding: chunked\r\n\r\n"
                           b"0\r\n\r\n")
            return
        if path == "/bad-chunk-size":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\nzz\r\nhello\r\n0\r\n\r\n")
            return
        if path == "/bad-chunk-lf":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\n5\nhello\r\n0\r\n\r\n")
            return
        if path == "/truncated-chunk":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\n10\r\nshort")
            return
        if path == "/missing-chunk-end":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\n5\r\nhello\r\n")
            return
        if path == "/bad-trailer":
            self.write_raw(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                           b"Connection: close\r\n\r\n5\r\nhello\r\n"
                           b"0\r\nBadTrailer\r\n\r\n")
            return
        if path == "/lf-only":
            self.write_raw(b"HTTP/1.1 200 OK\nContent-Length: 2\n\nok")
            return
        if path == "/status-1xx":
            self.write_raw(b"HTTP/1.1 199 Odd\r\nContent-Length: 0\r\n\r\n")
            return
        self.reply(404, "Not Found", [("Content-Type", "text/plain")],
                   b"unknown route", method)

    def reply(self, status: int, reason: str, headers, body: bytes,
              method: str):
        lines = [f"HTTP/1.1 {status} {reason}"]
        for name, value in headers:
            lines.append(f"{name}: {value}")
        lines.append(f"Content-Length: {len(body)}")
        lines.append("Connection: close")
        head = ("\r\n".join(lines) + "\r\n\r\n").encode("latin-1")
        self.write_raw(head)
        if method != "HEAD" and body:
            self.write_raw(body)


def serve_http(port: int, cert_dir: str | None, mode: str | None):
    try:
        if cert_dir is None:
            server = ThreadingServer(("127.0.0.1", port), Handler)
        else:
            server = QuietSslServer(("127.0.0.1", port), Handler)
            try:
                server.socket = ssl_context(cert_dir, mode or "normal").wrap_socket(
                    server.socket, server_side=True)
            except Exception:
                server.server_close()
                raise
    except OSError as error:
        raise RuntimeError(
            f"cannot bind 127.0.0.1:{port}: {error}"
        ) from error
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ready-file", required=True)
    parser.add_argument("--cert-dir", default="")
    parser.add_argument("--http-port", type=int, default=19180)
    parser.add_argument("--cross-port", type=int, default=19181)
    parser.add_argument("--https-port", type=int, default=19443)
    parser.add_argument("--wrong-host-port", type=int, default=19444)
    parser.add_argument("--expired-port", type=int, default=19445)
    parser.add_argument("--untrusted-port", type=int, default=19446)
    parser.add_argument("--old-port", type=int, default=19447)
    parser.add_argument("--tls12-port", type=int, default=19448)
    args = parser.parse_args()
    stop_event = threading.Event()

    def request_stop(_signum, _frame):
        stop_event.set()

    for signal_name in ("SIGTERM", "SIGINT"):
        signal_value = getattr(signal, signal_name, None)
        if signal_value is not None:
            try:
                signal.signal(signal_value, request_stop)
            except (ValueError, OSError):
                pass

    servers = []
    try:
        servers.append(serve_http(args.http_port, None, None))
        servers.append(serve_http(args.cross_port, None, None))
        servers.append(serve_http(args.https_port, args.cert_dir, "normal"))
        servers.append(serve_http(args.wrong_host_port, args.cert_dir, "wrong"))
        servers.append(serve_http(args.expired_port, args.cert_dir, "expired"))
        servers.append(serve_http(args.untrusted_port, args.cert_dir,
                                  "untrusted"))
        servers.append(serve_http(args.old_port, args.cert_dir, "old"))
        servers.append(serve_http(args.tls12_port, args.cert_dir, "tls12"))
        ready_parent = os.path.dirname(os.path.abspath(args.ready_file))
        if ready_parent:
            os.makedirs(ready_parent, exist_ok=True)
        with open(args.ready_file, "w", encoding="ascii") as handle:
            handle.write("ready\n")
        while not stop_event.wait(1.0):
            pass
    finally:
        for server in servers:
            try:
                server.shutdown()
            except Exception:
                pass
            try:
                server.server_close()
            except Exception:
                pass
        try:
            os.unlink(args.ready_file)
        except OSError:
            pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
