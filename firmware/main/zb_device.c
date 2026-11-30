/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Karol Pelzner, Alpine Systems
 */
#include "zb_device.h"

#include <math.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_zigbee_core.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "sdkconfig.h"

static const char *TAG = "zigbee";

/* ZCL character strings start with their length. */
#define MANUFACTURER_NAME   "\x0E" "Alpine Systems"
#define MODEL_IDENTIFIER    "\x09" "AlpineAir"
#define SW_BUILD_ID         "\x05" "0.1.0"

/* BACnet engineering units used by the Analog Input cluster */
#define UNITS_NONE          95
#define UNITS_PPB           97
#define UNITS_DECIBELS      199
#define UNITS_UG_PER_M3     219

typedef struct {
    uint8_t endpoint;
    const char *description;        /* ZCL string */
    uint16_t units;
    bool enabled;
} analog_ep_t;

static analog_ep_t s_analog[] = {
    { ZB_EP_PM1,   "\x0B" "PM1 (ug/m3)",      UNITS_UG_PER_M3, false },
    { ZB_EP_PM4,   "\x0B" "PM4 (ug/m3)",      UNITS_UG_PER_M3, false },
    { ZB_EP_PM10,  "\x0C" "PM10 (ug/m3)",     UNITS_UG_PER_M3, false },
    { ZB_EP_VOC,   "\x09" "VOC index",        UNITS_NONE,      false },
    { ZB_EP_NOX,   "\x09" "NOx index",        UNITS_NONE,      false },
    { ZB_EP_HCHO,  "\x12" "Formaldehyde (ppb)", UNITS_PPB,     false },
    { ZB_EP_SOUND, "\x12" "Sound LAeq (dB(A))", UNITS_DECIBELS, false },
};
#define N_ANALOG (sizeof(s_analog) / sizeof(s_analog[0]))

static zb_caps_t s_caps;
static zb_callbacks_t s_cb;
static bool s_led_on;
static bool s_pressure_scaled;
static volatile bool s_registered, s_joined;

/* ---- attribute updates -------------------------------------------------- */

static void set_attr(uint8_t endpoint, uint16_t cluster, uint16_t attr, void *value)
{
    if (!s_registered) {
        return;
    }
    esp_zb_lock_acquire(portMAX_DELAY);
    esp_zb_zcl_status_t st = esp_zb_zcl_set_attribute_val(endpoint, cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                                          attr, value, false);
    esp_zb_lock_release();
    if (st != ESP_ZB_ZCL_STATUS_SUCCESS) {
        ESP_LOGW(TAG, "attribute 0x%04X of cluster 0x%04X (endpoint %u) not updated: status 0x%02X",
                 attr, cluster, endpoint, (unsigned)st);
    }
}

void zb_set_temperature(float deg_c)
{
    if (s_caps.temperature) {
        int16_t v = isnan(deg_c) ? (int16_t)0x8000 : (int16_t)lroundf(deg_c * 100.0f);
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT, ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID, &v);
    }
}

void zb_set_humidity(float percent)
{
    if (s_caps.humidity) {
        uint16_t v = isnan(percent) ? 0xFFFF : (uint16_t)lroundf(percent * 100.0f);
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT,
                 ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, &v);
    }
}

void zb_set_pressure(float pascal)
{
    if (s_caps.pressure) {
        /* MeasuredValue is in hPa; ScaledValue (scale -1) adds one decimal. */
        int16_t hpa = isnan(pascal) ? (int16_t)0x8000 : (int16_t)lroundf(pascal / 100.0f);
        int16_t scaled = isnan(pascal) ? (int16_t)0x8000 : (int16_t)lroundf(pascal / 10.0f);
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
                 ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID, &hpa);
        if (s_pressure_scaled) {
            set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
                     ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_SCALED_VALUE_ID, &scaled);
        }
    }
}

void zb_set_co2(float ppm)
{
    if (s_caps.co2) {
        float v = ppm / 1.0e6f;         /* the cluster carries a fraction of one; NAN stays NAN */
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
                 ESP_ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID, &v);
    }
}

void zb_set_pm2_5(float ug_m3)
{
    if (s_caps.pm) {
        float v = ug_m3;
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_PM2_5_MEASUREMENT,
                 ESP_ZB_ZCL_ATTR_PM2_5_MEASUREMENT_MEASURED_VALUE_ID, &v);
    }
}

void zb_set_occupancy(bool occupied)
{
    if (s_caps.occupancy) {
        uint8_t v = occupied ? 1 : 0;
        set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING,
                 ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_ID, &v);
    }
}

void zb_set_analog(uint8_t endpoint, float value)
{
    for (size_t i = 0; i < N_ANALOG; i++) {
        if (s_analog[i].endpoint == endpoint && s_analog[i].enabled) {
            float v = value;
            set_attr(endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_INPUT, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_PRESENT_VALUE_ID, &v);
        }
    }
}

void zb_set_led_state(bool on)
{
    bool v = on;
    s_led_on = on;
    set_attr(ZB_EP_MAIN, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &v);
}

bool zb_device_joined(void)
{
    return s_joined;
}

void zb_device_factory_reset(void)
{
    ESP_LOGW(TAG, "factory reset: leaving the network and erasing the Zigbee storage");
    esp_zb_lock_acquire(portMAX_DELAY);
    esp_zb_factory_reset();             /* restarts the chip */
    esp_zb_lock_release();
}

/* ---- data model ----------------------------------------------------------- */

static esp_zb_cluster_list_t *main_endpoint_clusters(void)
{
    esp_zb_cluster_list_t *list = esp_zb_zcl_cluster_list_create();

    esp_zb_basic_cluster_cfg_t basic_cfg = {
        .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
        .power_source = ESP_ZB_ZCL_BASIC_POWER_SOURCE_DC_SOURCE,
    };
    esp_zb_attribute_list_t *basic = esp_zb_basic_cluster_create(&basic_cfg);
    ESP_ERROR_CHECK(esp_zb_basic_cluster_add_attr(basic, ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, (void *)MANUFACTURER_NAME));
    ESP_ERROR_CHECK(esp_zb_basic_cluster_add_attr(basic, ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, (void *)MODEL_IDENTIFIER));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_zb_basic_cluster_add_attr(basic, ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID, (void *)SW_BUILD_ID));
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_basic_cluster(list, basic, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));

    esp_zb_identify_cluster_cfg_t identify_cfg = { .identify_time = 0 };
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_identify_cluster(list, esp_zb_identify_cluster_create(&identify_cfg),
                                                             ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));

    /* On/Off switches the status LED ("night mode"). */
    esp_zb_on_off_cluster_cfg_t on_off_cfg = { .on_off = s_led_on };
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_on_off_cluster(list, esp_zb_on_off_cluster_create(&on_off_cfg),
                                                           ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));

    if (s_caps.temperature) {
        esp_zb_temperature_meas_cluster_cfg_t cfg = {
            .measured_value = (int16_t)0x8000, .min_value = -4000, .max_value = 12500,
        };
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_temperature_meas_cluster(
            list, esp_zb_temperature_meas_cluster_create(&cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    if (s_caps.humidity) {
        esp_zb_humidity_meas_cluster_cfg_t cfg = {
            .measured_value = 0xFFFF, .min_value = 0, .max_value = 10000,
        };
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_humidity_meas_cluster(
            list, esp_zb_humidity_meas_cluster_create(&cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    if (s_caps.pressure) {
        static int16_t scaled_value = (int16_t)0x8000, min_scaled = 3000, max_scaled = 11000;
        static int8_t scale = -1;
        esp_zb_pressure_meas_cluster_cfg_t cfg = {
            .measured_value = (int16_t)0x8000, .min_value = 300, .max_value = 1100,
        };
        esp_zb_attribute_list_t *pressure = esp_zb_pressure_meas_cluster_create(&cfg);
        /* The scaled attributes are optional; carry on without them if the stack refuses. */
        s_pressure_scaled =
            esp_zb_pressure_meas_cluster_add_attr(pressure, ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_SCALED_VALUE_ID, &scaled_value) == ESP_OK &&
            esp_zb_pressure_meas_cluster_add_attr(pressure, ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_MIN_SCALED_VALUE_ID, &min_scaled) == ESP_OK &&
            esp_zb_pressure_meas_cluster_add_attr(pressure, ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_MAX_SCALED_VALUE_ID, &max_scaled) == ESP_OK &&
            esp_zb_pressure_meas_cluster_add_attr(pressure, ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_SCALE_ID, &scale) == ESP_OK;
        if (!s_pressure_scaled) {
            ESP_LOGW(TAG, "pressure is reported in whole hPa only (scaled attributes not available)");
        }
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_pressure_meas_cluster(list, pressure, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    if (s_caps.co2) {
        esp_zb_carbon_dioxide_measurement_cluster_cfg_t cfg = {
            .measured_value = NAN, .min_measured_value = 0.0f, .max_measured_value = 0.04f,
        };
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_carbon_dioxide_measurement_cluster(
            list, esp_zb_carbon_dioxide_measurement_cluster_create(&cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    if (s_caps.pm) {
        esp_zb_pm2_5_measurement_cluster_cfg_t cfg = {
            .measured_value = NAN, .min_measured_value = 0.0f, .max_measured_value = 1000.0f,
        };
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_pm2_5_measurement_cluster(
            list, esp_zb_pm2_5_measurement_cluster_create(&cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    if (s_caps.occupancy) {
        /* ZCL has no "radar" sensor type; ultrasonic is the closest. */
        esp_zb_occupancy_sensing_cluster_cfg_t cfg = {
            .occupancy = 0,
            .sensor_type = ESP_ZB_ZCL_OCCUPANCY_SENSING_OCCUPANCY_SENSOR_TYPE_ULTRASONIC,
            .sensor_type_bitmap = 0x02,
        };
        ESP_ERROR_CHECK(esp_zb_cluster_list_add_occupancy_sensing_cluster(
            list, esp_zb_occupancy_sensing_cluster_create(&cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    }
    return list;
}

static esp_zb_cluster_list_t *analog_endpoint_clusters(analog_ep_t *ep)
{
    esp_zb_cluster_list_t *list = esp_zb_zcl_cluster_list_create();
    esp_zb_analog_input_cluster_cfg_t cfg = {
        .out_of_service = false, .present_value = 0.0f, .status_flags = 0,
    };
    esp_zb_attribute_list_t *analog = esp_zb_analog_input_cluster_create(&cfg);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_zb_analog_input_cluster_add_attr(
        analog, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_DESCRIPTION_ID, (void *)ep->description));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_zb_analog_input_cluster_add_attr(
        analog, ESP_ZB_ZCL_ATTR_ANALOG_INPUT_ENGINEERING_UNITS_ID, &ep->units));
    ESP_ERROR_CHECK(esp_zb_cluster_list_add_analog_input_cluster(list, analog, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE));
    return list;
}

static void register_device(void)
{
    esp_zb_ep_list_t *ep_list = esp_zb_ep_list_create();
    esp_zb_endpoint_config_t main_cfg = {
        .endpoint = ZB_EP_MAIN,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
        .app_device_version = 0,
    };
    ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, main_endpoint_clusters(), main_cfg));

    for (size_t i = 0; i < N_ANALOG; i++) {
        if (!s_analog[i].enabled) {
            continue;
        }
        esp_zb_endpoint_config_t cfg = {
            .endpoint = s_analog[i].endpoint,
            .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
            .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
            .app_device_version = 0,
        };
        ESP_ERROR_CHECK(esp_zb_ep_list_add_ep(ep_list, analog_endpoint_clusters(&s_analog[i]), cfg));
    }
    ESP_ERROR_CHECK(esp_zb_device_register(ep_list));
}

/* ---- stack callbacks ------------------------------------------------------ */

static void identify_handler(uint8_t identify_on)
{
    if (s_cb.identify != NULL) {
        s_cb.identify(identify_on != 0);
    }
}

static esp_err_t action_handler(esp_zb_core_action_callback_id_t callback_id, const void *message)
{
    if (callback_id == ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID) {
        const esp_zb_zcl_set_attr_value_message_t *m = (const esp_zb_zcl_set_attr_value_message_t *)message;
        if (m != NULL && m->info.status == ESP_ZB_ZCL_STATUS_SUCCESS && m->info.dst_endpoint == ZB_EP_MAIN &&
            m->info.cluster == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF && m->attribute.id == ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID &&
            m->attribute.data.type == ESP_ZB_ZCL_ATTR_TYPE_BOOL && m->attribute.data.value != NULL) {
            s_led_on = *(const bool *)m->attribute.data.value;
            if (s_cb.led_set != NULL) {
                s_cb.led_set(s_led_on);
            }
        }
    }
    return ESP_OK;
}

static void start_commissioning(uint8_t mode_mask)
{
    if (esp_zb_bdb_start_top_level_commissioning(mode_mask) != ESP_OK) {
        ESP_LOGW(TAG, "could not start commissioning (mode 0x%02X)", mode_mask);
    }
}

static void steer(void)
{
    s_joined = false;
    if (s_cb.joining != NULL) {
        s_cb.joining();
    }
    start_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct)
{
    uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t err_status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "stack initialised");
        start_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION);
        break;
    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status != ESP_OK) {
            ESP_LOGW(TAG, "%s failed (%s), retrying", esp_zb_zdo_signal_to_string(sig_type), esp_err_to_name(err_status));
            esp_zb_scheduler_alarm((esp_zb_callback_t)start_commissioning, ESP_ZB_BDB_MODE_INITIALIZATION, 1000);
        } else if (esp_zb_bdb_is_factory_new()) {
            ESP_LOGI(TAG, "not on a network yet: put the coordinator into pairing mode");
            steer();
        } else {
            ESP_LOGI(TAG, "rejoined the network after restart (channel %d, short address 0x%04hx)",
                     esp_zb_get_current_channel(), esp_zb_get_short_address());
            s_joined = true;
            if (s_cb.joined != NULL) {
                s_cb.joined(false);
            }
        }
        break;
    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "joined (PAN 0x%04hx, channel %d, short address 0x%04hx)",
                     esp_zb_get_pan_id(), esp_zb_get_current_channel(), esp_zb_get_short_address());
            s_joined = true;
            if (s_cb.joined != NULL) {
                s_cb.joined(true);
            }
        } else {
            /* keep trying: once a second while no network accepts us */
            esp_zb_scheduler_alarm((esp_zb_callback_t)start_commissioning, ESP_ZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
        break;
    case ESP_ZB_ZDO_SIGNAL_LEAVE: {
        const esp_zb_zdo_signal_leave_params_t *leave = (const esp_zb_zdo_signal_leave_params_t *)esp_zb_app_signal_get_params(p_sg_p);
        if (leave != NULL && leave->leave_type == ESP_ZB_NWK_LEAVE_TYPE_RESET) {
            ESP_LOGW(TAG, "removed from the network, looking for a new one");
            steer();
        }
        break;
    }
    default:
        ESP_LOGD(TAG, "signal %s (0x%x), status %s", esp_zb_zdo_signal_to_string(sig_type), (unsigned)sig_type,
                 esp_err_to_name(err_status));
        break;
    }
}

static void zigbee_task(void *arg)
{
    esp_zb_cfg_t cfg = {
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ROUTER,       /* USB powered: extends the mesh */
        .install_code_policy = false,
        .nwk_cfg.zczr_cfg = {
            .max_children = CONFIG_ALPINE_AIR_ZB_MAX_CHILDREN,
        },
    };

    (void)arg;
    esp_zb_init(&cfg);
    register_device();
    esp_zb_core_action_handler_register(action_handler);
    esp_zb_identify_notify_handler_register(ZB_EP_MAIN, identify_handler);
    esp_zb_set_primary_network_channel_set(ESP_ZB_TRANSCEIVER_ALL_CHANNELS_MASK);
    ESP_ERROR_CHECK(esp_zb_start(false));
    s_registered = true;
    esp_zb_stack_main_loop();
}

void zb_device_start(const zb_caps_t *caps, const zb_callbacks_t *callbacks, bool led_on)
{
    esp_zb_platform_config_t platform_cfg = {
        .radio_config = { .radio_mode = ZB_RADIO_MODE_NATIVE },
        .host_config = { .host_connection_mode = ZB_HOST_CONNECTION_MODE_NONE },
    };

    s_caps = *caps;
    if (callbacks != NULL) {
        s_cb = *callbacks;
    }
    s_led_on = led_on;
    for (size_t i = 0; i < N_ANALOG; i++) {
        switch (s_analog[i].endpoint) {
        case ZB_EP_PM1:
        case ZB_EP_PM4:
        case ZB_EP_PM10:  s_analog[i].enabled = caps->pm; break;
        case ZB_EP_VOC:   s_analog[i].enabled = caps->voc; break;
        case ZB_EP_NOX:   s_analog[i].enabled = caps->nox; break;
        case ZB_EP_HCHO:  s_analog[i].enabled = caps->hcho; break;
        case ZB_EP_SOUND: s_analog[i].enabled = caps->sound; break;
        default: break;
        }
    }
    ESP_ERROR_CHECK(esp_zb_platform_config(&platform_cfg));
    xTaskCreate(zigbee_task, "zigbee", 6144, NULL, 5, NULL);
}
