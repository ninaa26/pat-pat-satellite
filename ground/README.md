# Ground station

Runs on the Mac. Talks to the satellite over Wi-Fi (or the USB cable), shows it live in a browser page, and runs the
self-tests on every part. Only the Python that ships with macOS is needed: no installs.

## Use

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
| `--usb` | Over the USB cable instead of Wi-Fi |
| `--cli` | No page: type satellite commands in the terminal |
| `--hz 20` | Telemetry rate (default 10) |
| `--no-browser` | Don't open the page |

If macOS asks whether Python may accept incoming connections, allow it: that is how the beacon gets in. Without it
the station still tries 192.168.4.1.

## The page

- **Commands:** point, stop, wheel rpm, wings track or limp, each wing's angle, beep, gyro calibration, clear fault.
- **Self-test:** *Check everything* runs every check that doesn't move anything. Each part has its own button too.
  *Wings (moves)* and *Wheel (spins)* ask first. Results show as PASS, FAIL, WARN (works, but check) or LOOK (watch
  or listen: the OLED, LED and buzzer).
- **Live:** sun error, wheel speed, body angle on the stand, gyro, the three light sensors, the wings' power and
  angles, battery. Charts of the last 60 s.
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

`fake_sat.py` pretends to be the satellite, with made-up numbers, to try the page:

```bash
python3 ground/fake_sat.py
```

```bash
python3 ground/station.py --host 127.0.0.1
```

## Protocol

Lines of text, both ways, the same as the USB serial port. TCP port 4242, one client at a time.

- `TEL {json}`: telemetry, after `tele on <hz>`. Keys: `t` (ms), `mode`, `point`, `motor`, `fault`, `sun` (°),
  `gyro` (rad/s), `wheel` and `cmd` (rpm), `volts`, `lux` [left, right, rear], `wing_uw`, `wing_mv`, `wing_deg`,
  `wing_state` [right, left], `vbat`, `body` (°), `low_battery`, `seen` {part: 0|1}, `loop_us`, `late`.
- `TEST BEGIN <which>`, then `TEST <name> <PASS|FAIL|WARN|LOOK> <detail>` per check, then
  `TEST END pass=N fail=N warn=N look=N`.
- Beacon: `PATPAT <ip> 4242 free|busy` on UDP port 4243, once a second.

AI-written, like the firmware: see the course notes in [`../satellite/README.md`](../satellite/README.md).
