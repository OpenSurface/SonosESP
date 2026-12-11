// Compile-time switches for the two driver sources in this library ONLY.
//
// The shipped Arduino libraries are prebuilt with LCD_DSI_ISR_CACHE_SAFE,
// DW_GDMA_ISR_IRAM_SAFE and DW_GDMA_OBJ_DRAM_SAFE all off. Redefining them here
// changes nothing in the precompiled SDK; it only selects the matching branches
// in the copies of esp_lcd_panel_dpi.c and dw_gdma.c compiled from this folder,
// which replace the SDK's archive members at link time (see README.md).
#pragma once

#include "sdkconfig.h"
#include "esp_idf_version.h"
#include "esp_attr.h"

// The two .c files are verbatim ESP-IDF 5.5.4 (735507283d) plus the local
// changes listed in README.md, and they share private structs with code that
// stays precompiled (esp_lcd_dsi_bus_t in esp_lcd_mipi_dsi_bus.c). Another IDF
// can change those structs silently, so it has to fail here instead.
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(5, 5, 4)
#error "sonos_scanout: re-diff the pinned DPI/DW-GDMA sources against the new ESP-IDF before building (README.md)"
#endif

// The DSI bus and panel objects are only guaranteed to be in internal RAM when
// the SDK was built with these. Both shipped P4 variants (esp32p4_es and
// esp32p4) set them; a lib-builder change that drops them must stop the build.
#if !CONFIG_IDF_TARGET_ESP32P4 || !CONFIG_LCD_DSI_OBJ_FORCE_INTERNAL || !CONFIG_LCD_DSI_ISR_HANDLER_IN_IRAM
#error "sonos_scanout: needs an ESP32-P4 SDK with LCD_DSI_OBJ_FORCE_INTERNAL and LCD_DSI_ISR_HANDLER_IN_IRAM"
#endif

// Upstream refuses LCD_DSI_ISR_CACHE_SAFE together with flash auto-suspend
// (esp_lcd Kconfig). Neither shipped variant enables it today.
#if CONFIG_SPI_FLASH_AUTO_SUSPEND
#error "sonos_scanout: LCD_DSI_ISR_CACHE_SAFE is not valid with SPI_FLASH_AUTO_SUSPEND"
#endif

// Build-time kill switch. -DSONOS_SCANOUT_CACHE_SAFE=0 compiles the same files
// with the stock (cache-unsafe) branches: interrupts masked during flash writes,
// DW-GDMA objects from default caps. Exactly the SDK's behaviour, still with the
// counters, so a regression can be bisected without removing the library.
#ifndef SONOS_SCANOUT_CACHE_SAFE
#define SONOS_SCANOUT_CACHE_SAFE 1
#endif

#if SONOS_SCANOUT_CACHE_SAFE
#undef CONFIG_DW_GDMA_OBJ_DRAM_SAFE
#define CONFIG_DW_GDMA_OBJ_DRAM_SAFE 1
#undef CONFIG_DW_GDMA_ISR_IRAM_SAFE
#define CONFIG_DW_GDMA_ISR_IRAM_SAFE 1
#undef CONFIG_LCD_DSI_ISR_CACHE_SAFE
#define CONFIG_LCD_DSI_ISR_CACHE_SAFE 1
#endif
