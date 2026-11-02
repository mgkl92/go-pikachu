#!/usr/bin/env python3
"""Capture the 18 loading replies from a running server.

The client's socket layer shreds the burst (all recv threads share one fd), so the
payloads are captured with a plain Python client instead. The output is a small JS
table used by tools/frida_inject_loading.py to drive TK_SceneLoading directly.

Usage: python3 tools/capture_loading_replies.py [port] > build/loading_replies.js
"""
import socket
import struct
import sys

# request cmd -> (payload, expected reply cmd or None for a push)
REQUESTS = [
    (0x2775, b"", 0x2776),
    (0x27A9, b"", 0x27AA),
    (0x27D9, b"", 0x27DA),
    (0x283E, b"\x00\x00\x00\x00", 0x283F),
    (0x28AB, b"", 0x28AC),
    (0x28A1, b"", 0x28BB),
    (0x28D2, b"", 0x28D3),
    (0x296C, b"", 0x296D),
    (0x2969, b"", 0x296A),
    (0x298D, b"", 0x298E),
    (0x2A31, b"", 0x2A32),
    (0x2A95, b"", 0x2A96),
    (0x2AF9, b"", 0x2AFA),
    (0x2D51, b"\x01", 0x2D52),
    (0x3B61, b"", 0x3B62),
    (0x3C9E, b"", 0x3C9F),
    (0x4011, b"", 0x4012),
]

# Server-initiated frames the loading scene also waits for.
PUSHES = (0x2984, 0x3B67)


def read_frame(sock):
    head = b""
    while len(head) < 4:
        chunk = sock.recv(4 - len(head))
        if not chunk:
            return None
        head += chunk
    total = struct.unpack(">I", head)[0]
    body = b""
    while len(body) < total - 4:
        chunk = sock.recv(total - 4 - len(body))
        if not chunk:
            return None
        body += chunk
    kind = body[0]
    cmd = struct.unpack(">H", body[1:3])[0]
    assert kind == 0, f"kind {kind}"
    return cmd, body[3:]


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 12381
    sock = socket.create_connection(("127.0.0.1", port), timeout=10)
    captured = {}
    for cmd, payload, expected in REQUESTS:
        body = bytes([0]) + struct.pack(">H", cmd) + payload
        sock.sendall(struct.pack(">H", 2 + len(body)) + body)
        while True:
            frame = read_frame(sock)
            if frame is None:
                raise SystemExit(f"connection closed while waiting for 0x{expected:04x}")
            rcmd, rpayload = frame
            captured[rcmd] = rpayload
            if rcmd == expected:
                break
            if rcmd not in PUSHES:
                raise SystemExit(
                    f"unexpected reply 0x{rcmd:04x} while waiting for 0x{expected:04x}")
    sock.close()

    for cmd in PUSHES:
        if cmd not in captured:
            raise SystemExit(f"missing push 0x{cmd:04x}")

    out = ["var REPLIES = {"]
    for cmd in sorted(captured):
        hexstr = captured[cmd].hex()
        out.append(f"  0x{cmd:04X}: '{hexstr}',")
        print(f"0x{cmd:04X} {len(captured[cmd])}B", file=sys.stderr)
    out.append("};")
    print("\n".join(out))


if __name__ == "__main__":
    main()
