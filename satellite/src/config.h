// Pins, addresses and tuning numbers for the sun-pointing satellite. AI-written, see README.md.
//
// Numbers marked ASSUMED come from the Studio simulator or a datasheet, not from the real satellite.
// Measure them on the bench and change them here (or live with the `set` serial command).
#pragma once

// --- Pico 2 W pins, matching the Studio wiring ---------------------------------------------------
// I2C0 (core 0): MPU-6050, both INA219s, ADS1115, rear BH1750, OLED
#define PIN_SDA0 0
#define PIN_SCL0 1
// I2C1 (core 1): AS5600, the two front BH1750s
#define PIN_SDA1 10
#define PIN_SCL1 11
// SimpleFOC Mini
#define PIN_IN1 2
#define PIN_IN2 3
#define PIN_IN3 4
#define PIN_EN 5
#define PIN_NFT 6 // low means the driver found a fault
#define PIN_MPU_INT 15 // wired, not used yet: the gyro is polled

// --- I2C addresses ---------------------------------------------------------------------------------
#define ADDR_MPU 0x68
#define ADDR_INA_RIGHT 0x40
#define ADDR_INA_LEFT 0x41 // A0 bridged
#define ADDR_ADS 0x48
#define ADDR_BH_REAR 0x23
#define ADDR_OLED 0x3C
#define ADDR_AS5600 0x36
#define ADDR_BH_FRONT_RIGHT 0x23 // on I2C1
#define ADDR_BH_FRONT_LEFT 0x5C  // on I2C1

// --- Signs. Check each one on the bench (README "Bring-up"), then flip what is wrong --------------
#define SUN_SIGN 1.0f   // +1 if a torch on the sensor called left reads a positive sun error
#define GYRO_SIGN 1.0f  // +1 if turning the satellite anticlockwise from above reads positive
#define WHEEL_SIGN 1.0f // +1 if `wheel 300` spins the wheel anticlockwise from above

// --- Motor -----------------------------------------------------------------------------------------
#define POLE_PAIRS 7       // ASSUMED: 2204 with 14 poles. The startup alignment checks it
#define MOTOR_KV 260.0f    // listing value
#define MOTOR_OHMS 5.0f    // ASSUMED: measure phase to phase with a multimeter, then divide by 2
#define MOTOR_MAX_AMPS 2.0f
#define ALIGN_VOLTS 2.0f   // ASSUMED: enough to pull the rotor round; raise it if alignment fails
#define WHEEL_KP 0.3f      // V per rad/s. The simulator uses 0.05, too slow to steer the body
#define WHEEL_KI 2.0f      // V per rad
#define WHEEL_LIMIT_RPM 2000.0f   // pointing never asks for more than this
#define WHEEL_TRIP_RPM 2600.0f    // over this the motor is shut off
#define PWM_HZ 25000
#define FOC_PERIOD_US 200         // inner loop, 5 kHz
#define WHEEL_DIVIDER 5           // speed loop runs every 5th inner loop, 1 kHz
#define SENSOR_LATENCY_S 0.0003f  // ASSUMED: AS5600 filter plus the I2C read

// --- Battery ---------------------------------------------------------------------------------------
#define VBAT_NOMINAL 11.1f
#define VBAT_DIVIDER (122.0f / 22.0f) // 100k over 22k
#define VBAT_CUTOFF 9.9f   // 3.3 V per cell
#define VBAT_PRESENT 5.0f  // under this there is no battery, only USB
#define INA_SHUNT_OHMS 0.1f

// --- Satellite. ASSUMED: from the CAD and the simulator -------------------------------------------
#define BODY_INERTIA 1.24e-3f
#define WHEEL_INERTIA 1.71e-4f

// --- Sun pointing. Tuned against the simulated plant, not hardware --------------------------------
#define POINT_HZ 100
#define KP_ANGLE 1.5f          // turn rate wanted per radian of error, 1/s
#define KP_RATE 5.0f           // body acceleration wanted per rad/s of rate error, 1/s
#define KI_RATE 2.0f           // 1/s^2
#define MAX_RATE 0.6f          // rad/s
#define SEARCH_RATE 0.4f       // rad/s
#define LOCK_ENTER_DEG 1.5f    // close enough: stop correcting
#define LOCK_LEAVE_DEG 3.0f    // drifted away: correct again
#define BLEED_RATE 20.0f       // rad/s^2, top speed for slowing the wheel against bearing friction
#define DARK_LUX 80.0f         // ASSUMED: below this on every sensor there is no sun
#define AUTO_POINT 0           // 1 starts pointing by itself at power-on, with no laptop attached
