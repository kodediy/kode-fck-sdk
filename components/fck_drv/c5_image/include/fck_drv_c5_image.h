/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fck_drv_c5_image.h
 * @brief Whether a region about to be written into the C5's flash starts the
 *        way what goes at its address must start.
 *
 * The ROM loader writes any bytes anywhere: a bootloader for another chip, an
 * nRF image or a partition table at the wrong address goes in all the same,
 * and the C5 no longer starts until it is written again. The module is never
 * lost (fck_flash() reaches the ROM loader whatever the flash holds), but the
 * mistake is in the first bytes, so it is caught there, before the first
 * sector is erased:
 *
 * - anywhere, an MCUboot image (the nRF's) is refused;
 * - at FCK_BSP_C5_BOOTLOADER, only an ESP image for the ESP32-C5;
 * - at FCK_BSP_C5_PARTITIONS, only an ESP-IDF partition table;
 * - anywhere else, an ESP image for another chip is refused, and any other
 *   bytes are taken: an app, or a data partition of the app's own.
 *
 * Plain C: it reads the bytes it is handed and nothing else, and tests/host
 * runs it as it is. fck_drv_c5_rom hands it the first FCK_DRV_C5_IMAGE_HEAD
 * bytes of each region, a deflated one inflated that far.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** How many of a region's first bytes the check reads: an ESP image's header. */
#define FCK_DRV_C5_IMAGE_HEAD   24U

/** What the first bytes of a region say. */
typedef enum {
    FCK_DRV_C5_IMAGE_OK = 0,      /**< It may go there. */
    FCK_DRV_C5_IMAGE_SHORT,       /**< Too short to be what goes there. */
    FCK_DRV_C5_IMAGE_NRF,         /**< An MCUboot image: the nRF's, not the C5's. */
    FCK_DRV_C5_IMAGE_OTHER_CHIP,  /**< An ESP image for another chip. */
    FCK_DRV_C5_IMAGE_NOT_BOOT,    /**< Not an ESP image, where the bootloader goes. */
    FCK_DRV_C5_IMAGE_NOT_TABLE,   /**< Not a partition table, where the table goes. */
} fck_drv_c5_image_t;

/**
 * @brief Read the first bytes of a region bound for @p addr.
 *
 * @param addr Where it goes in the C5's flash.
 * @param head Its first bytes; NULL is SHORT.
 * @param len  How many: FCK_DRV_C5_IMAGE_HEAD, or the whole region if it is
 *             shorter.
 * @return FCK_DRV_C5_IMAGE_OK, or why it may not go there.
 */
fck_drv_c5_image_t fck_drv_c5_image_check(uint32_t addr, const uint8_t *head, size_t len);

/** @brief The reason, in a few words: a literal, never NULL. */
const char *fck_drv_c5_image_why(fck_drv_c5_image_t r);

#ifdef __cplusplus
}
#endif
