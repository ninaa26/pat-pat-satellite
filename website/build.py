#!/usr/bin/env python3
"""Builds the Pat Pat report website into website/_site/ (or the folder given).

    python3 website/build.py                  # -> website/_site/
    python3 website/build.py ~/somewhere/vha3_brl4

page.html is the page; assets/ holds the styles, scripts and pictures, copied as they are. The firmware listings in
Appendix B are read from this repo (satellite/, ground/) at build time, so the page always shows the code next to it.
The course's rules (one folder, names of letters/digits/underscores only, relative links) are checked at the end.
"""
import html
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent
OUT = Path(sys.argv[1]).expanduser().resolve() if len(sys.argv) > 1 else HERE / "_site"

# (file, one-line description) in the order the code viewer lists them
FILES = [
    ("satellite/src/config.h", "every pin, address, gain and limit"),
    ("satellite/src/main.c", "core 0: 100 Hz loop, commands, moods"),
    ("satellite/src/pointing.c", "sun estimate and steering law"),
    ("satellite/src/motor.c", "core 1: 5 kHz FOC, 1 kHz wheel speed"),
    ("satellite/src/foc_math.c", "Clarke/Park maths, voltage limit"),
    ("satellite/src/wings.c", "solar wing hill-climb"),
    ("satellite/src/servos.c", "50 Hz servo PWM"),
    ("satellite/src/sensors.c", "I2C drivers: MPU, BH1750, ADS, AS5600, OLED"),
    ("satellite/src/eyes.c", "the OLED face"),
    ("satellite/src/selftest.c", "test all: one line per part"),
    ("satellite/src/link.c", "Wi-Fi access point, TCP, beacon"),
    ("satellite/src/ble.c", "Bluetooth LE UART"),
    ("satellite/test/test_logic.c", "laptop tests on a model satellite"),
    ("ground/station.py", "ground station: links, logs, dashboard server"),
    ("ground/fake_sat.py", "pretend satellite for trying the station"),
]


def main():
    page = (HERE / "page.html").read_text()
    buttons, blobs, total = [], [], 0
    for rel, what in FILES:
        p = REPO / rel
        if not p.exists():
            print("missing, skipped:", rel)
            continue
        src = p.read_text()
        sid = "src_" + re.sub(r"[^a-z0-9]", "_", p.name.lower())
        n = src.count("\n") + 1
        total += src.count("\n")
        buttons.append(
            f'<li><button type="button" data-src="{sid}" data-name="{html.escape(rel)}" aria-pressed="false">'
            f"{html.escape(p.name)}<small>{html.escape(what)} · {n} lines</small></button></li>"
        )
        # <script type="text/plain"> keeps the text as is; only "</script" could end it early
        assert "</script" not in src.lower(), rel
        blobs.append(f'<script type="text/plain" id="{sid}">\n{src}</script>')
    page = page.replace("{{CODE_BUTTONS}}", "\n".join(buttons))
    page = page.replace("{{CODE_BLOBS}}", "\n".join(blobs))
    page = page.replace("{{CODE_LINES}}", f"{total:,}")

    if OUT.exists():
        shutil.rmtree(OUT)
    shutil.copytree(HERE / "assets", OUT)
    (OUT / "index.html").write_text(page)

    # Course rules: one directory, names of letters/digits/underscores, links relative and present
    bad = [f.name for f in OUT.iterdir() if not re.fullmatch(r"[A-Za-z0-9_]+\.[a-z0-9]+", f.name)]
    subdirs = [f.name for f in OUT.iterdir() if f.is_dir()]
    refs = set(re.findall(r'(?<![-\w])(?:src|href)="([^"#:]+)"', page))
    missing = sorted(r for r in refs if not (OUT / r).exists())
    print(f"{OUT}/index.html written, {len(buttons)} source files embedded ({total} lines)")
    print("bad names:", bad or "none", "| subfolders:", subdirs or "none", "| missing links:", missing or "none")
    if bad or subdirs or missing:
        sys.exit(1)


if __name__ == "__main__":
    main()
