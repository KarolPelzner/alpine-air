/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "sensors.h"

#include <math.h>
#include <string.h>

#include "board.h"
#include "esp_check.h"
#include "esp_log.h"
#include "i2c_bus.h"

static const char *TAG = "sensors";

/* ---- SEN6x ------------------------------------------------------------ */

#define SEN6X_CMD_START         0x0021
#define SEN6X_CMD_STOP          0x0104
#define SEN6X_CMD_PRODUCT_NAME  0xD014

static i2c_master_dev_handle_t s_sen;
static const sen6x_model_info_t *s_sen_info;

esp_err_t sen6x_init(const sen6x_model_info_t **info, char product_name[33])
{
    uint16_t w[16];

    ESP_RETURN_ON_ERROR(i2c_bus_add_device(BOARD_ADDR_SEN6X, &s_sen), TAG, "SEN6x: add device");
    /* After an MCU-only reset the sensor is still measuring and refuses most
     * commands, so stop it first. The result does not matter. */
    (void)sensirion_cmd(s_sen, SEN6X_CMD_STOP);
    delay_ms(1400);

    ESP_RETURN_ON_ERROR(sensirion_query(s_sen, SEN6X_CMD_PRODUCT_NAME, 20, w, 16), TAG, "SEN6x: product name");
    for (int i = 0; i < 16; i++) {
        product_name[2 * i] = (char)(w[i] >> 8);
        product_name[2 * i + 1] = (char)(w[i] & 0xFF);
    }
    product_name[32] = '\0';

    s_sen_info = sen6x_model_from_name(product_name);
    ESP_RETURN_ON_FALSE(s_sen_info != NULL, ESP_ERR_NOT_SUPPORTED, TAG,
                        "SEN6x: unknown product \"%s\"", product_name);
    ESP_RETURN_ON_ERROR(sensirion_cmd(s_sen, SEN6X_CMD_START), TAG, "SEN6x: start");
    delay_ms(50);
    *info = s_sen_info;
    return ESP_OK;
}

esp_err_t sen6x_read(sen6x_data_t *out)
{
    uint16_t w[16];
    esp_err_t err = sensirion_query(s_sen, s_sen_info->read_cmd, 20, w, s_sen_info->n_words);
    if (err == ESP_OK) {
        sen6x_decode(s_sen_info, w, out);
    }
    return err;
}

/* ---- SCD4x ------------------------------------------------------------ */

#define SCD4X_CMD_START_PERIODIC    0x21B1
#define SCD4X_CMD_STOP_PERIODIC     0x3F86
#define SCD4X_CMD_READ_MEASUREMENT  0xEC05
#define SCD4X_CMD_DATA_READY        0xE4B8
#define SCD4X_CMD_SENSOR_VARIANT    0x202F
#define SCD4X_CMD_AMBIENT_PRESSURE  0xE000

static i2c_master_dev_handle_t s_scd;

esp_err_t scd4x_init(const char **variant)
{
    uint16_t w;

    ESP_RETURN_ON_ERROR(i2c_bus_add_device(BOARD_ADDR_SCD4X, &s_scd), TAG, "SCD4x: add device");
    /* Same reason as for the SEN6x: leave periodic mode before talking to it. */
    (void)sensirion_cmd(s_scd, SCD4X_CMD_STOP_PERIODIC);
    delay_ms(500);

    /* Older SCD40 / SCD41 firmware does not know this command; that is not an error. */
    *variant = (sensirion_query(s_scd, SCD4X_CMD_SENSOR_VARIANT, 1, &w, 1) == ESP_OK)
               ? scd4x_variant_name(w) : "SCD4x";
    ESP_RETURN_ON_ERROR(sensirion_cmd(s_scd, SCD4X_CMD_START_PERIODIC), TAG, "SCD4x: start");
    return ESP_OK;
}

esp_err_t scd4x_read(float *co2_ppm, float *temp_c, float *rh_pct)
{
    uint16_t w[3];
    esp_err_t err = sensirion_query(s_scd, SCD4X_CMD_DATA_READY, 1, w, 1);
    if (err != ESP_OK) {
        return err;
    }
    if ((w[0] & 0x07FF) == 0) {
        return ESP_ERR_NOT_FINISHED;
    }
    err = sensirion_query(s_scd, SCD4X_CMD_READ_MEASUREMENT, 1, w, 3);
    if (err == ESP_OK) {
        scd4x_convert(w, co2_ppm, temp_c, rh_pct);
    }
    return err;
}

esp_err_t scd4x_set_ambient_pressure(float pressure_hpa)
{
    if (!(pressure_hpa > 700.0f && pressure_hpa < 1200.0f)) {
        return ESP_ERR_INVALID_ARG;
    }
    return sensirion_cmd_arg(s_scd, SCD4X_CMD_AMBIENT_PRESSURE, (uint16_t)lroundf(pressure_hpa));
}

/* ---- SHT4x ------------------------------------------------------------ */

#define SHT4X_CMD_MEASURE_HIGH  0xFD
#define SHT4X_CMD_SERIAL        0x89
#define SHT4X_CMD_SOFT_RESET    0x94

static i2c_master_dev_handle_t s_sht;

static esp_err_t sht4x_xfer(uint8_t cmd, uint32_t wait_ms, uint16_t words[2])
{
    uint8_t rx[6];
    esp_err_t err = i2c_master_transmit(s_sht, &cmd, 1, I2C_BUS_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    delay_ms(wait_ms);
    err = i2c_master_receive(s_sht, rx, sizeof(rx), I2C_BUS_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }
    return sensirion_unpack_words(rx, 2, words) ? ESP_OK : ESP_ERR_INVALID_CRC;
}

esp_err_t sht4x_init(void)
{
    uint16_t serial[2];
    const uint8_t reset = SHT4X_CMD_SOFT_RESET;

    ESP_RETURN_ON_ERROR(i2c_bus_add_device(BOARD_ADDR_SHT4X, &s_sht), TAG, "SHT4x: add device");
    (void)i2c_master_transmit(s_sht, &reset, 1, I2C_BUS_TIMEOUT_MS);
    delay_ms(2);
    /* The serial number read doubles as the check that this really is an SHT4x. */
    ESP_RETURN_ON_ERROR(sht4x_xfer(SHT4X_CMD_SERIAL, 2, serial), TAG, "SHT4x: serial number");
    return ESP_OK;
}

esp_err_t sht4x_read(float *temp_c, float *rh_pct)
{
    uint16_t w[2];
    esp_err_t err = sht4x_xfer(SHT4X_CMD_MEASURE_HIGH, 10, w);
    if (err == ESP_OK) {
        sht4x_convert(w[0], w[1], temp_c, rh_pct);
    }
    return err;
}

/* ---- BMP280 / BME280 -------------------------------------------------- */

#define BMX280_REG_CALIB_TP 0x88
#define BMX280_REG_CALIB_H1 0xA1
#define BMX280_REG_ID       0xD0
#define BMX280_REG_RESET    0xE0
#define BMX280_REG_CALIB_H2 0xE1
#define BMX280_REG_CTRL_HUM 0xF2
#define BMX280_REG_CTRL     0xF4
#define BMX280_REG_CONFIG   0xF5
#define BMX280_REG_DATA     0xF7

static i2c_master_dev_handle_t s_bmx;
static bmx280_calib_t s_bmx_calib;
static bool s_bmx_humidity;

esp_err_t bmx280_init(uint8_t addr, bool *has_humidity)
{
    uint8_t id = 0, buf[24];

    ESP_RETURN_ON_ERROR(i2c_bus_add_device(addr, &s_bmx), TAG, "BMx280: add device");
    ESP_RETURN_ON_ERROR(i2c_reg_read(s_bmx, BMX280_REG_ID, &id, 1), TAG, "BMx280: chip id");
    if (id == BMX280_CHIP_ID_BME280) {
        s_bmx_humidity = true;
    } else if (id == BMX280_CHIP_ID_BMP280 || id == 0x56 || id == 0x57) {
        s_bmx_humidity = false;
    } else {
        ESP_LOGW(TAG, "device at 0x%02X has chip id 0x%02X: neither BMP280 nor BME280", addr, id);
        return ESP_ERR_NOT_SUPPORTED;
    }

    ESP_RETURN_ON_ERROR(i2c_reg_write(s_bmx, BMX280_REG_RESET, 0xB6), TAG, "BMx280: reset");
    delay_ms(10);
    ESP_RETURN_ON_ERROR(i2c_reg_read(s_bmx, BMX280_REG_CALIB_TP, buf, 24), TAG, "BMx280: calibration");
    bmx280_parse_calib_tp(buf, &s_bmx_calib);
    if (s_bmx_humidity) {
        uint8_t h1 = 0;
        ESP_RETURN_ON_ERROR(i2c_reg_read(s_bmx, BMX280_REG_CALIB_H1, &h1, 1), TAG, "BME280: calibration H1");
        ESP_RETURN_ON_ERROR(i2c_reg_read(s_bmx, BMX280_REG_CALIB_H2, buf, 7), TAG, "BME280: calibration H2");
        bmx280_parse_calib_h(h1, buf, &s_bmx_calib);
        /* humidity oversampling x1; takes effect with the next write to CTRL */
        ESP_RETURN_ON_ERROR(i2c_reg_write(s_bmx, BMX280_REG_CTRL_HUM, 0x01), TAG, "BME280: ctrl_hum");
    }
    /* standby 500 ms, IIR filter 16  |  temperature x2, pressure x16, normal mode */
    ESP_RETURN_ON_ERROR(i2c_reg_write(s_bmx, BMX280_REG_CONFIG, 0x90), TAG, "BMx280: config");
    ESP_RETURN_ON_ERROR(i2c_reg_write(s_bmx, BMX280_REG_CTRL, 0x57), TAG, "BMx280: ctrl_meas");
    *has_humidity = s_bmx_humidity;
    return ESP_OK;
}

esp_err_t bmx280_read(float *temp_c, float *pressure_pa, float *rh_pct)
{
    uint8_t raw[8] = { 0 };
    esp_err_t err = i2c_reg_read(s_bmx, BMX280_REG_DATA, raw, s_bmx_humidity ? 8 : 6);
    if (err != ESP_OK) {
        return err;
    }
    /* 0x80000 is the reset value: no conversion has finished yet */
    if (raw[0] == 0x80 && raw[1] == 0x00 && (raw[2] & 0xF0) == 0x00) {
        return ESP_ERR_NOT_FINISHED;
    }
    bmx280_compensate(&s_bmx_calib, raw, s_bmx_humidity, temp_c, pressure_pa, rh_pct);
    return ESP_OK;
}
