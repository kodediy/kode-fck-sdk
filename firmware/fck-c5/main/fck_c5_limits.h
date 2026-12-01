/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fck_c5_limits.h
 * @brief The radio settings of fck-c5: every one of them, in this one table.
 *
 * The table is open: every channel the Wi-Fi driver knows, on both bands, at the chip's full power, and
 * no country of its own. Which channels, power and scanning are allowed depends on where the module is
 * used, and keeping to them is the responsibility of whoever uses it. fck_c5.c takes every radio number
 * from FCK_C5_LIMITS and holds none of its own.
 *
 * A fork that wants other values changes them here, and only here.
 *
 * Three settings decide what is compiled, so they are in sdkconfig.defaults and not below: Wi-Fi as a station
 * only (no SoftAP), Bluetooth LE with the observer role alone, and no IEEE 802.15.4. They are what this
 * firmware's commands need, not a limit: a fork that needs more turns them on.
 */
#ifndef FCK_C5_LIMITS_H_
#define FCK_C5_LIMITS_H_

#include <stdbool.h>
#include <stdint.h>
#include "esp_wifi_types.h"

/** A 5 GHz channel: its number, and its bit in the Wi-Fi driver's scan bitmap (wifi_5g_channel_bit_t). */
typedef struct {
    uint8_t  number;
    uint32_t bit;
} fck_c5_channel_5g_t;

/** Written this way a number the driver has no channel for does not compile. */
#define FCK_C5_CHANNEL_5G(n) { (n), WIFI_CHANNEL_##n }

/** Every 5 GHz channel the driver knows, 36 to 177. A list ends at the first number 0. */
#define FCK_C5_CHANNELS_5G_MAX 28

/** What one band may do. */
typedef struct {
    int8_t           tx_power_qdbm;  /**< The most it transmits, in quarters of a dBm, the unit of
                                      *   esp_wifi_set_max_tx_power(): 80 is 20.0 dBm.                    */
    wifi_bandwidth_t bandwidth;      /**< The widest channel it uses.                                    */
    uint16_t         protocols;      /**< The 802.11 modes that are on, WIFI_PROTOCOL_*.                 */
    wifi_scan_type_t scan_type;      /**< How `scan` looks for APs: WIFI_SCAN_TYPE_ACTIVE sends probe
                                      *   requests, WIFI_SCAN_TYPE_PASSIVE only listens.                 */
    uint16_t         active_min_ms;  /**< An active scan, per channel: how long it waits for a first
                                      *   answer (0: it stays active_max_ms whatever it hears) ...       */
    uint16_t         active_max_ms;  /**< ... and how long it stays at most.                             */
    uint16_t         passive_ms;     /**< How long it listens on a channel it scans passively, or on one
                                      *   the driver will not probe in an active scan (a DFS one).       */
} fck_c5_band_limits_t;

/** The radio settings of the firmware. */
typedef struct {
    const char *region;              /**< The region the table is for: reg= of #C5INFO.                  */
    const char *country;             /**< The country code the driver is given, with the channels below
                                      *   (2.4 GHz first to last, 5 GHz scan_5g and listen_5g) set by
                                      *   hand: the driver's own table for that code is not used.       */
    uint8_t     channel_2g_first;    /**< 2.4 GHz: the channels `scan` and `frames` use, first to last.  */
    uint8_t     channel_2g_last;
    uint8_t     survey_2g_last;      /**< 2.4 GHz: the last channel `chan` tries, from the first.         */
    fck_c5_band_limits_t band_2g;
    fck_c5_band_limits_t band_5g;
    /** 5 GHz: the channels `scan` covers. */
    fck_c5_channel_5g_t scan_5g[FCK_C5_CHANNELS_5G_MAX + 1];
    /** 5 GHz: the channels `chan` tries. It receives only. `frames` takes these and those of scan_5g. */
    fck_c5_channel_5g_t listen_5g[FCK_C5_CHANNELS_5G_MAX + 1];
    bool        ble_scan_passive;    /**< `ble scan` never sends a scan request.                         */
} fck_c5_limits_t;

static const fck_c5_limits_t FCK_C5_LIMITS = {
    .region = "ALL",

    /* "01", the world code, with every channel below allowed by hand, and never the country of an AP. */
    .country = "01",

    .channel_2g_first = 1,
    .channel_2g_last  = 14,
    /* `chan` lists what an SDK before fck-c5 0.3 takes, 13 and 25 channels: a longer list would be
     * refused by the apps already built. `scan` and `frames` cover all of them. */
    .survey_2g_last   = 13,

    /* 2.4 GHz: 20.0 dBm, the most the driver takes (it brings a request down to what the chip
     * does), 20 MHz, 802.11b included. An active scan: 120 ms on each channel, and 150 ms on one the
     * driver only listens on. */
    .band_2g = {
        .tx_power_qdbm = 80,
        .bandwidth     = WIFI_BW20,
        .protocols     = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX,
        .scan_type     = WIFI_SCAN_TYPE_ACTIVE,
        .active_min_ms = 0,
        .active_max_ms = 120,
        .passive_ms    = 150,
    },

    /* 5 GHz: 20.0 dBm, as 2.4 GHz, 20 MHz, scanned actively too: 120 ms on each channel. A channel the
     * driver only listens on (it may, on a DFS one) takes 150 ms, a beacon and a half. */
    .band_5g = {
        .tx_power_qdbm = 80,
        .bandwidth     = WIFI_BW20,
        .protocols     = WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AC | WIFI_PROTOCOL_11AX,
        .scan_type     = WIFI_SCAN_TYPE_ACTIVE,
        .active_min_ms = 0,
        .active_max_ms = 120,
        .passive_ms    = 150,
    },

    /* Every 5 GHz channel the driver knows, 36 to 177. */
    .scan_5g = {
        FCK_C5_CHANNEL_5G(36),  FCK_C5_CHANNEL_5G(40),  FCK_C5_CHANNEL_5G(44),  FCK_C5_CHANNEL_5G(48),
        FCK_C5_CHANNEL_5G(52),  FCK_C5_CHANNEL_5G(56),  FCK_C5_CHANNEL_5G(60),  FCK_C5_CHANNEL_5G(64),
        FCK_C5_CHANNEL_5G(100), FCK_C5_CHANNEL_5G(104), FCK_C5_CHANNEL_5G(108), FCK_C5_CHANNEL_5G(112),
        FCK_C5_CHANNEL_5G(116), FCK_C5_CHANNEL_5G(120), FCK_C5_CHANNEL_5G(124), FCK_C5_CHANNEL_5G(128),
        FCK_C5_CHANNEL_5G(132), FCK_C5_CHANNEL_5G(136), FCK_C5_CHANNEL_5G(140), FCK_C5_CHANNEL_5G(144),
        FCK_C5_CHANNEL_5G(149), FCK_C5_CHANNEL_5G(153), FCK_C5_CHANNEL_5G(157), FCK_C5_CHANNEL_5G(161),
        FCK_C5_CHANNEL_5G(165), FCK_C5_CHANNEL_5G(169), FCK_C5_CHANNEL_5G(173), FCK_C5_CHANNEL_5G(177),
    },

    /* The survey's 25: 36-64, 100-144 and 149-165. */
    .listen_5g = {
        FCK_C5_CHANNEL_5G(36),  FCK_C5_CHANNEL_5G(40),  FCK_C5_CHANNEL_5G(44),  FCK_C5_CHANNEL_5G(48),
        FCK_C5_CHANNEL_5G(52),  FCK_C5_CHANNEL_5G(56),  FCK_C5_CHANNEL_5G(60),  FCK_C5_CHANNEL_5G(64),
        FCK_C5_CHANNEL_5G(100), FCK_C5_CHANNEL_5G(104), FCK_C5_CHANNEL_5G(108), FCK_C5_CHANNEL_5G(112),
        FCK_C5_CHANNEL_5G(116), FCK_C5_CHANNEL_5G(120), FCK_C5_CHANNEL_5G(124), FCK_C5_CHANNEL_5G(128),
        FCK_C5_CHANNEL_5G(132), FCK_C5_CHANNEL_5G(136), FCK_C5_CHANNEL_5G(140), FCK_C5_CHANNEL_5G(144),
        FCK_C5_CHANNEL_5G(149), FCK_C5_CHANNEL_5G(153), FCK_C5_CHANNEL_5G(157), FCK_C5_CHANNEL_5G(161),
        FCK_C5_CHANNEL_5G(165),
    },

    /* Bluetooth LE: a passive scan, which never transmits. */
    .ble_scan_passive = true,
};

#endif /* FCK_C5_LIMITS_H_ */
