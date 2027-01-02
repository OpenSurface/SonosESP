#ifndef TOUCH_DRIVER_H
#define TOUCH_DRIVER_H

#include <Arduino.h>
#include "lvgl.h"
#include "touch_latch.h"
#include "config.h"   // GT911 pins + TOUCH_PANEL_* come from the SCREEN_SIZE block

// Function declarations
bool touch_init(void);
void touch_read(lv_indev_t *indev, lv_indev_data_t *data);

// The UI task marks a fully dark rest and handles activity from the sampler.
void touch_set_dark(bool dark);
TouchWake touch_take_wake_request(void);

// Auto-dim counts both live touches and screen wakes (including a new track).
void touch_note_activity(void);
uint32_t touch_last_activity_ms(void);

#endif // TOUCH_DRIVER_H
