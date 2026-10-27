#!/usr/bin/env python3
"""Wire-protocol smoke test: build a frame per the reversed format, send it,
print the response.

Request: [u16 BE len][u8 flag][u16 BE cmd][payload]
Reply:   [u32 BE len][u8 kind][u16 BE cmd][payload]
"""
import socket
import struct
import sys

CMD = 0x52D8  # cs_doublematch_update_lineup


def build(cmd: int, payload: bytes, flag: int = 0) -> bytes:
    body = bytes([flag]) + struct.pack(">H", cmd) + payload
    return struct.pack(">H", 2 + len(body)) + body


def parse(packet: bytes) -> dict:
    if packet[:2] == b"\x00\x00":
        total = struct.unpack(">I", packet[:4])[0]
        kind = packet[4]
        cmd = struct.unpack(">H", packet[5:7])[0]
        return {"len": total, "kind": kind, "cmd": cmd, "payload": packet[7:total]}
    total, flag, cmd = struct.unpack(">HBH", packet[:5])
    return {"len": total, "flag": flag, "cmd": cmd, "payload": packet[5:total]}


def read_packet(sock: socket.socket) -> bytes:
    head = sock.recv(2)
    if len(head) != 2:
        return b""
    if head == b"\x00\x00":
        rest = sock.recv(2)
        if len(rest) != 2:
            return b""
        total = struct.unpack(">I", head + rest)[0]
        received = b""
        while len(received) < total - 4:
            chunk = sock.recv(total - 4 - len(received))
            if not chunk:
                break
            received += chunk
        return head + rest + received
    total = struct.unpack(">H", head)[0]
    received = b""
    while len(received) < total - 2:
        chunk = sock.recv(total - 2 - len(received))
        if not chunk:
            break
        received += chunk
    return head + received


def main() -> int:
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 12380
    payload = struct.pack(">H", 2) + struct.pack(">QI", 7001, 42) + struct.pack(">QI", 7002, 7)
    request = build(CMD, payload)
    print(f"-> {len(request)} bytes: {request.hex()}")

    with socket.create_connection(("127.0.0.1", port), timeout=5) as sock:
        sock.sendall(request)
        packet = read_packet(sock)
        if not packet:
            print("no response header")
            return 1
        response = parse(packet)

    print(f"<- len={response['len']} cmd=0x{response['cmd']:04x} "
          f"payload={response['payload'].hex()}")
    assert response["cmd"] == CMD + 1, "response cmd must be request cmd + 1"
    assert response.get("kind", 0) == 0, "kind must be 0 (plain)"
    assert response["payload"], "response payload must not be empty"
    # 0x52d8 still resolves to a generated stub, so the payload is the stub wrapper
    # (u8 0 + name + zeroed fields) rather than an echo of the request.
    print("OK: framing, length prefix and cmd+1 convention verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
