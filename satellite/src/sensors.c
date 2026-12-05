#include "sensors.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/time.h"

#define I2C_BUS i2c0
#define I2C_HZ 400000
#define TIMEOUT_US 2000

#define DEG_TO_RAD 0.0174532925f

// MPU-6050
#define MPU_SMPLRT_DIV 0x19
#define MPU_CONFIG 0x1A
#define MPU_GYRO_CONFIG 0x1B
#define MPU_GYRO_ZOUT_H 0x47
#define MPU_PWR_MGMT_1 0x6B
#define MPU_LSB_PER_DPS 131.0f // at +/- 250 deg/s

// INA219: 16 V range, 40 mV shunt range, 12-bit samples, both channels running all the time
#define INA_CONFIG_REG 0x00
#define INA_SHUNT_REG 0x01
#define INA_BUS_REG 0x02
#define INA_CONFIG 0x019F
#define INA_SHUNT_V_PER_LSB 10e-6f
#define INA_BUS_V_PER_LSB 0.004f

// ADS1115: channel A0, +/- 4.096 V, continuous, 128 samples/s, comparator off
#define ADS_RESULT_REG 0x00
#define ADS_CONFIG_REG 0x01
#define ADS_CONFIG 0x4283
#define ADS_V_PER_LSB 125e-6f

#define BH_POWER_ON 0x01
#define BH_CONTINUOUS_LOW_RES 0x13
#define BH_LUX_PER_COUNT (1.0f / 1.2f)

sensors_t sensors;

static bool write_bytes(uint8_t addr, const uint8_t *b, int n) {
    return i2c_write_timeout_us(I2C_BUS, addr, b, n, false, TIMEOUT_US) == n;
}

static bool write8(uint8_t addr, uint8_t reg, uint8_t v) {
    uint8_t b[2] = {reg, v};
    return write_bytes(addr, b, 2);
}

static bool write16(uint8_t addr, uint8_t reg, uint16_t v) {
    uint8_t b[3] = {reg, (uint8_t)(v >> 8), (uint8_t)v};
    return write_bytes(addr, b, 3);
}

static bool read16(uint8_t addr, uint8_t reg, int16_t *out) {
    uint8_t b[2];
    if (i2c_write_timeout_us(I2C_BUS, addr, &reg, 1, true, TIMEOUT_US) != 1) return false;
    if (i2c_read_timeout_us(I2C_BUS, addr, b, 2, false, TIMEOUT_US) != 2) return false;
    *out = (int16_t)((b[0] << 8) | b[1]);
    return true;
}

// --- OLED -------------------------------------------------------------------------------------------

static bool oled_commands(const uint8_t *cmds, int n) {
    uint8_t b[32];
    b[0] = 0x00; // what follows is commands
    memcpy(b + 1, cmds, (size_t)n);
    return write_bytes(ADDR_OLED, b, n + 1);
}

static bool oled_init(void) {
    static const uint8_t setup[] = {
        0xAE,       // display off
        0xD5, 0x80, // clock
        0xA8, 0x3F, // 64 rows
        0xD3, 0x00, // no vertical offset
        0x40,       // start at row 0
        0x8D, 0x14, // charge pump on, needed on 3.3 V boards
        0x20, 0x02, // page addressing
        0xA1, 0xC8, // the way up for these modules; change if the eyes are upside down
        0xDA, 0x12, // pin layout for 64 rows
        0x81, 0xCF, // contrast
        0xD9, 0xF1, // precharge
        0xDB, 0x40, // deselect level
        0xA4, 0xA6, // show the RAM, not inverted
        0xAF,       // display on
    };
    return oled_commands(setup, sizeof setup);
}

int oled_send_page(const uint8_t *frame, int page) {
    if (sensors.oled_ok) {
        uint8_t where[3] = {(uint8_t)(0xB0 | page), 0x00, 0x10}; // this page, column 0
        uint8_t b[129];
        b[0] = 0x40; // what follows is pixels
        memcpy(b + 1, frame + page * 128, 128);
        oled_commands(where, 3);
        write_bytes(ADDR_OLED, b, sizeof b);
    }
    return (page + 1) % 8;
}

// --- Sensors ----------------------------------------------------------------------------------------

static bool read_raw_gyro(float *dps) {
    int16_t raw;
    if (!read16(ADDR_MPU, MPU_GYRO_ZOUT_H, &raw)) return false;
    *dps = (float)raw / MPU_LSB_PER_DPS;
    return true;
}

void sensors_calibrate_gyro(void) {
    float sum = 0.0f, dps;
    int n = 0;
    for (int i = 0; i < 200; i++) {
        if (read_raw_gyro(&dps)) {
            sum += dps;
            n++;
        }
        sleep_ms(5);
    }
    sensors.gyro_bias = n > 0 ? sum / (float)n * DEG_TO_RAD : 0.0f;
}

void sensors_read_gyro(void) {
    float dps;
    sensors.gyro_ok = read_raw_gyro(&dps);
    if (sensors.gyro_ok) sensors.gyro = dps * DEG_TO_RAD - sensors.gyro_bias;
}

void sensors_read_rear(void) {
    uint8_t b[2];
    sensors.rear_ok = i2c_read_timeout_us(I2C_BUS, ADDR_BH_REAR, b, 2, false, TIMEOUT_US) == 2;
    if (sensors.rear_ok) sensors.lux_rear = (float)((b[0] << 8) | b[1]) * BH_LUX_PER_COUNT;
}

static bool read_panel(uint8_t addr, float *mw) {
    int16_t shunt, bus;
    if (!read16(addr, INA_SHUNT_REG, &shunt) || !read16(addr, INA_BUS_REG, &bus)) return false;
    float shunt_v = (float)shunt * INA_SHUNT_V_PER_LSB;
    float bus_v = (float)(bus >> 3) * INA_BUS_V_PER_LSB;
    *mw = (bus_v + shunt_v) * (shunt_v / INA_SHUNT_OHMS) * 1000.0f;
    return true;
}

void sensors_read_power(void) {
    sensors.panel_left_ok = read_panel(ADDR_INA_LEFT, &sensors.panel_left_mw);
    sensors.panel_right_ok = read_panel(ADDR_INA_RIGHT, &sensors.panel_right_mw);
    int16_t raw;
    sensors.battery_ok = read16(ADDR_ADS, ADS_RESULT_REG, &raw);
    if (sensors.battery_ok) sensors.vbat = (float)raw * ADS_V_PER_LSB * VBAT_DIVIDER;
}

void sensors_init(void) {
    i2c_init(I2C_BUS, I2C_HZ);
    gpio_set_function(PIN_SDA0, GPIO_FUNC_I2C);
    gpio_set_function(PIN_SCL0, GPIO_FUNC_I2C);

    sensors.gyro_ok = write8(ADDR_MPU, MPU_PWR_MGMT_1, 0x01); // wake up, clock from the gyro
    write8(ADDR_MPU, MPU_SMPLRT_DIV, 9);                      // 100 samples/s
    write8(ADDR_MPU, MPU_CONFIG, 0x03);                       // 44 Hz filter, keeps wheel shake out
    write8(ADDR_MPU, MPU_GYRO_CONFIG, 0x00);                  // +/- 250 deg/s

    uint8_t on = BH_POWER_ON, mode = BH_CONTINUOUS_LOW_RES;
    sensors.rear_ok = write_bytes(ADDR_BH_REAR, &on, 1) && write_bytes(ADDR_BH_REAR, &mode, 1);

    sensors.panel_left_ok = write16(ADDR_INA_LEFT, INA_CONFIG_REG, INA_CONFIG);
    sensors.panel_right_ok = write16(ADDR_INA_RIGHT, INA_CONFIG_REG, INA_CONFIG);
    sensors.battery_ok = write16(ADDR_ADS, ADS_CONFIG_REG, ADS_CONFIG);
    sensors.oled_ok = oled_init();
}
