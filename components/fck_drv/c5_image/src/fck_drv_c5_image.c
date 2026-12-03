/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fck_drv_c5_image.c
 * @brief The first bytes of a region bound for the C5, read: fck_drv_c5_image.h.
 *
 * An ESP image starts with esp_image_header_t (ESP-IDF's esp_app_format.h):
 * 0xE9, the number of segments, the flash's mode, speed and size, the entry
 * point, then at byte 12 the chip's ID, 16 bits, and the ESP32-C5's is 23
 * (ESP_CHIP_ID_ESP32C5). An ESP-IDF partition table starts with an entry's
 * magic, 0xAA 0x50. An MCUboot image starts with 0x96F3B83D, little-endian.
 */
#include "fck_drv_c5_image.h"

#include <stdbool.h>

#include "fck_bsp.h"

#define ESP_IMAGE_MAGIC    0xE9U
#define ESP_SEGMENTS_MAX   16U
#define ESP_CHIP_ID_OFFSET 12U
#define TABLE_MAGIC_0      0xAAU
#define TABLE_MAGIC_1      0x50U
#define MCUBOOT_MAGIC      0x96F3B83DUL

static uint32_t le32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static uint16_t chip_id(const uint8_t *head)
{
    return (uint16_t)((uint16_t)head[ESP_CHIP_ID_OFFSET] | ((uint16_t)head[ESP_CHIP_ID_OFFSET + 1U] << 8));
}

/* An ESP image's header, whatever chip it is for: the magic, one to sixteen
 * segments, and a chip ID that fits a byte, as every one ESP-IDF knows does.
 * Bytes of an app's own data seldom look like all three. */
static bool looks_esp(const uint8_t *head, size_t len)
{
    return (FCK_DRV_C5_IMAGE_HEAD <= len) && (ESP_IMAGE_MAGIC == head[0]) && (1U <= head[1]) && (ESP_SEGMENTS_MAX >= head[1]) && (0U == head[ESP_CHIP_ID_OFFSET + 1U]);
}

fck_drv_c5_image_t fck_drv_c5_image_check(uint32_t addr, const uint8_t *head, size_t len)
{
    if ( (NULL == head) || (0U == len) )
    {
        return FCK_DRV_C5_IMAGE_SHORT;
    }
    if ( (4U <= len) && (MCUBOOT_MAGIC == le32(head)) )
    {
        return FCK_DRV_C5_IMAGE_NRF;
    }
    if ( FCK_BSP_C5_BOOTLOADER == addr )
    {
        if ( FCK_DRV_C5_IMAGE_HEAD > len )
        {
            return FCK_DRV_C5_IMAGE_SHORT;
        }
        if ( !looks_esp(head, len) )
        {
            return FCK_DRV_C5_IMAGE_NOT_BOOT;
        }
        return (FCK_BSP_C5_CHIP_ID == chip_id(head)) ? FCK_DRV_C5_IMAGE_OK : FCK_DRV_C5_IMAGE_OTHER_CHIP;
    }
    if ( FCK_BSP_C5_PARTITIONS == addr )
    {
        if ( 2U > len )
        {
            return FCK_DRV_C5_IMAGE_SHORT;
        }
        return ((TABLE_MAGIC_0 == head[0]) && (TABLE_MAGIC_1 == head[1])) ? FCK_DRV_C5_IMAGE_OK
                                                                          : FCK_DRV_C5_IMAGE_NOT_TABLE;
    }
    if ( looks_esp(head, len) && (FCK_BSP_C5_CHIP_ID != chip_id(head)) )
    {
        return FCK_DRV_C5_IMAGE_OTHER_CHIP;
    }
    return FCK_DRV_C5_IMAGE_OK;
}

const char *fck_drv_c5_image_why(fck_drv_c5_image_t r)
{
    switch ( r )
    {
        case FCK_DRV_C5_IMAGE_OK:
            return "it may go there";
        case FCK_DRV_C5_IMAGE_SHORT:
            return "too short for what goes there";
        case FCK_DRV_C5_IMAGE_NRF:
            return "an nRF image, not the C5's";
        case FCK_DRV_C5_IMAGE_OTHER_CHIP:
            return "an ESP image for another chip";
        case FCK_DRV_C5_IMAGE_NOT_BOOT:
            return "not an ESP image, where the bootloader goes";
        case FCK_DRV_C5_IMAGE_NOT_TABLE:
            return "not a partition table, where the table goes";
        default:
            return "unknown";
    }
}
