// Private glue between the two driver copies in this library. Not an SDK API.
#pragma once

#include <stdbool.h>
#include "esp_private/dw_gdma.h"

#ifdef __cplusplus
extern "C" {
#endif

// Call before dw_gdma_channel_register_event_callbacks(). The DW-GDMA driver
// cannot see what the callback will dereference (the DPI panel's link lists);
// the caller says whether all of it is in internal RAM. false keeps the
// channel interrupt off ESP_INTR_FLAG_IRAM, i.e. the stock behaviour.
void sonos_scanout_dw_allow_iram_isr(dw_gdma_channel_handle_t chan, bool allow);

// What the channel interrupt was actually allocated with.
bool sonos_scanout_dw_iram_isr(dw_gdma_channel_handle_t chan);

// Channel and group object placement, and a link list's.
bool sonos_scanout_dw_channel_internal(dw_gdma_channel_handle_t chan);
bool sonos_scanout_dw_link_internal(dw_gdma_link_list_handle_t list);

#ifdef __cplusplus
}
#endif
