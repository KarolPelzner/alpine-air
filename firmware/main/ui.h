/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Status LED (D2), buzzer (BZ1) and button (SW1).
 */
#pragma once

#include <stdbool.h>

typedef enum {
    UI_NET_STARTING,        /* dim white: probing sensors, stack starting */
    UI_NET_JOINING,         /* blue, blinking: looking for a Zigbee network */
    UI_NET_JOINED,          /* air quality colour */
} ui_net_state_t;

typedef enum {
    UI_AIR_UNKNOWN,         /* no CO2 or particle sensor fitted, or no data yet: dim cyan */
    UI_AIR_GOOD,            /* green */
    UI_AIR_FAIR,            /* yellow */
    UI_AIR_POOR,            /* red */
} ui_air_level_t;

typedef enum {
    UI_BEEP_SHORT,
    UI_BEEP_JOINED,
    UI_BEEP_RESET,
    UI_BEEP_ALARM,
} ui_beep_t;

typedef struct {
    void (*short_press)(void);          /* called after the LED was toggled */
    void (*long_press)(void);           /* held for 5 s */
} ui_callbacks_t;

void ui_init(const ui_callbacks_t *callbacks);
void ui_set_net_state(ui_net_state_t state);
void ui_set_air_level(ui_air_level_t level);
void ui_set_fault(bool fault);          /* a detected sensor stopped answering: magenta blink */
void ui_set_identify(bool on);          /* Zigbee Identify: white blink */
void ui_set_led_enabled(bool enabled);  /* "night mode"; stored in flash */
bool ui_led_enabled(void);
void ui_beep(ui_beep_t pattern);
