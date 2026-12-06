#!/usr/bin/env python3
"""Pat Pat ground station: talks to the satellite over Wi-Fi (or the USB cable) and shows it in a browser page.

    python3 ground/station.py              # finds the satellite on the network and opens the page
    python3 ground/station.py --host 192.168.4.1
    python3 ground/station.py --usb        # over the USB cable instead
    python3 ground/station.py --cli        # no page: a plain console in the terminal

Only the Python that comes with macOS is needed (3.9+, standard library). AI-written, see ../satellite/README.md.

The satellite speaks lines of text, the same as its USB serial port. Lines starting "TEL " carry telemetry as JSON,
lines starting "TEST " are self-test results. Everything else is printed as it comes. Each session is saved in
ground/logs: the whole conversation, telemetry as CSV, and a test report per test run.
"""
import argparse
import glob
import json
import os
import queue
import select
import socket
import sys
import termios
import threading
import time
import tty
import webbrowser
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

TCP_PORT = 4242
BEACON_PORT = 4243
OWN_NETWORK_IP = "192.168.4.1"  # where the satellite sits on its own "PatPat-Sat" network
HERE = Path(__file__).resolve().parent
LOGS = HERE / "logs"

TELE_COLUMNS = ["t", "mode", "point", "motor", "fault", "sun", "gyro", "wheel", "cmd", "volts", "lux_left",
                "lux_right", "lux_rear", "wing_uw_r", "wing_uw_l", "wing_mv_r", "wing_mv_l", "wing_deg_r",
                "wing_deg_l", "vbat", "body", "loop_us", "late"]


def stamp():
    return datetime.now().strftime("%Y%m%d-%H%M%S")


# --- finding the satellite -----------------------------------------------------------------------------

def listen_for_beacon(timeout):
    """The satellite says "PATPAT <ip> <port> free|busy" on UDP 4243 once a second."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"):
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(("", BEACON_PORT))
    s.settimeout(0.5)
    end = time.time() + timeout
    try:
        while time.time() < end:
            try:
                data, addr = s.recvfrom(256)
            except socket.timeout:
                continue
            parts = data.decode(errors="replace").split()
            if len(parts) >= 3 and parts[0] == "PATPAT":
                return parts[1] if parts[1] != "0.0.0.0" else addr[0], int(parts[2])
    finally:
        s.close()
    return None


def find_satellite(timeout=4.0):
    found = listen_for_beacon(timeout)
    if found:
        return found
    # No beacon heard: maybe the Mac is on the satellite's own network and the firewall ate the broadcast
    try:
        socket.create_connection((OWN_NETWORK_IP, TCP_PORT), timeout=1.5).close()
        return OWN_NETWORK_IP, TCP_PORT
    except OSError:
        return None


# --- the two ways to reach it ------------------------------------------------------------------------

class TcpPort:
    def __init__(self, host, port):
        self.name = f"Wi-Fi {host}:{port}"
        self.sock = socket.create_connection((host, port), timeout=5)
        self.sock.settimeout(None)

    def fileno(self):
        return self.sock.fileno()

    def read(self):
        data = self.sock.recv(4096)
        if not data:
            raise ConnectionError("satellite closed the connection")
        return data

    def write(self, data):
        self.sock.sendall(data)

    def close(self):
        self.sock.close()


class UsbPort:
    """The Pico's USB serial port, as a plain file in raw mode (the baud rate doesn't matter over USB)."""

    def __init__(self, path=None):
        path = path or next(iter(sorted(glob.glob("/dev/cu.usbmodem*"))), None)
        if not path:
            raise ConnectionError("no /dev/cu.usbmodem* found: is the Pico plugged in?")
        self.name = f"USB {path}"
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        tty.setraw(self.fd)
        attrs = termios.tcgetattr(self.fd)
        attrs[2] |= termios.CLOCAL | termios.CREAD
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)

    def fileno(self):
        return self.fd

    def read(self):
        try:
            data = os.read(self.fd, 4096)
        except BlockingIOError:
            return b""
        if not data:
            raise ConnectionError("USB port closed")
        return data

    def write(self, data):
        os.write(self.fd, data)

    def close(self):
        os.close(self.fd)


# --- the link: reads lines, keeps state, writes logs ---------------------------------------------------

class Link:
    def __init__(self, args):
        self.args = args
        self.port = None
        self.state = {"connected": False, "via": "", "tele": None, "tests": [], "test_summary": None}
        self.listeners = []
        self.lock = threading.Lock()
        LOGS.mkdir(exist_ok=True)
        s = stamp()
        self.log = open(LOGS / f"session-{s}.log", "a", buffering=1)
        self.csv = open(LOGS / f"telemetry-{s}.csv", "a", buffering=1)
        self.csv.write(",".join(TELE_COLUMNS) + "\n")
        self.test_lines = []
        threading.Thread(target=self.run, daemon=True).start()

    # listeners: one queue per open page
    def subscribe(self):
        q = queue.Queue(maxsize=2000)
        with self.lock:
            self.listeners.append(q)
        return q

    def unsubscribe(self, q):
        with self.lock:
            if q in self.listeners:
                self.listeners.remove(q)

    def emit(self, kind, data):
        msg = {"kind": kind, "data": data}
        with self.lock:
            for q in self.listeners:
                try:
                    q.put_nowait(msg)
                except queue.Full:
                    pass
        if self.args.cli and kind in ("line", "info"):
            print(data if kind == "line" else f"[station] {data}", flush=True)

    def info(self, text):
        self.log.write(f"{datetime.now().isoformat(timespec='seconds')} # {text}\n")
        self.emit("info", text)

    def send(self, cmd):
        cmd = cmd.strip()
        if not cmd:
            return False
        self.log.write(f"{datetime.now().isoformat(timespec='seconds')} > {cmd}\n")
        if not self.port:
            self.info("not connected, command not sent: " + cmd)
            return False
        try:
            self.port.write((cmd + "\n").encode())
            self.emit("sent", cmd)
            return True
        except OSError as e:
            self.info(f"send failed: {e}")
            return False

    def connect(self):
        a = self.args
        if a.usb is not None:
            return UsbPort(a.usb or None)
        host, port = a.host, a.sat_port
        if not host:
            self.info("looking for the satellite (UDP beacon on port 4243)...")
            found = find_satellite()
            if not found:
                raise ConnectionError("not found. Join the \"PatPat-Sat\" Wi-Fi (password patpatsat), or the same "
                                      "network as the satellite, or use --host / --usb")
            host, port = found
        return TcpPort(host, port)

    def run(self):
        while True:
            try:
                self.port = self.connect()
            except (OSError, ConnectionError) as e:
                self.info(f"connect: {e}; trying again in 3 s")
                time.sleep(3)
                continue
            self.state.update(connected=True, via=self.port.name)
            self.emit("status", {"connected": True, "via": self.port.name})
            self.info(f"connected over {self.port.name}")
            self.send(f"tele on {self.args.hz}")
            self.send("status")
            buf = b""
            try:
                while True:
                    r, _, _ = select.select([self.port], [], [], 1.0)
                    if not r:
                        continue
                    buf += self.port.read()
                    while b"\n" in buf:
                        raw, buf = buf.split(b"\n", 1)
                        self.handle(raw.decode(errors="replace").rstrip("\r"))
            except (OSError, ConnectionError) as e:
                self.info(f"link lost: {e}")
            try:
                self.port.close()
            except OSError:
                pass
            self.port = None
            self.state.update(connected=False, via="")
            self.emit("status", {"connected": False, "via": ""})
            time.sleep(2)

    def handle(self, line):
        if line.startswith("TEL "):
            try:
                t = json.loads(line[4:])
            except ValueError:
                return
            self.state["tele"] = t
            self.emit("tele", t)
            row = [t.get("t"), t.get("mode"), t.get("point"), t.get("motor"), t.get("fault"), t.get("sun"),
                   t.get("gyro"), t.get("wheel"), t.get("cmd"), t.get("volts"), *t.get("lux", [None] * 3),
                   *t.get("wing_uw", [None] * 2), *t.get("wing_mv", [None] * 2), *t.get("wing_deg", [None] * 2),
                   t.get("vbat"), t.get("body"), t.get("loop_us"), t.get("late")]
            self.csv.write(",".join("" if v is None else str(v) for v in row) + "\n")
            return
        self.log.write(f"{datetime.now().isoformat(timespec='seconds')} < {line}\n")
        if line.startswith("TEST "):
            self.handle_test(line)
        self.emit("line", line)

    def handle_test(self, line):
        parts = line.split(" ", 3)
        if len(parts) < 3:
            return
        if parts[1] == "BEGIN":
            self.test_lines = []
            self.state["tests"] = []
            self.emit("test_begin", parts[2])
        elif parts[1] == "END":
            summary = dict(kv.split("=", 1) for kv in line.split()[2:] if "=" in kv)
            self.state["test_summary"] = summary
            self.emit("test_end", summary)
            self.save_report(summary)
        elif parts[1] == "UNKNOWN":
            self.info(f"the satellite doesn't know the test {parts[2]}")
        else:
            r = {"name": parts[1], "verdict": parts[2], "detail": parts[3] if len(parts) > 3 else ""}
            self.state["tests"].append(r)
            self.test_lines.append(r)
            self.emit("test", r)

    def save_report(self, summary):
        path = LOGS / f"tests-{stamp()}.md"
        with open(path, "w") as f:
            f.write(f"# Pat Pat self-test, {datetime.now():%Y-%m-%d %H:%M}\n\nOver {self.state['via']}. "
                    f"Pass {summary.get('pass', '?')}, fail {summary.get('fail', '?')}, "
                    f"warn {summary.get('warn', '?')}, look {summary.get('look', '?')}.\n\n"
                    "| Check | Result | What it saw |\n| --- | --- | --- |\n")
            for r in self.test_lines:
                f.write(f"| {r['name']} | {r['verdict']} | {r['detail'].replace('|', '/')} |\n")
        self.info(f"test report saved: {path.relative_to(HERE.parent)}")


# --- the page -----------------------------------------------------------------------------------------

def make_handler(link):
    page = (HERE / "web" / "index.html").read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def send_body(self, body, ctype, code=200):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                self.send_body(page, "text/html; charset=utf-8")
            elif self.path == "/state":
                self.send_body(json.dumps(link.state).encode(), "application/json")
            elif self.path == "/events":
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                q = link.subscribe()
                try:
                    self.wfile.write(b"data: " + json.dumps({"kind": "state", "data": link.state}).encode() + b"\n\n")
                    self.wfile.flush()
                    while True:
                        try:
                            msg = q.get(timeout=15)
                            self.wfile.write(b"data: " + json.dumps(msg).encode() + b"\n\n")
                        except queue.Empty:
                            self.wfile.write(b": keep-alive\n\n")
                        self.wfile.flush()
                except (BrokenPipeError, ConnectionResetError):
                    pass
                finally:
                    link.unsubscribe(q)
            else:
                self.send_body(b"not here", "text/plain", 404)

        def do_POST(self):
            if self.path != "/cmd":
                self.send_body(b"not here", "text/plain", 404)
                return
            n = int(self.headers.get("Content-Length") or 0)
            try:
                cmd = json.loads(self.rfile.read(n) or b"{}").get("cmd", "")
            except ValueError:
                cmd = ""
            ok = link.send(str(cmd)[:120])
            self.send_body(json.dumps({"sent": ok}).encode(), "application/json")

    return Handler


def main():
    ap = argparse.ArgumentParser(description="Pat Pat ground station")
    ap.add_argument("--host", help="satellite address; default: find it by its beacon")
    ap.add_argument("--sat-port", type=int, default=TCP_PORT, help="satellite TCP port (default 4242)")
    ap.add_argument("--usb", nargs="?", const="", default=None, help="use the USB cable (optionally the tty path)")
    ap.add_argument("--port", type=int, default=8765, help="page port on this Mac (default 8765)")
    ap.add_argument("--hz", type=int, default=10, help="telemetry rate to ask for (default 10)")
    ap.add_argument("--cli", action="store_true", help="terminal console only, no page")
    ap.add_argument("--no-browser", action="store_true", help="don't open the page")
    args = ap.parse_args()

    link = Link(args)
    if args.cli:
        print("Pat Pat ground station console. Type satellite commands (`help`, `test all`, `status`); "
              "Ctrl-C quits.", flush=True)
        try:
            for line in sys.stdin:
                link.send(line)
        except KeyboardInterrupt:
            pass
        return

    server = ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(link))
    url = f"http://127.0.0.1:{args.port}/"
    print(f"Pat Pat ground station: {url}  (Ctrl-C quits; logs in {LOGS})", flush=True)
    if not args.no_browser:
        threading.Timer(0.5, webbrowser.open, (url,)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
