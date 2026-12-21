// Serial navigation for dev-tools builds (src/dev/devnav.cpp). AURA_DEV_NAV is
// 0 in the normal firmware and follows SONOS_DEV_TOOLS otherwise (config.h).
#ifndef AURA_DEVNAV_H
#define AURA_DEVNAV_H

#include "config.h"

#if AURA_DEV_NAV
// True when `cmd` was a "nav ..." command (handled).
bool auraDevNavCommand(const char* cmd);
// Set by "nav clock"; the clock trigger treats it as an immediate trigger.
extern volatile bool aura_dev_force_clock;
#endif

#endif // AURA_DEVNAV_H
