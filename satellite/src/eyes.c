#include "eyes.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define W 128
#define H 64
#define EYE_W 38
#define EYE_H 40
#define EYE_R 10
#define EYE_GAP 14
#define GAZE_PIXELS 16
#define BLINK_EVERY_MS 3700u
#define BLINK_MS 160u

static void pixel(uint8_t *f, int x, int y, bool on) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    uint8_t mask = (uint8_t)(1u << (y & 7));
    if (on) f[x + (y / 8) * W] |= mask;
    else f[x + (y / 8) * W] &= (uint8_t)~mask;
}

static void rounded_box(uint8_t *f, int x0, int y0, int w, int h, int r, bool on) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int y = 0; y < h; y++) {
        int inset = 0;
        int from_edge = y < r ? r - y : (y >= h - r ? y - (h - r) + 1 : 0);
        if (from_edge > 0) inset = r - (int)sqrtf((float)(r * r - from_edge * from_edge));
        for (int x = inset; x < w - inset; x++) pixel(f, x0 + x, y0 + y, on);
    }
}

// Blanks a thick line, used to cut lids out of the eyes.
static void line(uint8_t *f, int x0, int y0, int x1, int y1, int thick, bool on) {
    int steps = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);
    if (steps == 0) steps = 1;
    for (int i = 0; i <= steps; i++) {
        int x = x0 + (x1 - x0) * i / steps, y = y0 + (y1 - y0) * i / steps;
        for (int dy = 0; dy < thick; dy++)
            for (int dx = 0; dx < thick; dx++) pixel(f, x + dx - thick / 2, y + dy - thick / 2, on);
    }
}

static void cross(uint8_t *f, int cx, int cy) {
    line(f, cx - 13, cy - 13, cx + 13, cy + 13, 5, true);
    line(f, cx + 13, cy - 13, cx - 13, cy + 13, 5, true);
}

static void eye(uint8_t *f, int x, int y, int height, mood_t mood) {
    int top = y + (EYE_H - height) / 2;
    rounded_box(f, x, top, EYE_W, height, EYE_R, true);
    if (mood == MOOD_HAPPY && height > 10) {
        // A big dark circle pushed up from below leaves the arched eye of a smile
        int cx = x + EYE_W / 2, cy = y + EYE_H + 12;
        for (int dy = -32; dy <= 32; dy++)
            for (int dx = -32; dx <= 32; dx++)
                if (dx * dx + dy * dy <= 32 * 32) pixel(f, cx + dx, cy + dy, false);
    }
    if (mood == MOOD_TIRED) rounded_box(f, x - 1, top - 1, EYE_W + 2, height / 2 + 2, 0, false);
}

void eyes_draw(uint8_t *frame, mood_t mood, float gaze, uint32_t ms) {
    memset(frame, 0, EYES_FRAME_BYTES);

    int cy = H / 2;
    int total = 2 * EYE_W + EYE_GAP;

    if (mood == MOOD_SEARCH) gaze = sinf((float)ms * 0.0022f);
    if (gaze > 1.0f) gaze = 1.0f;
    if (gaze < -1.0f) gaze = -1.0f;
    int shift = (int)(gaze * GAZE_PIXELS);
    int left_x = (W - total) / 2 + shift;
    int right_x = left_x + EYE_W + EYE_GAP;

    if (mood == MOOD_FAULT) {
        cross(frame, left_x + EYE_W / 2, cy);
        cross(frame, right_x + EYE_W / 2, cy);
        return;
    }

    // A blink closes the eyes and opens them again, over a short triangle in time
    int height = EYE_H;
    uint32_t phase = ms % BLINK_EVERY_MS;
    if (phase < BLINK_MS) {
        int half = BLINK_MS / 2;
        int gone = phase < (uint32_t)half ? (int)phase : (int)BLINK_MS - (int)phase;
        height = EYE_H - (EYE_H - 4) * gone / half;
    }

    int y = cy - EYE_H / 2;
    eye(frame, left_x, y, height, mood);
    eye(frame, right_x, y, height, mood);
}
