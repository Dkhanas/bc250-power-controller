#!/usr/bin/env python3
"""BC-250: prints the Wi-Fi this console is using as one line of JSON, {"ssid","pass"} or {"error"}. Needs root.
Started by the socket /run/bc250-wifi.sock (only the console's own user can open it) when the Pico should get the same
Wi-Fi: Decky panel "Use this console's Wi-Fi", or steamos/install.sh. Installed by steamos/install.sh.
"""
import glob
import json
import os
import re
import subprocess

IWD = os.environ.get("BC250_IWD_DIR", "/var/lib/iwd")


def nmcli(*a):
    r = subprocess.run(["nmcli", "-e", "no", *a], capture_output=True, text=True, timeout=8)
    return r.stdout.rstrip("\n")


def iwd_pass(ssid):
    name = ssid if re.fullmatch(r"[A-Za-z0-9 _-]+", ssid) else "=" + ssid.encode().hex()
    for p in glob.glob(os.path.join(glob.escape(IWD), glob.escape(name) + ".*")):
        for line in open(p, encoding="utf-8", errors="replace"):
            if line.startswith("Passphrase="):
                return line[11:].rstrip("\n")
    return ""


def read():
    try:
        active = [x.split(":", 1) for x in nmcli("-t", "-f", "TYPE,UUID", "connection", "show", "--active").splitlines()]
    except (OSError, subprocess.SubprocessError):
        return {"error": "This system doesn't use NetworkManager: set the Pico's Wi-Fi on the phone page."}
    uuid = next((x[1] for x in active if x[0] == "802-11-wireless"), None)
    if not uuid:
        return {"error": "This console isn't on Wi-Fi (cable?): set the Pico's Wi-Fi on the phone page."}
    get = lambda f: nmcli("-s", "-g", f, "connection", "show", uuid)
    ssid, kind = get("802-11-wireless.ssid"), get("802-11-wireless-security.key-mgmt")
    if kind in ("", "--", "none", "owe"):
        if kind == "none":
            return {"error": "Old WEP Wi-Fi: the Pico can't use it."}
        return {"ssid": ssid, "pass": ""}
    if kind not in ("wpa-psk", "sae"):
        return {"error": "This Wi-Fi needs a user name to log in: the Pico can't do that."}
    pw = get("802-11-wireless-security.psk") or iwd_pass(ssid)
    if not pw:
        return {"error": "The password of this Wi-Fi isn't saved where it can be read: set it on the phone page."}
    if len(pw) > 63:
        return {"error": "This Wi-Fi is saved with a key instead of a password: set it on the phone page."}
    return {"ssid": ssid, "pass": pw}


print(json.dumps(read()))
