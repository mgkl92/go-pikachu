#!/usr/bin/env python3
"""Capture every byte the game client sends, before any server exists.

The client talks plain TCP (its own binary frame protocol) plus plain HTTP, and
uses hardcoded IPs once it leaves the shiny UI, so hostname redirection is not
enough. This probe is meant to be the target of an emulator-side iptables DNAT:

    iptables -t nat -A OUTPUT -p tcp --dport 80    -j DNAT --to-destination 10.0.2.2:18080
    iptables -t nat -A OUTPUT -p tcp --dport 443   -j DNAT --to-destination 10.0.2.2:18443
    iptables -t nat -A OUTPUT -p tcp --dport 12380 -j DNAT --to-destination 10.0.2.2:12380

Each listener carries a label so the log shows which original port was hit.
TLS connections still reveal the requested hostname through the ClientHello SNI.

Usage:
  python3 tools/capture_probe.py --listen 11010:CHECK,18080:HTTP,18443:HTTPS,12380:GAME
"""
import argparse
import socket
import struct
import threading
import time


def hexdump(data: bytes, width: int = 16, limit: int = 320) -> str:
    lines = []
    for offset in range(0, min(len(data), limit), width):
        chunk = data[offset:offset + width]
        hexpart = " ".join(f"{b:02x}" for b in chunk).ljust(width * 3)
        text = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        lines.append(f"  {offset:04x}  {hexpart} |{text}|")
    if len(data) > limit:
        lines.append(f"  ... {len(data)} bytes total")
    return "\n".join(lines)


def tls_sni(payload: bytes) -> str | None:
    """Pull the SNI hostname out of a TLS ClientHello (RFC 6066)."""
    if len(payload) < 6 or payload[0] != 0x16:
        return None
    try:
        pos = 5 + 4                                     # record hdr + handshake hdr
        pos += 2 + 32                                   # version + random
        session_len = payload[pos]
        pos += 1 + session_len
        cipher_len = struct.unpack_from(">H", payload, pos)[0]
        pos += 2 + cipher_len
        comp_len = payload[pos]
        pos += 1 + comp_len
        ext_total = struct.unpack_from(">H", payload, pos)[0]
        pos += 2
        end = pos + ext_total
        while pos + 4 <= min(end, len(payload)):
            ext_type, ext_len = struct.unpack_from(">HH", payload, pos)
            pos += 4
            if ext_type == 0x00:                        # server_name
                name_len = struct.unpack_from(">H", payload, pos + 3)[0]
                return payload[pos + 5:pos + 5 + name_len].decode("ascii", "replace")
            pos += ext_len
    except (IndexError, struct.error):
        return None
    return None


def http_host(payload: bytes) -> str | None:
    head = payload.split(b"\r\n\r\n", 1)[0]
    for line in head.split(b"\r\n"):
        if line.lower().startswith(b"host:"):
            return line[5:].strip().decode("latin-1")
    return None


STATE = {"offset": 0}


def handle(conn: socket.socket, addr, label: str, port: int) -> None:
    conn.settimeout(2.5)
    chunks = []
    while True:
        try:
            data = conn.recv(65536)
        except (socket.timeout, OSError):
            break
        if not data:
            break
        chunks.append(data)
        if len(b"".join(chunks)) > 1 << 20:
            break
    payload = b"".join(chunks)

    stamp = time.strftime("%H:%M:%S")
    host = http_host(payload) or tls_sni(payload)
    print(f"\n[{stamp}] {label} :{port} <- {addr[0]}:{addr[1]}  {len(payload)} bytes", flush=True)
    if host:
        print(f"  host: {host}", flush=True)
    request_line = payload.split(b"\r\n", 1)[0][:120]
    if request_line.startswith((b"GET", b"POST", b"HEAD")):
        print(f"  line: {request_line.decode('latin-1')}", flush=True)
    print(hexdump(payload), flush=True)
    try:
        conn.close()
    except OSError:
        pass


def serve(port: int, label: str) -> None:
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", port))
    server.listen(64)
    print(f"[probe] {label} listening on :{port}", flush=True)
    while True:
        conn, addr = server.accept()
        threading.Thread(target=handle, args=(conn, addr, label, port), daemon=True).start()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--listen", default="11010:CHECK,18080:HTTP,18443:HTTPS,12380:GAME,19999:OTHER")
    args = parser.parse_args()

    targets = []
    for item in args.listen.split(","):
        if not item.strip():
            continue
        port_text, _, label = item.partition(":")
        targets.append((int(port_text), label or "PORT"))

    for port, label in targets[1:]:
        threading.Thread(target=serve, args=(port, label), daemon=True).start()
    serve(*targets[0])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
