# Ground station

Runs on the Mac. Talks to the satellite over Bluetooth, Wi-Fi or the USB cable, shows it live in a browser page,
and runs the self-tests on every part. Uses the Python that ships with macOS.

## Over Bluetooth (the Mac keeps its own Wi-Fi)

Once, install bleak, the Bluetooth library (`--only-binary` because the macOS Python can't build it from source):

```bash
/usr/bin/python3 -m pip install --user --only-binary=:all: bleak
```

Then, with the satellite on and within about 10 m:

```bash
python3 ground/station.py --ble
```

The first time, macOS asks whether Terminal may use Bluetooth: allow it. If you said no, turn it on in System
Settings → Privacy & Security → Bluetooth; without it macOS stops Python outright. The satellite shows up as
**PatPat**; nothing to pair. Telemetry defaults to 5 a second over Bluetooth (10 over Wi-Fi).

## Over Wi-Fi

1. Power the satellite. Its Pico makes a Wi-Fi network: **PatPat-Sat**, password `patpatsat`.
2. Join that network from the Mac (the Mac loses the internet while on it).
3. Run:

```bash
python3 ground/station.py
```

The page opens at http://127.0.0.1:8765. It finds the satellite by its beacon, or tries 192.168.4.1.

| Option | Does |
| --- | --- |
| `--host 192.168.1.50` | Connect to this address instead of searching (when the satellite joined your home Wi-Fi) |
| `--ble` | Over Bluetooth instead of Wi-Fi |
| `--usb` | Over the USB cable instead of Wi-Fi |
| `--cli` | No page: type satellite commands in the terminal |
| `--hz 20` | Telemetry rate (default 10, or 5 over Bluetooth) |
| `--no-browser` | Don't open the page |

If macOS asks whether Python may accept incoming connections, allow it: that is how the beacon gets in. Without it
the station still tries 192.168.4.1.

## The page

- **Commands:** point, stop, wheel rpm, wings track or limp, each wing's angle, beep, gyro calibration, body angle
  calibration (*Calibrate body angle*, then turn the body a full turn by hand) and zero, clear fault. The station
  saves the last body angle calibration in `ground/body_cal.txt` and sends it back each time it connects, since
  the satellite forgets it at power-off.
- **Self-test:** *Check everything* runs every check that doesn't move anything. Each part has its own button too.
  *Wings (moves)* and *Wheel (spins)* ask first. Results show as PASS, FAIL, WARN (works, but check) or LOOK (watch
  or listen: the OLED, LED and buzzer).
- **Live:** sun error, wheel speed, body angle on the stand, gyro, the three light sensors, the wings' power and
  angles, battery. Charts of the last 60 s.
- **Screen:** *Show the screen* draws exactly what the OLED shows, a few times a second, and the mood menu holds
  the eyes in one mood to look at it.
- **Sensors answering:** a dot per part, green while it talks.
- **Console:** every line the satellite prints, and a box for any command (`help` lists them).

## Logs

Each session writes to `ground/logs/` (git ignores it):

| File | What |
| --- | --- |
| `session-*.log` | Everything sent and received, with times |
| `telemetry-*.csv` | One row per telemetry line, for plots in the report |
| `tests-*.md` | One table per test run |

## Without the satellite

`fake_sat.py` pretends to be the satellite over Wi-Fi (not Bluetooth), with made-up numbers, to try the page. Its
screen is drawn by the firmware's own `eyes.c`: run `satellite/test/run.sh` once to build it for the Mac.

```bash
python3 ground/fake_sat.py
```

```bash
python3 ground/station.py --host 127.0.0.1
```

## Protocol

Lines of text, both ways, the same as the USB serial port. Over Wi-Fi: TCP port 4242, one client at a time. Over
Bluetooth LE: the Nordic UART service (6E400001-B5A3-F393-E0A9-E50E24DCCA9E); the station writes to RX (…0002) and the
satellite notifies on TX (…0003), advertising as "PatPat".

- `TEL {json}`: telemetry, after `tele on <hz>`. Keys: `t` (ms), `mode`, `point`, `motor`, `fault`, `sun` (°),
  `gyro` (rad/s), `wheel` and `cmd` (rpm), `volts`, `lux` [left, right, rear], `wing_uw`, `wing_mv`, `wing_deg`,
  `wing_state` [right, left], `vbat`, `body` (°), `body_cal` (0|1), `body_g` (gauss), `body_sat` (0|1),
  `calbody` (0|1, calibrating), `low_battery`, `seen` {part: 0|1}, `loop_us`, `late`, `mood`.
- `TEST BEGIN <which>`, then `TEST <name> <PASS|FAIL|WARN|LOOK> <detail>` per check, then
  `TEST END pass=N fail=N warn=N look=N`.
- `EYES <base64>`: the OLED's 1024-byte frame (8 pages of 128 columns, one bit per pixel, bit 0 at the top), after
  `screen on <hz>`.
- Beacon: `PATPAT <ip> 4242 free|busy` on UDP port 4243, once a second.

AI-written, like the firmware: see the course notes in [`../satellite/README.md`](../satellite/README.md).
