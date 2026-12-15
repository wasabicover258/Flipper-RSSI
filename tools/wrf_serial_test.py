#!/usr/bin/env python3
"""
WRF firmware test over a serial port (USB-C of the BW16 / 5Ghost board) - no Flipper needed.

Sends only passive commands: HELLO, CAPS, PING, LISTAP, RSSI_START/RSSI_STOP, STA_START/STA_STOP, STOP
(plus one deliberately unknown word to check the error path). With the ORIGINAL 5Ghost firmware it
only sends HELLO, LISTAP and STOP (all documented in docs/PHASE0_AUDIT.md).

  python tools/wrf_serial_test.py --port COM5                 automatic test, log in logs/
  python tools/wrf_serial_test.py --port COM5 --bssid AA:BB:CC:DD:EE:FF --track-seconds 30
  python tools/wrf_serial_test.py --port COM5 --sta-seconds 60  longer passive station overview
  python tools/wrf_serial_test.py --port COM5 --monitor       type commands yourself
  python tools/wrf_serial_test.py --sim build/wrf_sim.exe     against the host simulator

Needs pyserial for --port:  python -m pip install pyserial
SPDX-License-Identifier: MIT
"""
import argparse
import datetime
import os
import queue
import re
import subprocess
import sys
import threading
import time

WRF_CHANNELS = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 36, 40, 44, 48, 52, 56, 60, 64, 100, 104,
                108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165]
MAC_RE = re.compile(r"^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$")
SEC_BITS = [(0x800000, "WPA3"), (0x400000, "WPA2"), (0x200000, "WPA"), (0x1, "WEP")]


# ----------------------------------------------------------------------------- links
class Link:
    """Line-oriented transport. Lines arrive on a queue from a reader thread."""

    def __init__(self, log):
        self.q = queue.Queue()
        self.log = log
        self.alive = True

    def _feed(self, data, buf):
        buf += data
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.rstrip(b"\r").decode("latin-1")
            self.log.rx(line)
            self.q.put(line)
        return buf

    def send(self, text):
        self.log.tx(text)
        self._write((text + "\n").encode("ascii"))

    def read_line(self, timeout):
        try:
            return self.q.get(timeout=max(0.0, timeout))
        except queue.Empty:
            return None

    def drain(self, seconds):
        end = time.time() + seconds
        out = []
        while True:
            line = self.read_line(end - time.time())
            if line is None:
                return out
            out.append(line)


class SerialLink(Link):
    def __init__(self, port, log):
        super().__init__(log)
        try:
            import serial  # pyserial
        except ImportError:
            sys.exit("pyserial fehlt:  python -m pip install pyserial")
        s = serial.Serial()
        s.port = port
        s.baudrate = 115200
        s.timeout = 0.05
        # The board enters download mode/reset via DTR/RTS. Keep both released so opening the
        # port does not reset the chip or put it into download mode.
        s.dtr = False
        s.rts = False
        s.open()
        self.s = s
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        buf = b""
        while self.alive:
            try:
                data = self.s.read(256)
            except Exception as e:  # unplugged
                self.log.note("Lesefehler: %s" % e)
                self.alive = False
                return
            if data:
                buf = self._feed(data, buf)

    def _write(self, b):
        self.s.write(b)
        self.s.flush()

    def close(self):
        self.alive = False
        time.sleep(0.1)
        self.s.close()


class SimLink(Link):
    def __init__(self, exe, log):
        super().__init__(log)
        self.p = subprocess.Popen([os.path.abspath(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        buf = b""
        while self.alive:
            data = self.p.stdout.read1(256) if hasattr(self.p.stdout, "read1") else self.p.stdout.read(1)
            if not data:
                self.alive = False
                return
            buf = self._feed(data, buf)

    def _write(self, b):
        self.p.stdin.write(b)
        self.p.stdin.flush()

    def close(self):
        self.alive = False
        try:
            self.p.stdin.close()
            self.p.wait(timeout=2)
        except Exception:
            self.p.kill()


# ----------------------------------------------------------------------------- log + results
class Log:
    def __init__(self, path, echo):
        self.t0 = time.time()
        self.f = open(path, "w", encoding="utf-8") if path else None
        self.echo = echo

    def _w(self, tag, text):
        line = "%8.3f %s %s" % (time.time() - self.t0, tag, text)
        if self.f:
            self.f.write(line + "\n")
            self.f.flush()
        if self.echo:
            print(line)

    def tx(self, t):
        self._w(">>", t)

    def rx(self, t):
        self._w("<<", t)

    def note(self, t):
        self._w("##", t)


class Results:
    def __init__(self, log):
        self.items = []
        self.log = log

    def add(self, status, name, detail=""):
        self.items.append((status, name, detail))
        self.log.note("%s %s %s" % (status, name, detail))
        print("  [%-4s] %s%s" % (status, name, (" - " + detail) if detail else ""))

    def ok(self, name, detail=""):
        self.add("OK", name, detail)

    def fail(self, name, detail=""):
        self.add("FAIL", name, detail)

    def warn(self, name, detail=""):
        self.add("WARN", name, detail)

    def info(self, name, detail=""):
        self.add("INFO", name, detail)

    @property
    def failed(self):
        return sum(1 for s, _, _ in self.items if s == "FAIL")


# ----------------------------------------------------------------------------- parsing
def pct_decode(s):
    out = bytearray()
    i = 0
    while i < len(s):
        if s[i] == "%":
            h = s[i + 1:i + 3]
            if len(h) != 2 or not re.match(r"^[0-9A-Fa-f]{2}$", h):
                return None
            out.append(int(h, 16))
            i += 3
        else:
            out += s[i].encode("latin-1")
            i += 1
    return bytes(out)


def parse_ap(line):
    """AP:/AP2: -> dict or None. idx from the left, fixed fields from the right."""
    ext = line.startswith("AP2:")
    body = line[4:] if ext else line[3:]
    idx, sep, rest = body.partition("|")
    if not sep or not idx.isdigit():
        return None
    for trailing in (5, 4):
        parts = rest.rsplit("|", trailing)
        if len(parts) != trailing + 1 or not MAC_RE.match(parts[1]):
            continue
        ssid_raw = parts[0]
        try:
            ch, sec, rssi = int(parts[2]), int(parts[3], 0), int(parts[4])
            pmf = int(parts[5]) if trailing == 5 and parts[5] != "" else None
        except ValueError:
            return None
        ssid = pct_decode(ssid_raw) if ext else ssid_raw.encode("latin-1")
        if ssid is None:
            return None
        return {"idx": int(idx), "ssid": ssid, "bssid": parts[1].upper(), "ch": ch, "sec": sec,
                "rssi": rssi, "pmf": pmf, "ext": ext}
    return None


def sec_label(sec):
    names = [n for bit, n in SEC_BITS if sec & bit]
    return "/".join(names) if names else ("OFFEN" if sec == 0 else "0x%X" % sec)


def show_ssid(b):
    if not b:
        return "<versteckt>"
    try:
        return b.decode("utf-8")
    except UnicodeDecodeError:
        return b.decode("latin-1")


# ----------------------------------------------------------------------------- tests
def wait_for(link, pred, timeout, collect=None):
    end = time.time() + timeout
    while True:
        line = link.read_line(end - time.time())
        if line is None:
            return None
        if collect is not None:
            collect.append(line)
        if pred(line):
            return line


def test_hello(link, r):
    for attempt in (1, 2):
        link.send("HELLO")
        line = wait_for(link, lambda l: l.startswith("IDENT:"), 2.5)
        if line:
            kv = dict(p.split("=", 1) for p in line[6:].split(";") if "=" in p)
            r.ok("HELLO -> IDENT", line)
            return kv
        r.warn("HELLO ohne Antwort", "Versuch %d" % attempt)
    r.fail("HELLO -> IDENT", "keine Antwort (falscher Port? Board in Download-Modus? RST druecken)")
    return None


def test_basic_wrf(link, r):
    link.send("CAPS")
    line = wait_for(link, lambda l: l.startswith("CAPS:"), 2)
    (r.ok if line and "rssi_track" in line else r.fail)("CAPS", line or "keine Antwort")
    link.send("PING")
    line = wait_for(link, lambda l: l == "PONG", 2)
    (r.ok if line else r.fail)("PING -> PONG", line or "keine Antwort")
    link.send("WRF_SELFTEST_UNKNOWN")
    line = wait_for(link, lambda l: l.startswith("ERR:"), 2)
    (r.ok if line == "ERR:UNKNOWN" else r.fail)("unbekannter Befehl -> ERR:UNKNOWN", line or "keine Antwort")
    link.send("RSSI_START 11:22")
    line = wait_for(link, lambda l: l.startswith("ERR:"), 2)
    (r.ok if line == "ERR:CMD:args" else r.fail)("falsche Argumente -> ERR:CMD:args", line or "keine Antwort")


def test_scan(link, r, wrf, rounds):
    cmd = "LISTAP" if rounds == 1 else "LISTAP %d" % rounds
    link.send(cmd)
    t0 = time.time()
    lines = []
    end_line = wait_for(link, lambda l: l.startswith("SCAN:"), 30.0 * rounds, lines)
    dur = time.time() - t0
    if end_line is None:
        r.fail(cmd, "kein SCAN:OK innerhalb %d s" % (30 * rounds))
        return []
    if end_line != "SCAN:OK":
        r.fail(cmd, end_line)
        return []
    aps, bad = [], []
    for l in lines:
        if l.startswith("AP:") or l.startswith("AP2:"):
            ap = parse_ap(l)
            (aps.append(ap) if ap else bad.append(l))
    limit = 25.0 * rounds
    (r.ok if dur <= limit else r.warn)("%s Dauer" % cmd, "%.1f s (FAP-Timeout %d s)" % (dur, limit))
    (r.ok if not bad else r.fail)("AP-Zeilen gueltig", "%d gueltig, %d ungueltig" % (len(aps), len(bad)))
    for l in bad[:5]:
        r.info("ungueltig", l)
    if wrf:
        (r.ok if all(a["ext"] for a in aps) else r.fail)("Format AP2 (wrf/2)")
        odd = [a for a in aps if a["ch"] not in WRF_CHANNELS]
        (r.ok if not odd else r.warn)("Kanaele plausibel", "%d ausserhalb der Sweep-Liste" % len(odd))
    rng = [a for a in aps if not (-120 <= a["rssi"] <= -1)]
    (r.ok if not rng else r.fail)("RSSI im Bereich -120..-1", "%d ausserhalb" % len(rng))
    pmf_bad = [a for a in aps if a["pmf"] not in (None, 0, 1, 2)]
    (r.ok if not pmf_bad else r.fail)("PMF 0/1/2")
    dup = len(aps) - len({a["bssid"] for a in aps})
    (r.ok if dup == 0 else r.fail)("BSSID eindeutig", "%d doppelt" % dup)
    idx_ok = [a["idx"] for a in aps] == list(range(len(aps)))
    (r.ok if idx_ok else r.warn)("Index fortlaufend 0..n-1")
    n24 = sum(1 for a in aps if a["ch"] <= 14)
    n5 = len(aps) - n24
    (r.ok if aps else r.warn)("Netze gefunden", "%d gesamt, %d x 2,4 GHz, %d x 5 GHz" % (len(aps), n24, n5))
    if aps and n5 == 0:
        r.warn("keine 5-GHz-Netze", "falls 5-GHz-Router in Reichweite: Hinweis auf Kanal-/Laenderproblem")
    diag = [l for l in lines if l.startswith("# sweep finished")]
    if diag:
        r.info("Firmware-Diagnose", diag[-1][2:])
    print()
    print("    %-3s %-32s %-17s %4s %-10s %5s %s" % ("#", "SSID", "BSSID", "Kan", "Sicherheit", "RSSI", "PMF"))
    for a in sorted(aps, key=lambda a: -a["rssi"]):
        print("    %-3d %-32s %-17s %4d %-10s %5d %s" % (a["idx"], show_ssid(a["ssid"])[:32], a["bssid"], a["ch"],
                                                     sec_label(a["sec"]), a["rssi"], "-" if a["pmf"] is None else a["pmf"]))
    print()
    return aps


def test_busy_and_stop(link, r):
    link.send("LISTAP")
    time.sleep(0.3)
    link.send("LISTAP")
    line = wait_for(link, lambda l: l.startswith("ERR:") or l.startswith("SCAN:"), 3)
    (r.ok if line == "ERR:LISTAP:busy" else r.fail)("zweites LISTAP waehrend Sweep -> busy", line or "keine Antwort")
    link.send("STOP")
    rest = link.drain(2.0)
    late = [l for l in rest if l.startswith("AP") or l.startswith("SCAN:")]
    (r.ok if not late else r.warn)("STOP bricht Sweep ab", "%d Zeilen nach STOP" % len(late))
    link.send("PING")
    line = wait_for(link, lambda l: l == "PONG", 2)
    (r.ok if line else r.fail)("nach STOP wieder bereit", line or "keine Antwort")


def test_track(link, r, bssid, ch, seconds):
    link.send("RSSI_START %s %d" % (bssid, ch))
    t0 = time.time()
    vals, missing, wrong, errs = [], 0, 0, []
    last_ping = t0
    print("    Verfolge %s auf Kanal %d fuer %d s (naeher ran / weiter weg gehen):" % (bssid, ch, seconds))
    while time.time() - t0 < seconds:
        if time.time() - last_ping > 5:
            link.send("PING")
            last_ping = time.time()
        line = link.read_line(0.2)
        if line is None:
            continue
        if line.startswith("ERR:"):
            errs.append(line)
            break
        if not line.startswith("RSSI:") or line == "RSSI:END":
            continue
        p = line[5:].split("|")
        if len(p) != 4 or p[0].upper() != bssid.upper():
            wrong += 1
            continue
        if p[2] == "-":
            missing += 1
            print("      %5.1f s   ---  (kein Frame)" % (time.time() - t0))
        else:
            v = int(p[2])
            vals.append(v)
            bar = "#" * max(0, min(40, (v + 100) // 2))
            print("      %5.1f s  %4d dBm  %s" % (time.time() - t0, v, bar))
    if errs:
        r.fail("RSSI_START", errs[0])
        return
    total = len(vals) + missing
    rate = total / float(seconds)
    (r.ok if 1.5 <= rate <= 2.5 else r.warn)("RSSI-Rate", "%.2f Zeilen/s (Soll ~2)" % rate)
    (r.ok if wrong == 0 else r.fail)("RSSI-Zeilen gehoeren zur Ziel-BSSID", "%d fremd" % wrong)
    if vals:
        r.ok("RSSI-Werte", "%d Werte, min %d, max %d, %d ohne Frame" % (len(vals), min(vals), max(vals), missing))
    else:
        r.fail("RSSI-Werte", "nur Luecken - AP auf diesem Kanal nicht empfangen?")
    link.send("RSSI_STOP")
    line = wait_for(link, lambda l: l == "RSSI:END", 2)
    (r.ok if line else r.fail)("RSSI_STOP -> RSSI:END", line or "keine Antwort")


STA_FLAGS = "DRAUPL"
MAC_RE = re.compile(r"^([0-9A-F]{2}:){5}[0-9A-F]{2}$")


def parse_sta2(fields):
    """Same field rules as the FAP parser (src/fap/protocol.c parse_sta). Returns dict or None."""
    if len(fields) != 8 or not MAC_RE.match(fields[0].upper()) or int(fields[0][:2], 16) & 1:
        return None
    flags, last, rssi, rage = fields[1], fields[2], fields[3], fields[4]
    if flags == "-" or any(c not in STA_FLAGS for c in flags) or len(set(flags)) != len(flags) or last not in flags:
        return None
    if (rssi == "-") != (rage == "-"):
        return None
    try:
        frames, first_ago, last_ago = int(fields[5]), int(fields[6]), int(fields[7])
        rv = None if rssi == "-" else int(rssi)
    except ValueError:
        return None
    if frames <= 0 or last_ago > first_ago or (rv is not None and not -120 <= rv <= -1):
        return None
    return {"mac": fields[0].upper(), "flags": flags, "last": last, "rssi": rv, "frames": frames, "last_ago": last_ago}


def sta_assess(s):
    if s["last"] == "L":
        return "Abmeldung gesehen"
    if "D" in s["flags"] or "R" in s["flags"]:
        return "wahrsch. zugeordnet"
    if "A" in s["flags"] or "U" in s["flags"]:
        return "Anmeldung gesehen"
    return "nur beobachtet"


def test_stations(link, r, bssid, ch, seconds):
    link.send("STA_START %s %d" % (bssid, ch))
    t0 = time.time()
    last_ping = t0
    status, bad, stations, errs = [], [], {}, []
    print("    Passive Stationsuebersicht fuer %s auf Kanal %d, %d s:" % (bssid, ch, seconds))
    while time.time() - t0 < seconds:
        if time.time() - last_ping > 5:
            link.send("PING")
            last_ping = time.time()
        line = link.read_line(0.2)
        if line is None:
            continue
        if line.startswith("ERR:"):
            errs.append(line)
            break
        if line == "STAS:END":
            errs.append("STAS:END vor STA_STOP")
            break
        if line.startswith("STAS:"):
            p = line[5:].split("|")
            if len(p) == 7 and p[0].upper() == bssid.upper() and all(x.isdigit() for x in p[1:]):
                status.append([int(x) for x in p[1:]])
            else:
                bad.append(line)
        elif line.startswith("STA2:"):
            s = parse_sta2(line[5:].split("|"))
            if s is None:
                bad.append(line)
            else:
                stations[s["mac"]] = s
    if errs:
        r.fail("STA_START", errs[0])
        return
    rate = len(status) / float(seconds)
    (r.ok if 0.6 <= rate <= 1.4 else r.warn)("STAS-Statuszeilen", "%.2f/s (Soll ~1)" % rate)
    (r.ok if not bad else r.fail)("STA-Zeilen gueltig", "%d ungueltig" % len(bad))
    for l in bad[:5]:
        r.info("ungueltig", l)
    if status:
        st = status[-1]
        r.info("Zaehler", "Kanal %d, %d Stationen, %d Frames gesamt, %d dieser BSSID, %d verdraengt" % tuple(st[:5]))
        (r.ok if st[0] == ch else r.fail)("STAS-Kanal = Zielkanal", "%d" % st[0])
        (r.ok if st[1] >= len(stations) else r.warn)("Stationszahl konsistent", "STAS %d, Zeilen %d" % (st[1], len(stations)))
    (r.ok if stations else r.warn)("Stationen beobachtet", "%d (keine = leise Geraete oder anderer Kanal, kein Fehler)" % len(stations))
    if stations:
        print()
        print("    %-17s %-20s %-6s %5s %7s" % ("MAC", "Einschaetzung", "Belege", "RSSI", "Frames"))
        for s in sorted(stations.values(), key=lambda s: -s["frames"]):
            print("    %-17s %-20s %-6s %5s %7d" % (s["mac"], sta_assess(s), s["flags"],
                                                  "-" if s["rssi"] is None else s["rssi"], s["frames"]))
        print()
    link.send("STA_STOP")
    line = wait_for(link, lambda l: l == "STAS:END", 3)
    (r.ok if line else r.fail)("STA_STOP -> STAS:END", line or "keine Antwort")


def monitor(link):
    print("Monitor: Befehle eintippen (HELLO, LISTAP, RSSI_START <bssid> <kanal>, RSSI_STOP, STOP, PING). Ende: leere Zeile + Strg+C")
    stop = threading.Event()

    def pr():
        while not stop.is_set():
            line = link.read_line(0.2)
            if line is not None:
                print("<< " + line)

    threading.Thread(target=pr, daemon=True).start()
    try:
        while True:
            cmd = input()
            if cmd.strip():
                link.send(cmd.strip())
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        stop.set()
        link.send("STOP")
        time.sleep(0.3)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--port", help="serieller Port, z. B. COM5")
    g.add_argument("--sim", help="Pfad zum Host-Simulator (build/wrf_sim.exe)")
    ap.add_argument("--bssid", help="Ziel fuer den RSSI-Test (Standard: staerkstes Netz)")
    ap.add_argument("--channel", type=int, help="Kanal der Ziel-BSSID (Standard: aus dem Scan)")
    ap.add_argument("--track-seconds", type=int, default=15)
    ap.add_argument("--rounds", type=int, default=1, choices=[1, 2, 3])
    ap.add_argument("--skip-track", action="store_true")
    ap.add_argument("--sta-seconds", type=int, default=20, help="Dauer der passiven Stationsuebersicht (0 = aus)")
    ap.add_argument("--monitor", action="store_true", help="interaktiv statt automatischem Test")
    ap.add_argument("--verbose", action="store_true", help="alle Rohzeilen anzeigen")
    ap.add_argument("--log", help="Logdatei (Standard: logs/serial_test_<zeit>.log)")
    a = ap.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    log_path = a.log or os.path.join(root, "logs", "serial_test_%s.log" % datetime.datetime.now().strftime("%Y%m%d_%H%M%S"))
    os.makedirs(os.path.dirname(log_path), exist_ok=True)
    log = Log(log_path, a.verbose or a.monitor)
    link = SimLink(a.sim, log) if a.sim else SerialLink(a.port, log)
    r = Results(log)
    try:
        boot = link.drain(1.5)  # banner, boot messages
        banner = [l for l in boot if l.startswith("# WRF")]
        if banner:
            r.info("Startmeldung", banner[-1][2:])
        if a.monitor:
            monitor(link)
            return 0
        print("== Kennung")
        ident = test_hello(link, r)
        if ident is None:
            return 2
        wrf = ident.get("brand") == "WRF"
        if not wrf:
            r.info("Fremde Firmware", "brand=%s fw=%s - nur HELLO/LISTAP/STOP werden getestet" % (ident.get("brand"), ident.get("fw")))
        else:
            (r.ok if ident.get("proto") == "2" else r.warn)("Protokollversion", "proto=%s" % ident.get("proto"))
            print("== Grundbefehle")
            test_basic_wrf(link, r)
        print("== Scan")
        aps = test_scan(link, r, wrf, a.rounds)
        if wrf:
            print("== Abbruch")
            test_busy_and_stop(link, r)
            if not a.skip_track:
                print("== RSSI-Verfolgung")
                target = None
                if a.bssid:
                    target = next((x for x in aps if x["bssid"] == a.bssid.upper()), None)
                    ch = a.channel or (target["ch"] if target else None)
                    if ch is None:
                        r.fail("Ziel", "%s nicht im Scan, bitte --channel angeben" % a.bssid)
                    else:
                        test_track(link, r, a.bssid.upper(), ch, a.track_seconds)
                elif aps:
                    target = max(aps, key=lambda x: x["rssi"])
                    test_track(link, r, target["bssid"], target["ch"], a.track_seconds)
                else:
                    r.warn("RSSI-Verfolgung uebersprungen", "kein Netz im Scan")
            feats = ident.get("feat", "").split(",")
            if a.sta_seconds <= 0:
                pass
            elif "sta_scan" not in feats:
                r.info("Stationsuebersicht uebersprungen", "Firmware ohne sta_scan (braucht WRF ab 0.2.0)")
            else:
                print("== Stationsuebersicht (passiv)")
                tgt = None
                if a.bssid:
                    tgt = next((x for x in aps if x["bssid"] == a.bssid.upper()), None)
                    ch = a.channel or (tgt["ch"] if tgt else None)
                    if ch is not None:
                        test_stations(link, r, a.bssid.upper(), ch, a.sta_seconds)
                elif aps:
                    tgt = max(aps, key=lambda x: x["rssi"])
                    test_stations(link, r, tgt["bssid"], tgt["ch"], a.sta_seconds)
        else:
            link.send("STOP")
    finally:
        link.close()
    print()
    print("Ergebnis: %d OK, %d WARN, %d FAIL   Log: %s" % (
        sum(1 for s, _, _ in r.items if s == "OK"), sum(1 for s, _, _ in r.items if s == "WARN"), r.failed, log_path))
    return 1 if r.failed else 0


if __name__ == "__main__":
    sys.exit(main())
