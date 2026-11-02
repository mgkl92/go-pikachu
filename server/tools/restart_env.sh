#!/bin/bash
# Rebuilds the emulator side after a reboot: root, frida-server, DNS props,
# screen timeout, the four adb reverse mappings and the iptables DNAT that
# stands in for /system/etc/hosts (that partition is read-only here).# Rebuild the whole emulator-side environment after a reboot.
set -u
export PATH="$HOME/android-sdk/platform-tools:$PATH"
adb wait-for-device
sleep 25
adb root >/dev/null 2>&1; sleep 3
adb shell "nohup /data/local/tmp/frida-server >/dev/null 2>&1 &"; sleep 3
adb shell "setprop net.dns1 8.8.8.8; setprop net.dns2 1.1.1.1"
adb shell settings put system screen_off_timeout 1800000
for p in 80 11010 12380 12381; do adb reverse tcp:$p tcp:$p >/dev/null 2>&1; done
# QuickSDK domains must resolve locally, and the system partition is read-only,
# so redirect port 80 with iptables instead of editing /system/etc/hosts.
# Only redirect traffic aimed at 127.0.0.1 (the address fake_dns hands out for the
# QuickSDK/crimoon hosts); other hosts keep their real IPs and must not be pulled
# onto the gateway.
adb shell "iptables -t nat -D OUTPUT -p tcp --dport 80 -j DNAT --to-destination 127.0.0.1:12380" 2>/dev/null
adb shell "iptables -t nat -D OUTPUT -p tcp -d 127.0.0.1/32 --dport 80 -j DNAT --to-destination 127.0.0.1:12380" 2>/dev/null
adb shell "iptables -t nat -A OUTPUT -p tcp -d 127.0.0.1/32 --dport 80 -j DNAT --to-destination 127.0.0.1:12380"

# Name resolution is the fragile part: netd caches negative answers for minutes,
# sdkapi00.sdk.quicksdk.net resolves through a CNAME the emulator resolver
# sometimes returns as EAI_NODATA, and every retry feeds the cache again. Send
# all device DNS to tools/fake_dns.py instead -- port 80 is already DNATed above,
# so the client only needs *an* address, not the real one.
if [ "${SKIP_DNS_NAT:-0}" != "1" ]; then
  adb shell "iptables -t nat -C OUTPUT -p udp --dport 53 -j DNAT --to-destination 10.0.2.2:15353" 2>/dev/null \
    || adb shell "iptables -t nat -A OUTPUT -p udp --dport 53 -j DNAT --to-destination 10.0.2.2:15353"
  # netd marks resolver traffic with the netId (0x10064/0x64) and the stock rules
  # only match packages with "iif lo", so local queries fall through to the
  # unreachable rule at 32000. Add unconditioned entries pointing at the table
  # that holds the gateway route.
  adb shell "ip rule list | grep -q 'fwmark 0x10064/0x1ffff lookup 1015' || ip rule add fwmark 0x10064/0x1ffff table 1015 priority 16001" 2>/dev/null
  adb shell "ip rule list | grep -q 'fwmark 0x64/0x1ffff lookup 1015' || ip rule add fwmark 0x64/0x1ffff table 1015 priority 23001" 2>/dev/null
fi
adb shell input keyevent KEYCODE_WAKEUP

# netd's resolver loses its sockets now and then ("send_dg: send: Operation not
# permitted", then every Java DNS lookup fails with EAI_NODATA and the channel
# SDK reports "init failed:net erro"), and restarting it also wipes the legacy
# routing tables that plain shell traffic uses. Both are cheap to repair, so do
# it up front and verify with a real lookup instead of debugging it later.
ensure_dns() {
  # netd negative-caches NODATA answers for minutes, so a "ping works" check is
  # not enough: the app can still fail with EAI_NODATA after the resolver has
  # been fixed. FORCE_NETD_RESTART=1 clears that cache (and the rules are
  # re-added below).
  if [ "${FORCE_NETD_RESTART:-0}" != "1" ] && adb shell "ping -c1 -W2 sdkapi00.sdk.quicksdk.net >/dev/null 2>&1"; then
    return 0
  fi
  echo "dns: restarting netd (cache/rules)"
  adb shell "setprop ctl.restart netd" >/dev/null 2>&1
  sleep 8
  # "onlink" is required: the legacy tables have no connected route for the
  # emulator gateway, so a bare "via" is rejected with ENETUNREACH.
  adb shell "ip route add default via 10.0.2.2 dev eth0 onlink table 98" 2>/dev/null
  adb shell "ip route add default via 10.0.2.2 dev eth0 onlink table 99" 2>/dev/null
  # netd marks its resolver traffic with the netId; the stock rules only match
  # "iif lo", so local queries need unconditioned entries or they hit the
  # unreachable rule at the end of the list.
  adb shell "ip rule list | grep -q 'fwmark 0x10064/0x1ffff lookup 1015' || ip rule add fwmark 0x10064/0x1ffff table 1015 priority 16001" 2>/dev/null
  adb shell "ip rule list | grep -q 'fwmark 0x64/0x1ffff lookup 1015' || ip rule add fwmark 0x64/0x1ffff table 1015 priority 23001" 2>/dev/null
  sleep 3
}
ensure_dns || true
if adb shell "ping -c1 -W2 sdkapi00.sdk.quicksdk.net >/dev/null 2>&1"; then
  echo "dns: ok"
else
  echo "dns: STILL BROKEN (reboot the emulator)"
fi

# A reboot restores the stock libgame.so, so the patched one has to be pushed
# again or the client falls back to the channel-SDK login and dies.
LOCAL_SO=${LOCAL_SO:-build/libgame_fix14.so}
if [ -f "$LOCAL_SO" ]; then
  local_md5=$(md5 -q "$LOCAL_SO" 2>/dev/null || md5sum "$LOCAL_SO" | cut -d' ' -f1)
  device_md5=$(adb shell "md5sum /data/app/*/net.crimoon.pm.quickgame*/lib/arm64/libgame.so 2>/dev/null" | cut -d' ' -f1 | tr -d '\r')
  if [ "$local_md5" != "$device_md5" ]; then
    echo "so: pushing $LOCAL_SO"
    adb push "$LOCAL_SO" /data/local/tmp/libgame.so >/dev/null 2>&1
    adb shell "cp /data/local/tmp/libgame.so /data/app/*/net.crimoon.pm.quickgame*/lib/arm64/libgame.so"
    device_md5=$(adb shell "md5sum /data/app/*/net.crimoon.pm.quickgame*/lib/arm64/libgame.so 2>/dev/null" | cut -d' ' -f1 | tr -d '\r')
  fi
  [ "$local_md5" = "$device_md5" ] && echo "so: ok ($device_md5)" || echo "so: MISMATCH local=$local_md5 device=$device_md5"
else
  echo "so: $LOCAL_SO missing"
fi

echo "frida: $(adb shell 'ps -A | grep -c frida-server')"
echo "reverse: $(adb reverse --list | wc -l) rules"
echo "dnat: $(adb shell 'iptables -t nat -L OUTPUT -n 2>/dev/null | grep -c 12380') rule"
