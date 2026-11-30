/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Hardware-independent conversion code for the sensors. Kept free of ESP-IDF
 * includes so it can be unit-tested on a PC (see test/).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sensirion I2C framing (SEN6x, SCD4x, SHT4x) ---------------------- */

uint8_t sensirion_crc8(const uint8_t *data, size_t len);
/* rx holds n_words * 3 bytes (MSB, LSB, CRC). Returns false on a CRC error. */
bool sensirion_unpack_words(const uint8_t *rx, size_t n_words, uint16_t *words);
void sensirion_pack_word(uint16_t word, uint8_t out[3]);

/* ---- SHT4x ------------------------------------------------------------ */

void sht4x_convert(uint16_t raw_t, uint16_t raw_rh, float *temp_c, float *rh_pct);

/* ---- SCD4x ------------------------------------------------------------ */

void scd4x_convert(const uint16_t words[3], float *co2_ppm, float *temp_c, float *rh_pct);
/* Variant word from get_sensor_variant (0x202F). Returns "SCD40", "SCD41", "SCD43" or "SCD4x". */
const char *scd4x_variant_name(uint16_t variant_word);

/* ---- SEN6x ------------------------------------------------------------ */

typedef enum {
    SEN6X_MODEL_UNKNOWN = 0,
    SEN6X_MODEL_SEN62,
    SEN6X_MODEL_SEN63C,
    SEN6X_MODEL_SEN65,
    SEN6X_MODEL_SEN66,
    SEN6X_MODEL_SEN68,
    SEN6X_MODEL_SEN69C,
} sen6x_model_t;

typedef struct {
    sen6x_model_t model;
    const char *name;
    uint16_t read_cmd;      /* "read measured values" command of this model */
    uint8_t n_words;
    bool has_voc_nox, has_co2, has_hcho;
} sen6x_model_info_t;

/* Values the model does not measure, or that are not ready yet, are NAN. */
typedef struct {
    float pm1, pm2_5, pm4, pm10;   /* ug/m3 */
    float rh_pct, temp_c;
    float voc_index, nox_index;
    float co2_ppm;
    float hcho_ppb;
} sen6x_data_t;

/* Look up a model from the product name string the sensor reports. NULL if unknown. */
const sen6x_model_info_t *sen6x_model_from_name(const char *product_name);
void sen6x_decode(const sen6x_model_info_t *info, const uint16_t *words, sen6x_data_t *out);

/* ---- BMP280 / BME280 -------------------------------------------------- */

#define BMX280_CHIP_ID_BMP280 0x58
#define BMX280_CHIP_ID_BME280 0x60

typedef struct {
    uint16_t dig_T1; int16_t dig_T2, dig_T3;
    uint16_t dig_P1; int16_t dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
    uint8_t dig_H1; int16_t dig_H2; uint8_t dig_H3; int16_t dig_H4, dig_H5; int8_t dig_H6;
} bmx280_calib_t;

/* tp: the 24 (or 26) bytes read from register 0x88. */
void bmx280_parse_calib_tp(const uint8_t *tp, bmx280_calib_t *c);
/* h1: register 0xA1; h: the 7 bytes read from register 0xE1 (BME280 only). */
void bmx280_parse_calib_h(uint8_t h1, const uint8_t *h, bmx280_calib_t *c);
/* raw: bytes from register 0xF7 (6 for BMP280, 8 for BME280). rh_pct may be NULL. */
void bmx280_compensate(const bmx280_calib_t *c, const uint8_t *raw, bool has_humidity,
                       float *temp_c, float *pressure_pa, float *rh_pct);

#ifdef __cplusplus
}
#endif
