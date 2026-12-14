// Dev-only serial navigation (src/aura/aura_devnav.cpp). Off unless -DAURA_DEV_NAV=1.
#ifndef AURA_DEVNAV_H
#define AURA_DEVNAV_H

#ifndef AURA_DEV_NAV
#define AURA_DEV_NAV 0
#endif

#if AURA_DEV_NAV
// True when `cmd` was a "nav ..." command (handled).
bool auraDevNavCommand(const char* cmd);
// Set by "nav clock"; the clock trigger treats it as an immediate trigger.
extern volatile bool aura_dev_force_clock;
// Also set by "nav clock": the clock stays up while music plays, until `nav player`.
extern volatile bool aura_dev_hold_clock;
#endif

#endif // AURA_DEVNAV_H
