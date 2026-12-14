/**
 * TEMPORARY: weak stand-ins for every Aura module entry point, so each module
 * can be built while the others are still being written. A module's real
 * (strong) definition replaces the stub at link time. Deleted once all modules
 * have landed.
 */
#include "aura_ui.h"

#define W __attribute__((weak))

W void buildAuraPlayer(void) {}
W void auraRestoreTrackLabels(void) {}
W void auraPlayerSync(void) {}
W bool auraPlayerBuilt(void) { return false; }

W bool auraShowRooms(void) { return false; }
W bool auraShowQueue(void) { return false; }
W bool auraShowSleep(void) { return false; }
W void auraCloseDrawer(void) {}
W bool auraDrawerOpen(void) { return false; }
W void auraDrawersNotify(uint32_t) {}

W void createAuraLibrary(void) {}
W void auraOpenLibrary(void) {}

W void createAuraSettings(void) {}
W void auraOpenSettings(AuraSection) {}
W void auraOpenUpdate(void) {}

W void buildAuraFace(lv_obj_t*) {}
W void auraFaceTick(const struct tm*) {}
W lv_obj_t* auraFaceRoot(void) { return nullptr; }
W void auraFaceBackdrop(lv_obj_t*, bool) {}
W void buildDuoFace(lv_obj_t*) {}
W void duoFaceTick(const struct tm*) {}
W lv_obj_t* duoFaceRoot(void) { return nullptr; }
W void duoFaceBackdrop(lv_obj_t*, bool) {}
W void buildDialFace(lv_obj_t*) {}
W void dialFaceTick(const struct tm*) {}
W lv_obj_t* dialFaceRoot(void) { return nullptr; }
W void dialFaceBackdrop(lv_obj_t*, bool) {}
W void buildQuietFace(lv_obj_t*) {}
W void quietFaceTick(const struct tm*) {}
W lv_obj_t* quietFaceRoot(void) { return nullptr; }
W void quietFaceBackdrop(lv_obj_t*, bool) {}
