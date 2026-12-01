/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fck_c5_limits.c
 * @brief The radio settings of the Wi-Fi driver. See fck_c5_limits.h.
 *
 * The numbers are the official firmware's (firmware/fck-c5, fck_c5_limits.h):
 * every channel of both bands, at the most the driver takes. Which of them may
 * be used where the module is depends on the country, and keeping to that is
 * the responsibility of whoever uses it. A setting the driver refuses keeps
 * the radio off, and the greeting names it.
 */
#include "fck_c5_limits.h"

#include "sdkconfig.h"

/* Nothing is refused at build time: the SoftAP, Bluetooth roles that
 * transmit and 802.15.4 are yours to turn on in menuconfig
 * (sdkconfig.defaults leaves them off, which keeps the image small). */

/* The world code with the channels set by hand (policy manual), not the
 * driver's table for a country, and never an AP's country. */
#define LIMITS_COUNTRY        "01"
/* The highest power the driver takes; it brings a request down to what the
 * chip does. esp_wifi_set_max_tx_power() takes quarters of a dBm. */
#define LIMITS_QDBM_2G        80          /* 20.0 dBm */
#define LIMITS_QDBM_5G        80          /* 20.0 dBm */
/* channel_bitmap: bits 1-14 are 2.4 GHz channels 1-14; bits 1-28 of the
 * 5 GHz map are channels 36 to 177 (wifi_5g_channel_bit_t): every one. */
#define LIMITS_SCAN_2G_MASK   0x7FFEU
#define LIMITS_SCAN_5G_MASK   0x1FFFFFFEUL

static esp_err_t   s_first = ESP_OK;
static const char *s_what  = "ok";

/* Keeps the first limit the driver refuses: the greeting reports it, and from
 * then on the radio stays off. */
static void limit(esp_err_t e, const char *what)
{
    if (e != ESP_OK && s_first == ESP_OK) {
        s_first = e;
        s_what  = what;
    }
}

esp_err_t fck_c5_limits_wifi_start(void)
{
    wifi_country_t cc = {
        .cc                   = LIMITS_COUNTRY,
        .schan                = 1,
        .nchan                = 14,
        .policy               = WIFI_COUNTRY_POLICY_MANUAL,
        .wifi_5g_channel_mask = LIMITS_SCAN_5G_MASK,
    };
    limit(esp_wifi_set_country(&cc), "country");
    wifi_bandwidths_t bw = { .ghz_2g = WIFI_BW20, .ghz_5g = WIFI_BW20 };
    limit(esp_wifi_set_bandwidths(WIFI_IF_STA, &bw), "bw20");
    wifi_protocols_t pr = {
        .ghz_2g = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX,
        .ghz_5g = WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AC
                  | WIFI_PROTOCOL_11AX,
    };
    limit(esp_wifi_set_protocols(WIFI_IF_STA, &pr), "protocols");
    if (s_first != ESP_OK) {
        return ESP_ERR_NOT_ALLOWED;   /* refused now or before: not started */
    }
    esp_err_t e = esp_wifi_start();
    if (e != ESP_OK) {
        return e;
    }
    /* Both only take once the driver has started. */
    limit(esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY), "band");
    limit(esp_wifi_set_max_tx_power(LIMITS_QDBM_2G), "power");
    int8_t q = 0;
    if (esp_wifi_get_max_tx_power(&q) == ESP_OK && q > LIMITS_QDBM_2G) {
        limit(ESP_FAIL, "power-readback");
    }
    if (s_first != ESP_OK) {
        (void)esp_wifi_stop();
        return ESP_ERR_NOT_ALLOWED;
    }
    return ESP_OK;
}

esp_err_t fck_c5_limits_scan_pass(bool five, wifi_ap_record_t *rec, uint16_t *n,
                                  uint16_t cap, uint16_t *total)
{
    if (s_first != ESP_OK) {
        return ESP_ERR_NOT_ALLOWED;   /* for a driver started some other way */
    }
    wifi_scan_config_t sc = { .show_hidden = true };
    esp_err_t          e  = esp_wifi_set_band_mode(five ? WIFI_BAND_MODE_5G_ONLY
                                                        : WIFI_BAND_MODE_2G_ONLY);
    if (e == ESP_OK) {
        e = esp_wifi_set_max_tx_power(five ? LIMITS_QDBM_5G : LIMITS_QDBM_2G);
    }
    sc.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    if (five) {
        sc.channel_bitmap.ghz_2_channels = 1U;   /* bit 0: no 2.4 GHz */
        sc.channel_bitmap.ghz_5_channels = LIMITS_SCAN_5G_MASK;
    } else {
        sc.channel_bitmap.ghz_2_channels = LIMITS_SCAN_2G_MASK;
        sc.channel_bitmap.ghz_5_channels = 1U;   /* bit 0: no 5 GHz */
    }
    if (e == ESP_OK) {
        e = esp_wifi_scan_start(&sc, true);
    }
    if (e == ESP_OK) {
        uint16_t heard = 0;
        (void)esp_wifi_scan_get_ap_num(&heard);
        *total += heard;
        uint16_t room = (uint16_t)(cap - *n);
        uint16_t got  = heard < room ? heard : room;
        if (got > 0U) {
            e = esp_wifi_scan_get_ap_records(&got, rec + *n);
            if (e == ESP_OK) {
                *n = (uint16_t)(*n + got);
            }
        }
    }
    /* The records are out, or never will be: free the driver's list, then go
     * back to resting. */
    (void)esp_wifi_clear_ap_list();
    (void)esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY);
    (void)esp_wifi_set_max_tx_power(LIMITS_QDBM_2G);
    return e;
}

const char *fck_c5_limits_region(void)
{
    return "ALL";
}

const char *fck_c5_limits_state(void)
{
    return s_first == ESP_OK ? "ok" : s_what;
}
