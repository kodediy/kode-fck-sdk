/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_subghz_tx.c
 * @brief Where the module may transmit: every frequency the CC1101 tunes,
 *        and nowhere else.
 *
 * The SDK closes no band inside the chip's three (fck_bsp.h): which of them
 * may be used where is the app's and its user's. This gate only keeps a
 * send off what the chip cannot tune. A change to it has to fail here first.
 */
#include "unity.h"

#include "fck_bsp.h"
#include "fck_drv_ook.h"
#include "fck_drv_subghz_scan.h"

TEST_CASE("every band the CC1101 tunes may transmit, 315, 433, 868 and 915 too", "[tx]")
{
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(315000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(310000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(318000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(390000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(433920000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(868350000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(915000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(925000000U));
}

TEST_CASE("each band's two ends transmit, the next hertz out does not", "[tx]")
{
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_TOP_MIN_HZ));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_TOP_MAX_HZ));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_MIDDLE_MIN_HZ));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_MIDDLE_MAX_HZ));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_BOTTOM_MIN_HZ));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_TOP_MIN_HZ - 1U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_TOP_MAX_HZ + 1U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_MIDDLE_MIN_HZ - 1U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_MIDDLE_MAX_HZ + 1U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_BOTTOM_MIN_HZ - 1U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ + 1U));
}

TEST_CASE("what the chip does not tune is never transmitted", "[tx]")
{
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(0U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(150000000U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(370000000U));   /* between top and middle */
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(600000000U));   /* between middle and bottom */
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(2440000000U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit(UINT32_MAX));
}

TEST_CASE("the gate is the CC1101's own: may_transmit is tunes, hertz for hertz", "[tx]")
{
    /* A walk over 290-940 MHz in 250 kHz steps, against the three bands as fck_bsp.h gives them. */
    for (uint32_t hz = 290000000U; hz <= 940000000U; hz += 250000U) {
        bool const in = ((hz >= FCK_BSP_SUBGHZ_TOP_MIN_HZ) && (hz <= FCK_BSP_SUBGHZ_TOP_MAX_HZ))
                        || ((hz >= FCK_BSP_SUBGHZ_MIDDLE_MIN_HZ) && (hz <= FCK_BSP_SUBGHZ_MIDDLE_MAX_HZ))
                        || ((hz >= FCK_BSP_SUBGHZ_BOTTOM_MIN_HZ) && (hz <= FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ));
        TEST_ASSERT_EQUAL(in, fck_drv_subghz_scan_may_transmit(hz));
    }
}

TEST_CASE("a transmission's width does not hold it to a band, it only must not wrap", "[tx]")
{
    /* A carrier on the band's edge sends its skirts past it, as the chip does. */
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit_width(FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ, 1000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit_width(FCK_BSP_SUBGHZ_TOP_MIN_HZ, 1000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit_width(868300000U, 2000000U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit_width(433920000U, 0U));
    /* The centre still has to be tuned. */
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(600000000U, 1000U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(FCK_BSP_SUBGHZ_BOTTOM_MAX_HZ + 1U, 0U));
}

TEST_CASE("no width wraps around the frequency's range", "[tx]")
{
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(100U, UINT32_MAX));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(UINT32_MAX, 100U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(0U, 0U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(433920000U, UINT32_MAX));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(433920000U, UINT32_MAX - 1U));
    /* Half of it, rounded up, is the most either side: 2 * 433.92 MHz + 1 wraps below 0 Hz. */
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_may_transmit_width(433920000U, 2U * 433920000U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_may_transmit_width(433920000U, 2U * 433920000U + 1U));
}

/* ---- What one call may keep the carrier on for ---------------------------------------- */

TEST_CASE("the carrier's time is the positive runs times the repeats, the off runs left out", "[tx][cap]")
{
    const int32_t frame[4] = { 350, -1050, 1050, -350 };
    TEST_ASSERT_EQUAL_UINT64(1400U, fck_drv_subghz_scan_on_air_us(frame, 4U, 1U));
    TEST_ASSERT_EQUAL_UINT64(14000U, fck_drv_subghz_scan_on_air_us(frame, 4U, 10U));
    TEST_ASSERT_EQUAL_UINT64(0U, fck_drv_subghz_scan_on_air_us(frame, 4U, 0U));
    TEST_ASSERT_EQUAL_UINT64(0U, fck_drv_subghz_scan_on_air_us(frame, 0U, 5U));
    const int32_t off[2] = { INT32_MIN, -5 };
    TEST_ASSERT_EQUAL_UINT64(0U, fck_drv_subghz_scan_on_air_us(off, 2U, 32U));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, fck_drv_subghz_scan_on_air_us(NULL, 4U, 1U));
}

TEST_CASE("the repeats do not overflow what they multiply", "[tx][cap]")
{
    static int32_t runs[4096];
    for (size_t i = 0U; i < 4096U; i++) {
        runs[i] = INT32_MAX;
    }
    uint64_t const one = 4096U * (uint64_t)INT32_MAX;
    TEST_ASSERT_EQUAL_UINT64(one, fck_drv_subghz_scan_on_air_us(runs, 4096U, 1U));
    TEST_ASSERT_EQUAL_UINT64(one * 255U, fck_drv_subghz_scan_on_air_us(runs, 4096U, 255U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(runs, 4096U, 255U)));
}

TEST_CASE("a call keeps the carrier on for 3 s at most: the cap itself goes, a microsecond more does not", "[tx][cap]")
{
    TEST_ASSERT_EQUAL_UINT32(3000U, FCK_DRV_SUBGHZ_SCAN_SEND_MS_MAX);
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(0U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(2999999U));
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(3000000U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(3000001U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(UINT64_MAX));
    /* By signals: three runs of a second, then a microsecond more; and with repeats. */
    const int32_t three[3]  = { 1000000, 1000000, 1000000 };
    const int32_t three1[4] = { 1000000, 1000000, 1000000, 1 };
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(three, 3U, 1U)));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(three1, 4U, 1U)));
    const int32_t half[2] = { 1500000, -3 };
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(half, 2U, 2U)));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(half, 2U, 3U)));
}

TEST_CASE("the runaway: 4096 seconds of carrier, 32 times over, is refused", "[tx][cap]")
{
    static int32_t runs[4096];
    for (size_t i = 0U; i < 4096U; i += 2U) {
        runs[i]      = 1000000;
        runs[i + 1U] = -1;
    }
    TEST_ASSERT_EQUAL_UINT64((uint64_t)2048U * 1000000U * 32U, fck_drv_subghz_scan_on_air_us(runs, 4096U, 32U));
    TEST_ASSERT_FALSE(fck_drv_subghz_scan_send_fits(fck_drv_subghz_scan_on_air_us(runs, 4096U, 32U)));
}

TEST_CASE("a remote's own signal fits: 16 frames of the slowest te", "[tx][cap]")
{
    static int32_t runs[16U * FCK_DRV_OOK_FRAME_RUNS];
    size_t const   n = fck_drv_ook_encode(FCK_DRV_OOK_EV1527, 24U, 0xFFFFFFU, FCK_DRV_OOK_TE_MAX_US, 16U, runs,
                                          sizeof(runs) / sizeof(runs[0]));
    TEST_ASSERT_TRUE(n > 0U);
    uint64_t const on = fck_drv_subghz_scan_on_air_us(runs, n, 1U);
    TEST_ASSERT_TRUE(on > 1000000U);
    TEST_ASSERT_TRUE(fck_drv_subghz_scan_send_fits(on));
}
