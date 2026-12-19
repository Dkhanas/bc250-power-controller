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


class Plugin:
    async def _main(self):
        self.pico = Pico()
        try:
            while True:
                await asyncio.sleep(2)
                await asyncio.to_thread(self.pico.close_if_idle, IDLE_CLOSE_S)
        finally:
            self.pico.close_if_idle(0)

    async def _unload(self):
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
