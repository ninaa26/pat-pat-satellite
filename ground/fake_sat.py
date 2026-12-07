#!/usr/bin/env python3
"""A pretend satellite, for trying the ground station without the hardware.

    python3 ground/fake_sat.py                 # serves on 127.0.0.1:4242 and sends the beacon
    python3 ground/station.py --host 127.0.0.1

It speaks the same lines as the firmware: TEL telemetry, TEST results, and short replies to the commands. The numbers
are made up (a slow sun sweep, a wheel that follows its command); nothing here checks real parts.

The screen (`screen on`, `mood`) is drawn by the firmware's own eyes.c, built for the Mac by satellite/test/run.sh as
satellite/build-test/libeyes.dylib, so the page shows exactly what the OLED would.
"""
import base64
import ctypes
from pathlib import Path
import argparse
import json
import math
import random
import socket
import threading
import time

MOODS = ["idle", "search", "turn", "happy", "worried", "startled", "tired", "fault"]  # same order as eyes.h
EYES_LIB = Path(__file__).resolve().parent.parent / "satellite" / "build-test" / "libeyes.dylib"


def load_eyes():
    try:
        lib = ctypes.CDLL(str(EYES_LIB))
    except OSError:
        print(f"no {EYES_LIB}: run satellite/test/run.sh to build it; the screen stays blank", flush=True)
        return None
    lib.eyes_draw.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_float, ctypes.c_uint32]
    lib.eyes_draw.restype = None
    return lib


TCP_PORT = 4242
BEACON_PORT = 4243

# (test group, check name, verdict, detail): the same names and wording the firmware's selftest.c prints
TESTS = [
    ("i2c", "i2c0.68", "PASS", "MPU-6050 answers at 0x68"),
    ("i2c", "i2c0.48", "PASS", "ADS1115 answers at 0x48"),
    ("i2c", "i2c0.23", "PASS", "rear BH1750 (J6) answers at 0x23"),
    ("i2c", "i2c0.3c", "PASS", "OLED (J5) answers at 0x3C"),
    ("i2c", "i2c0.compass", "PASS", "bottom compass (J18/J19) answers: QMC5883L at 0x0D"),
    ("imu", "imu.id", "PASS", "WHO_AM_I 0x68, a real MPU-6050"),
    ("imu", "imu.int", "PASS", "INT on GP15 follows the gyro's data-ready"),
    ("imu", "imu.gyro", "PASS", "held still: drift 0.04 deg/s, noise 0.031 deg/s"),
    ("adc", "adc", "PASS", "ADS1115 converting"),
    ("adc", "adc.battery", "PASS", "7.62 V (2 cells, 3.81 V each)"),
    ("adc", "adc.wing_right", "PASS", "A1 312.00 mV, 2071 uW, range 0.512 V; shine a light on it and run again: should rise"),
    ("adc", "adc.wing_left", "PASS", "A3 298.00 mV, 1889 uW, range 0.512 V; shine a light on it and run again: should rise"),
    ("light", "light.rear", "PASS", "212 lux"),
    ("light", "light.front_right", "PASS", "355 lux"),
    ("light", "light.front_left", "PASS", "340 lux"),
    ("enc", "enc.wheel", "PASS", "magnet good: agc 128 of 255, magnitude 1980"),
    ("enc", "enc.body", "PASS", "QMC5883L sees 3.62 gauss (steady to 0.02), angle 12.4 deg"),
    ("driver", "driver", "PASS", "SimpleFOC powered, nFT high: no fault"),
    ("driver", "driver.motor_core", "PASS", "motor loop worst 41 us of 200, 0 late"),
    ("wifi", "wifi", "PASS", "ground station connected over Wi-Fi"),
    ("wifi", "bluetooth", "PASS", "advertising as \"PatPat\", no ground station on it"),
    ("oled", "oled", "LOOK", "the screen should have gone all white, then a fine checkerboard"),
    ("led", "led", "LOOK", "status LED (D2, GP8) should have blinked 3 times"),
    ("buzzer", "buzzer", "LOOK", "3 short beeps (GP14). Silent but beeping between? Flip BUZZER_ON in config.h"),
]
MOVING = {
    "servos": [("servo.right", "LOOK", "right wing: flat, cells up 30 deg, down 30 deg, flat. Wrong way? flip WING_RIGHT_SIGN"),
               ("servo.left", "LOOK", "left wing: flat, cells up 30 deg, down 30 deg, flat. Wrong way? flip WING_LEFT_SIGN")],
    "wheel": [("wheel.align", "PASS", "7 pole pairs, direction 1"),
              ("wheel.spin", "PASS", "asked 300 rpm, got 296 rpm at 1.4 V; loop worst 44 us")],
}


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
        self.sun = 0.0
        self.mood_override = None
        self.screen_ms = 0
        self.frame = bytes(1024)
        self.body_cal = 0
        self.calbody_until = 0.0
        self.eyes = load_eyes()
        threading.Thread(target=self.draw_loop, daemon=True).start()

    def mood(self):
        if self.mood_override:
            return self.mood_override
        if abs(self.wheel) > 1500:
            return "startled"
        if self.mode == "idle":
            return "idle"
        if self.mode == "point" and self.point == "locked":
            return "happy"
        return "turn"

    def draw_loop(self):
        """12 frames a second, like the satellite, so the easing looks the same"""
        buf = ctypes.create_string_buffer(1024)
        while True:
            if self.eyes:
                self.eyes.eyes_draw(buf, MOODS.index(self.mood()), self.sun / 45.8, self.ms() & 0xFFFFFFFF)
                self.frame = buf.raw
            time.sleep(0.08)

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
        self.sun = sun
        self.wheel += (self.target - self.wheel) * 0.15
        r = lambda a: a + random.uniform(-a * 0.03, a * 0.03)
        return {"t": self.ms(), "mode": self.mode, "point": self.point,
                "motor": "running" if self.mode != "idle" else "off", "fault": "none",
                "sun": round(sun, 2), "gyro": round(random.gauss(0, 0.002), 4), "wheel": round(self.wheel),
                "cmd": round(self.target), "volts": 3.1 if self.mode != "idle" else 0,
                "lux": [round(r(300 + 200 * math.cos(math.radians(sun - 30)))), round(r(300 + 200 * math.cos(math.radians(sun + 30)))), round(r(80))],
                "wing_uw": [round(r(400), 1), round(r(380), 1)], "wing_mv": [312.0, 298.0],
                "wing_deg": self.wings[:], "wing_state": ["holding", "holding"], "vbat": 7.62, "body": round(sun % 360, 1),
                "body_cal": self.body_cal, "body_g": 3.62, "body_sat": 0, "calbody": int(time.time() < self.calbody_until),
                "low_battery": 0, "seen": {k: 1 for k in ("gyro", "rear", "left", "right", "adc", "oled", "body")},
                "loop_us": 410, "late": 0, "mood": self.mood()}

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
        elif c == "mood":
            self.mood_override = w[1] if len(w) > 1 and w[1] in MOODS else None
            out(f"eyes: {self.mood_override or 'mood follows what the satellite does'}")
        elif c == "screen":
            hz = int(w[2]) if len(w) > 2 else 4
            self.screen_ms = 1000 // max(1, min(12, hz)) if len(w) > 1 and w[1] == "on" else 0
        elif c == "calbody" and len(w) > 1 and w[1] == "zero":
            out("body angle is 0 here now" if self.body_cal else "refused: calibrate first (calbody)")
        elif c == "calbody":
            out("calbody: turn the body slowly by hand, one full turn and a bit, on the stand. It stops by itself "
                "(or `calbody done`, `calbody stop`)")
            self.calbody_until = time.time() + 4

            def done():
                time.sleep(4)
                for d in (90, 180, 270, 360):
                    out(f"calbody: {d} deg")
                self.body_cal = 1
                out("calbody: done, 212 readings over 402 deg, fit within 0.4 deg, chip axes XY. 0 deg is where it started")
                out("BODYCAL v1 0 1 152.40 -88.10 1.104000e-04 2.300000e-06 1.098000e-04 1 0.31416")
            threading.Thread(target=done, daemon=True).start()
        elif c == "bodycal" and len(w) == 10:
            self.body_cal = 1
            out("bodycal: loaded")
        elif c == "ping":
            out(f"pong {self.ms()}")
        elif c == "test":
            self.run_test(w[1] if len(w) > 1 else "", out)
        else:
            out(f"(fake satellite) ok: {line}")

    def run_test(self, which, out):
        if not which:
            out("tests: all (nothing moves), i2c, imu, adc, light, enc, driver, wifi, oled, led, buzzer; moving: servos, wheel")
            return
        out(f"TEST BEGIN {which}")
        counts = {"PASS": 0, "FAIL": 0, "WARN": 0, "LOOK": 0}
        picked = [t[1:] for t in TESTS if which in ("all", t[0])] + MOVING.get(which, [])
        for name, verdict, detail in picked:
            time.sleep(0.1)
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

    def screen_loop():
        while alive[0]:
            if sat.screen_ms:
                out("EYES " + base64.b64encode(sat.frame).decode())
                time.sleep(sat.screen_ms / 1000)
            else:
                time.sleep(0.1)

    out("Pat Pat (fake satellite): ground station connected. Type help.")
    threading.Thread(target=tele_loop, daemon=True).start()
    threading.Thread(target=screen_loop, daemon=True).start()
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
