/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#define I2C_BUS_TIMEOUT_MS 100

esp_err_t i2c_bus_init(void);
/* True if a device acknowledges the address (three attempts). */
bool i2c_bus_probe(uint8_t addr);
esp_err_t i2c_bus_add_device(uint8_t addr, i2c_master_dev_handle_t *dev);
/* Log every responding address that is not in the list of known ones. */
void i2c_bus_log_unknown(const uint8_t *known, size_t n_known);

/* Delay that is never shorter than requested, whatever the tick rate. */
void delay_ms(uint32_t ms);

/* Plain register access (BMP280 / BME280) */
esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value);

/* Sensirion 16-bit command protocol (SEN6x, SCD4x) */
esp_err_t sensirion_cmd(i2c_master_dev_handle_t dev, uint16_t cmd);
esp_err_t sensirion_cmd_arg(i2c_master_dev_handle_t dev, uint16_t cmd, uint16_t arg);
/* Send a command, wait, then read n_words CRC-protected words (n_words <= 16). */
esp_err_t sensirion_query(i2c_master_dev_handle_t dev, uint16_t cmd, uint32_t wait_ms,
                          uint16_t *words, size_t n_words);
