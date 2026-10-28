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
adb shell "iptables -t nat -D OUTPUT -p tcp --dport 80 -j DNAT --to-destination 127.0.0.1:12380" 2>/dev/null
adb shell "iptables -t nat -A OUTPUT -p tcp --dport 80 -j DNAT --to-destination 127.0.0.1:12380"
adb shell input keyevent KEYCODE_WAKEUP
echo "frida: $(adb shell 'ps -A | grep -c frida-server')"
echo "reverse: $(adb reverse --list | wc -l) rules"
echo "dnat: $(adb shell 'iptables -t nat -L OUTPUT -n 2>/dev/null | grep -c 12380') rule"
