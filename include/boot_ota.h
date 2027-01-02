#pragma once

#include <stdint.h>
#include "config.h"

namespace boot_ota {

enum class Request { None, Consumed, ClearFailed };

// Both success and failure restart the panel. Neither is safe until the
// request is spent. Treat an unreadable flag after the write as still set.
template <typename Prefs>
Request consumePending(Prefs& prefs) {
    if (!prefs.getBool(NVS_KEY_OTA_PENDING, false)) return Request::None;
    if (!prefs.putBool(NVS_KEY_OTA_PENDING, false) || prefs.getBool(NVS_KEY_OTA_PENDING, true)) {
        return Request::ClearFailed;
    }
    return Request::Consumed;
}

inline bool enoughDma(uint32_t free_dma) {
    return free_dma >= OTA_TARGET_FREE_DMA;
}

} // namespace boot_ota
