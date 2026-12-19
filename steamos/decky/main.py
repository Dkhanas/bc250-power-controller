"""BC-250 plugin for Decky Loader - the part that talks to the Pico over its USB log port (/dev/bc250).

Needs firmware v12.2 or newer: it answers "@ID COMMAND" with one line "#ID {json}" (firmware/src/log.c, net_usb_api).
Runs as the normal user; steamos/install.sh makes /dev/bc250 usable for it.
"""
import asyncio
import csv
import datetime as dt
import glob
import json
import os
import select
import termios
import threading
import time
import tty
import urllib.parse

try:
    import decky   # only there inside Decky Loader
except ImportError:
    decky = None

PORT = os.environ.get("BC250_PORT", "/dev/bc250")
HOME = os.environ.get("DECKY_USER_HOME") or os.path.expanduser("~")
LOGS = os.environ.get("BC250_LOG_DIR") or os.path.join(HOME, "bc250-logs")   # written by bc250-monitor
IDLE_CLOSE_S = 8          # panel closed: let go of the port, so `bc250 log` in a terminal gets everything
ALLOWED = {"auto_off": range(0, 1441), "sound": range(0, 4), "wifi_mode": range(0, 4), "ha_on": range(0, 2)}


class NoPort(Exception):
    pass


class Pico:
    """One open port, one request at a time."""

    def __init__(self):
        self.fd = None
        self.buf = b""
        self.seq = int(time.time()) % 9000
        self.lock = threading.Lock()
        self.used = 0.0

    def _open(self):
        if self.fd is not None:
            return
        try:
            fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        except OSError as e:
            raise NoPort(str(e))
        try:
            tty.setraw(fd)
            termios.tcflush(fd, termios.TCIFLUSH)
        except (OSError, termios.error) as e:
            os.close(fd)
            raise NoPort(str(e))
        self.fd, self.buf = fd, b""

    def _close(self):
        if self.fd is not None:
            try:
                os.close(self.fd)
            except OSError:
                pass
        self.fd, self.buf = None, b""

    def _ask(self, cmd, timeout):
        self._open()
        self.seq = (self.seq + 1) % 10000
        tag = b"#%d " % self.seq
        # the empty line first ends a half line the terminal echoed back before it was switched to raw
        os.write(self.fd, b"\n@%d %s\n" % (self.seq, cmd.encode()))
        end = time.monotonic() + timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                return None
            if not select.select([self.fd], [], [], left)[0]:
                return None
            data = os.read(self.fd, 4096)
            if not data:
                raise OSError("port closed")
            *lines, self.buf = (self.buf + data).split(b"\n")
            for line in lines:   # everything else is the Pico's log
                if line.startswith(tag):
                    return json.loads(line[len(tag):].decode("utf-8", "replace"))

    def ask(self, cmd, tries=2, timeout=1.2):
        with self.lock:
            self.used = time.monotonic()
            for k in range(tries):
                try:
                    r = self._ask(cmd, timeout)
                    if r is not None:
                        return r
                except (OSError, termios.error, ValueError):   # USB re-plugged (controller joined / left)
                    self._close()
                    if k + 1 < tries:
                        time.sleep(0.6)
            self._close()
            return None

    def close_if_idle(self, idle):
        with self.lock:
            if self.fd is not None and time.monotonic() - self.used >= idle:
                self._close()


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


class Plugin:
    async def _warn_task(self):
        warner = AutoOffWarner()
        while True:
            wait = 20   # no answer (USB re-plugged, or `bc250 log` is reading the port): try again soon
            try:
                status, _ = await self._request("status")
                if status:
                    auto = status.get("auto_off") or {}
                    show, wait = warner.check(auto.get("in", -1), auto.get("min", 0))
                    if show and decky:
                        await decky.emit("auto_off_warning", show)
            except Exception as e:   # must never end this task
                if decky:
                    decky.logger.warning("auto-off warning: %s", e)
            await asyncio.sleep(wait)

    async def _main(self):
        self.pico = Pico()
        self.warn = asyncio.create_task(self._warn_task())
        try:
            while True:
                await asyncio.sleep(2)
                await asyncio.to_thread(self.pico.close_if_idle, IDLE_CLOSE_S)
        finally:
            self.warn.cancel()
            self.pico.close_if_idle(0)

    async def _unload(self):
        warn = getattr(self, "warn", None)
        if warn:
            warn.cancel()
        pico = getattr(self, "pico", None)
        if pico:
            await asyncio.to_thread(pico.close_if_idle, 0)

    async def _request(self, cmd):
        """(answer, error): error is "" / "no_port" / "no_answer"."""
        try:
            r = await asyncio.to_thread(self.pico.ask, cmd)
        except NoPort:
            return None, "no_port"
        return (r, "") if r is not None else (None, "no_answer")

    async def get_state(self, with_settings=False):
        status, err = await self._request("status")
        out = {"error": err, "status": status, "temps": await asyncio.to_thread(temps)}
        if with_settings and not err:
            out["settings"], out["error"] = await self._request("settings")
        return out

    async def set_setting(self, key, value):
        value = int(value)
        if key not in ALLOWED or value not in ALLOWED[key]:
            return False
        r, _ = await self._request("set " + urllib.parse.urlencode({key: value}))
        return bool(r and r.get("ok"))

    async def action(self, name):
        if name not in ("pair", "beep", "wifi on", "wifi off"):
            return False
        r, _ = await self._request(name)
        return bool(r and r.get("ok"))
