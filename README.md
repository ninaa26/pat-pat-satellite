# Pat Pat Satellite

Firmware for the ECE 4760 final project: a reaction-wheel satellite that turns toward a lamp "sun", with solar wings on
micro servos. There are two Pico Ws:

| Folder | Board | Job |
| --- | --- | --- |
| [`satellite/`](satellite/) | Pico 2 W, inside the satellite | Reaction wheel (SimpleFOC Mini + 2204 gimbal motor + AS5600), MPU-6050 gyro, three BH1750 sun sensors, ADS1115, OLED eyes |
| `test-stand/` | Pico W, on the test stand | Not written yet |

The CAD, the Studio model and the schematic live in `~/Developer/Active/ece-satellite`, whose `firmware` folder is a
link to `satellite/` here.

## Build

Needs the Pico SDK at `~/Developer/pico-sdk` and the toolchain from the VS Code Pico extension (`~/.pico-sdk`).

```bash
cd satellite
./build.sh          # Pico 2 W -> build/satellite.uf2
./build.sh pico     # original Pico, same pins -> build-pico/satellite.uf2
test/run.sh         # logic tests on the laptop
```

Hold BOOTSEL, plug the Pico in, and drag the `.uf2` onto the drive that appears. Bring-up order and serial commands
are in [`satellite/README.md`](satellite/README.md).

## Known gaps (2026-12-05)

The wiring has moved on from the firmware:

- The INA219s are gone. The solar wings are now read by the ADS1115 on A1 (right wing) and A3 (left wing), through
  47 ohm loads and 10k guards; the firmware still reads the INA219s and only ADS channel A0 (battery).
- The two MG90S wing servos are not driven yet (planned on GP12 and GP13).

None of this has run on real hardware yet.
