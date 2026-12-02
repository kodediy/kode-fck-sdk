idf_component_register(SRCS "fck_c5.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_uart esp_driver_gpio esp_wifi esp_event esp_timer bt
                                     esp_app_format)

# What would close the module to the Kode for good stops the build, as the template's main.c does with
# #error (c5/main/main.c). Here and not in fck_c5.c, so that the image of a version stays the bytes it
# was released as. The Kode writes this C5 through its ROM loader and reads its starts in the ROM's log,
# and each of these burns eFuses the first time the firmware starts. sdkconfig.defaults sets none; this
# keeps a menuconfig, or an sdkconfig older than the defaults, from setting one. The bootloader's
# anti-rollback (secure version 4) burns nothing in ESP-IDF v6.1 and is allowed.
# tools/check_firmware.sh checks the sources and, in CI, the build.
foreach(burns SECURE_BOOT SECURE_FLASH_ENC_ENABLED SECURE_ENABLE_SECURE_ROM_DL_MODE
              SECURE_DISABLE_ROM_DL_MODE BOOTLOADER_APP_ANTI_ROLLBACK BOOT_ROM_LOG_ALWAYS_OFF
              BOOT_ROM_LOG_ON_GPIO_HIGH BOOT_ROM_LOG_ON_GPIO_LOW)
    if(CONFIG_${burns})
        message(FATAL_ERROR "CONFIG_${burns} burns an eFuse the first time fck-c5 starts, and then the "
                            "Kode can no longer write this C5 through its ROM loader. Turn it off in "
                            "idf.py menuconfig.")
    endif()
endforeach()
