/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Drivers for the I2C sensors. Every *_init() expects that i2c_bus_probe()
 * already found the device; it identifies the part and starts measuring.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "sensor_math.h"

/* Sensirion SEN6x (J2). On success *info describes the detected model. */
esp_err_t sen6x_init(const sen6x_model_info_t **info, char product_name[33]);
esp_err_t sen6x_read(sen6x_data_t *out);

/* Sensirion SCD40 / SCD41 / SCD43 (U5 or J11) */
esp_err_t scd4x_init(const char **variant);
/* ESP_ERR_NOT_FINISHED while no new sample is ready (one every 5 s). */
esp_err_t scd4x_read(float *co2_ppm, float *temp_c, float *rh_pct);
/* Pressure compensation; may be called while measuring. */
esp_err_t scd4x_set_ambient_pressure(float pressure_hpa);

/* Sensirion SHT4x (U6 or J15) */
esp_err_t sht4x_init(void);
esp_err_t sht4x_read(float *temp_c, float *rh_pct);

/* Bosch BMP280 or BME280 (U7 or J12). */
esp_err_t bmx280_init(uint8_t addr, bool *has_humidity);
/* rh_pct is NAN on a BMP280. */
esp_err_t bmx280_read(float *temp_c, float *pressure_pa, float *rh_pct);
