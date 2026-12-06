#!/usr/bin/env python3
"""A pretend satellite, for trying the ground station without the hardware.

    python3 ground/fake_sat.py                 # serves on 127.0.0.1:4242 and sends the beacon
    python3 ground/station.py --host 127.0.0.1

It speaks the same lines as the firmware: TEL telemetry, TEST results, and short replies to the commands. The numbers
are made up (a slow sun sweep, a wheel that follows its command); nothing here checks real parts.
"""
import argparse
import json
import math
import random
import socket
import threading
import time

TCP_PORT = 4242
BEACON_PORT = 4243

TESTS = [
    ("i2c", "PASS", "I2C0: MPU-6050 0x68, ADS1115 0x48, rear BH1750 0x23, OLED 0x3C, bottom AS5600 0x36"),
    ("imu", "PASS", "WHO_AM_I 0x68, drift 0.004 deg/s, noise 0.03 deg/s"),
    ("adc", "WARN", "battery 0.00 V (on USB?), right wing 312 mV, left wing 298 mV"),
    ("light", "PASS", "rear 212 lux, front left 340 lux, front right 355 lux"),
    ("enc", "PASS", "wheel magnet found, agc 128; body magnet found, agc 121"),
    ("driver", "PASS", "nFT high (no fault), worst loop 410 us, 0 late"),
    ("wifi", "PASS", "access point PatPat-Sat, 192.168.4.1, 1 client"),
    ("oled", "LOOK", "white for 1 s, then a checkerboard: did you see both?"),
    ("led", "LOOK", "3 blinks: did you see them?"),
    ("buzzer", "LOOK", "3 beeps: did you hear them?"),
]


class Sat:
    def __init__(self):
        self.t0 = time.time()
        self.mode = "idle"
        self.point = "search"
        self.target = 0.0
        self.wheel = 0.0
        self.tele_ms = 0
        self.wings = [0.0, 0.0]
        self.lock = threading.Lock()

    def ms(self):
        return int((time.time() - self.t0) * 1000)

    def tele(self):
        s = time.time() - self.t0
        if self.mode == "point":
            sun = 40 * math.exp(-((s - self.point_t) / 6)) * math.cos(s)
            self.point = "locked" if abs(sun) < 2 else "turn"
            self.target = -sun * 20
        else:
            sun = 90 * math.sin(s / 10)
        self.wheel += (self.target - self.wheel) * 0.15
        r = lambda a: a + random.uniform(-a * 0.03, a * 0.03)
        return {"t": self.ms(), "mode": self.mode, "point": self.point,
                "motor": "running" if self.mode != "idle" else "off", "fault": "none",
                "sun": round(sun, 2), "gyro": round(random.gauss(0, 0.002), 4), "wheel": round(self.wheel),
                "cmd": round(self.target), "volts": 3.1 if self.mode != "idle" else 0,
                "lux": [round(r(300 + 200 * math.cos(math.radians(sun - 30)))), round(r(300 + 200 * math.cos(math.radians(sun + 30)))), round(r(80))],
                "wing_uw": [round(r(400), 1), round(r(380), 1)], "wing_mv": [312.0, 298.0],
                "wing_deg": self.wings[:], "wing_state": ["holding", "holding"], "vbat": 7.62, "body": round(sun, 1),
                "low_battery": 0, "seen": {k: 1 for k in ("gyro", "rear", "left", "right", "adc", "oled", "body")},
                "loop_us": 410, "late": 0}

    def command(self, line, out):
        w = line.split()
        if not w:
            return
        c = w[0]
        if c == "tele":
            hz = int(w[2]) if len(w) > 2 else 10
            self.tele_ms = 1000 // max(1, min(50, hz)) if len(w) > 1 and w[1] == "on" else 0
        elif c == "status":
            out(f"mode {self.mode}, motor {'running' if self.mode != 'idle' else 'off'}, battery 7.62 V (fake)")
            out("wifi: access point PatPat-Sat, 192.168.4.1, ground station connected (fake)")
        elif c == "stop":
            self.mode, self.target = "idle", 0
            out("motor off, wheel coasting")
        elif c == "point":
            self.mode, self.point_t = "point", time.time() - self.t0
            out("pointing at the sun")
        elif c == "wheel" and len(w) > 1:
            self.mode, self.target = "wheel", max(-2000.0, min(2000.0, float(w[1])))
        elif c == "wing" and len(w) > 2:
            side = 1 if w[1].startswith("l") else 0
            self.wings[side] = max(-85.0, min(85.0, float(w[2])))
            out(f"{'left' if side else 'right'} wing held at {self.wings[side]:.0f} deg")
        elif c == "ping":
            out(f"pong {self.ms()}")
        elif c == "test":
            self.run_test(w[1] if len(w) > 1 else "", out)
        else:
            out(f"(fake satellite) ok: {line}")

    def run_test(self, which, out):
        if not which:
            out("tests: " + " ".join(n for n, _, _ in TESTS) + " servos wheel (all = everything that doesn't move)")
            return
        out(f"TEST BEGIN {which}")
        counts = {"PASS": 0, "FAIL": 0, "WARN": 0, "LOOK": 0}
        picked = [t for t in TESTS if which in ("all", t[0])]
        if which == "servos":
            picked = [("servos", "LOOK", "each wing 0, +30, -30, 0 deg: did both move?")]
        if which == "wheel":
            picked = [("wheel", "PASS", "aligned, 300 rpm asked, 296 rpm held (1 %)")]
        for name, verdict, detail in picked:
            time.sleep(0.3)
            out(f"TEST {name} {verdict} {detail}")
            counts[verdict] += 1
        if not picked:
            out(f"TEST UNKNOWN {which}")
        out("TEST END pass={PASS} fail={FAIL} warn={WARN} look={LOOK}".format(**counts))


def serve_client(conn, sat):
    lock = threading.Lock()
    alive = [True]

    def out(text):
        with lock:
            try:
                conn.sendall((text + "\r\n").encode())
            except OSError:
                alive[0] = False

    def tele_loop():
        while alive[0]:
            if sat.tele_ms:
                out("TEL " + json.dumps(sat.tele(), separators=(",", ":")))
                time.sleep(sat.tele_ms / 1000)
            else:
                time.sleep(0.1)

    out("Pat Pat (fake satellite): ground station connected. Type help.")
    threading.Thread(target=tele_loop, daemon=True).start()
    buf = b""
    try:
        while alive[0]:
            data = conn.recv(1024)
            if not data:
                break
            buf += data
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode(errors="replace").strip()
                threading.Thread(target=sat.command, args=(line, out), daemon=True).start()
    except OSError:
        pass
    alive[0] = False
    conn.close()


def beacon(ip, port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    while True:
        msg = f"PATPAT {ip} {port} free".encode()
        for dest in ("255.255.255.255", "127.0.0.1"):
            try:
                s.sendto(msg, (dest, BEACON_PORT))
            except OSError:
                pass
        time.sleep(1)


def main():
    ap = argparse.ArgumentParser(description="pretend Pat Pat satellite")
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=TCP_PORT)
    args = ap.parse_args()
    sat = Sat()
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((args.bind, args.port))
    srv.listen(1)
    threading.Thread(target=beacon, args=(args.bind, args.port), daemon=True).start()
    print(f"fake satellite on {args.bind}:{args.port}, beacon on UDP {BEACON_PORT}. Ctrl-C quits.", flush=True)
    try:
        while True:
            conn, addr = srv.accept()
            print(f"ground station connected from {addr[0]}", flush=True)
            threading.Thread(target=serve_client, args=(conn, sat), daemon=True).start()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
