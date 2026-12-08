/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_5_subghz.c
 * @brief The sub-GHz sends through the facade: the packet send's gate, every
 *        band the CC1101 tunes, and no account of air time.
 *
 * The CC1101 is the model's (fake_cc1101.c): a send that reaches it is
 * counted, with what it was given, and answers what a case says. What these
 * cases check is the facade's side: which sends get that far, which are
 * refused before it, that none is refused for the time already spent on
 * air, and the cap on what one call keeps the carrier on for (3 s).
 */
#include <string.h>

#include "unity.h"

#include "fck.h"
#include "fck_aos.h"
#include "fck_core.h"

#include "fake_world.h"

#define HZ_433   433920000U
#define HZ_868   868350000U
#define HZ_315   315000000U
#define HZ_915   915000000U

/* The fast settings: GFSK, 38.4 kbaud, 80 kHz wide. */
static const fck_subghz_packet_settings_t k_fast = {
    .modulation = FCK_SUBGHZ_GFSK, .baud = 38400U, .deviation_hz = 20630U, .filter_hz = 101000U,
    .sync_word = 0xD391U, .length = 8U, .crc = true, .whitening = true,
};

/* The slowest and the longest: a packet is about 947 ms on air. */
static const fck_subghz_packet_settings_t k_slow = {
    .modulation = FCK_SUBGHZ_2FSK, .baud = 600U, .deviation_hz = 5000U, .filter_hz = 58035U,
    .sync_word = 0xD391U, .length = FCK_SUBGHZ_PACKET_MAX, .crc = true, .whitening = false,
};

static const uint8_t k_eight[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

/* One second a repeat: carrier on for half of it, off for half. */
static const int32_t k_second[2] = { 500000, -500000 };

/* The most one call keeps the carrier on for: 6 repeats of k_second. */
static kode_status_t send_six(uint32_t hz)
{
    return fck_core_subghz_send_raw(hz, k_second, 2U, 6U);
}

static void begin(void)
{
    sim_begin_fck(NULL, NULL);
    sim_cc1101_reset();
}

static uint32_t left_of(uint32_t hz)
{
    uint32_t ms = 0xDEADU;
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_air_time_left(hz, &ms));
    return ms;
}

/* ---- The packet send ----------------------------------------------------------------- */

TEST_CASE("a packet goes to the radio with what the app gave, once per call", "[subghz][send]")
{
    begin();
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_433, &k_fast, k_eight, 8U, 3U));
    TEST_ASSERT_EQUAL_UINT32(1U, sim_cc1101.packet_sends);
    TEST_ASSERT_EQUAL_UINT32(0U, sim_cc1101.sends);
    TEST_ASSERT_EQUAL_UINT32(HZ_433, sim_cc1101.hz);
    TEST_ASSERT_EQUAL_UINT8(3U, sim_cc1101.repeats);
    TEST_ASSERT_EQUAL_UINT8(8U, sim_cc1101.length);
    TEST_ASSERT_EQUAL_UINT32(38400U, sim_cc1101.baud);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(k_eight, sim_cc1101.bytes, 8U);
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_868, &k_fast, k_eight, 8U, 1U));
    TEST_ASSERT_EQUAL_UINT32(2U, sim_cc1101.packet_sends);
}

TEST_CASE("a packet is refused before the radio: bad argument, a frequency the chip does not tune, or modem", "[subghz][send]")
{
    begin();
    fck_subghz_packet_settings_t s = k_fast;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, NULL, k_eight, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, NULL, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 0U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 7U, 1U));   /* not the settings' */
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 8U, 0U));
    TEST_ASSERT_EQUAL(KODE_DENIED,
                      fck_core_subghz_packet_send(HZ_433, &s, k_eight, 8U, FCK_SUBGHZ_SEND_REPEATS_MAX + 1U));
    /* What the chip does not tune: the gaps between its bands, and past them. */
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(370000000U, &s, k_eight, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(600000000U, &s, k_eight, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ + 1U, &s, k_eight, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(FCK_BSP_SUBGHZ_MIDDLE_MIN_HZ - 1U, &s, k_eight, 8U, 1U));
    /* A modem the chip cannot be set to. */
    s = k_fast;
    s.baud = 100U;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 8U, 1U));
    s = k_fast;
    s.modulation = (fck_subghz_modulation_t)7;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 8U, 1U));
    s = k_fast;
    s.length = 0U;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_433, &s, k_eight, 0U, 1U));
    TEST_ASSERT_EQUAL_UINT32(0U, sim_cc1101.packet_sends);
}

TEST_CASE("a packet goes on every band the chip tunes, its edges included", "[subghz][send]")
{
    begin();
    static const uint32_t k_hz[] = {
        HZ_315, HZ_433, HZ_868, HZ_915,
        FCK_BSP_SUBGHZ_TOP_MIN_HZ, FCK_BSP_SUBGHZ_TOP_MAX_HZ, FCK_BSP_SUBGHZ_MIDDLE_MIN_HZ,
        FCK_BSP_SUBGHZ_MIDDLE_MAX_HZ, FCK_BSP_SUBGHZ_BOTTOM_MIN_HZ, FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ,
    };
    for (size_t i = 0U; i < sizeof(k_hz) / sizeof(k_hz[0]); i++) {
        TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(k_hz[i], &k_fast, k_eight, 8U, 1U));
        TEST_ASSERT_EQUAL_UINT32(k_hz[i], sim_cc1101.hz);
    }
    TEST_ASSERT_EQUAL_UINT32(sizeof(k_hz) / sizeof(k_hz[0]), sim_cc1101.packet_sends);
    /* The widest the chip makes, a megahertz, goes on 868 too. */
    fck_subghz_packet_settings_t s = k_fast;
    s.baud         = 250000U;
    s.deviation_hz = 380000U;
    s.filter_hz    = 812500U;
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(868300000U, &s, k_eight, 8U, 1U));
}

TEST_CASE("what the radio says comes back", "[subghz][send]")
{
    begin();
    sim_cc1101.st = KODE_IO_ERROR;
    TEST_ASSERT_EQUAL(KODE_IO_ERROR, fck_core_subghz_packet_send(HZ_868, &k_fast, k_eight, 8U, 2U));
    sim_cc1101.st = KODE_DENIED;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_packet_send(HZ_868, &k_fast, k_eight, 8U, 2U));
    sim_cc1101.st = KODE_NO_RESOURCES;
    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES, fck_core_subghz_packet_send(HZ_868, &k_fast, k_eight, 8U, 2U));
}

/* ---- No account of air time ----------------------------------------------------------- */

TEST_CASE("the air time left is no limit, on every band the module sends on", "[subghz][air]")
{
    begin();
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, left_of(HZ_315));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, left_of(HZ_433));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, left_of(HZ_868));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, left_of(HZ_915));
    uint32_t ms = 0xDEADU;
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_air_time_left(600000000U, &ms));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_air_time_left(HZ_433, NULL));
    TEST_ASSERT_EQUAL_UINT32(0xDEADU, ms);
}

TEST_CASE("a raw send goes on 315, 433, 868 and 915", "[subghz][send]")
{
    begin();
    const int32_t frame[4] = { 350, -1050, 1050, -350 };
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_315, frame, 4U, 10U));
    TEST_ASSERT_EQUAL_UINT32(HZ_315, sim_cc1101.hz);
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_433, frame, 4U, 10U));
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_868, frame, 4U, 10U));
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_915, frame, 4U, 10U));
    TEST_ASSERT_EQUAL_UINT32(HZ_915, sim_cc1101.hz);
    TEST_ASSERT_EQUAL_UINT32(4U, sim_cc1101.sends);
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(600000000U, frame, 4U, 10U));
    TEST_ASSERT_EQUAL_UINT32(4U, sim_cc1101.sends);
}

TEST_CASE("sends are never refused for the time already on air: two minutes of carrier on 868", "[subghz][air]")
{
    begin();
    /* 40 calls of 3 s of carrier each, back to back: what v0.1.0 refused after 12. */
    for (unsigned i = 0U; i < 40U; i++) {
        TEST_ASSERT_EQUAL(KODE_OK, send_six(HZ_868));
    }
    TEST_ASSERT_EQUAL_UINT32(40U, sim_cc1101.sends);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, left_of(HZ_868));
    for (unsigned i = 0U; i < 40U; i++) {
        TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_868, &k_slow, sim_cc1101.bytes, FCK_SUBGHZ_PACKET_MAX, 3U));
    }
    TEST_ASSERT_EQUAL_UINT32(40U, sim_cc1101.packet_sends);
}

TEST_CASE("one call keeps the carrier on for 3 s at most: exactly that goes, a microsecond more does not", "[subghz][cap]")
{
    begin();
    /* 6 repeats of 0.5 s on is the cap to the microsecond; 7 is 3.5 s. */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_433, k_second, 2U, 6U));
    TEST_ASSERT_EQUAL_UINT32(1U, sim_cc1101.sends);
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(HZ_433, k_second, 2U, 7U));
    const int32_t at[6]   = { 1000000, -1, 1000000, -1, 1000000, -1 };
    const int32_t over[8] = { 1000000, -1, 1000000, -1, 1000000, -1, 1, -1 };
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(HZ_433, over, 8U, 1U));
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_433, at, 6U, 1U));
    TEST_ASSERT_EQUAL_UINT32(2U, sim_cc1101.sends);
}

TEST_CASE("a runaway signal is refused before the radio: 36 hours of carrier through the facade", "[subghz][cap]")
{
    begin();
    static int32_t runs[4096];
    for (size_t i = 0U; i < 4096U; i += 2U) {
        runs[i]      = 1000000;
        runs[i + 1U] = -1;
    }
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(HZ_868, runs, 4096U, FCK_SUBGHZ_SEND_REPEATS_MAX));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(HZ_433, runs, 4096U, 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED, fck_core_subghz_send_raw(HZ_433, runs, 8U, 1U));      /* 4 s */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_raw(HZ_433, runs, 2U, 3U));          /* 3 s: the cap */
    TEST_ASSERT_EQUAL_UINT32(1U, sim_cc1101.sends);
}

TEST_CASE("a packet call carries 3 s of packets at most, whatever its repeats", "[subghz][cap]")
{
    begin();
    /* A slow packet is about 947 ms on air: 3 fit the 3 s, 4 do not. */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_433, &k_slow, sim_cc1101.bytes, FCK_SUBGHZ_PACKET_MAX, 1U));
    uint8_t const most = 3U;
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_433, &k_slow, sim_cc1101.bytes, FCK_SUBGHZ_PACKET_MAX, most));
    TEST_ASSERT_EQUAL(KODE_DENIED,
                      fck_core_subghz_packet_send(HZ_433, &k_slow, sim_cc1101.bytes, FCK_SUBGHZ_PACKET_MAX, most + 1U));
    TEST_ASSERT_EQUAL(KODE_DENIED,
                      fck_core_subghz_packet_send(HZ_433, &k_slow, sim_cc1101.bytes, FCK_SUBGHZ_PACKET_MAX,
                                             FCK_SUBGHZ_SEND_REPEATS_MAX));
    TEST_ASSERT_EQUAL_UINT32(2U, sim_cc1101.packet_sends);
    /* The fast packet is 3.8 ms: all 32 repeats are 0.12 s. */
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_packet_send(HZ_433, &k_fast, k_eight, 8U, FCK_SUBGHZ_SEND_REPEATS_MAX));
}

TEST_CASE("a code goes, and 16 frames of the slowest fit one call", "[subghz][send]")
{
    begin();
    fck_subghz_code_t const code = { .proto = FCK_SUBGHZ_EV1527, .bits = 24U, .key = 0x123456U, .te_us = 350U };
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_code(HZ_433, &code, 4U));
    TEST_ASSERT_EQUAL_UINT32(1U, sim_cc1101.sends);
    /* The slowest te, the most frames, the key with most carrier: still under the cap. */
    fck_subghz_code_t const slow = { .proto = FCK_SUBGHZ_EV1527, .bits = 24U, .key = 0xFFFFFFU,
                                     .te_us = FCK_SUBGHZ_TE_MAX_US };
    TEST_ASSERT_EQUAL(KODE_OK, fck_core_subghz_send_code(HZ_433, &slow, FCK_SUBGHZ_FRAMES_MAX));
    TEST_ASSERT_EQUAL_UINT32(2U, sim_cc1101.sends);
}

