#!/bin/bash
# Build, verify and restart the local pkq-server (batch 6 deployment helper).
#
# Usage:
#   tools/deploy.sh [--db PATH] [--port PORT] [--log PATH]
#                   [--http-ports LIST] [--advertise-ip IP]
#                   [--no-build] [--cold-start]
#
# Defaults match HANDOFF.md:
#   --db data/pkq.db --port 12381 --log /tmp/pkq_srv.log
#   --http-ports 80,11010,12380 --advertise-ip 127.0.0.1
#
# This deploys the server. The client .so push + arm64 cold start stays in
# tools/m5_launch.sh; pass --cold-start to run it after the server is up.
set -euo pipefail
cd "$(dirname "$0")/.."

DB=data/pkq.db
PORT=12381
LOG=/tmp/pkq_srv.log
HTTP_PORTS=80,11010,12380
ADVERTISE_IP=127.0.0.1
DO_BUILD=1
COLD_START=0

while [ $# -gt 0 ]; do
  case "$1" in
    --db) DB=$2; shift 2 ;;
    --port) PORT=$2; shift 2 ;;
    --log) LOG=$2; shift 2 ;;
    --http-ports) HTTP_PORTS=$2; shift 2 ;;
    --advertise-ip) ADVERTISE_IP=$2; shift 2 ;;
    --no-build) DO_BUILD=0; shift ;;
    --cold-start) COLD_START=1; shift ;;
    -h|--help)
      sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *)
      echo "unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

if [ ! -f "$DB" ]; then
  echo "database not found: $DB" >&2
  exit 1
fi

if [ "$DO_BUILD" = 1 ]; then
  cmake --build build -j8
  ./build/pkq-server --self-test
  ctest --test-dir build --output-on-failure
fi

PID_FILE="${LOG%.*}.pid"
if pgrep -f "build/pkq-server --port $PORT" >/dev/null 2>&1; then
  echo "stopping existing server on port $PORT"
  pkill -f "build/pkq-server --port $PORT" || true
  sleep 1
fi

nohup ./build/pkq-server --port "$PORT" --http-ports "$HTTP_PORTS" \
  --advertise-ip "$ADVERTISE_IP" --db "$DB" > "$LOG" 2>&1 &
pid=$!
echo "$pid" > "$PID_FILE"

ready=0
for _ in $(seq 1 50); do
  if ! kill -0 "$pid" 2>/dev/null; then
    echo "server exited before becoming ready; tail of $LOG:" >&2
    tail -20 "$LOG" >&2 || true
    exit 1
  fi
  if python3 - "$PORT" <<'PY'
import socket
import sys

sock = socket.socket()
sock.settimeout(0.2)
try:
    sock.connect(("127.0.0.1", int(sys.argv[1])))
except OSError:
    sys.exit(1)
finally:
    sock.close()
PY
  then
    ready=1
    break
  fi
  sleep 0.2
done

if [ "$ready" != 1 ]; then
  echo "server did not listen on port $PORT; tail of $LOG:" >&2
  tail -20 "$LOG" >&2 || true
  kill "$pid" 2>/dev/null || true
  exit 1
fi

echo "deployed pid=$pid port=$PORT db=$DB log=$LOG"

if [ "$COLD_START" = 1 ]; then
  if [ "$PORT" != 12381 ]; then
    echo "--cold-start needs --port 12381 (tools/m5_launch.sh targets 12381)" >&2
    exit 1
  fi
  bash tools/m5_launch.sh
fi
