// The slower sensors on I2C0, plus the OLED. All of it runs on core 0.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool gyro_ok, rear_ok, panel_left_ok, panel_right_ok, battery_ok, oled_ok;
    float gyro;      // rad/s, bias removed, not yet signed for the satellite
    float gyro_bias; // rad/s
    float lux_rear;
    float panel_left_mw, panel_right_mw;
    float vbat;
} sensors_t;

extern sensors_t sensors;

void sensors_init(void);
void sensors_calibrate_gyro(void); // keep the satellite still for this second
void sensors_read_gyro(void);      // every control step
void sensors_read_rear(void);      // about every 20 ms
void sensors_read_power(void);     // a few times a second

// Sends one 128-byte strip of the frame, about 3.5 ms. The bus stays free between strips, so the gyro
// never has to wait for a whole screen. Returns the next strip number to send.
int oled_send_page(const uint8_t *frame, int page);
