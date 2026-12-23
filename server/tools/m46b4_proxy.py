#!/usr/bin/env python3
"""Loopback proxy for the M46b-4 6v6 device regression.

The emulator's port 12393 (the temp server's game port) and the HTTP login
ports are reversed to this process.  HTTP connections are plain byte tunnels;
framed game connections are tunnelled client->server verbatim while the
server->client stream is parsed by response frame.  A status=1 reply to
cs_battle_challenge (0x27DE -> 0x27DF) has its sc_fight_request body replaced
with the 12-unit fixture from m46b4_fixture.py, keeping the server's reward,
score and telemetry suffix intact.

The fixture mode is read from --mode-file on every 0x27DF reply, so a test can
switch between win1, win0 and off without restarting the proxy or the client.

Usage:
  python3 tools/m46b4_proxy.py --listen 12394 --upstream 12393 \\
      --fixture off --mode-file /tmp/pkq_m46b4_mode \\
      --dump-prefix /tmp/pkq_m46b4_resp
"""
import argparse
import os
import socket
import struct
import sys
import threading
import time

import m46b4_fixture


def log(message: str) -> None:
    print(f"[m46b4-proxy] {message}", flush=True)


def recv_exact(sock: socket.socket, count: int) -> bytes:
    data = bytearray()
    while len(data) < count:
        chunk = sock.recv(count - len(data))
        if not chunk:
            raise EOFError
        data.extend(chunk)
    return bytes(data)


def looks_like_http(head: bytes) -> bool:
    return head[:4] in (b"GET ", b"POST", b"HEAD", b"PUT ", b"DELE",
                        b"OPTI", b"CONN")


class Proxy:
    def __init__(self, listen_port: int, upstream_port: int, fixture: str,
                 mode_file: str, dump_prefix: str):
        self.listen_port = listen_port
        self.upstream_port = upstream_port
        self.fixture = fixture
        self.mode_file = mode_file
        self.dump_prefix = dump_prefix
        self.counter = 0
        self.counter_lock = threading.Lock()

    def current_mode(self) -> str:
        if self.mode_file:
            try:
                with open(self.mode_file, encoding="utf-8") as handle:
                    mode = handle.read().strip()
                if mode in ("win1", "win0", "off"):
                    return mode
            except OSError:
                pass
        return self.fixture

    def dump_response(self, mode: str, original: bytes, rewritten: bytes) -> None:
        if not self.dump_prefix:
            return
        with self.counter_lock:
            self.counter += 1
            number = self.counter
        tag = f"{mode}_{number}"
        directory = os.path.dirname(self.dump_prefix)
        if directory:
            os.makedirs(directory, exist_ok=True)
        base = f"{self.dump_prefix}_{tag}"
        with open(base + "_orig.bin", "wb") as handle:
            handle.write(original)
        with open(base + "_fixture.bin", "wb") as handle:
            handle.write(rewritten)
        with open(base + "_summary.txt", "w", encoding="utf-8") as handle:
            handle.write(
                f"mode={mode}\norig_bytes={len(original)}\n"
                f"fixture_bytes={len(rewritten)}\n"
                f"scenario={m46b4_fixture.scenario_summary(mode == 'win1')}\n")

    def handle(self, client: socket.socket, peer) -> None:
        upstream = None
        try:
            head = recv_exact(client, 4)
            upstream = socket.create_connection(("127.0.0.1", self.upstream_port))
            if looks_like_http(head):
                upstream.sendall(head)
                self.pipe_http(client, upstream)
            else:
                upstream.sendall(head)
                sender = threading.Thread(
                    target=self.pipe_c2s, args=(client, upstream), daemon=True)
                sender.start()
                self.pipe_s2c(upstream, client)
        except (EOFError, ConnectionError, OSError):
            pass
        finally:
            for sock in (client, upstream):
                if sock is not None:
                    try:
                        sock.close()
                    except OSError:
                        pass

    @staticmethod
    def pipe_http(client: socket.socket, upstream: socket.socket) -> None:
        def pump(src: socket.socket, dst: socket.socket) -> None:
            try:
                while True:
                    chunk = src.recv(65536)
                    if not chunk:
                        break
                    dst.sendall(chunk)
            except OSError:
                pass
            finally:
                try:
                    dst.shutdown(socket.SHUT_WR)
                except OSError:
                    pass

        other = threading.Thread(target=pump, args=(upstream, client), daemon=True)
        other.start()
        pump(client, upstream)
        other.join(timeout=30)

    @staticmethod
    def pipe_c2s(client: socket.socket, upstream: socket.socket) -> None:
        try:
            while True:
                chunk = client.recv(65536)
                if not chunk:
                    break
                upstream.sendall(chunk)
        except OSError:
            pass
        finally:
            try:
                upstream.shutdown(socket.SHUT_WR)
            except OSError:
                pass

    def pipe_s2c(self, upstream: socket.socket, client: socket.socket) -> None:
        try:
            while True:
                header = recv_exact(upstream, 4)
                total = struct.unpack(">I", header)[0]
                if total < 7 or total > 16 * 1024 * 1024:
                    # Not a response frame: pass the bytes through and stop
                    # trying to interpret this connection.
                    client.sendall(header)
                    while True:
                        chunk = upstream.recv(65536)
                        if not chunk:
                            return
                        client.sendall(chunk)
                rest = recv_exact(upstream, total - 4)
                frame = header + rest
                kind = rest[0]
                cmd = (rest[1] << 8) | rest[2]
                payload = rest[3:]
                mode = self.current_mode()
                if (kind == 0 and cmd == 0x27DF and payload and payload[0] == 1
                        and mode in ("win1", "win0")):
                    try:
                        new_payload = m46b4_fixture.splice_battle_payload(
                            payload, mode == "win1")
                    except Exception as exc:  # keep the stream alive on bad input
                        log(f"fixture splice failed cmd=0x{cmd:04x}: {exc}")
                        client.sendall(frame)
                        continue
                    new_total = 7 + len(new_payload)
                    rewritten = (struct.pack(">I", new_total) + bytes([kind])
                                 + struct.pack(">H", cmd) + new_payload)
                    self.dump_response(mode, frame, rewritten)
                    log(f"s2c cmd=0x{cmd:04x} payload={len(payload)}B "
                        f"-> fixture({mode})={len(new_payload)}B")
                    client.sendall(rewritten)
                else:
                    if kind == 0:
                        log(f"s2c cmd=0x{cmd:04x} {len(payload)}B"
                            + (" (pass)" if cmd == 0x27DF else ""))
                    client.sendall(frame)
        except (EOFError, ConnectionError, OSError):
            pass

    def serve(self) -> None:
        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        listener.bind(("127.0.0.1", self.listen_port))
        listener.listen(32)
        log(f"listening 127.0.0.1:{self.listen_port} -> upstream "
            f"127.0.0.1:{self.upstream_port} fixture={self.fixture} "
            f"mode_file={self.mode_file}")
        while True:
            client, peer = listener.accept()
            threading.Thread(target=self.handle, args=(client, peer),
                             daemon=True).start()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--listen", type=int, default=12394)
    parser.add_argument("--upstream", type=int, default=12393)
    parser.add_argument("--fixture", default="off",
                        choices=("off", "win1", "win0"))
    parser.add_argument("--mode-file", default="")
    parser.add_argument("--dump-prefix", default="")
    args = parser.parse_args()
    Proxy(args.listen, args.upstream, args.fixture, args.mode_file,
          args.dump_prefix).serve()
    return 0


if __name__ == "__main__":
    sys.exit(main())
