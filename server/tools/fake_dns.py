#!/usr/bin/env python3
"""Answer every DNS query with 127.0.0.1.

The channel SDK resolves names like sdkapi00.sdk.quicksdk.net before it opens a
TCP connection, so the existing "DNAT port 80" trick never fires: the request
dies at name resolution (`UnknownHostException`). Pointing the resolver at this
server makes every SDK hostname resolve to the loopback, where the mock gateway
already answers.

Run it on the host and redirect the device's DNS (port 5353 -> host) with:
  adb shell "iptables -t nat -A OUTPUT -p udp --dport 53 -j DNAT \
      --to-destination 10.0.2.2:5353"
"""
import socket
import struct
import sys


UPSTREAM = ("223.5.5.5", 53)  # ali dns, reachable from the host
# Hosts that must land on the local gateway (port 80 is DNATed to it). Everything
# else is forwarded verbatim so services the game talks to over https keep working
# instead of hitting 127.0.0.1:443 and getting ECONNREFUSED.
HIJACK_MARKERS = (b".quicksdk.net", b".quicksdp.net", b"quick.crimoon.net",
                  b".crimoon.net", b".quickgame")


def domain_of(question: bytes) -> bytes:
    """question section -> lowercase fqdn (no trailing dot)."""
    labels = []
    i = 0
    while i < len(question):
        n = question[i]
        if n == 0 or n > 63:
            break
        labels.append(question[i + 1:i + 1 + n])
        i += 1 + n
    return b".".join(labels).lower()


def should_hijack(name: bytes) -> bool:
    return any(marker in name for marker in HIJACK_MARKERS)


def forward(data: bytes):
    """Send the original query upstream and return the raw response."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    # Short timeout: a slow upstream must not block the client's DNS thread (that
    # surfaced as EAI_NODATA and a failing channel-SDK init). We fall back to the
    # loopback answer below instead.
    sock.settimeout(0.8)
    try:
        sock.sendto(data, UPSTREAM)
        reply, _ = sock.recvfrom(512)
        return reply
    except Exception:
        return None
    finally:
        sock.close()


def parse_question(data: bytes):
    """Return (question_bytes, qtype) for the first question, or (None, 0)."""
    i = 12
    while i < len(data):
        length = data[i]
        if length == 0:
            i += 1
            break
        i += 1 + length
    if i + 4 > len(data):
        return None, 0
    qtype = struct.unpack(">H", data[i:i + 2])[0]
    return data[12:i + 4], qtype


def answer(data: bytes) -> bytes:
    question, qtype = parse_question(data)
    if question is None:
        return b""
    if not should_hijack(domain_of(question)):
        reply = forward(data)
        if reply:
            return reply
        # Upstream unavailable: answer with the loopback instead of silence so the
        # caller gets *an* address immediately rather than an EAI_NODATA failure.
        pass
    tid = data[0:2]
    # QR=1, RD=1, RA=1, no error
    header = tid + b"\x81\x80" + struct.pack(">HHHH", 1, 1, 0, 0)
    if qtype == 28:  # AAAA: answer with "no such host" instead of NOERROR/0.
        # An empty NOERROR answer makes getaddrinfo return EAI_NODATA for the
        # whole lookup (netd reports "android_getaddrinfo failed"), which is what
        # the SDK sees as "init failed:net erro"; NXDOMAIN falls back to the A
        # record cleanly.
        header = tid + b"\x81\x83" + struct.pack(">HHHH", 1, 1, 0, 0)
        return header + question
    if qtype != 1:  # anything else: NOERROR with no answer
        header = tid + b"\x81\x80" + struct.pack(">HHHH", 1, 0, 0, 0)
        return header + question
    # name pointer to offset 12, type A, class IN, ttl 60, rdlength 4, 127.0.0.1
    rr = b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 4) + bytes([127, 0, 0, 1])
    return header + question + rr


def main() -> int:
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 5353
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("0.0.0.0", port))
    print(f"[dns] hijack quicksdk/crimoon -> 127.0.0.1, forward the rest to {UPSTREAM[0]}, udp/{port}", flush=True)
    while True:
        data, addr = sock.recvfrom(512)
        reply = answer(data)
        if reply:
            sock.sendto(reply, addr)


if __name__ == "__main__":
    sys.exit(main())
