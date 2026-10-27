#!/usr/bin/env python3
"""File-backed HTTP stub for the client's account/resource endpoints.

Serves whatever is under --root so each round of "what does the client want" is a
one-file edit instead of a recompile. Every request is logged with headers and
body, because the client's real parameters are the thing we are trying to learn.

Usage:
  python3 tools/mock_http.py --listen 80:CDN,11010:CHECK --root data/client_http
Then drop fixtures like data/client_http/pm/chn/NewRes/minres.json.
"""
import argparse
import os
import socket
import threading
import time

MIME = {
    ".json": "application/json",
    ".xml": "text/xml",
    ".html": "text/html",
    ".txt": "text/plain",
    ".xb": "application/octet-stream",
    ".zip": "application/zip",
}


def log(message: str) -> None:
    print(message, flush=True)


def read_request(conn: socket.socket) -> bytes:
    conn.settimeout(3.0)
    data = b""
    while b"\r\n\r\n" not in data:
        try:
            chunk = conn.recv(65536)
        except (socket.timeout, OSError):
            break
        if not chunk:
            break
        data += chunk
    head, _, rest = data.partition(b"\r\n\r\n")
    length = 0
    for line in head.split(b"\r\n"):
        if line.lower().startswith(b"content-length:"):
            length = int(line.split(b":", 1)[1].strip() or 0)
    while len(rest) < length:
        try:
            chunk = conn.recv(65536)
        except (socket.timeout, OSError):
            break
        if not chunk:
            break
        rest += chunk
    return head + b"\r\n\r\n" + rest


def resolve(root: str, path: str) -> str | None:
    path = path.split("?", 1)[0]
    # This client appends its parameters straight onto the base URL, so requests
    # look like "/&devid=...&version=..." with no "?" at all. Treat such a
    # segment as the root document.
    first = path.lstrip("/").split("/", 1)[0]
    if "=" in first:
        path = "/"
    clean = []
    for segment in path.split("/"):
        if segment in ("", "."):
            continue
        if segment == "..":
            return None
        clean.append(segment)
    candidate = os.path.join(root, *clean) if clean else os.path.join(root, "index.html")
    return candidate if os.path.isfile(candidate) else None


_SEQUENCE_STATE: dict[str, int] = {}
_SEQUENCE_LOCK = threading.Lock()
_SEQUENCE_GUARD = threading.Lock()


def sequence_body(root: str, path: str) -> bytes | None:
    """Serve successive lines of `<root>/<path>.seq`, one per request.

    Used to sweep candidate responses (e.g. the `type` values of the login reply)
    in a single client run instead of restarting the game for every attempt.
    """
    resolved = resolve(root, path)
    if resolved is None:
        return None
    seq_path = resolved + ".seq"
    if not os.path.isfile(seq_path):
        return None
    with _SEQUENCE_LOCK:
        index = _SEQUENCE_STATE.get(seq_path, 0)
        _SEQUENCE_STATE[seq_path] = index + 1
    with open(seq_path, "r", encoding="utf-8") as handle_in:
        lines = [line for line in handle_in.read().splitlines() if line.strip()]
    if not lines:
        return None
    body = lines[min(index, len(lines) - 1)]
    log(f"  seq[{index}] -> {body}")
    return body.encode()


def handle(conn: socket.socket, addr, label: str, root: str, fallback_status: str,
           linger: float = 0.0) -> None:
    raw = read_request(conn)
    head, _, body = raw.partition(b"\r\n\r\n")
    lines = head.split(b"\r\n")
    request_line = lines[0].decode("latin-1") if lines else ""
    parts = request_line.split(" ")
    method, path = (parts[0], parts[1]) if len(parts) >= 2 else ("?", "?")
    headers = {}
    for line in lines[1:]:
        if b":" in line:
            name, _, value = line.partition(b":")
            headers[name.decode("latin-1").strip().lower()] = value.decode("latin-1").strip()

    log(f"\n[{time.strftime('%H:%M:%S')}] {label} {method} {path}  body={len(body)}B")
    interesting = {k: v for k, v in headers.items()
                   if k not in ("accept-encoding", "connection", "user-agent")}
    if interesting:
        log("  hdrs: " + " ".join(f"{k}={v}" for k, v in interesting.items()))
    if body:
        log("  body: " + body[:600].decode("latin-1", "replace"))

    sequenced = sequence_body(root, path) if method in ("GET", "POST") else None
    if sequenced is not None:
        payload = sequenced
        content_type = "application/json"
        status = "200 OK"
        log(f"  -> 200 sequence ({len(payload)}B)")
    else:
        target = resolve(root, path) if method in ("GET", "POST") else None
        payload = None
    if sequenced is None and target is not None:
        with open(target, "rb") as handle_in:
            payload = handle_in.read()
        content_type = MIME.get(os.path.splitext(target)[1], "application/octet-stream")
        status = "200 OK"
        log(f"  -> 200 {target} ({len(payload)}B)")
    elif sequenced is None:
        payload = b""
        content_type = "application/json"
        status = fallback_status
        log(f"  -> {status} (no fixture)")

    connection_header = ("Connection: keep-alive\r\n" if KEEPALIVE
                         else "Connection: close\r\n")
    response = (
        f"HTTP/1.1 {status}\r\n"
        f"Content-Type: {content_type}\r\n"
        f"Content-Length: {len(payload)}\r\n"
        + connection_header +
        "\r\n"
    ).encode() + payload
    try:
        conn.sendall(response)
        if linger > 0:
            # cocos2d-x's HTTP worker reads until Content-Length; closing instantly
            # occasionally loses the tail, so hold the socket briefly.
            time.sleep(linger)
    except OSError:
        pass
    try:
        conn.close()
    except OSError:
        pass


LINGER = 0.0
KEEPALIVE = False


def serve(port: int, label: str, root: str, fallback_status: str) -> None:
    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", port))
    server.listen(64)
    log(f"[mock] {label} listening on :{port} root={root}")
    while True:
        conn, addr = server.accept()
        threading.Thread(target=handle, args=(conn, addr, label, root, fallback_status, LINGER),
                         daemon=True).start()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--listen", default="80:CDN,11010:CHECK,12380:GAME")
    parser.add_argument("--root", default="data/client_http")
    parser.add_argument("--fallback-status", default="404 Not Found")
    parser.add_argument("--keepalive", action="store_true",
                        help="advertise keep-alive so the client finishes on Content-Length")
    parser.add_argument("--linger", type=float, default=0.5,
                        help="seconds to keep the socket open after the response")
    args = parser.parse_args()

    os.makedirs(args.root, exist_ok=True)
    global LINGER, KEEPALIVE
    LINGER = args.linger
    KEEPALIVE = args.keepalive
    targets = []
    for item in args.listen.split(","):
        if not item.strip():
            continue
        port_text, _, label = item.partition(":")
        targets.append((int(port_text), label or "PORT"))

    for port, label in targets[1:]:
        threading.Thread(target=serve, args=(port, label, args.root, args.fallback_status),
                         daemon=True).start()
    serve(targets[0][0], targets[0][1], args.root, args.fallback_status)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
