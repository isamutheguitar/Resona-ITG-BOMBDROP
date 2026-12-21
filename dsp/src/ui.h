// ui.h: standalone module view header for ITG BOMBDROP DSP.
#ifndef UI_H
#define UI_H

#include <stdint.h>
#include <resona/ui.h>
#include "params.h"

struct Screen {
    const char *title;
    float values[P_COUNT];
    int focus;
    int editing;
};

void screen_init(Screen &s, const char *title);
void screen_set(Screen &s, uint32_t index, float value);
void screen_tick(Screen &s);
void screen_draw(const Screen &s, const resona_ui *ui);
int screen_event(Screen &s, const resona_event &e);
float screen_value(const Screen &s, uint32_t index);

#endif
