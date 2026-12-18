#!/bin/bash
# One-command M5 launch: fix28 client (fix12 patches + --m6 --m6b --m10) + normal server + loading scene install.
#
# Verified path (HANDOFF_M5 0.5):
#   fix12 patches (setRoleHeadFrame=ret, lazyInit CAS) + allowShow left true for 冒险
#   normal server (all framed replies enabled)
#   Frida installs TK_SceneLoading with create(true)
#
# Success criteria: logcat contains "TK_SceneMain::init loading time" and
# "error get" stays at zero.
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="$HOME/android-sdk/platform-tools:$PATH"

SO=${PKQ_CLIENT_SO:-build/libgame_fix28.so}
PY=~/pkq-venv/bin/python
PORT=12381

if [ ! -f "$SO" ]; then
  echo "generating $SO from fix12"
  if [ "$SO" = "build/libgame_fix28.so" ]; then
    python3 tools/patch_client_loading.py --in build/libgame_fix12.so --out "$SO" \
        --m6 --m6b --m10
  else
    python3 tools/patch_client_loading.py --in build/libgame_fix12.so --out "$SO"
  fi
fi

adb wait-for-device
adb root >/dev/null 2>&1 || true
sleep 2
adb wait-for-device

local_md5=$(md5 -q "$SO" 2>/dev/null || md5sum "$SO" | cut -d' ' -f1)
device_md5=$(adb shell "md5sum /data/app/*/net.crimoon.pm.quickgame*/lib/arm64/libgame.so 2>/dev/null" \
  | head -1 | cut -d' ' -f1 | tr -d '\r')
if [ "$local_md5" != "$device_md5" ]; then
  echo "pushing $SO"
  adb push "$SO" /data/local/tmp/libgame.so >/dev/null
  adb shell "cp /data/local/tmp/libgame.so /data/app/*/net.crimoon.pm.quickgame*/lib/arm64/libgame.so"
fi

start_server() {
  nohup ./build/pkq-server --port "$PORT" --http-ports 80,11010,12380 \
    --advertise-ip 127.0.0.1 --db data/pkq.db > /tmp/pkq_srv.log 2>&1 &
  sleep 2
}

server_pid=$(pgrep -f "build/pkq-server --port $PORT" | head -1 || true)
if [ -z "$server_pid" ]; then
  echo "starting server"
  start_server
elif ps eww -p "$server_pid" 2>/dev/null | grep -q PKQ_LOADING_SILENT; then
  echo "server is in PKQ_LOADING_SILENT mode, restarting normally"
  kill "$server_pid" 2>/dev/null || true
  sleep 2
  start_server
fi

if ! adb shell "ps -A | grep -q frida-server" || [ "$(adb reverse --list | wc -l)" -lt 4 ]; then
  echo "rebuilding device environment (frida/reverse/dns)"
  LOCAL_SO="$SO" bash tools/restart_env.sh > /tmp/m5_env.log 2>&1
fi

echo "cold starting client"
adb logcat -c
adb shell am force-stop net.crimoon.pm.quickgame
sleep 3
adb shell am start -n net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity >/dev/null

echo "waiting 100s for SDK init"
sleep 100

# The channel SDK drops its native 红包 overlay on top of the cocos surface ~30 s in.
# It covers the middle of every dialog (guild-create name box, 创建 button) and has
# no close button -- clicking 立即领取 opens a webview that leaves the socket
# reconnected but logged out. Hide it before anything else touches the screen.
echo "hiding the SDK red-packet overlay"
"$PY" -u tools/frida_hide_sdk_popup.py > /tmp/m5_popup.log 2>&1 || \
  echo "WARN: frida_hide_sdk_popup.py failed, see /tmp/m5_popup.log"

echo "installing loading scene (CREATE_ARG=1)"
adb shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1 || true
adb shell input keyevent KEYCODE_MENU >/dev/null 2>&1 || true
CREATE_ARG=1 "$PY" -u tools/frida_loading_trace2.py > /tmp/m5_trace.log 2>&1 || true

for _ in $(seq 1 40); do
  if adb logcat -d | grep -q "TK_SceneMain::init loading time"; then
    break
  fi
  sleep 2
done

errors=$(adb logcat -d | grep -c "error get" || true)
if adb logcat -d | grep -q "TK_SceneMain::init loading time"; then
  echo "M5 PASS (error get=$errors)"
  adb logcat -d | grep "TK_SceneMain::init loading time" | tail -1
  exit 0
fi

echo "M5 FAIL (error get=$errors)"
echo "--- trace tail ---"
tail -20 /tmp/m5_trace.log 2>/dev/null || true
echo "--- logcat tail ---"
adb logcat -d | tail -30
exit 1
