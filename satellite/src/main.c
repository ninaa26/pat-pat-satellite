// Sun-pointing satellite. AI-written, see README.md.
//
// Core 1 runs the motor (motor.c). Core 0, here, runs a 100 Hz loop: read the gyro, work out where the
// sun is, ask the motor for a wheel speed, turn the solar wings toward the light, send a strip of the eyes,
// and answer the USB serial port.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "eyes.h"
#include "foc_math.h"
#include "hardware/gpio.h"
#include "link.h"
#include "motor.h"
#include "pico/stdlib.h"
#include "pointing.h"
#include "selftest.h"
#include "sensors.h"
#include "servos.h"
#include "wings.h"

#define RPM_TO_RAD (TWO_PI_F / 60.0f)
#define RAD_TO_RPM (60.0f / TWO_PI_F)
#define RAD_TO_DEG (360.0f / TWO_PI_F)
#define DEG_TO_RAD (TWO_PI_F / 360.0f)
#define TICK_US (1000000 / POINT_HZ)
#define LOW_BATTERY_TICKS POINT_HZ // one second below the cutoff

typedef enum { MODE_IDLE, MODE_WHEEL, MODE_POINT } run_mode_t;

static pointing_t point;
static wing_t wing_right, wing_left;
static bool servos_live[2]; // pulses going out, so the servo holds its angle
static run_mode_t mode = MODE_IDLE;
static float manual_target = 0.0f; // rad/s
static bool logging = false;
static int tele_period_ms = 0; // 0: off. Otherwise a TEL line this often, for the ground station
static uint8_t frame[EYES_FRAME_BYTES];
static mood_t current_mood = MOOD_IDLE; // what the eyes show now, for the telemetry
static int mood_override = -1;  // `mood happy` holds one mood for a look; -1 picks it from what the satellite does
static int screen_period_ms = 0; // `screen on`: send each frame to the ground station this often (0: off)
static int low_battery_ticks = 0;
static bool low_battery = false;
static int beep_ticks = 0; // buzzer stays on while this counts down, one per control tick

static void beep(int ms) {
    beep_ticks = ms * POINT_HZ / 1000;
    if (beep_ticks < 1) beep_ticks = 1;
    gpio_put(PIN_BUZZER, BUZZER_ON);
}

// Status LED: slow blink idle, fast blink on a fault or low battery, steady on while locked on the sun.
// Buzzer: a beep at start, on a motor fault and when the battery runs low.
static void lights_and_sound(uint32_t ms) {
    bool on;
    if (motor.state == MOTOR_FAULT || low_battery) on = (ms / 125) % 2;
    else if (mode == MODE_POINT && point.state == POINT_LOCKED) on = true;
    else on = (ms / 500) % 2;
    gpio_put(PIN_LED, on);

    static bool faulted = false;
    bool fault = motor.state == MOTOR_FAULT;
    if (fault && !faulted) beep(400);
    faulted = fault;

    if (beep_ticks > 0 && --beep_ticks == 0) gpio_put(PIN_BUZZER, !BUZZER_ON);
}

static float battery_volts(void) {
    return sensors.battery_ok ? sensors.vbat : 0.0f;
}

// Motor needs the battery: USB alone powers the Pico but not the driver.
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
    wing_stop(&wing_right); // the wings hold where they are
    wing_stop(&wing_left);
}

static void start_wings(void) {
    wing_start(&wing_right);
    wing_start(&wing_left);
    servos_live[0] = servos_live[1] = true;
}

static void start_pointing(void) {
    if (!point_ready()) return;
    pointing_reset(&point, motor.state == MOTOR_RUN ? motor.speed * WHEEL_SIGN : 0.0f);
    motor.want_run = true;
    mode = MODE_POINT;
    start_wings();
}

static const char *state_names[] = {"off", "aligning", "running", "fault"};
static const char *mode_names[] = {"idle", "wheel", "point"};
static const char *point_names[] = {"search", "turn", "locked", "unloading"};
static const char *wing_names[] = {"holding", "tracking", "dark", "sweeping"};

static void print_status(void) {
    printf("mode %s, pointing %s, motor %s, fault: %s\n", mode_names[mode], point_names[point.state],
           state_names[motor.state], motor_fault_name(motor.fault));
    printf("sun error %.1f deg, gyro %.3f rad/s, wheel %.0f rpm (asked %.0f)\n", point.sun.error * RAD_TO_DEG,
           sensors.gyro * GYRO_SIGN, motor.speed * RAD_TO_RPM, motor.target * RAD_TO_RPM);
    printf("light left %.0f right %.0f rear %.0f lux\n", motor.lux_left, motor.lux_right, sensors.lux_rear);
    printf("battery %.2f V\n", battery_volts());
    char body[24] = "not calibrated (calbody)";
    if (sensors.body_cal) snprintf(body, sizeof body, "%.1f deg", sensors.body_angle * RAD_TO_DEG);
    if (!sensors.body_ok)
        printf("body angle: bottom compass (GY-271, J18/J19) not answering\n");
    else
        printf("body angle %s on the stand; bottom compass %s at 0x%02X sees %.2f gauss%s%s\n", body,
               sensors.body_chip, sensors.body_addr, sensors.body_gauss,
               sensors.body_saturated ? ", MAXED OUT (magnet too close)" : "",
               sensors_body_cal_running() ? ", calibrating: keep turning" : "");
    printf("wing right %.2f mV (%.0f uW) at %.0f deg, %s, range %.3f V%s\n", sensors.wing_right_mv,
           sensors.wing_right_uw, wing_right.angle_deg, servos_live[0] ? wing_names[wing_right.state] : "limp",
           sensors.wing_right_range, sensors.wing_right_clipped ? ", CLIPPED" : "");
    printf("wing left  %.2f mV (%.0f uW) at %.0f deg, %s, range %.3f V%s\n", sensors.wing_left_mv,
           sensors.wing_left_uw, wing_left.angle_deg, servos_live[1] ? wing_names[wing_left.state] : "limp",
           sensors.wing_left_range, sensors.wing_left_clipped ? ", CLIPPED" : "");
    printf("alignment: %d pole pairs, direction %d\n", motor.pole_pairs_seen, motor.direction);
    printf("encoder: magnet %s%s%s, agc %u of 255, magnitude %u\n", (motor.enc_status & 0x20) ? "found" : "not found",
           (motor.enc_status & 0x10) ? ", too weak (move closer)" : "", (motor.enc_status & 0x08) ? ", too strong (move away)" : "",
           motor.enc_agc, motor.enc_magnitude);
    if (motor.fault != FAULT_NONE)
        printf("fault tripped at tick %lu (%.2f s), speed %.0f rpm\n", (unsigned long)motor.fault_tick,
               motor.fault_tick * FOC_PERIOD_US * 1e-6f, motor.fault_speed / RPM_TO_RAD);
    printf("motor loop: worst %lu us of %d, %lu late\n", (unsigned long)motor.worst_tick_us, FOC_PERIOD_US,
           (unsigned long)motor.overruns);
    link_print_status();
    printf("seen: gyro %d rear %d left %d right %d adc %d oled %d body %d\n", sensors.gyro_ok, sensors.rear_ok,
           motor.left_ok, motor.right_ok, sensors.adc_ok, sensors.oled_ok, sensors.body_ok);
}

// Named numbers the `set` command can change without a rebuild. Lost at power-off.
static struct {
    const char *name;
    float *value;
} settings[] = {
    {"kp_angle", &point.cfg.kp_angle}, {"kp_rate", &point.cfg.kp_rate},     {"ki_rate", &point.cfg.ki_rate},
    {"max_rate", &point.cfg.max_rate}, {"search", &point.cfg.search_rate},  {"bleed", &point.cfg.bleed_rate},
    {"dark", &point.cfg.dark_lux},     {"wing_dark", &wing_right.cfg.dark_uw},
    {"wing_noise", &wing_right.cfg.noise}, {"wing_period", &wing_right.cfg.period_s},
    {"wing_settle", &wing_right.cfg.settle_s},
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
    } else if (!strcmp(word, "wings") && arg && !strcmp(arg, "on")) {
        start_wings();
        printf("wings tracking\n");
    } else if (!strcmp(word, "wings") && arg && !strcmp(arg, "off")) {
        wing_stop(&wing_right);
        wing_stop(&wing_left);
        servos_live[0] = servos_live[1] = false;
        servo_off(SERVO_RIGHT);
        servo_off(SERVO_LEFT);
        printf("wing servos limp\n");
    } else if (!strcmp(word, "wing") && arg && arg2 && (arg[0] == 'r' || arg[0] == 'l')) {
        int side = arg[0] == 'l';
        wing_hold(side ? &wing_left : &wing_right, strtof(arg2, NULL));
        servos_live[side] = true;
        printf("%s wing held at %.0f deg\n", side ? "left" : "right",
               side ? wing_left.angle_deg : wing_right.angle_deg);
    } else if (!strcmp(word, "clear")) {
        stop();
        motor.clear_fault = true;
    } else if (!strcmp(word, "log")) {
        logging = arg && !strcmp(arg, "on");
        if (logging) printf("ms,mode,sun_deg,gyro,wheel_rpm,cmd_rpm,left,right,rear,wr_uw,wl_uw,wr_deg,wl_deg,vbat,body_deg\n");
    } else if (!strcmp(word, "calgyro")) {
        if (mode != MODE_IDLE) {
            printf("refused: stop first, this takes a second and keep it still\n"); // the motor would trip
        } else {
            sensors_calibrate_gyro();
            printf("gyro bias %.4f rad/s\n", sensors.gyro_bias);
        }
    } else if (!strcmp(word, "calbody")) {
        if (arg && !strcmp(arg, "zero")) {
            sensors_body_zero();
            printf(sensors.body_cal ? "body angle is 0 here now\n" : "refused: calibrate first (calbody)\n");
            if (sensors.body_cal) sensors_body_cal_print();
        } else if (arg && !strcmp(arg, "stop")) {
            sensors_body_cal_end(false);
            printf("calbody: stopped, old calibration kept\n");
        } else if (arg && !strcmp(arg, "done")) {
            sensors_body_cal_end(true);
        } else if (mode != MODE_IDLE) {
            printf("refused: stop first, then turn the body by hand\n"); // the wheel would fight the hand
        } else if (!sensors_body_cal_start()) {
            printf("calbody: the bottom compass (GY-271, J18/J19) is not answering\n");
        } else {
            printf("calbody: turn the body slowly by hand, one full turn and a bit, on the stand. It stops by itself "
                   "(or `calbody done`, `calbody stop`)\n");
        }
    } else if (!strcmp(word, "bodycal")) {
        // bodycal <ax> <ay> <cx> <cy> <w00> <w01> <w11> <sign> <zero>: the numbers of a BODYCAL line, from the station
        if (!arg) {
            sensors_body_cal_print();
        } else {
            float v[9];
            int n = 0;
            v[n++] = strtof(arg, NULL);
            if (arg2) v[n++] = strtof(arg2, NULL);
            if (n == 2)
                for (char *tok; n < 9 && (tok = strtok(NULL, " "));) v[n++] = strtof(tok, NULL);
            if (n == 9 && sensors_body_cal_load(v)) {
                printf("bodycal: loaded\n");
            } else {
                printf("bodycal: needs the nine numbers of a BODYCAL line\n");
            }
        }
    } else if (!strcmp(word, "tele")) {
        int hz = arg2 ? atoi(arg2) : TELEMETRY_HZ;
        if (hz < 1) hz = 1;
        if (hz > 50) hz = 50;
        tele_period_ms = arg && !strcmp(arg, "on") ? 1000 / hz : 0;
    } else if (!strcmp(word, "test")) {
        if (!arg) {
            selftest_list();
        } else {
            selftest_ctx_t ctx = {.idle = mode == MODE_IDLE, .wings_limp = !servos_live[0] && !servos_live[1],
                                  .vbat = battery_volts()};
            selftest_run(arg, &ctx);
        }
    } else if (!strcmp(word, "wifi")) {
        link_print_status();
    } else if (!strcmp(word, "mood")) {
        mood_override = -1;
        for (int i = 0; arg && i < MOOD_COUNT; i++)
            if (!strcmp(arg, eyes_mood_names[i])) mood_override = i;
        printf("eyes: %s\n", mood_override < 0 ? "mood follows what the satellite does" : eyes_mood_names[mood_override]);
    } else if (!strcmp(word, "screen")) {
        int hz = arg2 ? atoi(arg2) : 4;
        if (hz < 1) hz = 1;
        if (hz > 12) hz = 12; // the OLED itself only gets 12 frames a second
        screen_period_ms = arg && !strcmp(arg, "on") ? 1000 / hz : 0;
    } else if (!strcmp(word, "ping")) {
        printf("pong %lu\n", (unsigned long)to_ms_since_boot(get_absolute_time()));
    } else if (!strcmp(word, "beep")) {
        beep(arg ? atoi(arg) : 200);
    } else if (!strcmp(word, "set")) {
        set_value(arg, arg2);
    } else {
        printf("commands: status, point, wheel <rpm>, stop, wings on|off, wing r|l <deg>, clear, log on|off, "
               "calgyro, calbody [zero|done|stop], bodycal [numbers], beep [ms], set <name> <value>, test [name], tele on [hz]|off, wifi, ping, "
               "mood <idle|search|turn|happy|worried|startled|tired|fault|auto>, screen on [hz]|off\n");
    }
}

static void read_serial(void) {
    static char line[128]; // a bodycal line is about 90 characters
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
        beep(1000);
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

static void wings_step(void) {
    // `set wing_*` changes the right wing's numbers; the left one follows
    wing_left.cfg = wing_right.cfg;

    float r = wing_step(&wing_right, sensors.wing_right_uw, 1.0f / POINT_HZ);
    float l = wing_step(&wing_left, sensors.wing_left_uw, 1.0f / POINT_HZ);
    if (servos_live[0]) servo_set(SERVO_RIGHT, r);
    if (servos_live[1]) servo_set(SERVO_LEFT, l);
}

static mood_t choose_mood(uint32_t ms) {
    static uint32_t search_since;
    bool searching = mode == MODE_POINT && point.state == POINT_SEARCH;
    if (!searching) search_since = 0;
    else if (!search_since) search_since = ms | 1u;

    if (mood_override >= 0) return (mood_t)mood_override;
    if (motor.state == MOTOR_FAULT) return MOOD_FAULT;
    if (low_battery) return MOOD_TIRED;
    if (fabsf(motor.speed) * RAD_TO_RPM > STARTLED_RPM) return MOOD_STARTLED;
    if (mode == MODE_IDLE) return MOOD_IDLE;
    if (mode == MODE_WHEEL) return MOOD_TURN;
    if (point.state == POINT_LOCKED) return MOOD_HAPPY;
    if (searching) return ms - search_since > WORRIED_AFTER_MS ? MOOD_WORRIED : MOOD_SEARCH;
    return MOOD_TURN;
}

// "EYES <base64 of the 1024-byte frame>": the ground station draws exactly what the OLED shows
static void screen_line(void) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char out[(EYES_FRAME_BYTES + 2) / 3 * 4 + 1];
    int n = 0;
    for (int i = 0; i < EYES_FRAME_BYTES; i += 3) {
        uint32_t v = (uint32_t)frame[i] << 16;
        if (i + 1 < EYES_FRAME_BYTES) v |= (uint32_t)frame[i + 1] << 8;
        if (i + 2 < EYES_FRAME_BYTES) v |= frame[i + 2];
        out[n++] = digits[(v >> 18) & 63];
        out[n++] = digits[(v >> 12) & 63];
        out[n++] = i + 1 < EYES_FRAME_BYTES ? digits[(v >> 6) & 63] : '=';
        out[n++] = i + 2 < EYES_FRAME_BYTES ? digits[v & 63] : '=';
    }
    out[n] = 0;
    printf("EYES %s\n", out);
}

static void log_line(uint32_t ms) {
    printf("%lu,%d,%.2f,%.4f,%.0f,%.0f,%.0f,%.0f,%.0f,%.1f,%.1f,%.1f,%.1f,%.2f,%.1f\n", (unsigned long)ms, mode,
           point.sun.error * RAD_TO_DEG, sensors.gyro * GYRO_SIGN, motor.speed * RAD_TO_RPM,
           motor.target * RAD_TO_RPM, motor.lux_left, motor.lux_right, sensors.lux_rear, sensors.wing_right_uw,
           sensors.wing_left_uw, wing_right.angle_deg, wing_left.angle_deg, battery_volts(),
           sensors.body_angle * RAD_TO_DEG);
}

// One line of JSON for the ground station: "TEL {...}"
static void tele_line(uint32_t ms) {
    printf("TEL {\"t\":%lu,\"mode\":\"%s\",\"point\":\"%s\",\"motor\":\"%s\",\"fault\":\"%s\","
           "\"sun\":%.2f,\"gyro\":%.4f,\"wheel\":%.0f,\"cmd\":%.0f,\"volts\":%.2f,"
           "\"lux\":[%.0f,%.0f,%.0f],\"wing_uw\":[%.1f,%.1f],\"wing_mv\":[%.2f,%.2f],\"wing_deg\":[%.1f,%.1f],"
           "\"wing_state\":[\"%s\",\"%s\"],\"vbat\":%.2f,\"body\":%.1f,\"body_cal\":%d,\"body_g\":%.2f,"
           "\"body_sat\":%d,\"calbody\":%d,\"low_battery\":%d,"
           "\"seen\":{\"gyro\":%d,\"rear\":%d,\"left\":%d,\"right\":%d,\"adc\":%d,\"oled\":%d,\"body\":%d},"
           "\"loop_us\":%lu,\"late\":%lu,\"mood\":\"%s\"}\n",
           (unsigned long)ms, mode_names[mode], point_names[point.state], state_names[motor.state],
           motor_fault_name(motor.fault), point.sun.error * RAD_TO_DEG, sensors.gyro * GYRO_SIGN,
           motor.speed * RAD_TO_RPM, motor.target * RAD_TO_RPM, motor.volts, motor.lux_left, motor.lux_right,
           sensors.lux_rear, sensors.wing_right_uw, sensors.wing_left_uw, sensors.wing_right_mv, sensors.wing_left_mv,
           wing_right.angle_deg, wing_left.angle_deg, servos_live[0] ? wing_names[wing_right.state] : "limp",
           servos_live[1] ? wing_names[wing_left.state] : "limp", battery_volts(), sensors.body_angle * RAD_TO_DEG,
           sensors.body_cal, sensors.body_gauss, sensors.body_saturated, sensors_body_cal_running(), low_battery, sensors.gyro_ok, sensors.rear_ok, motor.left_ok, motor.right_ok, sensors.adc_ok,
           sensors.oled_ok, sensors.body_ok, (unsigned long)motor.worst_tick_us, (unsigned long)motor.overruns,
           eyes_mood_names[current_mood]);
}

int main(void) {
    stdio_init_all();
    gpio_init(PIN_LED);
    gpio_set_dir(PIN_LED, GPIO_OUT);
    gpio_init(PIN_BUZZER);
    gpio_set_dir(PIN_BUZZER, GPIO_OUT);
    gpio_put(PIN_BUZZER, !BUZZER_ON);
    sleep_ms(500); // let the sensors power up

    sensors_init();
    motor_start();
    servos_init(); // after the motor, so its own PWM slices are already set up
    link_init();   // Wi-Fi: joins or makes the network in the background

    wing_cfg_t wcfg = {
        .limit_deg = WING_LIMIT_DEG,
        .sweep_step_deg = WING_SWEEP_STEP_DEG,
        .start_step_deg = WING_START_STEP_DEG,
        .min_step_deg = WING_MIN_STEP_DEG,
        .max_step_deg = WING_MAX_STEP_DEG,
        .period_s = WING_PERIOD_S,
        .settle_s = WING_SETTLE_S,
        .dark_uw = WING_DARK_UW,
        .noise = WING_NOISE,
    };
    wing_init(&wing_right, &wcfg);
    wing_init(&wing_left, &wcfg);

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

    eyes_draw(frame, MOOD_IDLE, 0.0f, to_ms_since_boot(get_absolute_time()));
    for (int page = 0; page < 8; page++) oled_send_page(frame, page);

    sensors_calibrate_gyro();
    sensors_read_adc_all();
    print_status();

#if AUTO_POINT
    sleep_ms(2000);
    sensors_read_gyro();
    sensors_read_adc_all();
    start_pointing();
#endif

    beep(150); // ready
    absolute_time_t next = get_absolute_time();
    uint32_t tick = 0;
    int page = 0;
    for (;;) {
        next = delayed_by_us(next, TICK_US);
        uint32_t ms = to_ms_since_boot(get_absolute_time());

        motor.core0_alive = tick;
        sensors_read_gyro();
        if (tick % 2 == 0) sensors_read_rear();
        else sensors_read_body();
        sensors_read_adc();
        check_battery();
        control_step();
        wings_step();
        lights_and_sound(ms);

        // A strip every tick: a whole frame every 80 ms, 12 frames a second
        if (page == 0) {
            current_mood = choose_mood(ms);
            eyes_draw(frame, current_mood, point.sun.error / 0.8f, ms);
            static uint32_t last_screen;
            if (screen_period_ms && ms - last_screen >= (uint32_t)screen_period_ms) {
                last_screen = ms;
                screen_line();
            }
        }
        page = oled_send_page(frame, page);

        link_poll();
        read_serial();
        if (logging && tick % 10 == 0) log_line(ms);
        static uint32_t last_tele;
        if (tele_period_ms && ms - last_tele >= (uint32_t)tele_period_ms) {
            last_tele = ms;
            tele_line(ms);
        }

        tick++;
        sleep_until(next);
    }
}
