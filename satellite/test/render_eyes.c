// Writes the eyes as plain image files so they can be looked at without an OLED.
#include <stdio.h>

#include "../src/eyes.h"

static void save(const char *name, mood_t mood, float gaze, uint32_t ms) {
    uint8_t f[EYES_FRAME_BYTES];
    eyes_draw(f, mood, gaze, ms);
    FILE *o = fopen(name, "w");
    fprintf(o, "P2\n128 64\n1\n");
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 128; x++) fprintf(o, "%d ", (f[x + (y / 8) * 128] >> (y & 7)) & 1);
        fprintf(o, "\n");
    }
    fclose(o);
}

int main(int argc, char **argv) {
    (void)argc;
    char n[300];
    struct { const char *name; mood_t m; float g; uint32_t ms; } s[] = {
        {"turn_centre", MOOD_TURN, 0, 1000}, {"turn_left", MOOD_TURN, -1, 1000}, {"turn_right", MOOD_TURN, 0.6f, 1000},
        {"happy", MOOD_HAPPY, 0, 1000}, {"tired", MOOD_TIRED, 0, 1000}, {"fault", MOOD_FAULT, 0, 1000},
        {"blink", MOOD_TURN, 0, 80}, {"search", MOOD_SEARCH, 0, 300},
    };
    for (int i = 0; i < 8; i++) {
        snprintf(n, sizeof n, "%s/%s.pgm", argv[1], s[i].name);
        save(n, s[i].m, s[i].g, s[i].ms);
    }
    return 0;
}
