# Pat Pat Satellite

Firmware for the ECE 4760 final project: a reaction-wheel satellite that turns toward a lamp "sun", with solar wings on
micro servos. There are two Pico Ws:

| Folder | Board | Job |
| --- | --- | --- |
| [`satellite/`](satellite/) | Pico 2 W, inside the satellite | Reaction wheel (SimpleFOC Mini + 2204 gimbal motor + AS5600), MPU-6050 gyro, three BH1750 sun sensors, solar wings on two MG90S servos read by an ADS1115, OLED eyes |
| [`ground/`](ground/) | The Mac | Ground station: talks to the satellite over Bluetooth or Wi-Fi, live charts, runs the self-tests, saves logs |
| `test-stand/` | Pico W, on the test stand | Not written yet |
| [`website/`](website/) | — | The final-report web page, live at https://ninaa26.github.io/pat-pat-satellite/ |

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

## Ground station

Over Bluetooth, so the Mac stays on its own Wi-Fi (install bleak once, see the ground README):

```bash
python3 ground/station.py --ble
```

Or join the satellite's Wi-Fi (**PatPat-Sat**, password `patpatsat`) and run it without `--ble`.

A page opens with live telemetry, the commands, and a **Check everything** button that tests each part. See
[`ground/README.md`](ground/README.md).

## Not tested yet

None of this has run on real hardware. The logic tests (`test/run.sh`) cover the motor maths, sun pointing on a
model of the satellite, and the wing tracking on a model wing. Servo centre, scale and direction, the wings' dark
level and noise all need checking on the bench: see the bring-up order in [`satellite/README.md`](satellite/README.md).
