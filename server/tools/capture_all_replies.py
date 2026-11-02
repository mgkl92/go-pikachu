#!/usr/bin/env python3
"""Replay the recorded client requests against the server and capture every reply.

The client's recv threads share a single fd, so the real burst is unreadable. Sending
the same requests from Python and collecting the frames in order gives a clean
(cmd, payload) list that can be injected with SocketClient::testResponse.

Usage: python3 tools/capture_all_replies.py /tmp/reqs.log > build/loading_replies_all.js
"""
import socket
import struct
import sys

PORT = 12381


def parse_requests(path):
    out = []
    with open(path) as handle:
        for line in handle:
            line = line.strip()
            if not line.startswith('REQ '):
                continue
            _, cmd_hex, payload_hex = (line.split() + [''])[:3]
            out.append((int(cmd_hex, 16), bytes.fromhex(payload_hex)))
    return out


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
    assert body[0] == 0, f"kind {body[0]}"
    cmd = struct.unpack(">H", body[1:3])[0]
    return cmd, body[3:]


def main():
    requests = parse_requests(sys.argv[1] if len(sys.argv) > 1 else "/tmp/reqs.log")
    sock = socket.create_connection(("127.0.0.1", PORT), timeout=10)
    for cmd, payload in requests:
        body = bytes([0]) + struct.pack(">H", cmd) + payload
        sock.sendall(struct.pack(">H", 2 + len(body)) + body)

    replies = []
    sock.settimeout(1.0)
    while True:
        try:
            frame = read_frame(sock)
        except socket.timeout:
            break
        if frame is None:
            break
        replies.append(frame)
    sock.close()

    out = ["var REPLIES_ALL = ["]
    for cmd, payload in replies:
        out.append(f"  [0x{cmd:04X}, '{payload.hex()}'],")
    out.append("];")
    print("\n".join(out))
    print(f"requests={len(requests)} replies={len(replies)}", file=sys.stderr)
    # Count how many of the 18 loading commands were captured.
    wanted = {0x2776, 0x27AA, 0x27DA, 0x283F, 0x28AC, 0x28BB, 0x28D3, 0x296D,
              0x2984, 0x298E, 0x2A32, 0x2A96, 0x2AFA, 0x2D52, 0x3B62, 0x3B67,
              0x3C9F, 0x4012}
    got = {cmd for cmd, _ in replies}
    print(f"loading replies captured {len(wanted & got)}/18; missing "
          f"{sorted(hex(c) for c in wanted - got)}", file=sys.stderr)


if __name__ == "__main__":
    main()
