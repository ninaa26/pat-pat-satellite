// Sun-pointing satellite. AI-written, see README.md.
//
// Core 1 runs the motor (motor.c). Core 0, here, runs a 100 Hz loop: read the gyro, work out where the
// sun is, ask the motor for a wheel speed, send a strip of the eyes, and answer the USB serial port.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "eyes.h"
#include "foc_math.h"
#include "motor.h"
#include "pico/stdlib.h"
#include "pointing.h"
#include "sensors.h"

#define RPM_TO_RAD (TWO_PI_F / 60.0f)
#define RAD_TO_RPM (60.0f / TWO_PI_F)
#define RAD_TO_DEG (360.0f / TWO_PI_F)
#define DEG_TO_RAD (TWO_PI_F / 360.0f)
#define TICK_US (1000000 / POINT_HZ)
#define LOW_BATTERY_TICKS POINT_HZ // one second below the cutoff

typedef enum { MODE_IDLE, MODE_WHEEL, MODE_POINT } run_mode_t;

static pointing_t point;
static run_mode_t mode = MODE_IDLE;
static float manual_target = 0.0f; // rad/s
static bool logging = false;
static uint8_t frame[EYES_FRAME_BYTES];
static int low_battery_ticks = 0;
static bool low_battery = false;

static float battery_volts(void) {
    return sensors.battery_ok ? sensors.vbat : 0.0f;
}

// Motor needs the 3S pack: USB alone powers the Pico but not the driver.
static bool battery_ready(void) {
    if (battery_volts() >= VBAT_PRESENT && !low_battery) return true;
    printf("refused: no battery reading above %.1f V (now %.2f V)\n", VBAT_PRESENT, battery_volts());
    return false;
}

static bool point_ready(void) {
    if (!sensors.gyro_ok) printf("refused: gyro not answering\n");
    else if (!motor.left_ok || !motor.right_ok) printf("refused: front light sensor not answering\n");
    else return battery_ready();
    return false;
}

static void stop(void) {
    mode = MODE_IDLE;
    manual_target = 0.0f;
    motor.target = 0.0f;
    motor.want_run = false;
}

static void start_pointing(void) {
    if (!point_ready()) return;
    pointing_reset(&point, motor.state == MOTOR_RUN ? motor.speed * WHEEL_SIGN : 0.0f);
    motor.want_run = true;
    mode = MODE_POINT;
}

static const char *state_names[] = {"off", "aligning", "running", "fault"};
static const char *fault_names[] = {"none",    "no encoder", "no magnet", "rotor did not move", "wrong pole pairs",
                                    "driver",  "overspeed",  "stall",     "main loop stopped"};
static const char *mode_names[] = {"idle", "wheel", "point"};
static const char *point_names[] = {"search", "turn", "locked", "unloading"};

static void print_status(void) {
    printf("mode %s, pointing %s, motor %s, fault: %s\n", mode_names[mode], point_names[point.state],
           state_names[motor.state], fault_names[motor.fault]);
    printf("sun error %.1f deg, gyro %.3f rad/s, wheel %.0f rpm (asked %.0f)\n", point.sun.error * RAD_TO_DEG,
           sensors.gyro * GYRO_SIGN, motor.speed * RAD_TO_RPM, motor.target * RAD_TO_RPM);
    printf("light left %.0f right %.0f rear %.0f lux\n", motor.lux_left, motor.lux_right, sensors.lux_rear);
    printf("battery %.2f V, panels left %.1f right %.1f mW\n", battery_volts(), sensors.panel_left_mw,
           sensors.panel_right_mw);
    printf("alignment: %d pole pairs, direction %d\n", motor.pole_pairs_seen, motor.direction);
    printf("motor loop: worst %lu us of %d, %lu late\n", (unsigned long)motor.worst_tick_us, FOC_PERIOD_US,
           (unsigned long)motor.overruns);
    printf("seen: gyro %d rear %d left %d right %d panelL %d panelR %d adc %d oled %d\n", sensors.gyro_ok,
           sensors.rear_ok, motor.left_ok, motor.right_ok, sensors.panel_left_ok, sensors.panel_right_ok,
           sensors.battery_ok, sensors.oled_ok);
}

// Named numbers the `set` command can change without a rebuild. Lost at power-off.
static struct {
    const char *name;
    float *value;
} settings[] = {
    {"kp_angle", &point.cfg.kp_angle}, {"kp_rate", &point.cfg.kp_rate},     {"ki_rate", &point.cfg.ki_rate},
    {"max_rate", &point.cfg.max_rate}, {"search", &point.cfg.search_rate},  {"bleed", &point.cfg.bleed_rate},
    {"dark", &point.cfg.dark_lux},
};

static void set_value(const char *name, const char *text) {
    for (size_t i = 0; i < sizeof settings / sizeof settings[0]; i++) {
        if (name && strcmp(name, settings[i].name) == 0) {
            if (text) *settings[i].value = strtof(text, NULL);
            printf("%s = %g\n", settings[i].name, (double)*settings[i].value);
            return;
        }
    }
    printf("known:");
    for (size_t i = 0; i < sizeof settings / sizeof settings[0]; i++) printf(" %s", settings[i].name);
    printf("\n");
}

static void run_command(char *line) {
    char *word = strtok(line, " ");
    char *arg = strtok(NULL, " ");
    char *arg2 = strtok(NULL, " ");
    if (!word) return;

    if (!strcmp(word, "stop")) {
        stop();
        printf("motor off, wheel coasting\n");
    } else if (!strcmp(word, "status")) {
        print_status();
    } else if (!strcmp(word, "point")) {
        start_pointing();
    } else if (!strcmp(word, "wheel") && arg) {
        float rpm = clampf(strtof(arg, NULL), -WHEEL_LIMIT_RPM, WHEEL_LIMIT_RPM);
        if (battery_ready()) {
            mode = MODE_WHEEL;
            manual_target = rpm * RPM_TO_RAD;
            motor.want_run = true;
        }
    } else if (!strcmp(word, "clear")) {
        stop();
        motor.clear_fault = true;
    } else if (!strcmp(word, "log")) {
        logging = arg && !strcmp(arg, "on");
        if (logging) printf("ms,mode,sun_deg,gyro,wheel_rpm,cmd_rpm,left,right,rear,pl_mw,pr_mw,vbat\n");
    } else if (!strcmp(word, "calgyro")) {
        if (mode != MODE_IDLE) {
            printf("refused: stop first, this takes a second and keep it still\n"); // the motor would trip
        } else {
            sensors_calibrate_gyro();
            printf("gyro bias %.4f rad/s\n", sensors.gyro_bias);
        }
    } else if (!strcmp(word, "set")) {
        set_value(arg, arg2);
    } else {
        printf("commands: status, point, wheel <rpm>, stop, clear, log on|off, calgyro, set <name> <value>\n");
    }
}

static void read_serial(void) {
    static char line[48];
    static size_t len = 0;
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\r' || c == '\n') {
            line[len] = 0;
            len = 0;
            run_command(line);
        } else if (len < sizeof line - 1) {
            line[len++] = (char)c;
        }
    }
}

static void check_battery(void) {
    float v = battery_volts();
    // Below VBAT_PRESENT there is simply no pack connected, which is fine on the bench
    bool low = v >= VBAT_PRESENT && v < VBAT_CUTOFF;
    low_battery_ticks = low ? low_battery_ticks + 1 : 0;
    if (low_battery_ticks > LOW_BATTERY_TICKS && !low_battery) {
        low_battery = true;
        stop();
        printf("battery low, motor off\n");
    }
    if (v >= VBAT_PRESENT) motor.vbus = v;
}

static void control_step(void) {
    float wheel = motor.speed * WHEEL_SIGN;
    if (mode == MODE_WHEEL) {
        motor.target = manual_target;
    } else if (mode == MODE_POINT) {
        float left = SUN_SIGN > 0.0f ? motor.lux_left : motor.lux_right;
        float right = SUN_SIGN > 0.0f ? motor.lux_right : motor.lux_left;
        float cmd = pointing_step(&point, left, right, sensors.lux_rear, sensors.gyro * GYRO_SIGN, 1.0f / POINT_HZ);
        // Hold still while the motor is still aligning
        if (motor.state == MOTOR_RUN) {
            motor.target = cmd * WHEEL_SIGN;
        } else {
            pointing_reset(&point, wheel);
            motor.target = 0.0f;
        }
    }
    if (motor.state == MOTOR_FAULT && mode != MODE_IDLE) stop();
}

static mood_t choose_mood(void) {
    if (motor.state == MOTOR_FAULT) return MOOD_FAULT;
    if (low_battery) return MOOD_TIRED;
    if (mode != MODE_POINT) return MOOD_TURN;
    if (point.state == POINT_LOCKED) return MOOD_HAPPY;
    return point.state == POINT_TURN ? MOOD_TURN : MOOD_SEARCH;
}

static void log_line(uint32_t ms) {
    printf("%lu,%d,%.2f,%.4f,%.0f,%.0f,%.0f,%.0f,%.0f,%.1f,%.1f,%.2f\n", (unsigned long)ms, mode,
           point.sun.error * RAD_TO_DEG, sensors.gyro * GYRO_SIGN, motor.speed * RAD_TO_RPM,
           motor.target * RAD_TO_RPM, motor.lux_left, motor.lux_right, sensors.lux_rear, sensors.panel_left_mw,
           sensors.panel_right_mw, battery_volts());
}

int main(void) {
    stdio_init_all();
    sleep_ms(500); // let the sensors power up

    sensors_init();
    motor_start();

    pointing_cfg_t cfg = {
        .kp_angle = KP_ANGLE,
        .kp_rate = KP_RATE,
        .ki_rate = KI_RATE,
        .max_rate = MAX_RATE,
        .search_rate = SEARCH_RATE,
        .lock_enter = LOCK_ENTER_DEG * DEG_TO_RAD,
        .lock_leave = LOCK_LEAVE_DEG * DEG_TO_RAD,
        .bleed_rate = BLEED_RATE,
        .body_inertia = BODY_INERTIA,
        .wheel_inertia = WHEEL_INERTIA,
        .wheel_limit = WHEEL_LIMIT_RPM * RPM_TO_RAD,
        .dark_lux = DARK_LUX,
    };
    pointing_init(&point, &cfg);

    eyes_draw(frame, MOOD_TURN, 0.0f, 1000);
    for (int page = 0; page < 8; page++) oled_send_page(frame, page);

    sensors_calibrate_gyro();
    sensors_read_power();
    print_status();

#if AUTO_POINT
    sleep_ms(2000);
    sensors_read_gyro();
    sensors_read_power();
    start_pointing();
#endif

    absolute_time_t next = get_absolute_time();
    uint32_t tick = 0;
    int page = 0;
    for (;;) {
        next = delayed_by_us(next, TICK_US);
        uint32_t ms = to_ms_since_boot(get_absolute_time());

        motor.core0_alive = tick;
        sensors_read_gyro();
        if (tick % 2 == 0) sensors_read_rear();
        if (tick % 20 == 5) sensors_read_power();
        check_battery();
        control_step();

        // A strip every tick: a whole frame every 80 ms, 12 frames a second
        if (page == 0) eyes_draw(frame, choose_mood(), point.sun.error / 0.8f, ms);
        page = oled_send_page(frame, page);

        read_serial();
        if (logging && tick % 10 == 0) log_line(ms);

        tick++;
        sleep_until(next);
    }
}
