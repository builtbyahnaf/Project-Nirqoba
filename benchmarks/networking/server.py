"""Controlled local echo endpoints for the networking benchmark.

The TCP endpoint echoes every received chunk and the UDP endpoint echoes every
datagram. Both bind only to 127.0.0.1. The script writes a ready marker after
all sockets are bound and runs until its parent terminates it.
"""

from __future__ import annotations

import argparse
import socket
import socketserver
import threading
import time


class EchoHandler(socketserver.BaseRequestHandler):
    def handle(self):
        try:
            while True:
                data = self.request.recv(65536)
                if not data:
                    return
                self.request.sendall(data)
        except OSError:
            return


class ThreadingTCPServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve_udp(port: int, stop_event: threading.Event):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("127.0.0.1", port))
    sock.settimeout(0.2)
    try:
        while not stop_event.is_set():
            try:
                data, address = sock.recvfrom(65535)
            except socket.timeout:
                continue
            except OSError:
                break
            try:
                sock.sendto(data, address)
            except OSError:
                pass
    finally:
        sock.close()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ready-file", required=True)
    parser.add_argument("--tcp-port", type=int, default=19200)
    parser.add_argument("--udp-port", type=int, default=19201)
    args = parser.parse_args()

    tcp_server = ThreadingTCPServer(("127.0.0.1", args.tcp_port), EchoHandler)
    tcp_thread = threading.Thread(target=tcp_server.serve_forever, daemon=True)
    tcp_thread.start()

    stop_event = threading.Event()
    udp_thread = threading.Thread(target=serve_udp, args=(args.udp_port, stop_event), daemon=True)
    udp_thread.start()

    with open(args.ready_file, "w", encoding="ascii") as handle:
        handle.write("ready\n")
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        pass
    finally:
        stop_event.set()
        tcp_server.shutdown()
        tcp_server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
