/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * PC-side unit tests for the hardware-independent firmware code.
 *     make -C firmware/test        (needs only gcc)
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "aweight.h"
#include "ld2410_parser.h"
#include "sensor_math.h"

static int g_fail;

#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            g_fail++;                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);     \
            printf(__VA_ARGS__);                            \
            printf("\n");                                   \
        }                                                   \
    } while (0)
#define NEAR(a, b, tol) (fabs((double)(a) - (double)(b)) <= (tol))

static void test_sensirion(void)
{
    const uint8_t beef[2] = { 0xBE, 0xEF };
    CHECK(sensirion_crc8(beef, 2) == 0x92, "CRC of 0xBEEF must be 0x92 (Sensirion datasheets)");

    uint8_t rx[6];
    uint16_t w[2];
    sensirion_pack_word(0x1234, rx);
    sensirion_pack_word(0xABCD, rx + 3);
    CHECK(sensirion_unpack_words(rx, 2, w) && w[0] == 0x1234 && w[1] == 0xABCD, "pack/unpack round trip");
    rx[4] ^= 0x01;
    CHECK(!sensirion_unpack_words(rx, 2, w), "corrupted word must fail the CRC");

    float t, rh;
    sht4x_convert(0, 0, &t, &rh);
    CHECK(NEAR(t, -45.0, 1e-3) && NEAR(rh, 0.0, 1e-3), "SHT4x lower end (RH clamps at 0)");
    sht4x_convert(0x6666, 0x8000, &t, &rh);     /* 0x6666 = 26214, 0x8000 = 32768 */
    CHECK(NEAR(t, -45.0 + 175.0 * 26214 / 65535.0, 1e-3), "SHT4x temperature");
    CHECK(NEAR(rh, -6.0 + 125.0 * 32768 / 65535.0, 1e-3), "SHT4x humidity");

    /* Example from the SCD4x datasheet: 500 ppm, 25 degC, 37 %RH */
    const uint16_t scd[3] = { 0x01F4, 0x6667, 0x5EB9 };
    float co2;
    scd4x_convert(scd, &co2, &t, &rh);
    CHECK(NEAR(co2, 500, 0.01) && NEAR(t, 25.0, 0.01) && NEAR(rh, 37.0, 0.01),
          "SCD4x datasheet example, got %.1f ppm %.2f C %.2f %%", co2, t, rh);
    CHECK(strcmp(scd4x_variant_name(0x1440), "SCD41") == 0, "SCD41 variant");
    CHECK(strcmp(scd4x_variant_name(0x5441), "SCD43") == 0, "SCD43 variant");
}

static void test_sen6x(void)
{
    const sen6x_model_info_t *m = sen6x_model_from_name("SEN68");
    CHECK(m != NULL && m->model == SEN6X_MODEL_SEN68 && m->n_words == 9, "SEN68 lookup");
    CHECK(sen6x_model_from_name("SEN63C")->model == SEN6X_MODEL_SEN63C, "SEN63C lookup");
    CHECK(sen6x_model_from_name("SEN66")->read_cmd == 0x0300, "SEN66 read command");
    CHECK(sen6x_model_from_name("SPS30") == NULL, "unknown product name");

    /* PM1 1.2, PM2.5 3.4, PM4 5.6, PM10 7.8 ug/m3, 45.67 %RH, 21.5 C, VOC 100.0, NOx unknown, HCHO 12.3 ppb */
    const uint16_t w[9] = { 12, 34, 56, 78, 4567, 4300, 1000, 0x7FFF, 123 };
    sen6x_data_t d;
    sen6x_decode(m, w, &d);
    CHECK(NEAR(d.pm1, 1.2, 1e-4) && NEAR(d.pm2_5, 3.4, 1e-4) && NEAR(d.pm4, 5.6, 1e-4) && NEAR(d.pm10, 7.8, 1e-4), "SEN68 PM");
    CHECK(NEAR(d.rh_pct, 45.67, 1e-3) && NEAR(d.temp_c, 21.5, 1e-3), "SEN68 T/RH");
    CHECK(NEAR(d.voc_index, 100.0, 1e-3) && isnan(d.nox_index), "SEN68 VOC / unknown NOx");
    CHECK(NEAR(d.hcho_ppb, 12.3, 1e-3) && isnan(d.co2_ppm), "SEN68 HCHO, no CO2");

    const uint16_t w66[9] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x7FFF, (uint16_t)-1000, 10, 10, 812 };
    sen6x_decode(sen6x_model_from_name("SEN66"), w66, &d);
    CHECK(isnan(d.pm2_5) && isnan(d.rh_pct) && NEAR(d.temp_c, -5.0, 1e-3), "SEN66 unknown values and negative T");
    CHECK(NEAR(d.co2_ppm, 812, 1e-3) && isnan(d.hcho_ppb), "SEN66 CO2");
}

static void test_bmx280(void)
{
    /* Worked example from the BMP280 datasheet (section 3.12) */
    bmx280_calib_t c = {
        .dig_T1 = 27504, .dig_T2 = 26435, .dig_T3 = -1000,
        .dig_P1 = 36477, .dig_P2 = -10685, .dig_P3 = 3024, .dig_P4 = 2855, .dig_P5 = 140,
        .dig_P6 = -7, .dig_P7 = 15500, .dig_P8 = -14600, .dig_P9 = 6000,
    };
    const uint32_t adc_t = 519888, adc_p = 415148;
    const uint8_t raw[6] = {
        (uint8_t)(adc_p >> 12), (uint8_t)(adc_p >> 4), (uint8_t)(adc_p << 4),
        (uint8_t)(adc_t >> 12), (uint8_t)(adc_t >> 4), (uint8_t)(adc_t << 4),
    };
    float t, p, rh;
    bmx280_compensate(&c, raw, false, &t, &p, &rh);
    CHECK(NEAR(t, 25.08, 0.01), "BMP280 temperature %.3f", t);
    CHECK(NEAR(p, 100653.27, 1.0), "BMP280 pressure %.2f", p);
    CHECK(isnan(rh), "BMP280 has no humidity");

    /* calibration parsing: little endian, signed where the datasheet says so */
    uint8_t tp[24];
    const int16_t vals[12] = { 27504, 26435, -1000, (int16_t)36477, -10685, 3024, 2855, 140, -7, 15500, -14600, 6000 };
    for (int i = 0; i < 12; i++) {
        tp[2 * i] = (uint8_t)(vals[i] & 0xFF);
        tp[2 * i + 1] = (uint8_t)((uint16_t)vals[i] >> 8);
    }
    bmx280_calib_t c2;
    memset(&c2, 0, sizeof(c2));
    bmx280_parse_calib_tp(tp, &c2);
    CHECK(c2.dig_T1 == 27504 && c2.dig_T3 == -1000 && c2.dig_P1 == 36477 && c2.dig_P8 == -14600 && c2.dig_P9 == 6000,
          "calibration parsing");

    /* BME280 humidity: typical calibration, mid-scale reading must land in a plausible range */
    const uint8_t h[7] = { 0x6E, 0x01, 0x00, 0x13, 0x29, 0x03, 0x1E };
    bmx280_parse_calib_h(0x4B, h, &c2);
    CHECK(c2.dig_H2 == 366 && c2.dig_H4 == 313 && c2.dig_H5 == 50 && c2.dig_H6 == 30, "BME280 H calibration parsing (%d %d %d)", c2.dig_H2, c2.dig_H4, c2.dig_H5);
    const uint8_t raw8[8] = { raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], 0x6E, 0x00 };
    bmx280_compensate(&c2, raw8, true, &t, &p, &rh);
    CHECK(rh > 20.0f && rh < 70.0f, "BME280 humidity plausible, got %.2f", rh);
}

static void test_ld2410(void)
{
    /* Report frame from the LD2410C protocol manual: stationary target, energy 59 */
    const uint8_t frame[] = { 0x00, 0xF4, 0x13, /* noise before the frame */
                              0xF4, 0xF3, 0xF2, 0xF1, 0x0D, 0x00, 0x02, 0xAA, 0x02, 0x51, 0x00, 0x00, 0x00, 0x00,
                              0x3B, 0x00, 0x00, 0x55, 0x00, 0xF8, 0xF7, 0xF6, 0xF5 };
    ld2410_parser_t p;
    ld2410_parser_reset(&p);
    int n_data = 0;
    ld2410_target_t tgt;
    memset(&tgt, 0, sizeof(tgt));
    for (int rep = 0; rep < 2; rep++) {
        for (size_t i = 0; i < sizeof(frame); i++) {
            if (ld2410_parser_feed(&p, frame[i]) == LD2410_FRAME_DATA) {
                n_data++;
                CHECK(ld2410_decode_target(p.payload, p.len, &tgt), "decode target");
            }
        }
    }
    CHECK(n_data == 2, "two data frames expected, got %d", n_data);
    CHECK(!tgt.moving && tgt.stationary && tgt.moving_distance_cm == 81 && tgt.stationary_energy == 59,
          "target fields");

    /* header restart: F4 F4 F3 F2 F1 ... must still lock on */
    ld2410_parser_reset(&p);
    n_data = 0;
    ld2410_parser_feed(&p, 0xF4);
    for (size_t i = 3; i < sizeof(frame); i++) {
        n_data += ld2410_parser_feed(&p, frame[i]) == LD2410_FRAME_DATA;
    }
    CHECK(n_data == 1, "resynchronise on a repeated header byte");

    uint8_t cmd[24];
    const uint8_t enable_val[2] = { 0x01, 0x00 };
    const uint8_t expect[] = { 0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x00, 0x01, 0x00, 0x04, 0x03, 0x02, 0x01 };
    size_t n = ld2410_build_command(LD2410_CMD_ENABLE_CONFIG, enable_val, 2, cmd, sizeof(cmd));
    CHECK(n == sizeof(expect) && memcmp(cmd, expect, n) == 0, "enable-configuration command bytes");

    const uint8_t ack[] = { 0xFD, 0xFC, 0xFB, 0xFA, 0x08, 0x00, 0xFF, 0x01, 0x00, 0x00, 0x01, 0x00, 0x40, 0x00,
                            0x04, 0x03, 0x02, 0x01 };
    ld2410_parser_reset(&p);
    ld2410_frame_t last = LD2410_FRAME_NONE;
    for (size_t i = 0; i < sizeof(ack); i++) {
        ld2410_frame_t f = ld2410_parser_feed(&p, ack[i]);
        if (f != LD2410_FRAME_NONE) {
            last = f;
        }
    }
    CHECK(last == LD2410_FRAME_ACK && p.len == 8 && p.payload[0] == 0xFF && p.payload[1] == 0x01, "ACK frame");
}

static double a_weight_db(double f)
{
    const double f1 = 20.598997, f2 = 107.65265, f3 = 737.86223, f4 = 12194.217;
    double q = f * f;
    double ra = (f4 * f4 * q * q) / ((q + f1 * f1) * sqrt((q + f2 * f2) * (q + f3 * f3)) * (q + f4 * f4));
    return 20.0 * log10(ra) + 2.0;
}

/* Run a sine of the given peak amplitude (in 24-bit counts) through the filter, return output level re input in dB. */
static double measure_gain_db(double freq, double amp)
{
    aweight_t f;
    aweight_reset(&f);
    const int fs = AWEIGHT_SAMPLE_RATE_HZ, settle = fs, n = fs * 2;
    double sum = 0;
    for (int i = 0; i < settle + n; i++) {
        int32_t x = (int32_t)lrint(amp * sin(2.0 * M_PI * freq * i / fs));
        double y = (double)aweight_process(&f, x) / (double)(1 << AWEIGHT_IN_SHIFT);
        if (i >= settle) {
            sum += y * y;
        }
    }
    return 10.0 * log10(sum / n) - 20.0 * log10(amp / sqrt(2.0));
}

static void test_aweight(void)
{
    static const struct { double f, tol; } pts[] = {
        { 31.5, 0.5 }, { 63, 0.3 }, { 125, 0.3 }, { 250, 0.3 }, { 500, 0.3 }, { 1000, 0.1 },
        { 2000, 0.3 }, { 4000, 0.5 }, { 8000, 1.0 }, { 10000, 1.0 },
    };
    const double full = 8388607.0;
    printf("  A-weighting response (dB)   freq     ideal   at -6 dBFS   at -80 dBFS\n");
    for (size_t i = 0; i < sizeof(pts) / sizeof(pts[0]); i++) {
        double ideal = a_weight_db(pts[i].f);
        double hi = measure_gain_db(pts[i].f, full * 0.5);
        double lo = measure_gain_db(pts[i].f, full * 1e-4);
        printf("                           %7.1f  %+7.2f      %+7.2f       %+7.2f\n", pts[i].f, ideal, hi, lo);
        CHECK(NEAR(hi, ideal, pts[i].tol), "A-weighting at %.1f Hz: %.2f vs %.2f", pts[i].f, hi, ideal);
        CHECK(NEAR(lo, ideal, pts[i].tol + 0.3), "A-weighting at %.1f Hz, low level: %.2f vs %.2f", pts[i].f, lo, ideal);
    }

    /* DC offset and silence must not produce an output level */
    aweight_t f;
    aweight_reset(&f);
    double sum = 0;
    const int fs = AWEIGHT_SAMPLE_RATE_HZ;
    for (int i = 0; i < 3 * fs; i++) {
        double y = (double)aweight_process(&f, 250000) / (double)(1 << AWEIGHT_IN_SHIFT);
        if (i >= 2 * fs) {
            sum += y * y;
        }
    }
    double dbfs = 10.0 * log10(sum / fs + 1e-30) - 20.0 * log10(full / sqrt(2.0));
    printf("  residual with a constant (DC) input: %.1f dBFS\n", dbfs);
    CHECK(dbfs < -115.0, "DC must be rejected, residual %.1f dBFS", dbfs);
}

int main(void)
{
    test_sensirion();
    test_sen6x();
    test_bmx280();
    test_ld2410();
    test_aweight();
    printf(g_fail ? "%d check(s) FAILED\n" : "all host tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
