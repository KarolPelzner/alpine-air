/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Zigbee side of Alpine Air: a mains-powered router whose endpoints and
 * clusters are built from the sensors found at start-up.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Endpoint numbers are fixed, so a coordinator-side definition does not
 * depend on which sensors happen to be fitted. */
#define ZB_EP_MAIN      1       /* Basic, Identify, On/Off (status LED), T, RH, pressure, CO2, PM2.5, occupancy */
#define ZB_EP_PM1       10      /* Analog Input, ug/m3 */
#define ZB_EP_PM4       11      /* Analog Input, ug/m3 */
#define ZB_EP_PM10      12      /* Analog Input, ug/m3 */
#define ZB_EP_VOC       13      /* Analog Input, Sensirion VOC index 1..500 */
#define ZB_EP_NOX       14      /* Analog Input, Sensirion NOx index 1..500 */
#define ZB_EP_HCHO      15      /* Analog Input, formaldehyde in ppb */
#define ZB_EP_SOUND     16      /* Analog Input, LAeq in dB(A) */

typedef struct {
    bool temperature, humidity, pressure, co2, pm, voc, nox, hcho, sound, occupancy;
} zb_caps_t;

typedef struct {
    void (*joining)(void);              /* looking for a network */
    void (*joined)(bool first_time);    /* on the network; first_time is false after a reboot */
    void (*identify)(bool on);
    void (*led_set)(bool on);           /* On/Off cluster written by the coordinator */
} zb_callbacks_t;

/* Build the device from the capabilities and start the Zigbee task. */
void zb_device_start(const zb_caps_t *caps, const zb_callbacks_t *callbacks, bool led_on);
bool zb_device_joined(void);
/* Leave the network, erase the Zigbee storage and restart. */
void zb_device_factory_reset(void);

/* Attribute updates. NAN marks a value as invalid. Calls for a capability
 * that was not registered are ignored. */
void zb_set_temperature(float deg_c);
void zb_set_humidity(float percent);
void zb_set_pressure(float pascal);
void zb_set_co2(float ppm);
void zb_set_pm2_5(float ug_m3);
void zb_set_occupancy(bool occupied);
void zb_set_analog(uint8_t endpoint, float value);
void zb_set_led_state(bool on);
