/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_c5_image.c
 * @brief fck_drv_c5_image: what the first bytes of a region bound for the C5
 *        say, before the ROM loader erases a sector.
 *
 * The heads are the first 24 bytes of fck-c5 0.3.0's images as the release
 * carries them (firmware/README.md lists their SHA-256) and of fck-nrf 0.2.0's
 * zephyr.signed.bin. What matters most is what must never pass: the nRF's
 * image, or an image for another chip, where the C5's bootloader goes.
 */
#include <string.h>

#include "unity.h"

#include "fck_bsp.h"
#include "fck_drv_c5_image.h"

static const uint8_t BOOT[24] = {
    0xe9, 0x03, 0x02, 0x2f, 0xa0, 0xbb, 0x84, 0x40, 0xee, 0x00, 0x00, 0x00,
    0x17, 0x00, 0x00, 0x64, 0x00, 0xc7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
};
static const uint8_t TABLE[24] = {
    0xaa, 0x50, 0x01, 0x02, 0x00, 0x90, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00,
    0x6e, 0x76, 0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t APP[24] = {
    0xe9, 0x05, 0x02, 0x2f, 0x26, 0x06, 0x80, 0x40, 0xee, 0x00, 0x00, 0x00,
    0x17, 0x00, 0x00, 0x64, 0x00, 0xc7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
};
static const uint8_t NRF[24] = {
    0x3d, 0xb8, 0xf3, 0x96, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00,
    0xa4, 0xe2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
};

/* @p src with its chip ID (bytes 12 and 13) changed to @p id. */
static void with_chip(uint8_t out[24], const uint8_t src[24], uint16_t id)
{
    memcpy(out, src, 24U);
    out[12] = (uint8_t)(id & 0xFFU);
    out[13] = (uint8_t)(id >> 8);
}

TEST_CASE("fck-c5's three images go where an ESP-IDF build puts them", "[c5_image]")
{
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, BOOT, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, TABLE, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(FCK_BSP_C5_APP, APP, 24U));
}

TEST_CASE("the nRF's image is refused at any address of the C5", "[c5_image]")
{
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NRF, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, NRF, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NRF, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, NRF, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NRF, fck_drv_c5_image_check(FCK_BSP_C5_APP, NRF, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NRF, fck_drv_c5_image_check(0x200000U, NRF, 4U));
}

TEST_CASE("an image built for another ESP chip is refused, the bootloader and the app alike", "[c5_image]")
{
    uint8_t s3[24];
    uint8_t c6[24];
    with_chip(s3, BOOT, 0x0009U);   /* ESP_CHIP_ID_ESP32S3 */
    with_chip(c6, APP, 0x000DU);    /* ESP_CHIP_ID_ESP32C6 */
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OTHER_CHIP, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, s3, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OTHER_CHIP, fck_drv_c5_image_check(FCK_BSP_C5_APP, c6, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OTHER_CHIP, fck_drv_c5_image_check(0x110000U, c6, 24U));
}

TEST_CASE("where the bootloader goes, only an ESP image; where the table goes, only a table", "[c5_image]")
{
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NOT_BOOT, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, TABLE, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NOT_TABLE, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, APP, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NOT_TABLE, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, BOOT, 24U));

    /* 0xE9 but no segments, or a chip ID past a byte: not an ESP image's header. */
    uint8_t b[24];
    memcpy(b, BOOT, 24U);
    b[1] = 0U;
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NOT_BOOT, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, b, 24U));
    with_chip(b, BOOT, 0x1700U);
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_NOT_BOOT, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, b, 24U));
}

TEST_CASE("elsewhere, an app's own data goes in whatever it starts with", "[c5_image]")
{
    static const uint8_t data[8] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(0x9000U, data, sizeof(data)));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(0x300000U, TABLE, 24U));

    /* 0xE9 in a short region, or with no segments, is data, not an image for another chip. */
    uint8_t e9[24];
    with_chip(e9, APP, 0x0009U);
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(0x300000U, e9, 16U));
    e9[1] = 0x40U;
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(0x300000U, e9, 24U));
}

TEST_CASE("a head too short for what goes there is refused, and nothing is read past it", "[c5_image]")
{
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_SHORT, fck_drv_c5_image_check(FCK_BSP_C5_BOOTLOADER, BOOT, 23U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_SHORT, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, TABLE, 1U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_SHORT, fck_drv_c5_image_check(FCK_BSP_C5_APP, NULL, 24U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_SHORT, fck_drv_c5_image_check(FCK_BSP_C5_APP, APP, 0U));
    TEST_ASSERT_EQUAL(FCK_DRV_C5_IMAGE_OK, fck_drv_c5_image_check(FCK_BSP_C5_PARTITIONS, TABLE, 2U));
}

TEST_CASE("every answer has its reason in words", "[c5_image]")
{
    for (int r = (int)FCK_DRV_C5_IMAGE_OK; r <= (int)FCK_DRV_C5_IMAGE_NOT_TABLE; r++) {
        const char *why = fck_drv_c5_image_why((fck_drv_c5_image_t)r);
        TEST_ASSERT_NOT_NULL(why);
        TEST_ASSERT_TRUE(strcmp("unknown", why) != 0);
    }
    TEST_ASSERT_EQUAL_STRING("unknown", fck_drv_c5_image_why((fck_drv_c5_image_t)99));
}
