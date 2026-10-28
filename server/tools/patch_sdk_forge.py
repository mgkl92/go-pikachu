#!/usr/bin/env python3
"""Make QuickSDK report success without its servers, by patching smali.

The channel SDK can never finish init() against a dead backend, so every login
attempt ends with `login failed content：请先初始化` and the native side silently
gives up. Previously this was worked around with a frida hook
(tools/frida_forge_sdk.py); this script bakes the same behaviour into the APK so
the client needs no runtime instrumentation.

Patched methods in com/quickgamesdk/QGManager:
  init(Activity, String, QGCallBack)  -> callBack.onSuccess()
  login(Activity, QGCallBack)         -> callBack.onSuccess()
  slienceLogin(Activity, QGCallBack)  -> callBack.onSuccess()
  getUID / getUserName                -> "pkqtest001"
  getLoginToken / getAuthToken        -> "pkqtesttoken0001"
  getChannelId                        -> "0"
  getLoginType                        -> "guest"
  isGuest / getRealName               -> true

Usage:
  python3 tools/patch_sdk_forge.py --smali <decompiled smali_classes2 dir>
The script is idempotent: methods it has already replaced are detected and left
alone, so rerunning the whole pipeline always yields the same APK.
"""
import argparse
import os
import re
import sys

MARKER = "__pkq_forged"

# onSuccess must not run inside init()/login(): the native callback ends up
# re-entering the SDK mid-initialisation and the client exits. Posting it 120ms
# later reproduces the frida forge that used to work.
FORGE_BODY = """    .locals 2

    new-instance v0, Ljava/lang/Thread;
    new-instance v1, Lcom/quickgamesdk/PkqForge;
    invoke-direct {{v1, p{cb}}}, Lcom/quickgamesdk/PkqForge;-><init>(Lcom/quickgamesdk/callback/QGCallBack;)V
    invoke-direct {{v0, v1}}, Ljava/lang/Thread;-><init>(Ljava/lang/Runnable;)V
    invoke-virtual {{v0}}, Ljava/lang/Thread;->start()V

    return-void
"""

STRING_BODY = """    .locals 1

    const-string v0, "{value}"

    return-object v0
"""

BOOL_BODY = """    .locals 1

    const/4 v0, 0x{v}

    return v0
"""

# (method signature fragment, kind, extra)
# init/login are NOT replaced directly: calling onSuccess synchronously inside
# init() runs the native callback on the wrong beat and the client exits. Instead
# the SDK is allowed to run its own flow and only its failure branch is flipped
# (see CALLBACK_FLIP below), which keeps the threading/timing identical to the
# frida version that used to work.
REPLACEMENTS = [
    ("public static init(Landroid/app/Activity;Ljava/lang/String;Lcom/quickgamesdk/callback/QGCallBack;)V",
     "forge", 2),
    ("public static login(Landroid/app/Activity;Lcom/quickgamesdk/callback/QGCallBack;)V",
     "forge", 1),
    ("public static slienceLogin(Landroid/app/Activity;Lcom/quickgamesdk/callback/QGCallBack;)V",
     "forge", 1),
    ("public static getUID()Ljava/lang/String;", "string", "pkqtest001"),
    ("public static getUserName()Ljava/lang/String;", "string", "pkqtest001"),
    ("public static getLoginToken()Ljava/lang/String;", "string", "pkqtesttoken0001"),
    ("public static getAuthToken()Ljava/lang/String;", "string", "pkqtesttoken0001"),
    ("public static getChannelId()Ljava/lang/String;", "string", "0"),
    ("public static getLoginType()Ljava/lang/String;", "string", "guest"),
    ("public static isGuest()Z", "bool", 1),
    ("public static getRealName()Z", "bool", 1),
]


# <class file under com/quickgamesdk> -> (old invoke line, new invoke line)
CALLBACK_FLIP = {
    "QGManager$2.smali": (
        'invoke-interface {v1, v2}, Lcom/quickgamesdk/callback/QGCallBack;->onFailed(Ljava/lang/String;)V',
        'invoke-interface {v1}, Lcom/quickgamesdk/callback/QGCallBack;->onSuccess()V',
    ),
}


def flip_callbacks(directory: str) -> int:
    """Make the SDK's own failure branch report success instead."""
    changed = 0
    for name, (old, new) in CALLBACK_FLIP.items():
        path = os.path.join(directory, name)
        if not os.path.exists(path):
            print(f"  !! {name} not found")
            continue
        text = open(path, encoding="utf-8", errors="replace").read()
        if new in text and old not in text:
            continue                      # already flipped
        if old not in text:
            print(f"  !! pattern missing in {name}")
            continue
        open(path, "w", encoding="utf-8").write(text.replace(old, new))
        changed += 1
        print(f"  flipped onFailed -> onSuccess in {name}")
    return changed


def find_method(text: str, signature: str):
    """Return (start, end) offsets of the .method block matching `signature`."""
    pattern = re.compile(r"\.method[^\n]*" + re.escape(signature) + r"[^\n]*\n")
    match = pattern.search(text)
    if match is None:
        return None
    end = text.find(".end method", match.end())
    if end < 0:
        return None
    return match.start(), end + len(".end method")


def patch(path: str) -> int:
    text = open(path, encoding="utf-8", errors="replace").read()
    changed = 0
    for signature, kind, extra in REPLACEMENTS:
        span = find_method(text, signature)
        if span is None:
            print(f"  !! {signature} not found")
            continue
        start, end = span
        body = text[start:end]
        if MARKER in body:
            continue
        if kind == "forge":
            new_body = FORGE_BODY.format(cb=extra)
        elif kind == "string":
            new_body = STRING_BODY.format(value=extra)
        else:
            new_body = BOOL_BODY.format(v=extra)
        header = body.split("\n", 1)[0]
        text = text[:start] + header + "\n" + new_body + "    # " + MARKER + "\n.end method" + text[end:]
        changed += 1
    if changed:
        open(path, "w", encoding="utf-8").write(text)
    return changed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--smali", required=True,
                        help="directory containing com/quickgamesdk/QGManager.smali")
    args = parser.parse_args()
    target = os.path.join(args.smali, "com", "quickgamesdk", "QGManager.smali")
    if not os.path.exists(target):
        raise SystemExit(f"not found: {target}")
    changed = patch(target)
    changed += flip_callbacks(os.path.dirname(target))
    print(f"[sdk-forge] patched {changed} method(s) in {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
