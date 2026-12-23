"""BC-250 plugin for Decky Loader - the part that talks to the Pico.

It asks the bc250-page service (steamos/bc250-page.py) through a socket; only that service reads the Pico's USB port.
Needs firmware v1.0.0 or newer. Runs as the normal user, steamos/install.sh installs both.
"""
import asyncio
import csv
import datetime as dt
import glob
import http.client
import json
import os
import shutil
import socket
import time
import urllib.parse

try:
    import decky   # only there inside Decky Loader
except ImportError:
    decky = None

SOCKET = os.environ.get("BC250_SOCKET", "/run/bc250-page/sock")
HOME = os.environ.get("DECKY_USER_HOME") or os.path.expanduser("~")
LOGS = os.environ.get("BC250_LOG_DIR") or os.path.join(HOME, "bc250-logs")   # written by bc250-monitor
ALLOWED = {"auto_off": range(0, 1441), "sound": range(0, 4), "wifi_mode": (1, 3)}


class _Connection(http.client.HTTPConnection):
    def connect(self):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(self.timeout)
        self.sock.connect(SOCKET)


def ask(method, path, form=None, timeout=12):
    """(answer, error). error = "" or what is wrong, in words for the panel."""
    c = _Connection("bc250", timeout=timeout)
    try:
        c.request(method, path, urllib.parse.urlencode(form) if form else None)
        r = c.getresponse()
        data = r.read()
        if r.status == 503:
            return None, data.decode("utf-8", "replace")
        out = json.loads(data)
        if r.status != 200 and isinstance(out, dict):
            out["ok"] = False
        return out, ""
    except (FileNotFoundError, ConnectionRefusedError, PermissionError):
        return None, "The BC-250 setup is missing or stopped. In Desktop Mode, run install.sh again."
    except (OSError, ValueError, http.client.HTTPException):
        return None, "The Pico didn't answer. One moment."
    finally:
        c.close()


def temps():
    """Newest line of the monitor's log, None if it is missing or old."""
    files = sorted(glob.glob(os.path.join(LOGS, "thermal-*.csv")))
    if not files:
        return None
    try:
        with open(files[-1], "rb") as f:
            head = f.readline().decode().strip()
            f.seek(0, os.SEEK_END)
            f.seek(max(len(head), f.tell() - 400))
            last = f.read().decode("utf-8", "replace").strip().splitlines()[-1]
        row = next(csv.DictReader([head, last]))
        if (dt.datetime.now() - dt.datetime.fromisoformat(row["time"])).total_seconds() > 60:
            return None
        num = lambda k: round(float(row[k])) if row.get(k) else None
        return {"gpu": num("edge_c"), "cpu": num("tctl_c"), "watt": num("ppt_w"),
                "front": num("front_rpm"), "back": num("back_rpm")}
    except (OSError, ValueError, KeyError, IndexError, TypeError, StopIteration):
        return None


HWMON = os.environ.get("BC250_HWMON", "/sys/class/hwmon")
FAN_NAMES = {"Pump Fan": "Front", "System Fan #1": "Back"}   # labels on the BC-250's fan chip (as in bc250-monitor)
_fans_seen = set()   # fans that have spun since the plugin started: a fan stopped for now stays in the list


def fans():
    """Every fan the board reports, read live: [{"name": "Front", "rpm": 1480}, ...]. The front and back fan always show, also while
    they stand still (0 rpm). Other headers read 0 with nothing plugged in, so they show once their fan has spun: a third fan simply
    shows up once it is connected."""
    out = []
    for path in sorted(glob.glob(os.path.join(HWMON, "hwmon*", "fan*_input"))):
        try:
            with open(path) as f:
                rpm = int(f.read().strip())
        except (OSError, ValueError):
            continue
        if rpm >= 10000:   # tach misread (65535)
            continue
        try:
            with open(path.replace("_input", "_label")) as f:
                label = f.read().strip()
        except OSError:
            label = os.path.basename(path).split("_")[0].replace("fan", "Fan ")
        if rpm > 0 or label in FAN_NAMES:
            _fans_seen.add(path)
        if path in _fans_seen:
            out.append({"name": FAN_NAMES.get(label, label.replace("System ", "")), "rpm": rpm})
    return out


DRM = os.environ.get("BC250_DRM", "/sys/class/drm")


def vram():
    """Graphics memory in GB, read live: {"used": 6.4, "total": 8.3}, None if the driver doesn't say. The BC-250 has one memory for
    everything: a small part is set aside as VRAM and the graphics chip borrows the rest from RAM (GTT), so both count."""
    for dev in sorted(glob.glob(os.path.join(DRM, "card[0-9]*", "device"))):
        try:
            n = {}
            for key in ("vram_used", "gtt_used", "vram_total", "gtt_total"):
                with open(os.path.join(dev, "mem_info_" + key)) as f:
                    n[key] = int(f.read().strip())
        except (OSError, ValueError):   # a screen connector, or not amdgpu
            continue
        return {"used": round((n["vram_used"] + n["gtt_used"]) / 2**30, 1),
                "total": round((n["vram_total"] + n["gtt_total"]) / 2**30, 1)}
    return None


MEMINFO = os.environ.get("BC250_MEMINFO", "/proc/meminfo")


def ram_free():
    """RAM that games can still get, in GB (MemAvailable: free, or in use only as a cache). None if it can't be read."""
    try:
        with open(MEMINFO) as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return round(int(line.split()[1]) / 2**20, 1)
    except (OSError, ValueError, IndexError):
        pass
    return None


def disk_free():
    """Free space in GB where Steam installs games (the home folder's disk), None if it can't be read."""
    try:
        return round(shutil.disk_usage(HOME).free / 2**30)
    except OSError:
        return None


class AutoOffWarner:
    """Decides when to say on the TV that the Pico will turn the console off, and when to ask the Pico again.

    The Pico isn't asked all the time: the time left can only run down or jump back up (console used), so the next
    question is due when the next step could be reached. MAX_WAIT is for a setting changed meanwhile.
    """
    STEPS = (10, 5, 1)   # minutes
    MAX_WAIT = 240

    def __init__(self):
        self.done = None   # last step shown in this countdown

    def check(self, left, limit):
        """left = seconds (-1 = not counting), limit = the setting in minutes -> (step to show or None, seconds to wait)"""
        if left < 0 or not limit:
            self.done = None
            return None, 60
        if self.done is not None and left > self.done * 60 + 5:   # used again: a new countdown
            self.done = None
        steps = [m for m in self.STEPS if m < limit]   # set to 10 min: no "10 minutes" right after the last use
        show = None
        due = min((m for m in steps if left <= m * 60), default=None)
        if due is not None and (self.done is None or due < self.done):
            self.done = due
            if left > due * 60 - 40:   # seen too late (port was busy): the text would be wrong, wait for the next step
                show = due
        nxt = max((m * 60 for m in steps if m * 60 < left), default=None)
        return show, 20 if nxt is None else min(self.MAX_WAIT, left - nxt + 0.5)


class PicoWatch:
    """Decides when to say that the Pico stopped (lost) and that it is back (back). A USB re-plug when a controller connects
    takes ~2 s, so only a longer silence counts. An update has its own messages."""
    LOST_S = 7

    def __init__(self):
        self.missing_since = None
        self.told_lost = False
        self.told_boot = None   # the hang restart already reported (by its start time)

    def check(self, status, updating, now):
        if not status:
            if self.missing_since is None:
                self.missing_since = now
            if updating:
                self.missing_since = now   # not a hang
            elif not self.told_lost and now - self.missing_since >= self.LOST_S:
                self.told_lost = True
                return "lost"
            return None
        self.missing_since = None
        boot = round(now - status.get("uptime", 0), -1)
        hang = status.get("hang_restart") and status.get("uptime", 999) < 120 and boot != self.told_boot
        if self.told_lost or hang:
            self.told_lost = False
            if hang:
                self.told_boot = boot
            if status.get("state") in ("RUNNING", "STOPPING"):
                return "back"
        return None


def wifi_problem(status):
    """What to say on the TV about the Pico's Wi-Fi, "" = nothing. Its Wi-Fi is normally off while the console is on, so this
    goes by how the last connection ended ("" = not tried since the Pico got power: can't tell)."""
    w = status.get("wifi") or {}
    if w.get("mode") == 3 or "ssid" not in w:   # off on purpose
        return ""
    if not w["ssid"]:
        return "none"
    return "" if w.get("last") in ("", "ok", None) else w["last"]


class Plugin:
    async def _warn_task(self):
        warner = AutoOffWarner()
        wifi_checked = False   # once per start of the console
        while True:
            wait = 20   # no answer: try again soon
            try:
                status, _ = await self._request("GET", "/api/status")
                if status:
                    auto = status.get("auto_off") or {}
                    show, wait = warner.check(auto.get("in", -1), auto.get("min", 0))
                    if show and decky:
                        await decky.emit("auto_off_warning", show)
                    if not wifi_checked and not status.get("ready"):
                        wait = min(wait, 10)
                    elif not wifi_checked:
                        wifi_checked = True
                        if wifi_problem(status):
                            await asyncio.sleep(60)   # bc250-page may be giving it this console's Wi-Fi right now
                            status, _ = await self._request("GET", "/api/status")
                            problem = wifi_problem(status or {})
                            if problem and decky:
                                await decky.emit("wifi_problem", problem)
            except Exception as e:   # must never end this task
                if decky:
                    decky.logger.warning("messages: %s", e)
            await asyncio.sleep(wait)

    async def _update_task(self):
        """Messages on the TV during an update: before the controllers stop, and how it ended."""
        was = ""   # "busy", then "restart"
        while True:
            try:
                u, _ = await self._request("GET", "/local/update")
                step = (u or {}).get("step")
                now = "restart" if step == "busy" and u.get("phase") == 3 else step
                if u and now != was:
                    if decky and (now == "restart" or (was and now in ("done", "error"))):
                        await decky.emit("update_step", now, u.get("text", ""))
                    was = now if now in ("busy", "restart") else ""
            except Exception as e:   # must never end this task
                if decky:
                    decky.logger.warning("update: %s", e)
            await asyncio.sleep(3 if was else 10)

    async def _pico_task(self):
        """Messages on the TV if the Pico stops answering while the console is on: it restarts by itself (watchdog), the
        controllers come back after ~20 s once their middle button is pressed."""
        watch = PicoWatch()
        while True:
            try:
                status, err = await self._request("GET", "/api/status")
                updating = False
                if not status and not err.startswith(("The Pico isn't", "Connecting")):
                    watch.missing_since = None   # the console's service itself is away (restart, install.sh): can't tell
                    await asyncio.sleep(4)
                    continue
                if not status:
                    u, _ = await self._request("GET", "/local/update")
                    updating = bool(u and u.get("step") == "busy")
                say = watch.check(status, updating, time.monotonic())
                if say and decky:
                    await decky.emit("pico_" + say)
            except Exception as e:   # must never end this task
                if decky:
                    decky.logger.warning("pico watch: %s", e)
            await asyncio.sleep(2 if watch.missing_since else 4)

    async def _main(self):
        self.tasks = [asyncio.create_task(self._warn_task()), asyncio.create_task(self._update_task()),
                      asyncio.create_task(self._pico_task())]

    async def _unload(self):
        for task in getattr(self, "tasks", []):
            task.cancel()

    async def _request(self, method, path, form=None):
        return await asyncio.to_thread(ask, method, path, form)

    async def get_state(self, with_settings=False):
        status, err = await self._request("GET", "/api/status")
        out = {"error": err, "status": status, "temps": await asyncio.to_thread(temps), "fans": await asyncio.to_thread(fans),
               "vram": await asyncio.to_thread(vram), "ram_free": await asyncio.to_thread(ram_free),
               "disk_free": await asyncio.to_thread(disk_free)}
        out["update"], _ = await self._request("GET", "/local/update")
        if with_settings and not err:
            out["settings"], out["error"] = await self._request("GET", "/api/settings")
        return out

    async def set_setting(self, key, value):
        value = int(value)
        if key not in ALLOWED or value not in ALLOWED[key]:
            return False
        r, _ = await self._request("POST", "/api/settings", {key: value})
        return bool(r and r.get("ok"))

    async def update_start(self):
        r, err = await self._request("POST", "/local/update")
        return "" if r and r.get("ok") else (r or {}).get("msg") or err or "The update didn't start. Try again."

    async def set_channel(self, channel):
        if channel not in ("release", "dev"):
            return False
        r, _ = await self._request("POST", "/local/channel", {"channel": channel})
        return bool(r and r.get("ok"))

    async def update_look(self):
        """Ask GitHub now. -> what to say: a new version, up to date, or what is wrong."""
        r, err = await self._request("GET", "/local/look")
        if not r:
            return {"ok": False, "text": err or "The check didn't work. Try again."}
        if not r.get("ok"):
            return {"ok": False, "text": r.get("msg", "The check didn't work. Try again.")}
        if r.get("available"):
            return {"ok": True, "text": f"{r['latest']} is available. Press Update at the top."}
        if r.get("step") == "busy":
            return {"ok": True, "text": "An update is running already."}
        return {"ok": True, "text": f"Everything is up to date ({r.get('version') or r.get('latest')})."}

    async def action(self, name):
        if name not in ("pair", "beep"):
            return False
        r, _ = await self._request("POST", "/api/" + name)
        return bool(r and r.get("ok"))

    async def wifi_test(self, copy=False):
        """Start a test of the saved network, or (copy) of this console's own Wi-Fi, which is saved if it works."""
        r, _ = await self._request("POST", "/local/wifi_copy" if copy else "/api/wifi_test")
        return r or {"ok": False, "msg": "The Pico didn't answer. Try again."}

    async def wifi_join(self, ssid, password):
        """Try another network. Saved only if it works. Result: wifi_result(), as for wifi_test()."""
        r, err = await self._request("POST", "/api/wifi_test", {"ssid": str(ssid)[:32], "pass": str(password)[:63]})
        return r or {"ok": False, "msg": err or "The Pico didn't answer. Try again."}

    async def wifi_networks(self, search=False):
        """Networks the Pico sees (2.4 GHz), strongest first. search = look again (a few seconds), None = no answer."""
        if search:
            await self._request("POST", "/api/networks/scan")
        r, _ = await self._request("GET", "/api/networks")
        return r

    async def wifi_result(self):
        r, _ = await self._request("GET", "/api/wifi_test")
        return r
