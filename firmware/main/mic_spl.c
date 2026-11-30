/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "mic_spl.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#include "aweight.h"
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "mic";

#define BLOCK_SAMPLES   480                     /* 10 ms at 48 kHz */
#define ENERGY_SHIFT    8                       /* keeps a 10 ms block inside 64 bits */

static i2s_chan_handle_t s_rx;
static SemaphoreHandle_t s_lock;
static double s_energy;                         /* sum of squared filter output */
static uint32_t s_samples;
static int32_t s_block[BLOCK_SAMPLES];

static bool read_block(size_t *n_samples)
{
    size_t bytes = 0;
    if (i2s_channel_read(s_rx, s_block, sizeof(s_block), &bytes, pdMS_TO_TICKS(200)) != ESP_OK) {
        return false;
    }
    *n_samples = bytes / sizeof(int32_t);
    return *n_samples > 0;
}

/* A fitted microphone always shows noise of a few hundred counts (24-bit).
 * With the position empty, R14 holds the data line low and every sample is 0. */
static bool microphone_present(void)
{
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    size_t n = 0;

    for (int block = 0; block < 40; block++) {
        if (!read_block(&n)) {
            return false;
        }
        if (block < 15) {
            continue;                           /* start-up time of the microphone */
        }
        for (size_t i = 0; i < n; i++) {
            int32_t s = s_block[i] >> 8;
            lo = (s < lo) ? s : lo;
            hi = (s > hi) ? s : hi;
        }
    }
    ESP_LOGD(TAG, "detection: min %ld, max %ld", (long)lo, (long)hi);
    return (hi > lo) && ((int64_t)hi - (int64_t)lo > 16);
}

static void mic_task(void *arg)
{
    aweight_t filter;
    size_t n = 0;
    uint32_t settle = AWEIGHT_SAMPLE_RATE_HZ;   /* let the filter forget the DC step */

    (void)arg;
    aweight_reset(&filter);
    for (;;) {
        if (!read_block(&n)) {
            continue;
        }
        uint64_t acc = 0;
        for (size_t i = 0; i < n; i++) {
            int64_t y = aweight_process(&filter, s_block[i] >> 8);      /* 24-bit data, left aligned */
            acc += (uint64_t)(y * y) >> ENERGY_SHIFT;
        }
        if (settle > 0) {
            settle = (settle > n) ? settle - (uint32_t)n : 0;
            continue;
        }
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_energy += (double)acc * (double)(1 << ENERGY_SHIFT);
        s_samples += (uint32_t)n;
        xSemaphoreGive(s_lock);
    }
}

bool mic_spl_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AWEIGHT_SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_PIN_I2S_BCLK,
            .ws = BOARD_PIN_I2S_WS,
            .dout = I2S_GPIO_UNUSED,
            .din = BOARD_PIN_I2S_SD,
        },
    };
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;     /* L/R select of both microphones is tied low */

    if (i2s_new_channel(&chan_cfg, NULL, &s_rx) != ESP_OK) {
        ESP_LOGE(TAG, "I2S channel allocation failed");
        return false;
    }
    if (i2s_channel_init_std_mode(s_rx, &std_cfg) != ESP_OK || i2s_channel_enable(s_rx) != ESP_OK) {
        ESP_LOGE(TAG, "I2S start failed");
        i2s_del_channel(s_rx);
        return false;
    }
    if (!microphone_present()) {
        i2s_channel_disable(s_rx);
        i2s_del_channel(s_rx);
        return false;
    }
    s_lock = xSemaphoreCreateMutex();
    xTaskCreate(mic_task, "mic", 4096, NULL, 4, NULL);
    return true;
}

bool mic_spl_take_laeq(float *laeq_dba)
{
    double energy;
    uint32_t samples;

    if (s_lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    energy = s_energy;
    samples = s_samples;
    if (samples >= AWEIGHT_SAMPLE_RATE_HZ / 2) {
        s_energy = 0;
        s_samples = 0;
    }
    xSemaphoreGive(s_lock);
    if (samples < AWEIGHT_SAMPLE_RATE_HZ / 2) {
        return false;
    }

    /* dBFS relative to a full-scale sine, then to dB SPL with the microphone
     * sensitivity: both supported microphones give -26 dBFS at 94 dB SPL. */
    const double full_scale_rms_sq = (double)AWEIGHT_FULL_SCALE * (double)AWEIGHT_FULL_SCALE / 2.0;
    double mean_sq = energy / (double)samples;
    if (mean_sq < 1.0) {
        mean_sq = 1.0;
    }
    double dbfs = 10.0 * log10(mean_sq / full_scale_rms_sq);
    *laeq_dba = (float)(dbfs + 94.0 - (double)CONFIG_ALPINE_AIR_MIC_SENSITIVITY_DBFS
                        + (double)CONFIG_ALPINE_AIR_MIC_OFFSET_TENTH_DB / 10.0);
    return true;
}
