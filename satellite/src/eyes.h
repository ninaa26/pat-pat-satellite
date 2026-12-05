// Draws the satellite's eyes into a 128 x 64 SSD1306 frame. Plain pixels, so a laptop can show them too.
#pragma once
#include <stdint.h>

#define EYES_FRAME_BYTES 1024

typedef enum {
    MOOD_SEARCH, // eyes wander, looking for the sun
    MOOD_TURN,   // wide open, looking at the sun
    MOOD_HAPPY,  // locked on, smiling eyes
    MOOD_TIRED,  // low battery, half shut
    MOOD_FAULT,  // crosses
} mood_t;

// `gaze` runs -1 (looking off the screen's left) to +1 (right).
void eyes_draw(uint8_t *frame, mood_t mood, float gaze, uint32_t ms);
