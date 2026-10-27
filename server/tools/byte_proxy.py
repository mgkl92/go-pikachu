#!/usr/bin/env python3
"""Byte-level TCP proxy that logs both directions.

Sitting between the client and the game server answers a question no amount of
static analysis can: did the bytes we wrote actually reach the client, and what
did the client send back? Unlike tcpdump it needs no root and it shows both
directions of a single connection in order.

Usage:
  python3 tools/byte_proxy.py --listen 12380 --target 12381
Then point the game server at 12381 and let the client talk to 12380.
"""
import argparse
import socket
import threading
import time

LOCK = threading.Lock()
VERBOSE = True


def log(message: str) -> None:
    with LOCK:
        print(message, flush=True)


def hexdump(data: bytes, limit: int = 200) -> str:
    shown = data[:limit]
    text = " ".join(f"{b:02x}" for b in shown)
    if len(data) > limit:
        text += f" ... ({len(data)}B)"
    return text


def pump(source: socket.socket, sink: socket.socket, label: str, connection: int) -> None:
    while True:
        try:
            data = source.recv(65536)
        except OSError as error:
            log(f"#{connection} {label} error {error}")
            break
        if not data:
            log(f"#{connection} {label} eof")
            break
        if VERBOSE:
            stamp = time.strftime("%H:%M:%S")
            log(f"[{stamp}] #{connection} {label} {len(data)}B  {hexdump(data)}")
        try:
            sink.sendall(data)
        except OSError as error:
            log(f"#{connection} {label} forward failed {error}")
            break
    try:
        sink.shutdown(socket.SHUT_WR)
    except OSError:
        pass


def handle(client: socket.socket, address, target_port: int, connection: int) -> None:
    try:
        # The connect timeout must not follow the socket: an idle game connection
        # sends nothing for up to the 10 s heartbeat interval, and a 5 s recv
        # timeout here silently tears the session down (the client sees EOF and
        # drops to TK_SceneReconnect).
        upstream = socket.create_connection(("127.0.0.1", target_port), timeout=5)
        upstream.settimeout(None)
        client.settimeout(None)
    except OSError as error:
        log(f"#{connection} upstream connect failed: {error}")
        client.close()
        return

    log(f"#{connection} open {address[0]}:{address[1]} -> :{target_port}")
    up = threading.Thread(target=pump, args=(client, upstream, "C->S", connection), daemon=True)
    down = threading.Thread(target=pump, args=(upstream, client, "S->C", connection), daemon=True)
    up.start()
    down.start()
    up.join()
    down.join()
    client.close()
    upstream.close()
    log(f"#{connection} closed")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--listen", type=int, default=12380)
    parser.add_argument("--target", type=int, default=12381)
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()

    global VERBOSE
    VERBOSE = not args.quiet

    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", args.listen))
    server.listen(32)
    log(f"[proxy] :{args.listen} -> :{args.target}")

    connection = 0
    while True:
        client, address = server.accept()
        connection += 1
        threading.Thread(target=handle, args=(client, address, args.target, connection),
                         daemon=True).start()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
