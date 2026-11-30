/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "i2c_bus.h"

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sensor_math.h"

static const char *TAG = "i2c";

static i2c_master_bus_handle_t s_bus;

void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

esp_err_t i2c_bus_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_PIN_I2C_SDA,
        .scl_io_num = BOARD_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = false,      /* R12 / R13 on the board */
    };
    return i2c_new_master_bus(&cfg, &s_bus);
}

bool i2c_bus_probe(uint8_t addr)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        if (i2c_master_probe(s_bus, addr, 50) == ESP_OK) {
            return true;
        }
        delay_ms(20);
    }
    return false;
}

esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *dev)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = BOARD_I2C_FREQ_HZ,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, dev);
}

void i2c_bus_log_unknown(const uint8_t *known, size_t n_known)
{
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        bool is_known = false;
        for (size_t i = 0; i < n_known; i++) {
            is_known = is_known || (known[i] == addr);
        }
        if (!is_known && i2c_master_probe(s_bus, addr, 20) == ESP_OK) {
            ESP_LOGW(TAG, "device at 0x%02X is not supported by this firmware (extra I2C header?)", addr);
        }
    }
}

esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, I2C_BUS_TIMEOUT_MS);
}

esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    const uint8_t tx[2] = { reg, value };
    return i2c_master_transmit(dev, tx, sizeof(tx), I2C_BUS_TIMEOUT_MS);
}

esp_err_t sensirion_cmd(i2c_master_dev_handle_t dev, uint16_t cmd)
{
    const uint8_t tx[2] = { (uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF) };
    return i2c_master_transmit(dev, tx, sizeof(tx), I2C_BUS_TIMEOUT_MS);
}

esp_err_t sensirion_cmd_arg(i2c_master_dev_handle_t dev, uint16_t cmd, uint16_t arg)
{
    uint8_t tx[5] = { (uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF) };
    sensirion_pack_word(arg, &tx[2]);
    return i2c_master_transmit(dev, tx, sizeof(tx), I2C_BUS_TIMEOUT_MS);
}

esp_err_t sensirion_query(i2c_master_dev_handle_t dev, uint16_t cmd, uint32_t wait_ms,
                          uint16_t *words, size_t n_words)
{
    uint8_t rx[16 * 3];
    ESP_RETURN_ON_FALSE(n_words <= 16, ESP_ERR_INVALID_ARG, TAG, "too many words");
    esp_err_t err = sensirion_cmd(dev, cmd);
    if (err != ESP_OK) {
        return err;
    }
    delay_ms(wait_ms);
    err = i2c_master_receive(dev, rx, n_words * 3, I2C_BUS_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    return sensirion_unpack_words(rx, n_words, words) ? ESP_OK : ESP_ERR_INVALID_CRC;
}
