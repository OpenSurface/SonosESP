// Shared between the files of src/dev/ only. Nothing outside this folder
// includes it: the rest of the firmware sees include/dev_tools.h.
#ifndef DEV_INTERNAL_H
#define DEV_INTERNAL_H

// screenshot.cpp
bool devScreenshotService(void);                // sends a captured frame; true if it did
bool devScreenshotCommand(const char* cmd);     // "screenshot" | "shotline <hex>" | "shotfree"

#endif // DEV_INTERNAL_H
