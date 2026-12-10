#ifndef DISPLAY_DRIVER_H
#define DISPLAY_DRIVER_H

#include <Arduino.h>
#include "lvgl.h"
#include "config.h"   // DISPLAY_WIDTH / DISPLAY_HEIGHT come from the SCREEN_SIZE block

// Display specifications (MIPI DSI). App sees LANDSCAPE dimensions; the driver
// rotates to the panel's portrait orientation. DISPLAY_WIDTH/HEIGHT are defined
// per variant in config.h (SCREEN_SIZE) — do not redefine them here.
#define DISPLAY_BUF_SIZE (DISPLAY_WIDTH * DISPLAY_HEIGHT)  // Full frame buffer

// LCD_RST and touch pins are defined per variant in config.h (SCREEN_SIZE block).

// Note: MIPI DSI interface uses dedicated hardware pins on ESP32-P4
// No manual pin configuration needed for DSI data/clock

// Function declarations
bool display_init(void);
void display_deinit(void);
void display_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map);
void display_set_brightness(uint8_t brightness_percent);

// Call immediately before EVERY deliberate esp_restart()/ESP.restart():
//
//     display_prepare_for_restart();
//     ESP.restart();
//
// Backlight off, then MIPI DCS display-off (0x28) and sleep-in (0x10), so the
// panel is dark when its video signal stops. Without it the LCD controller
// sits in its power-on state between the reset and the boot screen's first
// paint - a flat blue field, for a couple of seconds.
//
// Takes ~170 ms and always returns: it does not restart the chip itself, takes
// no mutex, makes no LVGL call, and skips the panel commands if the display was
// never initialised. Safe from any task with an internal-RAM stack (the same
// rule esp_restart() already imposes - see the DMA-recovery note in main.cpp).
// After it runs, display_set_brightness() keeps the backlight at 0, so an
// auto-dim fade on another task cannot relight it before the reset lands.
void display_prepare_for_restart(void);

// Drive the backlight line low. For the top of setup(), before display_init()
// takes the pin over for PWM; a no-op once the display is up.
void display_hold_backlight_dark(void);

#endif // DISPLAY_DRIVER_H
