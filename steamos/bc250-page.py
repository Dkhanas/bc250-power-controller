#!/usr/bin/env python3
"""BC-250: the phone page while the console is on (firmware v1.0.0+). Installed by steamos/install.sh as bc250-page.

The page lives in the Pico. While the console is on the Pico's Wi-Fi is off, so this service passes every request on to
the Pico over USB (/dev/bc250) and the answer back:  phone -> home network -> this service -> USB -> Pico.

 - It tells the Pico "page ADDRESS" every few seconds. Silence = the Pico switches its Wi-Fi on and takes the page over.
 - On shutdown it says "page bye" and goes on until the Pico is on the Wi-Fi (at most HANDOVER_S).
 - It answers for the name bc250.local, but only while the Pico's Wi-Fi is off.
 - A Pico without Wi-Fi gets this console's, whenever it appears (plugged in later, new firmware ...). Nothing to click.
 - It keeps the Pico's firmware up to date: install.sh leaves the matching file in FIRMWARE. A Pico with an older one gets it
   over USB and restarts into it; the console stays on, the controllers are gone for about 20 s. And it tells the Decky panel if there is an update (UPDATE_SOCKET starts it).
 - It is the only reader of the port. The Decky panel and the `bc250` command use it through SOCKET (no PIN needed there).
Only the Python standard library. Runs as the normal user.
"""
import base64
import collections
import fcntl
import hashlib
import http.client
import http.server
import ipaddress
import json
import os
import re
import select
import signal
import socket
import socketserver
import struct
import subprocess
import sys
import termios
import threading
import time
import tty
import urllib.parse
import urllib.request

PORT = os.environ.get("BC250_PORT", "/dev/bc250")
HTTP_PORT = int(os.environ.get("BC250_HTTP_PORT", "80"))
SOCKET = os.environ.get("BC250_SOCKET", "/run/bc250-page/sock")
WIFI_SOCKET = os.environ.get("BC250_WIFI_SOCKET", "/run/bc250-wifi.sock")   # root helper: the console's own Wi-Fi
FIRMWARE = os.environ.get("BC250_FIRMWARE", "/etc/bc250/firmware.uf2")     # from install.sh, with its version next to it:
VERSION = os.environ.get("BC250_VERSION", "/etc/bc250/version")
STATE = os.path.join(os.environ.get("STATE_DIRECTORY", "/tmp"), "firmware.json")   # how far the Pico's update got
PARTS = os.path.join(os.environ.get("STATE_DIRECTORY", "/tmp"), "parts.json")      # which parts the running update touches
UPDATE_SOCKET = os.environ.get("BC250_UPDATE_SOCKET", "/run/bc250-update.sock")    # root: bc250-update.sh
UPDATE_STATUS = os.environ.get("BC250_UPDATE_STATUS", "/run/bc250-update/status")  # what it is doing, one line
LATEST_URL = os.environ.get("BC250_LATEST_URL", "https://github.com/Dkhanas/bc250-power-controller/releases/latest")
DEV_URL = os.environ.get("BC250_DEV_URL", "https://api.github.com/repos/Dkhanas/bc250-power-controller/git/ref/tags/dev-build")
DEV_REL_URL = os.environ.get("BC250_DEV_REL_URL", "https://api.github.com/repos/Dkhanas/bc250-power-controller/releases/tags/dev-build")
CHANNEL = os.path.join(os.environ.get("STATE_DIRECTORY", "/tmp"), "channel")   # "dev" = updates from the dev branch (testing)
STEAMOS_HASH = os.environ.get("BC250_STEAMOS_HASH", "/etc/bc250/steamos-hash")   # from install.sh: fingerprint of the console part
SOURCE = os.environ.get("BC250_SOURCE_FILE", "/etc/bc250/source")   # from install.sh: the commit (or release) installed
LOOK_S = 6 * 3600   # for a newer release
NAME = "bc250.local"
OLD_FIRMWARE_S = 6  # port there this long, never an answer: firmware too old for it
ALIVE_S = 4         # "page ADDRESS" this often; the Pico waits 15 s (PAGE_LOST_MS in config.h)
POLL_S = 4          # the Pico's log lines wake us earlier when something changes
HANDOVER_S = 10
FRESH_S = 900       # a firmware from install.sh this new starts at once, an older one when the console goes off
WARN_S = 8          # the panel says "controllers stop" this long before they do
BACK_S = 120        # the Pico has this long to come back with the new firmware
DONE_S = 120        # "done" stays in the panel
MAX_FIRMWARE = 4 * 1024 * 1024
MAX_BODY = 900      # the Pico's line buffer is 1200
PATH_OK = re.compile(r"/[A-Za-z0-9_./-]{0,46}")


def no_close_wait(fd):
    """Closing the port must never wait for data the Pico doesn't take (a hung Pico held up the shutdown by ~50 s: the kernel
    waits up to 30 s per close, and the process can't even be killed meanwhile). Needs root: udev does it when the port appears
    (--port-nowait, see install.sh); here it is only a second try."""
    TIOCGSERIAL, TIOCSSERIAL, CLOSING_WAIT, NONE = 0x541E, 0x541F, 40, 65535   # struct serial_struct, linux/serial.h
    buf = bytearray(72)
    fcntl.ioctl(fd, TIOCGSERIAL, buf)
    if struct.unpack_from("H", buf, CLOSING_WAIT)[0] != NONE:
        struct.pack_into("H", buf, CLOSING_WAIT, NONE)
        fcntl.ioctl(fd, TIOCSSERIAL, buf)


def say(*a):
    print(*a, flush=True)


def numbers(version):
    """"v1.2.0" -> (1, 2, 0, 1); a test build "v1.2.1.dev-a1b2c3d" -> (1, 2, 1, 0): older than the release v1.2.1.
    () if it isn't one."""
    m = re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)(\.dev-[0-9a-f]+)?", (version or "").strip())
    if not m:
        return ()
    return (int(m[1]), int(m[2]), int(m[3]), 0 if m[4] else 1)


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


class NoAnswer(Exception):
    pass


class Pico:
    """The USB port. One thread reads it: answers go to the one who asked, everything else is the Pico's log."""

    def __init__(self):
        self.fd = None
        self.ask_lock = threading.Lock()      # one request at a time
        self.write_lock = threading.Lock()
        self.cond = threading.Condition()
        self.seq = int(time.time()) % 90000
        self.want = None                      # id we are waiting for
        self.answer = None                    # (code, type, body), or False = port went away
        self.subs = []                        # queues that get the log lines
        self.on_log = None
        self.opened_at = self.answered_at = 0.0
        threading.Thread(target=self._reader, daemon=True).start()

    def _open(self):
        fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            no_close_wait(fd)
        except OSError:
            pass   # not root (udev did it), or not a real USB port
        try:
            tty.setraw(fd)
            termios.tcflush(fd, termios.TCIFLUSH)
            os.write(fd, b"\n")   # ends a half line the terminal may have echoed back before it was raw
        except (OSError, termios.error):
            os.close(fd)
            raise OSError("port not ready")
        return fd

    def _reader(self):
        while True:
            try:
                fd = self._open()
            except OSError:
                time.sleep(0.3)   # unplugged, or re-plugged because a controller joined / left
                continue
            with self.write_lock:
                self.fd = fd
            self.opened_at = time.monotonic()
            try:
                self._read(fd)
            except (OSError, ValueError):
                pass
            with self.write_lock:
                self.fd = None
                os.close(fd)
            with self.cond:
                if self.want is not None:
                    self.answer = False
                self.cond.notify_all()
            time.sleep(0.3)

    def _read(self, fd):
        buf = b""
        head, need = None, 0   # an answer's first line, and how many bytes follow it
        while True:
            if not select.select([fd], [], [], 5)[0]:
                continue
            data = os.read(fd, 65536)
            if not data:
                raise OSError("port closed")
            buf += data
            while True:
                if head:
                    if len(buf) < need:
                        break
                    body, buf = buf[:need], buf[need:]
                    self.answered_at = time.monotonic()
                    with self.cond:
                        if head[0] == self.want:
                            self.answer = (head[1], head[2], body)
                            self.cond.notify_all()
                    head = None
                    continue
                line, nl, rest = buf.partition(b"\n")
                if not nl:
                    break
                buf = rest
                m = re.fullmatch(rb"#(\d+) (\d{3}) (\d+) (.*?)\r?", line)
                if m:
                    head = (int(m[1]), int(m[2]), m[4].decode("ascii", "replace"))
                    need = int(m[3])
                elif line.startswith(b"["):
                    self._log(line.decode("utf-8", "replace").rstrip("\r"))

    def _log(self, line):
        if self.on_log:
            self.on_log(line)
        with self.cond:
            for q in self.subs:
                q.append(line)
            if self.subs:
                self.cond.notify_all()

    def write(self, data, timeout=1.0):
        end = time.monotonic() + timeout
        with self.write_lock:
            while data:
                if self.fd is None:
                    raise OSError("no port")
                if not select.select([], [self.fd], [], max(0, end - time.monotonic()))[1]:
                    raise OSError("port is stuck")
                data = data[os.write(self.fd, data):]

    def problem(self):
        """Why there is no answer, and what to do, in plain words."""
        if not os.path.exists(PORT):
            return "The Pico isn't connected. Plug its USB cable into the console."
        if self.fd is not None and self.answered_at < self.opened_at and time.monotonic() - self.opened_at > OLD_FIRMWARE_S:
            return "The Pico needs newer firmware. Turn the console off and install the newest one on the phone page (Settings → Firmware)."
        return "Connecting to the Pico. One moment."

    def line(self, text):
        """A plain log-port line without an answer. False if the port isn't there."""
        try:
            self.write(text.encode() + b"\n")
            return True
        except OSError:
            return False

    def _ask(self, req, timeout):
        self.seq = (self.seq + 1) % 100000
        with self.cond:
            self.want, self.answer = self.seq, None
        try:
            self.write(b"@%d http %s\n" % (self.seq, req))
            with self.cond:
                self.cond.wait_for(lambda: self.answer is not None, timeout)
                return self.answer or None
        except OSError:
            return None
        finally:
            with self.cond:
                self.want = None

    def ask(self, method, path, pin="*", body="", tries=3, timeout=2.0):
        """-> (code, content type, body). pin "*" = from this console, the Pico doesn't ask for the PIN."""
        req = " ".join((method, path, pin, body)).encode()
        with self.ask_lock:
            for k in range(tries):
                r = self._ask(req, timeout)
                if r:
                    return r
                if k + 1 < tries:
                    time.sleep(0.5)   # re-plugged: the port is back in a moment
        raise NoAnswer

    def json(self, method, path, body="", **kw):
        code, _, data = self.ask(method, path, body=body, **kw)
        r = json.loads(data.decode("utf-8", "replace"))
        if code != 200 and isinstance(r, dict):
            r.setdefault("ok", False)
        return r


class Mdns:
    """Answers "where is bc250.local?" while on. Own small responder: works with or without avahi, and can hand the name
    over to the Pico at the right moment (the Pico would rename itself if we still answered while it joins)."""
    GROUP, MPORT = "224.0.0.251", 5353
    TTL = 10   # short, the name moves

    def __init__(self):
        self.ip = None
        self.sock = None
        self.lock = threading.Lock()

    @staticmethod
    def _name(n):
        return b"".join(bytes([len(p)]) + p.encode() for p in n.split(".")) + b"\0"

    def _packet(self, ttl, ident=0, question=b"", flush=0x8000):
        name = self._name(NAME)
        a = name + struct.pack("!HHIH", 1, 1 | flush, ttl, 4) + socket.inet_aton(self.ip)
        # "there is only an IPv4 address": without it iPhones can wait seconds for an IPv6 answer
        nsec = name + struct.pack("!HHIH", 47, 1 | flush, ttl, len(name) + 3) + name + b"\0\x01\x40"
        return struct.pack("!6H", ident, 0x8400, 1 if question else 0, 1, 0, 1) + question + a + nsec

    def start(self, ip):
        with self.lock:
            if self.sock and self.ip == ip:
                return
            self._stop()
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
            except OSError:
                pass
            try:
                s.bind(("", self.MPORT))
                s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                             socket.inet_aton(self.GROUP) + socket.inet_aton(ip))
                s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(ip))
                s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
            except OSError as e:
                s.close()
                say("mdns:", e)
                return
            s.settimeout(1)
            self.sock, self.ip = s, ip
            say(f"{NAME} is now this console ({ip})")
        threading.Thread(target=self._serve, args=(s,), daemon=True).start()

    def stop(self):
        with self.lock:
            self._stop()

    def _stop(self):
        s, self.sock = self.sock, None
        if s:
            try:
                s.sendto(self._packet(0), (self.GROUP, self.MPORT))   # "forget it"
            except OSError:
                pass
            s.close()
            say(f"{NAME} given back")

    def _serve(self, s):
        sent = 0
        try:
            while self.sock is s:
                if sent < 3:   # tell everybody, so that phones drop the Pico's address
                    s.sendto(self._packet(self.TTL), (self.GROUP, self.MPORT))
                    sent += 1
                try:
                    data, src = s.recvfrom(9000)
                except TimeoutError:
                    continue
                q = self._asked(data)
                if q is None or self.sock is not s:
                    continue
                if src[1] != self.MPORT:   # a simple resolver: answer it directly
                    s.sendto(self._packet(self.TTL, struct.unpack("!H", data[:2])[0], q, 0), src)
                else:
                    s.sendto(self._packet(self.TTL), (self.GROUP, self.MPORT))
        except OSError:
            pass   # closed by stop()

    def _asked(self, d):
        """The question for our name (bytes), None if there isn't one."""
        try:
            _, flags, count = struct.unpack("!HHH", d[:6])
            if flags & 0x8000:
                return None
            p = 12
            for _ in range(min(count, 32)):
                labels, jumped, at = [], False, p
                while True:
                    n = d[at]
                    if n >= 0xC0:
                        if not jumped:
                            p = at + 2
                        jumped = True
                        nxt = ((n & 0x3F) << 8) | d[at + 1]
                        if nxt >= at:
                            return None
                        at = nxt
                        continue
                    if n == 0:
                        if not jumped:
                            p = at + 1
                        break
                    labels.append(d[at + 1:at + 1 + n].decode("utf-8", "replace"))
                    at += 1 + n
                qtype = struct.unpack("!H", d[p:p + 2])[0]
                p += 4
                if ".".join(labels).lower() == NAME and qtype in (1, 28, 255):
                    return self._name(NAME) + struct.pack("!HH", qtype, 1)
        except (IndexError, struct.error):
            pass
        return None


def my_ip():
    """This console's address in the home network, None without one. Sends nothing."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((os.environ.get("BC250_ROUTE_TO", "1.1.1.1"), 53))
        ip = s.getsockname()[0]
        return None if ip.startswith("127.") and "BC250_ROUTE_TO" not in os.environ else ip
    except OSError:
        return None
    finally:
        s.close()


class Updates:
    """The Pico's firmware (over USB) and what the Decky panel shows about updates."""

    def __init__(self, app):
        self.app = app
        self.latest = ""
        self.started = time.monotonic()
        self.latest_sha = ""     # Testing: commit of the newest test build
        self.latest_hash = ""    # fingerprint of its console part
        self.step = ""           # "send" = firmware on its way to the Pico (percent), "restart" = the Pico starts it
        self.percent = 0
        self.restart_at = self.finished = 0
        self.failed = ""
        self.busy = threading.Lock()

    # ---- is there something newer on GitHub?
    @staticmethod
    def channel():
        return "dev" if read(CHANNEL) == "dev" else "release"

    def set_channel(self, ch):
        try:
            with open(CHANNEL, "w", encoding="utf-8") as f:
                f.write("dev" if ch == "dev" else "release")
        except OSError as e:
            say("channel:", e)
            return False
        self.latest = self.latest_sha = ""
        self.look()
        return True

    @staticmethod
    def fetch(url, api=False):
        h = {"User-Agent": "bc250"}
        if api:
            h["Accept"] = "application/vnd.github+json"
        with urllib.request.urlopen(urllib.request.Request(url, headers=h), timeout=15) as r:
            return json.loads(r.read()) if api else r.read(200).decode("ascii", "replace").strip()

    def look(self):
        """What GitHub has: self.latest (firmware version), self.latest_sha (Testing: its commit), self.latest_hash (fingerprint of
        its console part, "" = not known)."""
        try:
            hash_url = ""
            if self.channel() == "dev":   # newest test build (GitHub builds every push to dev): its version and commit
                sha = self.fetch(DEV_URL, True)["object"]["sha"][:7]
                assets = self.fetch(DEV_REL_URL, True).get("assets", [])
                names = [a["name"] for a in assets]
                ver = next((n[len("bc250_power_"):-4] for n in names if n.startswith("bc250_power_v") and n.endswith(".uf2")), "")
                hash_url = next((a.get("browser_download_url", "") for a in assets if a["name"] == "steamos-hash.txt"), "")
                self.latest, self.latest_sha = ver or "test build " + sha, sha
            else:
                with urllib.request.urlopen(LATEST_URL, timeout=15) as r:   # leads to .../releases/tag/vX.Y.Z
                    self.latest = r.geturl().rsplit("/", 1)[-1]
                hash_url = LATEST_URL.rsplit("/", 1)[0] + "/download/" + self.latest + "/steamos-hash.txt"
            try:
                h = self.fetch(hash_url) if hash_url else ""
                self.latest_hash = h if re.fullmatch(r"[0-9a-f]{64}", h) else ""
            except OSError:
                self.latest_hash = ""   # older releases don't have it
            return True
        except (OSError, ValueError, KeyError):
            return False   # no internet: next time

    def look_forever(self):
        while True:
            self.look()
            time.sleep(LOOK_S if self.latest else 300)

    def start(self):
        """The Update button: the root helper downloads the release and runs its install.sh."""
        s = self.state()   # remember which parts this update touches: the panel shows the same steps until it is done
        try:
            with open(PARTS, "w", encoding="utf-8") as f:
                json.dump({"console_part": s["console_part"], "pico_part": s["pico_part"]}, f)
        except OSError:
            pass
        try:
            with socket.socket(socket.AF_UNIX) as s:
                s.settimeout(5)
                s.connect(UPDATE_SOCKET)
                s.recv(10)   # "ok" once it runs
            return True
        except OSError:
            return False

    # ---- the Pico's firmware
    _hash = (None, "")

    def file_id(self):
        """Short hash of the firmware file (cached by its time stamp): on dev the version number often stays while the code changes."""
        try:
            stamp = os.stat(FIRMWARE).st_mtime_ns
        except OSError:
            return ""
        if self._hash[0] != stamp:
            try:
                with open(FIRMWARE, "rb") as f:
                    self._hash = (stamp, hashlib.sha256(f.read()).hexdigest()[:16])
            except OSError:
                return ""
        return self._hash[1]

    def firmware_state(self):
        wanted, file = read(VERSION), self.file_id()
        try:
            st = json.loads(read(STATE) or "{}")
        except ValueError:
            st = {}
        if st.get("version") == wanted and st.get("file", file) == file:
            st["file"] = file
            return st
        return {"version": wanted, "file": file, "tries": 0, "done": False, "sent": False}

    def keep(self, st):
        try:
            with open(STATE, "w", encoding="utf-8") as f:
                json.dump(st, f)
        except OSError as e:
            say("firmware state:", e)

    def check_pico(self, status):
        """Called with every status: send the firmware if the Pico's is older. Twice at most, and never again once it ran (so
        "go back to the previous firmware" on the phone page stays)."""
        st = self.firmware_state()
        wanted, has = numbers(st["version"]), numbers(status.get("version"))
        if not wanted or not has or st["done"]:
            return
        # Testing (dev): a different firmware goes to the Pico once (then it is "sent"), whatever its number says. A test build
        # is named after the last commit that changed the firmware, so a console-only change leaves the Pico alone.
        # Stable: only a higher version, so "go back" on the phone page stays.
        need = (status.get("version") != st["version"] and not st.get("sent")) if self.channel() == "dev" else has < wanted
        if not need:
            st["done"] = True
            self.failed = ""
            return self.keep(st)
        fw = status.get("fw", {})
        if fw.get("staged") == st["version"] or status.get("state") != "RUNNING" or not fw.get("web_update"):
            return
        if st["tries"] >= 2:
            self.failed = self.failed or "The Pico didn't take the new firmware. Update it on the phone page."
            return
        if self.busy.acquire(blocking=False):
            threading.Thread(target=self._send, args=(st,), daemon=True).start()

    def transfer(self, data, version, now):
        """The file -> the Pico's free slot. now = the Pico restarts into it right away; the console and the game go on, only the
        controllers are gone for a moment. Returns True if it does, False if it waits for the console to go off."""
        pico = self.app.pico

        def step(what, body, **kw):
            r = pico.json("POST", "/api/fw_" + what, body, **kw)
            if not r.get("ok"):
                raise ValueError(r.get("msg") or "refused")
            return r

        self.percent, self.step = 0, "send"
        step("begin", f"len={len(data)}", tries=1, timeout=5)
        for off in range(0, len(data), 768):
            step("data", f"off={off}&d=" + base64.urlsafe_b64encode(data[off:off + 768]).decode(), tries=6)
            self.percent = off * 100 // len(data)
            if self.app.stopping:
                raise ValueError("the console is shutting down")
        if not now:
            step("end", "ver=" + version, tries=1, timeout=5)
            return False
        self.step, self.restart_at = "restart", time.monotonic() + WARN_S
        if any(c.get("conn") for c in self.app.status.get("ctrls", [])):
            time.sleep(WARN_S)   # the panel and the TV message say it first
        try:
            return bool(step("end", f"ver={version}&now=1", tries=1, timeout=5).get("live"))
        except NoAnswer:
            return True   # restarted before its answer got here; wait_back() finds out

    def wait_back(self, wanted):
        """After the restart: "" = the new firmware runs and is kept, else what is wrong."""
        t0 = time.monotonic()
        while time.monotonic() - t0 < BACK_S and not self.app.stopping:
            time.sleep(1)
            self.app.wake.set()   # ask it now, not in 4 s
            st = self.app.status
            if not st or st.get("uptime", 0) > time.monotonic() - t0 + 3 or st.get("fw", {}).get("trial"):
                continue
            if st.get("hang_restart"):   # it went back to the old one after a crash (equal version numbers on dev)
                return "The new Pico firmware didn't work. The Pico went back to the old one, you can go on playing."
            return "" if st.get("version") == wanted else \
                "The new Pico firmware didn't work. The Pico went back to the old one, you can go on playing."
        return "The Pico doesn't answer. Turn the console off and on again."

    def _send(self, st):
        wanted = st["version"]
        try:
            with open(FIRMWARE, "rb") as f:
                data = f.read()
            now = self.fresh()   # somebody is updating right now. Days later it would hit a game: then at the next switch-off
            say(f"sending firmware {wanted} to the Pico")
            live = self.transfer(data, wanted, now)
            st["tries"] += 1
            st["sent"] = True
            self.failed = ""
            if not live:
                return say("the Pico has it, it starts when the console goes off")
            say("the Pico restarts into it")
            self.failed = self.wait_back(wanted)
            if self.failed:
                st["tries"] = 2   # not again and again: the controllers stop every time
                say("firmware:", self.failed)
            elif not self.app.stopping:
                st["done"] = True
                self.finished = time.monotonic()
                say(f"the Pico runs {wanted}")
        except (OSError, ValueError, NoAnswer) as e:
            st["tries"] += 1
            self.failed = "The Pico didn't take the new firmware. It is tried again later."
            say("firmware not sent:", e or "no answer")
            self.step = ""
            time.sleep(60)
        finally:
            self.step = ""
            self.keep(st)
            self.busy.release()

    def upload(self, data, pin):
        """A firmware file chosen on the phone page. -> (code, answer for the page); the page itself watches the restart."""
        if not self.busy.acquire(blocking=False):
            return 409, {"ok": False, "msg": "An update is running"}
        try:
            if self.app.pico.ask("GET", "/api/settings", pin)[0] == 403:
                return 403, {"ok": False, "msg": "PIN required"}
            if self.transfer(data, "new", True):
                return 200, {"ok": True, "live": True, "msg": "Firmware received. The Pico restarts into it now (about 20 s)."}
            return 200, {"ok": True, "live": False, "msg": "Firmware received. It starts when you turn the console off."}
        except ValueError as e:
            return 400, {"ok": False, "msg": str(e)}
        finally:
            self.step = ""
            self.busy.release()

    @staticmethod
    def fresh():
        """install.sh put a new firmware there just now."""
        try:
            return abs(time.time() - os.path.getmtime(VERSION)) < FRESH_S
        except OSError:
            return False

    @staticmethod
    def updater_runs():
        try:
            with open(UPDATE_STATUS + ".lock", "rb") as f:
                fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
            return False
        except BlockingIOError:
            return True
        except OSError:
            return False

    def state(self):
        """For the panel. step: "" nothing, busy, ready (finishes at the next switch-off), done, error. While busy: phase 0 download,
        1 Pico, 2 Pico restarts, 3 console (the Pico goes first: installing the console part reloads the Decky panel), and percent
        for all of it together."""
        have, status = read(VERSION), self.app.status
        st = self.firmware_state()
        staged = status.get("fw", {}).get("staged")
        doing = read(UPDATE_STATUS)
        if doing and not doing.startswith(("done", "error")) and not self.updater_runs():
            doing = "error The update was interrupted. Try again."
        now = time.monotonic()
        # between install.sh and the Pico's turn (this service restarts in between): still the same update
        old = numbers(status.get("version")) < numbers(have) if status.get("version") else now - self.started < 12
        if self.channel() == "dev" and status.get("version"):
            old = status.get("version") != st["version"] and not st.get("sent")   # Testing: a different firmware, whatever its number
        waiting = (self.fresh() and old and not st["done"] and st["tries"] < 2 and not self.failed
                   and status.get("state", "RUNNING") == "RUNNING")
        try:
            done_now = doing.startswith("done") and time.time() - os.path.getmtime(UPDATE_STATUS) < DONE_S
        except OSError:
            done_now = False
        out = {"version": have, "pico": status.get("version", ""), "latest": self.latest, "step": "", "text": "", "percent": None,
               "phase": None}

        def busy(phase, percent, text):
            out.update(step="busy", phase=phase, percent=int(percent), text=text)

        pico_phase = doing.startswith("pico") or not doing or doing.startswith("done")   # the updater waits for the Pico, or is done
        if doing.startswith("Downloading"):
            busy(0, 4, doing)
        elif doing and not pico_phase and not doing.startswith("error"):
            busy(3, 85, doing)   # the console part
        elif self.step == "send":
            busy(1, 10 + self.percent * 0.5, "Controllers may lag a little.")
        elif self.step == "restart":
            gone = now - self.restart_at
            busy(2, 60 + max(0, min(20, gone * 0.7)), "Controllers stop for about 20 seconds. Then press their middle button.")
        elif doing.startswith("pico") and waiting:
            busy(1, 10, "One moment.")
        elif doing.startswith("pico"):
            busy(3, 82, "Next: the console part. This panel reloads.")
        elif doing.startswith("error"):
            out.update(step="error", text=doing.partition(" ")[2])
        elif staged:
            out.update(step="ready", text="Finishes when you turn the console off.")
        elif self.failed:
            out.update(step="error", text=self.failed)
        elif waiting:
            busy(1, 10, "One moment.")
        elif self.finished and now - self.finished < DONE_S:
            out.update(step="done", text="Press your controller's middle button if it doesn't react.")
        elif done_now:
            out.update(step="done")   # the Pico's firmware didn't change: it wasn't touched
        if self.channel() == "dev":
            newer = bool(self.latest_sha) and self.latest_sha != read(SOURCE)[:7]
        else:
            newer = numbers(self.latest) > numbers(have) > ()
        out["channel"], out["source"] = self.channel(), read(SOURCE)[:7]
        # which parts the update touches. The console part: its fingerprint differs (not known: count it in). The Pico: another
        # firmware than it runs.
        pico_now = status.get("version") or have
        out["console_part"] = not self.latest_hash or self.latest_hash != read(STEAMOS_HASH)
        out["pico_part"] = self.latest != pico_now if self.channel() == "dev" else numbers(self.latest) > numbers(pico_now)
        if newer and not out["console_part"] and not out["pico_part"]:
            newer = False   # e.g. only the notes changed: nothing to install
        src = read(SOURCE)
        out["console"] = src if re.fullmatch(r"v[0-9.]+", src) else "dev-" + src[:7] if src else ""
        if out["step"] in ("busy", "ready"):   # the steps of the running update stay as they were at its start
            try:
                out.update(json.loads(read(PARTS) or "{}"))
            except ValueError:
                pass
        if self.channel() == "dev" and newer and not out["pico_part"]:
            out["latest"] = "A console update"   # same firmware, only the console part changed
        if newer and out["step"] == "done":
            out.update(step="", text="")
        out["available"] = doing.startswith("error") or (out["step"] in ("", "error") and newer)
        return out


class App:
    def __init__(self):
        self.pico = Pico()
        self.mdns = Mdns()
        self.ip = None
        self.status = {}
        self.files = {}          # page files by path, for one firmware version
        self.files_of = None
        self.listening = False
        self.stopping = False
        self.wake = threading.Event()
        self.test = {"seq": None, "reach": ""}
        self.gave_wifi = False   # tried once for this Pico
        self.uptime = 0
        self.updates = Updates(self)
        self.pico.on_log = self._log

    def _log(self, line):
        if "wifi: " in line or " -> " in line:   # the Pico's Wi-Fi or the console changes: look now, not in 2 s
            self.wake.set()

    # ---- keeps the Pico informed, and the name with the right one
    def watch(self):
        alive_at = 0
        while not self.stopping:
            self.wake.clear()
            self.ip = my_ip()
            # (status: only a Pico that knows this protocol)
            if self.listening and self.ip and self.status and time.monotonic() - alive_at >= ALIVE_S - 0.5:
                if self.pico.line("page " + self.ip):
                    alive_at = time.monotonic()
            try:
                self.status = self.pico.json("GET", "/api/status", tries=1)
            except (NoAnswer, ValueError):
                self.status = {}
            self.first_wifi()
            if self.status and not self.stopping:
                self.updates.check_pico(self.status)
            if not self.stopping:
                if self.listening and self.ip and self.status and not self.status.get("wifi", {}).get("on", True):
                    self.mdns.start(self.ip)
                else:
                    self.mdns.stop()
            self.wake.wait(POLL_S)

    def first_wifi(self):
        """The Pico has no Wi-Fi yet: give it this console's, once. It tries it and saves it only if it works."""
        st = self.status
        if not st:
            return
        if st.get("uptime", 0) < self.uptime:
            self.gave_wifi = False   # restarted, or another Pico
        self.uptime = st.get("uptime", 0)
        wifi = st.get("wifi", {})
        if self.gave_wifi or self.stopping or wifi.get("ssid") != "" or wifi.get("mode") == 3 or st.get("state") != "RUNNING":
            return
        self.gave_wifi = True
        try:
            code, r = self.copy_wifi()
        except (NoAnswer, ValueError):
            self.gave_wifi = False
            return
        say("the Pico has no Wi-Fi: trying this console's" if code == 200 else f"the Pico has no Wi-Fi, and: {r}")

    def known_hosts(self):
        return {NAME, self.ip, *self.status.get("hosts", [])} - {None, ""}

    # ---- page files: the Pico's own (so they always fit its firmware), read over USB once
    def file(self, path):
        version = self.status.get("version")
        if version != self.files_of:
            self.files, self.files_of = {}, version
        if path not in self.files:
            r = self.pico.ask("GET", path)
            if r[0] != 200 or not version:
                return r
            self.files[path] = r
        return self.files[path]

    # ---- Wi-Fi test: the Pico joins and tries the internet, we try the Pico's page (= what a phone needs)
    def test_started(self, seq):
        self.test = {"seq": seq, "reach": ""}
        threading.Thread(target=self._test, args=(seq,), daemon=True).start()

    def _test(self, seq):
        end = time.monotonic() + 60
        while time.monotonic() < end and not self.stopping:
            time.sleep(0.7)
            try:
                t = self.pico.json("GET", "/api/wifi_test")
            except (NoAnswer, ValueError):
                continue
            if t.get("seq") != seq or t.get("state") == "failed":
                return
            if t.get("ip") and not self.test["reach"]:
                self.test["reach"] = "ok" if self._open_pico(t["ip"]) else "failed"
            if t.get("state") == "ok" and self.test["reach"]:
                try:
                    self.pico.ask("POST", "/api/wifi_test_done")
                except NoAnswer:
                    pass
                return

    @staticmethod
    def _open_pico(ip):
        for _ in range(3):
            try:
                c = http.client.HTTPConnection(ip, int(os.environ.get("BC250_PICO_HTTP_PORT", "80")), timeout=3)
                c.request("GET", "/api/status")
                if "hosts" in json.loads(c.getresponse().read()):
                    return True
            except (OSError, ValueError, http.client.HTTPException):
                time.sleep(0.5)
        return False

    def copy_wifi(self):
        """This console's own Wi-Fi -> the Pico, which tries it and saves it only if it works."""
        try:
            with socket.socket(socket.AF_UNIX) as s:
                s.settimeout(10)
                s.connect(WIFI_SOCKET)
                data = b""
                while chunk := s.recv(4096):
                    data += chunk
            w = json.loads(data)
        except (OSError, ValueError):
            return 409, {"ok": False, "msg": "Couldn't read this console's Wi-Fi. Run steamos/install.sh again."}
        if w.get("error"):
            return 409, {"ok": False, "msg": w["error"]}
        return self.start_test(urllib.parse.urlencode({"ssid": w["ssid"], "pass": w["pass"]}))

    def start_test(self, body, pin="*"):
        code, ctype, data = self.pico.ask("POST", "/api/wifi_test", pin, body, tries=1, timeout=4)
        if ctype.startswith("application/json"):
            r = json.loads(data)
            if code == 200:
                self.test_started(r["seq"])
            return code, r
        return code, data

    # ---- shutdown
    def shutting_down(self):
        if os.environ.get("BC250_TEST_SHUTDOWN"):
            return True
        if self.status.get("state") == "STOPPING":
            return True
        try:
            r = subprocess.run(["systemctl", "is-system-running"], capture_output=True, text=True, timeout=2)
            return r.stdout.strip() in ("stopping", "")
        except (OSError, subprocess.SubprocessError):
            return True

    def finish(self):
        down = self.shutting_down()
        self.stopping = True
        self.mdns.stop()
        if not down:   # restarted / removed: the Pico must not take it for a crash
            self.pico.line("page off")
            return
        say("shutting down: handing the page over to the Pico")
        end = time.monotonic() + HANDOVER_S
        said, silent = False, 0
        while time.monotonic() < end:
            said = said or self.pico.line("page bye")
            if silent >= 3:   # the Pico hangs: writing more only fills the port, the console must shut down now
                return say("the Pico doesn't answer")
            try:
                w = self.pico.json("GET", "/api/status", tries=1, timeout=1)["wifi"]
                if w["up"]:
                    time.sleep(1.5)   # the Pico announces bc250.local
                    say("the Pico has the page")
                    return
                if w["mode"] == 3 or not w["ssid"]:
                    return   # Wi-Fi "Off" or never set up: nobody to hand it to
                silent = 0
            except NoAnswer:
                silent += 1
            except (ValueError, KeyError):
                pass
            time.sleep(0.4)
        say("the Pico wasn't on the Wi-Fi in time")


WAIT_PAGE = """<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="refresh" content="3"><title>BC-250</title><meta name="color-scheme" content="light dark">
<body style="font:18px system-ui,sans-serif;max-width:420px;margin:15vh auto;padding:0 20px;text-align:center">
<h1>BC-250</h1><p>WHY</p><p style="opacity:.6;font-size:14px">This page goes on by itself.</p>"""


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 10
    app = None
    local = False   # True on SOCKET: programs on this console

    def log_message(self, *a):
        pass

    def setup(self):
        super().setup()
        if self.local:
            self.client_address = ("local", 0)

    def send(self, code, data=b"", ctype="application/json", extra=()):
        if isinstance(data, (dict, list)):
            data = json.dumps(data).encode()
        self.close_connection = True
        try:
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Connection", "close")
            origin = self.origin()
            if origin and origin in self.app.known_hosts():
                self.send_header("Access-Control-Allow-Origin", "http://" + origin)
                self.send_header("Vary", "Origin")
            for k, v in extra or (("Cache-Control", "no-store"),):
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(data)
        except OSError:
            pass   # phone gone

    def origin(self):
        o = self.headers.get("Origin", "")
        return o[7:] if o.startswith("http://") else o

    def allowed(self, post):
        """Only our own pages: not a web site that points a name of its own at this address, or posts here unseen."""
        if self.local:
            return True
        host = re.sub(r":\d+$", "", self.headers.get("Host", "")).lower()
        try:
            ipaddress.IPv4Address(host)
        except ValueError:
            if "." in host and not host.endswith((".local", ".lan", ".home", ".box", ".internal", ".home.arpa")):
                return False
        o = self.origin()
        return not (post and o) or re.sub(r":\d+$", "", o).lower() == host or o in self.app.known_hosts()

    def path_of(self):
        p = self.path.split("?")[0]
        return p if PATH_OK.fullmatch(p) and ".." not in p else None

    def do_OPTIONS(self):
        self.send(204, extra=(("Access-Control-Allow-Methods", "GET, POST"),
                              ("Access-Control-Allow-Headers", "X-PIN, Content-Type"),
                              ("Access-Control-Allow-Private-Network", "true"), ("Access-Control-Max-Age", "600")))

    def do_GET(self):
        self.answer("GET")

    def do_POST(self):
        self.answer("POST")

    def answer(self, method):
        path = self.path_of()
        if not path or not self.allowed(method == "POST"):
            return self.send(404, b"not found", "text/plain")
        try:
            size = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            size = -1
        if path == "/api/update":   # firmware file from the phone page
            return self.firmware(method, size)
        if not 0 <= size <= MAX_BODY:
            return self.send(404, b"too long", "text/plain")
        body = self.rfile.read(size).decode("utf-8", "replace") if size else ""
        try:
            if self.local and path.startswith("/local/"):
                return self.local_call(method, path, body)
            if body and not re.fullmatch(r"[!-~]+", body):   # one line on the port
                return self.send(404, b"bad form", "text/plain")
            pin = "*" if self.local else self.headers.get("X-PIN", "")
            if not self.local and not re.fullmatch(r"[0-9]{1,15}", pin):
                pin = "-"
            self.forward(method, path, pin, body)
        except NoAnswer:
            why = self.app.pico.problem()
            if method == "GET" and not path.startswith(("/api/", "/local/")):
                return self.send(503, WAIT_PAGE.replace("WHY", why).encode(), "text/html; charset=utf-8")
            self.send(503, why.encode(), "text/plain; charset=utf-8")

    def firmware(self, method, size):
        up = self.app.updates
        if method == "GET":   # how far it is
            return self.send(200, {"percent": up.percent if up.step == "send" else 100 if up.step else None})
        if not 0 < size <= MAX_FIRMWARE or size % 512:
            return self.send(400, {"ok": False, "msg": "that's not a firmware file (.uf2) for this Pico"})
        try:
            data = self.rfile.read(size)
        except OSError:
            return None
        if len(data) != size:
            return self.send(400, {"ok": False, "msg": "the file arrived incomplete"})
        pin = self.headers.get("X-PIN", "")
        try:
            self.send(*up.upload(data, "*" if self.local else pin if re.fullmatch(r"[0-9]{1,15}", pin) else "-"))
        except NoAnswer:
            self.send(409, {"ok": False, "msg": "The Pico didn't answer. Try again."})

    def forward(self, method, path, pin, body):
        app = self.app
        if method == "GET" and not path.startswith("/api/"):
            code, ctype, data = app.file(path)
            if ctype.startswith("text/html"):
                app.pico.line("busy")   # somebody opened a page: counts as use (the copy above didn't tell the Pico)
            return self.send(code, data, ctype, (("Cache-Control", "max-age=60"),))
        if path == "/api/wifi_test" and method == "POST":
            code, r = app.start_test(body, pin)
            return self.send(code, r, "application/json" if isinstance(r, dict) else "text/plain")
        code, ctype, data = app.pico.ask(method, path, pin, body)
        if path == "/api/wifi_test" and code == 200:
            r = json.loads(data)
            r["reach"] = app.test["reach"] if app.test["seq"] == r.get("seq") else ""
            if r["state"] == "ok" and app.test["seq"] == r.get("seq") and not r["reach"]:
                r["state"] = "checking"
            data = r
        self.send(code, data, ctype)

    # ---- for the Decky panel and the bc250 command
    def local_call(self, method, path, body):
        app = self.app
        if path == "/local/wifi_copy" and method == "POST":
            code, r = app.copy_wifi()
            return self.send(code, r if isinstance(r, dict) else {"ok": False, "msg": r.decode("utf-8", "replace")})
        if path == "/local/update":
            if method == "POST" and not app.updates.start():
                return self.send(409, {"ok": False, "msg": "The update didn't start. Run install.sh again."})
            return self.send(200, {"ok": True, **app.updates.state()})
        if path == "/local/channel":   # updates from releases (default) or the dev branch
            if method == "POST":
                ch = urllib.parse.parse_qs(body).get("channel", [""])[0]
                if ch not in ("release", "dev") or not app.updates.set_channel(ch):
                    return self.send(400, {"ok": False, "msg": "Not saved. Try again."})
            return self.send(200, {"ok": True, **app.updates.state()})
        if path == "/local/look":   # for a new release, now (the panel's "Check for updates")
            if not app.updates.look():
                return self.send(200, {"ok": False, "msg": "No internet connection. Try again later.", **app.updates.state()})
            return self.send(200, {"ok": True, **app.updates.state()})
        q = collections.deque(maxlen=2000)
        if path == "/local/send" and method == "POST":   # a log-port command -> the lines the Pico printed
            with app.pico.cond:
                app.pico.subs.append(q)
            try:
                if not app.pico.line("\n" + re.sub(r"[\r\n]+", " ", body)):
                    raise NoAnswer
                time.sleep(0.9)
            finally:
                with app.pico.cond:
                    app.pico.subs = [x for x in app.pico.subs if x is not q]
            return self.send(200, "".join(x + "\n" for x in q).encode(), "text/plain; charset=utf-8")
        if path == "/local/log":   # the log so far, then new lines until the other side stops reading
            with app.pico.cond:
                app.pico.subs.append(q)
            try:
                data = app.pico.ask("GET", "/api/log")[2]
                self.close_connection = True
                self.send_response(200)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(data)
                while True:
                    with app.pico.cond:
                        app.pico.cond.wait_for(lambda: q, 5)
                        out = "".join(q.popleft() + "\n" for _ in range(len(q)))
                    self.wfile.write(out.encode())
                    self.wfile.flush()
                    if not out and select.select([self.connection], [], [], 0)[0]:
                        return   # closed
            except OSError:
                return
            finally:
                with app.pico.cond:
                    app.pico.subs = [x for x in app.pico.subs if x is not q]
        self.send(404, b"not found", "text/plain")


class LocalHandler(Handler):
    local = True


class Web(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


class Local(socketserver.ThreadingMixIn, socketserver.UnixStreamServer):
    daemon_threads = True


def main():
    if sys.argv[1:2] == ["--port-nowait"]:   # from the udev rule, as root, when /dev/bc250 appears
        try:
            fd = os.open(sys.argv[2], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            try:
                no_close_wait(fd)
            finally:
                os.close(fd)
        except (OSError, IndexError) as e:
            print("bc250: port setting:", e, file=sys.stderr)
        return 0
    app = Handler.app = App()
    done = threading.Event()
    for s in (signal.SIGTERM, signal.SIGINT):
        signal.signal(s, lambda *_: done.set())
    try:
        os.unlink(SOCKET)
    except FileNotFoundError:
        pass
    old = os.umask(0o177)   # only this user
    local = Local(SOCKET, LocalHandler)
    os.umask(old)
    threading.Thread(target=local.serve_forever, daemon=True).start()
    threading.Thread(target=app.watch, daemon=True).start()
    threading.Thread(target=app.updates.look_forever, daemon=True).start()

    told = False
    while not done.is_set():
        if not app.listening:
            try:
                web = Web(("", HTTP_PORT), Handler)
                threading.Thread(target=web.serve_forever, daemon=True).start()
                app.listening = True
                app.wake.set()
                say(f"phone page on port {HTTP_PORT}")
            except OSError as e:
                if not told:
                    say(f"port {HTTP_PORT} is taken ({e}): no phone page while the console is on; trying again")
                told = True
        done.wait(None if app.listening else 30)
    app.finish()
    return 0


if __name__ == "__main__":
    sys.exit(main())
