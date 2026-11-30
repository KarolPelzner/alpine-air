/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "ld2410.h"

#include <string.h>

#include "board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ld2410_parser.h"

static const char *TAG = "radar";

#define RADAR_UART          UART_NUM_1
#define STALE_TICKS         pdMS_TO_TICKS(3000)

static ld2410_parser_t s_parser;
static ld2410_presence_cb_t s_cb;
static volatile bool s_present;
static volatile uint16_t s_distance_cm;
static volatile TickType_t s_last_frame;

/* Read bytes until a frame of the wanted kind arrives or the time is up. */
static bool wait_frame(ld2410_frame_t kind, uint32_t timeout_ms)
{
    uint8_t buf[64];
    TickType_t start = xTaskGetTickCount();

    while ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms)) {
        int n = uart_read_bytes(RADAR_UART, buf, sizeof(buf), pdMS_TO_TICKS(50));
        for (int i = 0; i < n; i++) {
            if (ld2410_parser_feed(&s_parser, buf[i]) == kind) {
                return true;
            }
        }
    }
    return false;
}

/* Send a command and wait for its acknowledge. The reply payload stays in s_parser. */
static bool command(uint16_t cmd, const uint8_t *value, size_t value_len)
{
    uint8_t frame[24];
    size_t n = ld2410_build_command(cmd, value, value_len, frame, sizeof(frame));

    uart_write_bytes(RADAR_UART, frame, n);
    for (int tries = 0; tries < 4; tries++) {
        if (!wait_frame(LD2410_FRAME_ACK, 300)) {
            return false;
        }
        /* payload: command | 0x0100 (little endian), status (2 bytes, 0 = ok), data */
        if (s_parser.len >= 4 && s_parser.payload[0] == (uint8_t)(cmd & 0xFF) && s_parser.payload[1] == 0x01) {
            return s_parser.payload[2] == 0 && s_parser.payload[3] == 0;
        }
    }
    return false;
}

static bool enter_config(void)
{
    const uint8_t value[2] = { 0x01, 0x00 };
    return command(LD2410_CMD_ENABLE_CONFIG, value, sizeof(value));
}

static void log_firmware_version(void)
{
    if (enter_config()) {
        if (command(LD2410_CMD_READ_FIRMWARE, NULL, 0) && s_parser.len >= 12) {
            const uint8_t *p = s_parser.payload;
            ESP_LOGI(TAG, "LD2410 firmware V%u.%02X.%02X%02X%02X%02X", p[7], p[6], p[11], p[10], p[9], p[8]);
        }
    }
    /* Always leave configuration mode, otherwise the radar stops reporting. */
    if (!command(LD2410_CMD_END_CONFIG, NULL, 0)) {
        (void)command(LD2410_CMD_END_CONFIG, NULL, 0);
    }
}

static void set_presence(bool present, uint16_t distance_cm)
{
    bool changed = (present != s_present);
    s_present = present;
    s_distance_cm = distance_cm;
    if (changed && s_cb != NULL) {
        s_cb(present);
    }
}

static void radar_task(void *arg)
{
    uint8_t buf[64];
    ld2410_target_t target;

    (void)arg;
    for (;;) {
        int n = uart_read_bytes(RADAR_UART, buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            if (ld2410_parser_feed(&s_parser, buf[i]) == LD2410_FRAME_DATA &&
                ld2410_decode_target(s_parser.payload, s_parser.len, &target)) {
                s_last_frame = xTaskGetTickCount();
                set_presence(target.moving || target.stationary, target.detection_distance_cm);
            }
        }
        if (!ld2410_healthy()) {
            /* No serial data: fall back to the radar's OUT pin. */
            set_presence(gpio_get_level(BOARD_PIN_RADAR_OUT) != 0, 0);
        }
    }
}

bool ld2410_init(ld2410_presence_cb_t on_change)
{
    const uart_config_t cfg = {
        .baud_rate = BOARD_RADAR_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    const gpio_config_t out_cfg = {
        .pin_bit_mask = 1ULL << BOARD_PIN_RADAR_OUT,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,       /* defined level with the socket empty */
    };

    s_cb = on_change;
    gpio_config(&out_cfg);
    if (uart_driver_install(RADAR_UART, 1024, 0, 0, NULL, 0) != ESP_OK ||
        uart_param_config(RADAR_UART, &cfg) != ESP_OK ||
        uart_set_pin(RADAR_UART, BOARD_PIN_RADAR_TX, BOARD_PIN_RADAR_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGE(TAG, "UART setup failed");
        return false;
    }
    ld2410_parser_reset(&s_parser);

    /* The radar reports about ten times a second without being asked. If it
     * is silent it may have been left in configuration mode, so also try a
     * command before giving up. */
    bool found = wait_frame(LD2410_FRAME_DATA, 1500);
    if (!found) {
        found = enter_config();
    }
    if (!found) {
        uart_driver_delete(RADAR_UART);
        gpio_reset_pin(BOARD_PIN_RADAR_TX);
        return false;
    }
    log_firmware_version();
    s_last_frame = xTaskGetTickCount();
    xTaskCreate(radar_task, "radar", 3072, NULL, 4, NULL);
    return true;
}

bool ld2410_present(void)
{
    return s_present;
}

uint16_t ld2410_distance_cm(void)
{
    return s_distance_cm;
}

bool ld2410_healthy(void)
{
    return (xTaskGetTickCount() - s_last_frame) < STALE_TICKS;
}
