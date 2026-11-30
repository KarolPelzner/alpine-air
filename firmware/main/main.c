/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 *
 * Alpine Air firmware: start-up, sensor detection and the measuring loop.
 *
 *  1. Wait for the sensors to power up, then probe every position of the board.
 *  2. Build the Zigbee device from what was found and start the stack.
 *  3. Read the sensors, pick the best source for each quantity and publish.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"
#include "ld2410.h"
#include "mic_spl.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "sensors.h"
#include "ui.h"
#include "zb_device.h"

static const char *TAG = "alpine_air";

#define FAULT_AFTER_FAILURES    5       /* consecutive failed reads before a sensor counts as lost */

/* Status LED thresholds (worst of CO2 and PM2.5 wins) */
#define CO2_FAIR_PPM            1000.0f
#define CO2_POOR_PPM            1500.0f
#define PM25_FAIR_UG_M3         15.0f
#define PM25_POOR_UG_M3         35.0f

typedef struct {
    bool present;
    uint8_t failures;
} sensor_slot_t;

static struct {
    sensor_slot_t sen6x, scd4x, sht4x, bmx280;
    bool bmx_humidity, mic, radar;
    const sen6x_model_info_t *sen_info;
} s_hw;

/* Latest reading of every source; NAN = no valid value. */
static struct {
    sen6x_data_t sen;
    float scd_co2, scd_t, scd_rh;
    float sht_t, sht_rh;
    float bmx_t, bmx_pa, bmx_rh;
} s_val;

/* ---- detection ----------------------------------------------------------- */

static void report(const char *position, bool found, const char *what)
{
    ESP_LOGI(TAG, "  [%c] %-28s %s", found ? 'x' : ' ', position, found ? what : "not fitted");
}

static void detect_sensors(void)
{
    static const uint8_t known[] = { BOARD_ADDR_SEN6X, BOARD_ADDR_SCD4X, BOARD_ADDR_SHT4X,
                                     BOARD_ADDR_BMX280, BOARD_ADDR_BMX280_ALT };
    char text[64];

    ESP_LOGI(TAG, "Looking for sensors:");
    /* A missing device is the normal case here, not an error worth a log line. */
    esp_log_level_set("i2c.master", ESP_LOG_NONE);

    /* SEN6x: PM, VOC, NOx, formaldehyde or CO2 depending on the model */
    char product[33] = "";
    if (i2c_bus_probe(BOARD_ADDR_SEN6X)) {
        s_hw.sen6x.present = (sen6x_init(&s_hw.sen_info, product) == ESP_OK);
    }
    snprintf(text, sizeof(text), "%s (0x%02X)", product, BOARD_ADDR_SEN6X);
    report("J2  SEN6x module", s_hw.sen6x.present, text);

    /* SCD4x: CO2 */
    const char *variant = "";
    if (i2c_bus_probe(BOARD_ADDR_SCD4X)) {
        s_hw.scd4x.present = (scd4x_init(&variant) == ESP_OK);
    }
    snprintf(text, sizeof(text), "%s (0x%02X)", variant, BOARD_ADDR_SCD4X);
    report("U5 / J11  CO2", s_hw.scd4x.present, text);

    /* SHT4x: temperature and humidity */
    if (i2c_bus_probe(BOARD_ADDR_SHT4X)) {
        s_hw.sht4x.present = (sht4x_init() == ESP_OK);
    }
    snprintf(text, sizeof(text), "SHT4x (0x%02X)", BOARD_ADDR_SHT4X);
    report("U6 / J15  temp / humidity", s_hw.sht4x.present, text);

    /* BMP280 or BME280: pressure */
    uint8_t bmx_addr = BOARD_ADDR_BMX280;
    if (!i2c_bus_probe(bmx_addr)) {
        bmx_addr = BOARD_ADDR_BMX280_ALT;
    }
    if (i2c_bus_probe(bmx_addr)) {
        s_hw.bmx280.present = (bmx280_init(bmx_addr, &s_hw.bmx_humidity) == ESP_OK);
    }
    snprintf(text, sizeof(text), "%s (0x%02X)", s_hw.bmx_humidity ? "BME280" : "BMP280", bmx_addr);
    report("U7 / J12  pressure", s_hw.bmx280.present, text);

    i2c_bus_log_unknown(known, sizeof(known));
    esp_log_level_set("i2c.master", ESP_LOG_ERROR);

    /* I2S microphone and radar have no bus address; they are detected by their data. */
    s_hw.mic = mic_spl_init();
    report("U8 / J8  microphone", s_hw.mic, "I2S data present");
}

static zb_caps_t capabilities(void)
{
    const sen6x_model_info_t *sen = s_hw.sen6x.present ? s_hw.sen_info : NULL;
    zb_caps_t caps = {
        .temperature = s_hw.sht4x.present || s_hw.scd4x.present || s_hw.bmx280.present || sen != NULL,
        .humidity = s_hw.sht4x.present || s_hw.scd4x.present || s_hw.bmx_humidity || sen != NULL,
        .pressure = s_hw.bmx280.present,
        .co2 = s_hw.scd4x.present || (sen != NULL && sen->has_co2),
        .pm = sen != NULL,
        .voc = sen != NULL && sen->has_voc_nox,
        .nox = sen != NULL && sen->has_voc_nox,
        .hcho = sen != NULL && sen->has_hcho,
        .sound = s_hw.mic,
        .occupancy = s_hw.radar,
    };
    return caps;
}

/* ---- measuring ----------------------------------------------------------- */

static void invalidate_all(void)
{
    float *f = (float *)&s_val;
    for (size_t i = 0; i < sizeof(s_val) / sizeof(float); i++) {
        f[i] = NAN;
    }
}

/* Book-keeping after a read: returns true once the sensor has failed too often. */
static bool lost(sensor_slot_t *slot, esp_err_t err, const char *name)
{
    if (err == ESP_OK || err == ESP_ERR_NOT_FINISHED) {
        if (slot->failures >= FAULT_AFTER_FAILURES) {
            ESP_LOGI(TAG, "%s is answering again", name);
        }
        slot->failures = 0;
        return false;
    }
    if (slot->failures < FAULT_AFTER_FAILURES && ++slot->failures == FAULT_AFTER_FAILURES) {
        ESP_LOGE(TAG, "%s stopped answering (%s)", name, esp_err_to_name(err));
    }
    return slot->failures >= FAULT_AFTER_FAILURES;
}

static void read_sensors(uint32_t second)
{
    if (s_hw.sht4x.present && second % 2 == 0) {
        if (lost(&s_hw.sht4x, sht4x_read(&s_val.sht_t, &s_val.sht_rh), "SHT4x")) {
            s_val.sht_t = s_val.sht_rh = NAN;
        }
    }
    if (s_hw.bmx280.present && second % 2 == 0) {
        if (lost(&s_hw.bmx280, bmx280_read(&s_val.bmx_t, &s_val.bmx_pa, &s_val.bmx_rh), "BMx280")) {
            s_val.bmx_t = s_val.bmx_pa = s_val.bmx_rh = NAN;
        }
    }
    if (s_hw.sen6x.present && second % 2 == 1) {
        sen6x_data_t d;
        esp_err_t err = sen6x_read(&d);
        if (err == ESP_OK) {
            s_val.sen = d;
        }
        if (lost(&s_hw.sen6x, err, "SEN6x")) {
            float *f = (float *)&s_val.sen;
            for (size_t i = 0; i < sizeof(s_val.sen) / sizeof(float); i++) {
                f[i] = NAN;
            }
        }
    }
    if (s_hw.scd4x.present && second % 5 == 0) {
        if (lost(&s_hw.scd4x, scd4x_read(&s_val.scd_co2, &s_val.scd_t, &s_val.scd_rh), "SCD4x")) {
            s_val.scd_co2 = s_val.scd_t = s_val.scd_rh = NAN;
        }
        /* Keep the CO2 reading honest when the weather changes. */
        if (second % 60 == 0 && !isnan(s_val.bmx_pa)) {
            (void)scd4x_set_ambient_pressure(s_val.bmx_pa / 100.0f);
        }
    }
}

/* First valid value in order of preference. */
static float first_valid(float a, float b, float c, float d)
{
    return !isnan(a) ? a : !isnan(b) ? b : !isnan(c) ? c : d;
}

static ui_air_level_t air_level(float co2, float pm2_5)
{
    if (isnan(co2) && isnan(pm2_5)) {
        return UI_AIR_UNKNOWN;
    }
    if (co2 >= CO2_POOR_PPM || pm2_5 >= PM25_POOR_UG_M3) {
        return UI_AIR_POOR;
    }
    if (co2 >= CO2_FAIR_PPM || pm2_5 >= PM25_FAIR_UG_M3) {
        return UI_AIR_FAIR;
    }
    return UI_AIR_GOOD;
}

static void co2_alarm(float co2)
{
#if CONFIG_ALPINE_AIR_CO2_ALARM_PPM > 0
    static bool armed = true;
    if (armed && co2 >= (float)CONFIG_ALPINE_AIR_CO2_ALARM_PPM) {
        armed = false;
        ui_beep(UI_BEEP_ALARM);
    } else if (!armed && co2 < (float)CONFIG_ALPINE_AIR_CO2_ALARM_PPM - 200.0f) {
        armed = true;
    }
#else
    (void)co2;
#endif
}

static void publish(void)
{
    /* The SHT4x sits on its own island away from the heat; the others are fallbacks. */
    float temp = first_valid(s_val.sht_t, s_val.scd_t, s_val.bmx_t, s_val.sen.temp_c);
    float rh = first_valid(s_val.sht_rh, s_val.scd_rh, s_val.bmx_rh, s_val.sen.rh_pct);
    float co2 = first_valid(s_val.scd_co2, s_val.sen.co2_ppm, NAN, NAN);
    float laeq = NAN;

    zb_set_temperature(temp);
    zb_set_humidity(rh);
    zb_set_pressure(s_val.bmx_pa);
    zb_set_co2(co2);
    zb_set_pm2_5(s_val.sen.pm2_5);
    zb_set_analog(ZB_EP_PM1, s_val.sen.pm1);
    zb_set_analog(ZB_EP_PM4, s_val.sen.pm4);
    zb_set_analog(ZB_EP_PM10, s_val.sen.pm10);
    zb_set_analog(ZB_EP_VOC, s_val.sen.voc_index);
    zb_set_analog(ZB_EP_NOX, s_val.sen.nox_index);
    zb_set_analog(ZB_EP_HCHO, s_val.sen.hcho_ppb);
    if (s_hw.mic && mic_spl_take_laeq(&laeq)) {
        zb_set_analog(ZB_EP_SOUND, laeq);
    }
    if (s_hw.radar) {
        zb_set_occupancy(ld2410_present());
    }

    bool fault = s_hw.sen6x.failures >= FAULT_AFTER_FAILURES || s_hw.scd4x.failures >= FAULT_AFTER_FAILURES ||
                 s_hw.sht4x.failures >= FAULT_AFTER_FAILURES || s_hw.bmx280.failures >= FAULT_AFTER_FAILURES ||
                 (s_hw.radar && !ld2410_healthy());
    ui_set_fault(fault);
    ui_set_air_level(air_level(co2, s_val.sen.pm2_5));
    co2_alarm(co2);

    ESP_LOGI(TAG, "T %.2f C  RH %.1f %%  p %.1f hPa  CO2 %.0f ppm  PM2.5 %.1f  VOC %.0f  NOx %.0f  HCHO %.1f ppb  "
                  "LAeq %.1f dB(A)  presence %d",
             temp, rh, s_val.bmx_pa / 100.0f, co2, s_val.sen.pm2_5, s_val.sen.voc_index, s_val.sen.nox_index,
             s_val.sen.hcho_ppb, laeq, s_hw.radar ? (int)ld2410_present() : -1);
}

static void sensor_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();

    (void)arg;
    for (uint32_t second = 1;; second++) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000));
        read_sensors(second);
        if (second % CONFIG_ALPINE_AIR_REPORT_INTERVAL_S == 0) {
            publish();
        }
    }
}

/* ---- glue ------------------------------------------------------------------ */

static void on_presence(bool present)   { zb_set_occupancy(present); }
static void on_joining(void)            { ui_set_net_state(UI_NET_JOINING); }
static void on_identify(bool on)        { ui_set_identify(on); }
static void on_led_set(bool on)         { ui_set_led_enabled(on); }
static void on_short_press(void)        { zb_set_led_state(ui_led_enabled()); }

static void on_joined(bool first_time)
{
    ui_set_net_state(UI_NET_JOINED);
    if (first_time) {
        ui_beep(UI_BEEP_JOINED);
    }
}

static void factory_reset_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1000));    /* let the beeps finish before the restart */
    zb_device_factory_reset();
    vTaskDelete(NULL);
}

/* Runs in the UI task, which also plays the beeps: do the waiting elsewhere. */
static void on_long_press(void)
{
    ui_beep(UI_BEEP_RESET);
    xTaskCreate(factory_reset_task, "reset", 3072, NULL, 4, NULL);
}

void app_main(void)
{
    static const ui_callbacks_t ui_cb = { .short_press = on_short_press, .long_press = on_long_press };
    static const zb_callbacks_t zb_cb = {
        .joining = on_joining, .joined = on_joined, .identify = on_identify, .led_set = on_led_set,
    };

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_LOGI(TAG, "%s, firmware 0.1.0", BOARD_NAME);
    ui_init(&ui_cb);
    ui_beep(UI_BEEP_SHORT);
    invalidate_all();

    /* The SEN6x needs about a second after power-up, the radar a little less. */
    delay_ms(1500);
    ESP_ERROR_CHECK(i2c_bus_init());
    detect_sensors();
    s_hw.radar = ld2410_init(on_presence);
    report("J9  LD2410C radar", s_hw.radar, "serial data present");

    zb_caps_t caps = capabilities();
    ESP_LOGI(TAG, "Zigbee device will report:%s%s%s%s%s%s%s%s%s%s",
             caps.temperature ? " temperature" : "", caps.humidity ? " humidity" : "",
             caps.pressure ? " pressure" : "", caps.co2 ? " CO2" : "", caps.pm ? " PM1/2.5/4/10" : "",
             caps.voc ? " VOC" : "", caps.nox ? " NOx" : "", caps.hcho ? " formaldehyde" : "",
             caps.sound ? " sound" : "", caps.occupancy ? " presence" : "");
    if (!caps.temperature && !caps.co2 && !caps.pm && !caps.sound && !caps.occupancy && !caps.pressure) {
        ESP_LOGW(TAG, "no sensor found: the device will join the network with the status LED only");
    }

    zb_device_start(&caps, &zb_cb, ui_led_enabled());
    xTaskCreate(sensor_task, "sensors", 4096, NULL, 4, NULL);
}
