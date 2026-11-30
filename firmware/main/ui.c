/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "ui.h"

#include <stdint.h>

#include "board.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "nvs.h"
#include "sdkconfig.h"

static const char *TAG = "ui";

#define TICK_MS             20
#define LONG_PRESS_TICKS    (5000 / TICK_MS)
#define BUZZER_DUTY_RES     LEDC_TIMER_10_BIT
#define BUZZER_DUTY_ON      512

typedef struct { uint16_t freq_hz; uint16_t ms; } tone_t;      /* freq 0 = pause */
typedef struct { uint8_t r, g, b; } rgb_t;

static led_strip_handle_t s_strip;
static QueueHandle_t s_tones;
static ui_callbacks_t s_cb;
static volatile ui_net_state_t s_net = UI_NET_STARTING;
static volatile ui_air_level_t s_air = UI_AIR_UNKNOWN;
static volatile bool s_fault, s_identify;
static volatile bool s_led_enabled = true;

static void queue_tones(const tone_t *tones, int count)
{
    for (int i = 0; i < count; i++) {
        xQueueSend(s_tones, &tones[i], 0);
    }
}

void ui_beep(ui_beep_t pattern)
{
    static const tone_t k_short[] = { { 2700, 60 } };
    static const tone_t k_joined[] = { { 2000, 90 }, { 0, 40 }, { 2700, 140 } };
    static const tone_t k_reset[] = { { 2700, 120 }, { 0, 80 }, { 2700, 120 }, { 0, 80 }, { 2000, 300 } };
    static const tone_t k_alarm[] = { { 2700, 200 }, { 0, 150 }, { 2700, 200 }, { 0, 150 }, { 2700, 200 } };

    if (s_tones == NULL) {
        return;
    }
    switch (pattern) {
    case UI_BEEP_SHORT:  queue_tones(k_short, 1); break;
    case UI_BEEP_JOINED: queue_tones(k_joined, 3); break;
    case UI_BEEP_RESET:  queue_tones(k_reset, 5); break;
    case UI_BEEP_ALARM:  queue_tones(k_alarm, 5); break;
    }
}

static void buzzer_set(uint16_t freq_hz)
{
    if (freq_hz > 0) {
        ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, freq_hz);
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, freq_hz > 0 ? BUZZER_DUTY_ON : 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static rgb_t current_colour(uint32_t tick)
{
    static const rgb_t off = { 0, 0, 0 };
    const bool blink_fast = ((tick * TICK_MS) % 500) < 250;
    const bool blink_slow = ((tick * TICK_MS) % 2000) < 1000;
    const bool flash = ((tick * TICK_MS) % 4000) < 300;

    if (s_identify) {
        return blink_fast ? (rgb_t){ 255, 255, 255 } : off;
    }
    if (s_net == UI_NET_STARTING) {
        return (rgb_t){ 40, 40, 40 };
    }
    if (s_net == UI_NET_JOINING) {
        return blink_slow ? (rgb_t){ 0, 0, 255 } : off;
    }
    if (!s_led_enabled) {
        return off;
    }
    if (s_fault && flash) {
        return (rgb_t){ 255, 0, 255 };
    }
    switch (s_air) {
    case UI_AIR_GOOD: return (rgb_t){ 0, 255, 0 };
    case UI_AIR_FAIR: return (rgb_t){ 255, 150, 0 };
    case UI_AIR_POOR: return (rgb_t){ 255, 0, 0 };
    default:          return (rgb_t){ 0, 60, 60 };
    }
}

static void ui_task(void *arg)
{
    uint32_t tick = 0, held = 0, tone_ticks_left = 0;
    bool long_fired = false, tone_active = false;
    rgb_t shown = { 1, 2, 3 };                      /* force the first refresh */
    TickType_t wake = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
        tick++;

        /* --- button: active low, already debounced by R20 / C23 --- */
        if (gpio_get_level(BOARD_PIN_BUTTON) == 0) {
            held++;
            if (held >= LONG_PRESS_TICKS && !long_fired) {
                long_fired = true;
                if (s_cb.long_press != NULL) {
                    s_cb.long_press();
                }
            }
        } else {
            if (held >= 2 && !long_fired) {
                ui_set_led_enabled(!s_led_enabled);
                ui_beep(UI_BEEP_SHORT);
                if (s_cb.short_press != NULL) {
                    s_cb.short_press();
                }
            }
            held = 0;
            long_fired = false;
        }

        /* --- buzzer --- */
        if (tone_ticks_left > 0) {
            tone_ticks_left--;
        }
        if (tone_ticks_left == 0) {
            tone_t tone;
            if (xQueueReceive(s_tones, &tone, 0) == pdTRUE) {
                buzzer_set(tone.freq_hz);
                tone_active = true;
                tone_ticks_left = (tone.ms + TICK_MS - 1) / TICK_MS;
            } else if (tone_active) {
                buzzer_set(0);
                tone_active = false;
            }
        }

        /* --- LED --- */
        rgb_t c = current_colour(tick);
        if (c.r != shown.r || c.g != shown.g || c.b != shown.b) {
            const uint32_t k = CONFIG_ALPINE_AIR_LED_BRIGHTNESS;
            shown = c;
            if (s_strip != NULL) {
                led_strip_set_pixel(s_strip, 0, c.r * k / 255, c.g * k / 255, c.b * k / 255);
                led_strip_refresh(s_strip);
            }
        }
    }
}

void ui_init(const ui_callbacks_t *callbacks)
{
    const gpio_config_t button_cfg = {
        .pin_bit_mask = 1ULL << BOARD_PIN_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    const ledc_timer_config_t timer_cfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = BUZZER_DUTY_RES,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 2700,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel_cfg = {
        .gpio_num = BOARD_PIN_BUZZER,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = BOARD_PIN_LED_DATA,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    nvs_handle_t nvs;
    uint8_t stored = 1;

    if (callbacks != NULL) {
        s_cb = *callbacks;
    }
    if (nvs_open("alpine_air", NVS_READONLY, &nvs) == ESP_OK) {
        (void)nvs_get_u8(nvs, "led", &stored);
        nvs_close(nvs);
    }
    s_led_enabled = (stored != 0);

    gpio_config(&button_cfg);
    ledc_timer_config(&timer_cfg);
    ledc_channel_config(&channel_cfg);
    if (led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip) != ESP_OK) {
        ESP_LOGE(TAG, "status LED driver failed to start");
        s_strip = NULL;
    }
    s_tones = xQueueCreate(16, sizeof(tone_t));
    xTaskCreate(ui_task, "ui", 3072, NULL, 3, NULL);
}

void ui_set_net_state(ui_net_state_t state) { s_net = state; }
void ui_set_air_level(ui_air_level_t level) { s_air = level; }
void ui_set_fault(bool fault)               { s_fault = fault; }
void ui_set_identify(bool on)               { s_identify = on; }
bool ui_led_enabled(void)                   { return s_led_enabled; }

void ui_set_led_enabled(bool enabled)
{
    nvs_handle_t nvs;

    if (enabled == s_led_enabled) {
        return;
    }
    s_led_enabled = enabled;
    if (nvs_open("alpine_air", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_u8(nvs, "led", enabled ? 1 : 0);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}
