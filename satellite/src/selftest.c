// Checks every part of the satellite. AI-written, see README.md.
//
// Runs on core 0 from a command, so the main loop waits meanwhile. wait_ms() keeps the Wi-Fi link going and
// keeps telling core 1 that core 0 is alive. Core 1 owns I2C1, so the wheel encoder and the front light
// sensors are judged from what core 1 reports, never by touching that bus from here.
#include "selftest.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "eyes.h"
#include "foc_math.h"
#include "hardware/gpio.h"
#include "link.h"
#include "motor.h"
#include "pico/stdlib.h"
#include "sensors.h"
#include "servos.h"

#define RPM_TO_RAD (TWO_PI_F / 60.0f)
#define RAD_TO_DEG (360.0f / TWO_PI_F)

static int n_pass, n_fail, n_warn, n_look;

static void result(const char *name, const char *verdict, const char *fmt, ...) {
    char detail[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof detail, fmt, ap);
    va_end(ap);
    printf("TEST %s %s %s\n", name, verdict, detail);
    if (!strcmp(verdict, "PASS")) n_pass++;
    else if (!strcmp(verdict, "FAIL")) n_fail++;
    else if (!strcmp(verdict, "WARN")) n_warn++;
    else n_look++;
}

static void wait_ms(uint32_t ms) {
    absolute_time_t until = make_timeout_time_ms(ms);
    while (!time_reached(until)) {
        sleep_ms(5);
        motor.core0_alive++;
        link_poll();
    }
}

// --- I2C0, owned by this core ------------------------------------------------------------------------

static void test_i2c(void) {
    static const struct {
        uint8_t addr;
        const char *name;
    } want[] = {{ADDR_MPU, "MPU-6050"}, {ADDR_ADS, "ADS1115"}, {ADDR_BH_REAR, "rear BH1750 (J6)"},
                {ADDR_OLED, "OLED (J5)"}, {ADDR_AS5600_BODY, "bottom AS5600 (J18/J19)"}};
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
        char name[24];
        snprintf(name, sizeof name, "i2c0.%02x", want[i].addr);
        if (sensors_probe(want[i].addr)) result(name, "PASS", "%s answers at 0x%02X", want[i].name, want[i].addr);
        else result(name, "FAIL", "%s not answering at 0x%02X: check its 4 wires and 3V3", want[i].name, want[i].addr);
    }
    // Anything else on the bus is a surprise: a second board at the wrong address, or a short
    for (int a = 0x08; a < 0x78; a++) {
        bool known = false;
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) known |= want[i].addr == a;
        if (!known && sensors_probe((uint8_t)a)) result("i2c0.extra", "WARN", "something unexpected answers at 0x%02X", a);
    }
}

static void test_imu(void) {
    uint8_t who = 0;
    if (!sensors_read_regs(ADDR_MPU, 0x75, &who, 1)) {
        result("imu.id", "FAIL", "MPU-6050 not answering");
        return;
    }
    if (who == 0x68) result("imu.id", "PASS", "WHO_AM_I 0x68, a real MPU-6050");
    else result("imu.id", "WARN", "WHO_AM_I 0x%02X: a clone chip; the gyro registers are usually the same", who);

    float sum = 0, sum2 = 0;
    int ok = 0;
    for (int i = 0; i < 100; i++) {
        sensors_read_gyro();
        if (sensors.gyro_ok) {
            float d = sensors.gyro * RAD_TO_DEG;
            sum += d, sum2 += d * d, ok++;
        }
        wait_ms(10);
    }
    if (ok < 90) {
        result("imu.gyro", "FAIL", "only %d of 100 readings came back", ok);
        return;
    }
    float mean = sum / ok, sd = sqrtf(fmaxf(sum2 / ok - mean * mean, 0.0f));
    const char *v = sd < 0.3f && fabsf(mean) < 1.0f ? "PASS" : "WARN";
    result("imu.gyro", v, "held still: drift %.2f deg/s, noise %.3f deg/s%s", mean, sd,
           fabsf(mean) >= 1.0f ? " (moving, or run calgyro)" : sd >= 0.3f ? " (noisy: is something vibrating?)" : "");
}

static void test_adc(const selftest_ctx_t *ctx) {
    (void)ctx;
    sensors_read_adc_all();
    if (!sensors.adc_ok) {
        result("adc", "FAIL", "ADS1115 not answering");
        return;
    }
    result("adc", "PASS", "ADS1115 converting");
    float v = sensors.battery_ok ? sensors.vbat : 0.0f;
    if (v < VBAT_PRESENT) result("adc.battery", "WARN", "%.2f V: no battery, running on USB (or J1 pin 3 open)", v);
    else if (v < VBAT_CUTOFF) result("adc.battery", "FAIL", "%.2f V: under the %.1f V cutoff, charge it", v, VBAT_CUTOFF);
    else result("adc.battery", "PASS", "%.2f V (%d cells, %.2f V each)", v, BATTERY_CELLS, v / BATTERY_CELLS);
    result("adc.wing_right", sensors.wing_right_clipped ? "WARN" : "PASS", "A1 %.2f mV, %.0f uW, range %.3f V%s",
           sensors.wing_right_mv, sensors.wing_right_uw, sensors.wing_right_range,
           sensors.wing_right_clipped ? ", clipped" : "; shine a light on it and run again: should rise");
    result("adc.wing_left", sensors.wing_left_clipped ? "WARN" : "PASS", "A3 %.2f mV, %.0f uW, range %.3f V%s",
           sensors.wing_left_mv, sensors.wing_left_uw, sensors.wing_left_range,
           sensors.wing_left_clipped ? ", clipped" : "; shine a light on it and run again: should rise");
}

static void test_light(void) {
    sensors_read_rear();
    if (sensors.rear_ok) result("light.rear", "PASS", "%.0f lux", sensors.lux_rear);
    else result("light.rear", "FAIL", "rear BH1750 (J6) not answering");
    // the front pair are on core 1's bus: use what it last read
    if (motor.right_ok) result("light.front_right", "PASS", "%.0f lux", motor.lux_right);
    else result("light.front_right", "FAIL", "front right BH1750 (J8, 0x23 on I2C1) not answering");
    if (motor.left_ok) result("light.front_left", "PASS", "%.0f lux", motor.lux_left);
    else result("light.front_left", "FAIL", "front left BH1750 (J15, 0x5C on I2C1: ADDR to 3V3?) not answering");
}

static void judge_magnet(const char *name, uint8_t st, uint8_t agc, uint16_t mag, float angle_deg) {
    char at[32] = "";
    if (!isnan(angle_deg)) snprintf(at, sizeof at, ", angle %.1f deg", angle_deg);
    if (!(st & 0x20)) result(name, "FAIL", "no magnet seen (status 0x%02X): check the magnet and the gap", st);
    else if (st & 0x10) result(name, "WARN", "magnet too weak or too far (agc %u of 255, magnitude %u)%s", agc, mag, at);
    else if (st & 0x08) result(name, "WARN", "magnet too strong or too close (agc %u, magnitude %u)%s", agc, mag, at);
    else result(name, "PASS", "magnet good: agc %u of 255, magnitude %u%s", agc, mag, at);
}

static void test_encoders(void) {
    // wheel AS5600, read by core 1 at start-up and after each `clear`
    if (motor.fault == FAULT_NO_ENCODER && motor.enc_status == 0)
        result("enc.wheel", "FAIL", "wheel AS5600 (J7/J16, I2C1) not answering");
    else
        judge_magnet("enc.wheel", motor.enc_status, motor.enc_agc, motor.enc_magnitude, NAN);
    // bottom AS5600 on this core's bus
    uint8_t st, agc;
    uint16_t mag;
    if (!sensors_body_health(&st, &agc, &mag)) {
        result("enc.body", "FAIL", "bottom AS5600 (J18/J19, I2C0) not answering");
        return;
    }
    sensors_read_body();
    judge_magnet("enc.body", st, agc, mag, sensors.body_angle * RAD_TO_DEG);
}

static void test_oled(void) {
    if (!sensors.oled_ok) {
        result("oled", "FAIL", "OLED (J5) did not answer at start-up");
        return;
    }
    static uint8_t frame[EYES_FRAME_BYTES];
    memset(frame, 0xFF, sizeof frame);
    for (int p = 0; p < 8; p++) oled_send_page(frame, p);
    wait_ms(700);
    for (int i = 0; i < EYES_FRAME_BYTES; i++) frame[i] = (i / 8) % 2 ? 0x0F : 0xF0;
    for (int p = 0; p < 8; p++) oled_send_page(frame, p);
    wait_ms(700);
    result("oled", "LOOK", "the screen should have gone all white, then a fine checkerboard");
}

static void test_led(void) {
    for (int i = 0; i < 3; i++) {
        gpio_put(PIN_LED, 1);
        wait_ms(250);
        gpio_put(PIN_LED, 0);
        wait_ms(250);
    }
    result("led", "LOOK", "status LED (D2, GP8) should have blinked 3 times");
}

static void test_buzzer(void) {
    for (int i = 0; i < 3; i++) {
        gpio_put(PIN_BUZZER, BUZZER_ON);
        wait_ms(120);
        gpio_put(PIN_BUZZER, !BUZZER_ON);
        wait_ms(200);
    }
    result("buzzer", "LOOK", "3 short beeps (GP14). Silent but beeping between? Flip BUZZER_ON in config.h");
}

static void test_driver(const selftest_ctx_t *ctx) {
    bool nft = gpio_get(PIN_NFT);
    if (ctx->vbat < VBAT_PRESENT)
        result("driver", "WARN", "no battery, so the SimpleFOC is unpowered; nFT reads %s", nft ? "high" : "low");
    else if (nft) result("driver", "PASS", "SimpleFOC powered, nFT high: no fault");
    else result("driver", "FAIL", "SimpleFOC pulls nFT low: it reports a fault (over-current, heat, low supply)");
    result("driver.motor_core", motor.overruns < 10 ? "PASS" : "WARN", "motor loop worst %lu us of %d, %lu late",
           (unsigned long)motor.worst_tick_us, FOC_PERIOD_US, (unsigned long)motor.overruns);
}

static void test_wifi(void) {
    if (link_client()) result("wifi", "PASS", "ground station connected over Wi-Fi");
    else if (link_up()) result("wifi", "PASS", "Wi-Fi up, no ground station on it (this run is over USB)");
    else result("wifi", "WARN", "Wi-Fi not up");
}

// --- the two that move ---------------------------------------------------------------------------

static void test_servos(const selftest_ctx_t *ctx) {
    if (!ctx->idle || !ctx->wings_limp) {
        result("servos", "FAIL", "refused: `stop` and `wings off` first");
        return;
    }
    if (ctx->vbat < VBAT_PRESENT) {
        result("servos", "FAIL", "refused: no battery, and the servos' 5 V comes from the converter");
        return;
    }
    static const float steps[] = {0, 30, -30, 0};
    static const char *names[] = {"servo.right", "servo.left"};
    for (int s = 0; s < 2; s++) {
        for (size_t i = 0; i < sizeof steps / sizeof steps[0]; i++) {
            servo_set((servo_id_t)s, steps[i]);
            wait_ms(700);
        }
        servo_off((servo_id_t)s);
        result(names[s], "LOOK", "%s wing: flat, cells up 30 deg, down 30 deg, flat. Wrong way? flip WING_%s_SIGN",
               s ? "left" : "right", s ? "LEFT" : "RIGHT");
    }
}

static void test_wheel(const selftest_ctx_t *ctx) {
    if (!ctx->idle) {
        result("wheel", "FAIL", "refused: `stop` first");
        return;
    }
    if (ctx->vbat < VBAT_PRESENT) {
        result("wheel", "FAIL", "refused: no battery");
        return;
    }
    if (motor.state == MOTOR_FAULT) {
        motor.clear_fault = true;
        wait_ms(50);
    }
    motor.target = 0.0f;
    motor.want_run = true;
    absolute_time_t until = make_timeout_time_ms(8000);
    while (motor.state != MOTOR_RUN && motor.state != MOTOR_FAULT && !time_reached(until)) wait_ms(20);
    if (motor.state != MOTOR_RUN) {
        motor.want_run = false;
        result("wheel.align", "FAIL", "%s", motor.state == MOTOR_FAULT ? motor_fault_name(motor.fault) : "alignment took over 8 s");
        return;
    }
    result("wheel.align", motor.pole_pairs_seen == POLE_PAIRS ? "PASS" : "FAIL", "%d pole pairs, direction %d",
           motor.pole_pairs_seen, motor.direction);

    const float want = 300.0f * RPM_TO_RAD * WHEEL_SIGN;
    motor.target = want;
    wait_ms(1500);
    float sum = 0;
    int n = 0;
    for (int i = 0; i < 50 && motor.state == MOTOR_RUN; i++, n++) {
        sum += motor.speed;
        wait_ms(20);
    }
    float got = n ? sum / n : 0.0f;
    motor.target = 0.0f;
    wait_ms(800);
    motor.want_run = false;
    if (motor.state == MOTOR_FAULT) {
        result("wheel.spin", "FAIL", "%s", motor_fault_name(motor.fault));
        return;
    }
    float err = fabsf(got - want) / fabsf(want);
    result("wheel.spin", err < 0.25f ? "PASS" : "FAIL", "asked 300 rpm, got %.0f rpm at %.1f V; loop worst %lu us",
           got / RPM_TO_RAD * WHEEL_SIGN, motor.volts, (unsigned long)motor.worst_tick_us);
}

// --- dispatch --------------------------------------------------------------------------------------

bool selftest_run(const char *which, const selftest_ctx_t *ctx) {
    n_pass = n_fail = n_warn = n_look = 0;
    bool all = !strcmp(which, "all");
    bool known = all;
    printf("TEST BEGIN %s\n", which);
#define RUN(name, call)                                                                                           \
    if (all || !strcmp(which, name)) {                                                                             \
        known = true;                                                                                              \
        call;                                                                                                      \
    }
    RUN("i2c", test_i2c());
    RUN("imu", test_imu());
    RUN("adc", test_adc(ctx));
    RUN("light", test_light());
    RUN("enc", test_encoders());
    RUN("driver", test_driver(ctx));
    RUN("wifi", test_wifi());
    RUN("oled", test_oled());
    RUN("led", test_led());
    RUN("buzzer", test_buzzer());
#undef RUN
    if (!strcmp(which, "servos")) known = true, test_servos(ctx);
    if (!strcmp(which, "wheel")) known = true, test_wheel(ctx);
    if (!known) printf("TEST UNKNOWN %s\n", which);
    printf("TEST END pass=%d fail=%d warn=%d look=%d\n", n_pass, n_fail, n_warn, n_look);
    return known;
}

void selftest_list(void) {
    printf("tests: all (nothing moves), i2c, imu, adc, light, enc, driver, wifi, oled, led, buzzer; "
           "moving: servos, wheel\n");
}
