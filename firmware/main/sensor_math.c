/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "sensor_math.h"

#include <math.h>
#include <string.h>

/* ---- Sensirion -------------------------------------------------------- */

uint8_t sensirion_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;                       /* polynomial 0x31, init 0xFF */
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

bool sensirion_unpack_words(const uint8_t *rx, size_t n_words, uint16_t *words)
{
    for (size_t i = 0; i < n_words; i++) {
        const uint8_t *p = rx + 3 * i;
        if (sensirion_crc8(p, 2) != p[2]) {
            return false;
        }
        words[i] = (uint16_t)((p[0] << 8) | p[1]);
    }
    return true;
}

void sensirion_pack_word(uint16_t word, uint8_t out[3])
{
    out[0] = (uint8_t)(word >> 8);
    out[1] = (uint8_t)(word & 0xFF);
    out[2] = sensirion_crc8(out, 2);
}

/* ---- SHT4x ------------------------------------------------------------ */

void sht4x_convert(uint16_t raw_t, uint16_t raw_rh, float *temp_c, float *rh_pct)
{
    float rh = -6.0f + 125.0f * (float)raw_rh / 65535.0f;
    if (rh < 0.0f) {
        rh = 0.0f;
    } else if (rh > 100.0f) {
        rh = 100.0f;
    }
    *temp_c = -45.0f + 175.0f * (float)raw_t / 65535.0f;
    *rh_pct = rh;
}

/* ---- SCD4x ------------------------------------------------------------ */

void scd4x_convert(const uint16_t words[3], float *co2_ppm, float *temp_c, float *rh_pct)
{
    *co2_ppm = (float)words[0];
    *temp_c = -45.0f + 175.0f * (float)words[1] / 65535.0f;
    *rh_pct = 100.0f * (float)words[2] / 65535.0f;
}

const char *scd4x_variant_name(uint16_t variant_word)
{
    switch (variant_word & 0xF000) {
    case 0x0000: return "SCD40";
    case 0x1000: return "SCD41";
    case 0x5000: return "SCD43";
    default:     return "SCD4x";
    }
}

/* ---- SEN6x ------------------------------------------------------------ */

static const sen6x_model_info_t k_sen6x_models[] = {
    /* SEN62 and SEN69C: commands taken from the datasheet, not tested on hardware. */
    { SEN6X_MODEL_SEN62,  "SEN62",  0x04A3, 6,  false, false, false },
    { SEN6X_MODEL_SEN63C, "SEN63C", 0x0471, 7,  false, true,  false },
    { SEN6X_MODEL_SEN65,  "SEN65",  0x0446, 8,  true,  false, false },
    { SEN6X_MODEL_SEN66,  "SEN66",  0x0300, 9,  true,  true,  false },
    { SEN6X_MODEL_SEN68,  "SEN68",  0x0467, 9,  true,  false, true  },
    { SEN6X_MODEL_SEN69C, "SEN69C", 0x04B5, 10, true,  true,  true  },
};

const sen6x_model_info_t *sen6x_model_from_name(const char *product_name)
{
    const sen6x_model_info_t *best = NULL;
    size_t best_len = 0;
    for (size_t i = 0; i < sizeof(k_sen6x_models) / sizeof(k_sen6x_models[0]); i++) {
        size_t n = strlen(k_sen6x_models[i].name);
        /* longest prefix wins, so "SEN63C" is not taken for a shorter name */
        if (strncmp(product_name, k_sen6x_models[i].name, n) == 0 && n > best_len) {
            best = &k_sen6x_models[i];
            best_len = n;
        }
    }
    return best;
}

static float sen_u16(uint16_t w, float scale)
{
    return (w == 0xFFFF) ? NAN : (float)w / scale;
}

static float sen_i16(uint16_t w, float scale)
{
    return (w == 0x7FFF) ? NAN : (float)(int16_t)w / scale;
}

void sen6x_decode(const sen6x_model_info_t *info, const uint16_t *words, sen6x_data_t *out)
{
    size_t i = 0;
    out->pm1 = sen_u16(words[i++], 10.0f);
    out->pm2_5 = sen_u16(words[i++], 10.0f);
    out->pm4 = sen_u16(words[i++], 10.0f);
    out->pm10 = sen_u16(words[i++], 10.0f);
    out->rh_pct = sen_i16(words[i++], 100.0f);
    out->temp_c = sen_i16(words[i++], 200.0f);
    out->voc_index = NAN;
    out->nox_index = NAN;
    out->hcho_ppb = NAN;
    out->co2_ppm = NAN;
    if (info->has_voc_nox) {
        out->voc_index = sen_i16(words[i++], 10.0f);
        out->nox_index = sen_i16(words[i++], 10.0f);
    }
    if (info->has_hcho) {
        out->hcho_ppb = sen_u16(words[i++], 10.0f);
    }
    if (info->has_co2) {
        out->co2_ppm = sen_u16(words[i++], 1.0f);
    }
}

/* ---- BMP280 / BME280 -------------------------------------------------- */

static uint16_t le_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t le_i16(const uint8_t *p) { return (int16_t)le_u16(p); }

void bmx280_parse_calib_tp(const uint8_t *tp, bmx280_calib_t *c)
{
    c->dig_T1 = le_u16(tp + 0);
    c->dig_T2 = le_i16(tp + 2);
    c->dig_T3 = le_i16(tp + 4);
    c->dig_P1 = le_u16(tp + 6);
    c->dig_P2 = le_i16(tp + 8);
    c->dig_P3 = le_i16(tp + 10);
    c->dig_P4 = le_i16(tp + 12);
    c->dig_P5 = le_i16(tp + 14);
    c->dig_P6 = le_i16(tp + 16);
    c->dig_P7 = le_i16(tp + 18);
    c->dig_P8 = le_i16(tp + 20);
    c->dig_P9 = le_i16(tp + 22);
}

void bmx280_parse_calib_h(uint8_t h1, const uint8_t *h, bmx280_calib_t *c)
{
    c->dig_H1 = h1;
    c->dig_H2 = le_i16(h + 0);
    c->dig_H3 = h[2];
    c->dig_H4 = (int16_t)(((int8_t)h[3] * 16) | (h[4] & 0x0F));
    c->dig_H5 = (int16_t)(((int8_t)h[5] * 16) | (h[4] >> 4));
    c->dig_H6 = (int8_t)h[6];
}

void bmx280_compensate(const bmx280_calib_t *c, const uint8_t *raw, bool has_humidity,
                       float *temp_c, float *pressure_pa, float *rh_pct)
{
    /* Floating-point formulas from the Bosch BMP280 / BME280 datasheets. */
    int32_t adc_p = ((int32_t)raw[0] << 12) | ((int32_t)raw[1] << 4) | (raw[2] >> 4);
    int32_t adc_t = ((int32_t)raw[3] << 12) | ((int32_t)raw[4] << 4) | (raw[5] >> 4);

    double v1 = ((double)adc_t / 16384.0 - (double)c->dig_T1 / 1024.0) * (double)c->dig_T2;
    double v2 = ((double)adc_t / 131072.0 - (double)c->dig_T1 / 8192.0);
    v2 = v2 * v2 * (double)c->dig_T3;
    double t_fine = v1 + v2;
    *temp_c = (float)(t_fine / 5120.0);

    v1 = t_fine / 2.0 - 64000.0;
    v2 = v1 * v1 * (double)c->dig_P6 / 32768.0;
    v2 = v2 + v1 * (double)c->dig_P5 * 2.0;
    v2 = v2 / 4.0 + (double)c->dig_P4 * 65536.0;
    v1 = ((double)c->dig_P3 * v1 * v1 / 524288.0 + (double)c->dig_P2 * v1) / 524288.0;
    v1 = (1.0 + v1 / 32768.0) * (double)c->dig_P1;
    if (v1 == 0.0) {
        *pressure_pa = NAN;
    } else {
        double p = 1048576.0 - (double)adc_p;
        p = (p - v2 / 4096.0) * 6250.0 / v1;
        v1 = (double)c->dig_P9 * p * p / 2147483648.0;
        v2 = p * (double)c->dig_P8 / 32768.0;
        *pressure_pa = (float)(p + (v1 + v2 + (double)c->dig_P7) / 16.0);
    }

    if (rh_pct != NULL) {
        if (!has_humidity) {
            *rh_pct = NAN;
        } else {
            int32_t adc_h = ((int32_t)raw[6] << 8) | raw[7];
            double h = t_fine - 76800.0;
            h = ((double)adc_h - ((double)c->dig_H4 * 64.0 + (double)c->dig_H5 / 16384.0 * h)) *
                ((double)c->dig_H2 / 65536.0 *
                 (1.0 + (double)c->dig_H6 / 67108864.0 * h * (1.0 + (double)c->dig_H3 / 67108864.0 * h)));
            h = h * (1.0 - (double)c->dig_H1 * h / 524288.0);
            if (h > 100.0) {
                h = 100.0;
            } else if (h < 0.0) {
                h = 0.0;
            }
            *rh_pct = (float)h;
        }
    }
}
