/**
 * Aura - the contract between the Aura screens and the rest of the firmware.
 *
 * Every Aura module exports exactly what is declared here and nothing else is
 * reached across module boundaries. The data layer (Sonos controller, art task,
 * lyrics, weather, OTA, NVS) is NOT reimplemented: Aura calls it.
 *
 *   module                 file(s)                         owns
 *   ─────────────────────  ──────────────────────────────  ─────────────────────────────
 *   palette + kit          src/aura/aura_palette.cpp       colours, shared styles (aura.h)
 *                          src/aura/aura_kit.cpp           primitives (aura.h)
 *   time + weather text    src/aura/aura_time.cpp          the helpers below
 *   player                 src/aura/aura_player.cpp        scr_main for the Aura theme
 *   drawers                src/aura/aura_drawers.cpp       Rooms, Queue, Sleep timer
 *   library                src/aura/aura_library.cpp       what to play (replaces Sources)
 *   clock faces            src/aura/aura_faces.cpp         Aura, Duo, Dial, Quiet
 *   settings               src/aura/aura_settings*.cpp     five sections + sub-pages
 */
#ifndef AURA_UI_H
#define AURA_UI_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "lvgl.h"

// ── Time and weather text (aura_time.cpp) ───────────────────────────────────
// All LVGL-thread only, never block (getLocalTime with a zero timeout).

// "18:24" or "6:24" (12-hour drops the leading zero). `ampm` gets "AM"/"PM" in
// 12-hour mode and "" otherwise (may be NULL). False before NTP sync.
bool auraTimeText(const struct tm* t, char* hhmm, size_t n, char* ampm, size_t an);
// Hours and minutes separately, for faces that colour the colon: "18" / "24".
void auraTimeParts(const struct tm* t, char* hh, size_t hn, char* mm, size_t mn);
// "Sunday 13 December" (no leading zero on the day).
void auraDateText(const struct tm* t, char* out, size_t n);
// Now, or false before NTP sync.
bool auraNow(struct tm* out);
// True when weather is switched on and a forecast has arrived.
bool auraWeatherValid(void);
// The Aura icon (AU_IC_*) for a WMO code. `night` picks the moon for clear sky.
const char* auraWxGlyph(int wmo, bool night);
// "Partly cloudy" - sentence case.
const char* auraWxCondition(int wmo);
// True when `hour` (0-23, location-local) is before sunrise or after sunset.
bool auraIsNightHour(int hour);
// "22:15" / "10:15 PM": the clock time `secs_left` from now. False before NTP.
bool auraStopTimeText(int secs_left, char* out, size_t n);

// ── Player (aura_player.cpp) ────────────────────────────────────────────────
void buildAuraPlayer(void);          // ThemeBuildFn - the THEMES[0] builder
void auraRestoreTrackLabels(void);   // themeRestoreTrackLabels() for Aura
// Repaints the Aura player from the ui_* caches and the current device. Called
// at the end of every updateUI(), after a palette change and after a mode
// change. Cheap when nothing changed. No-op unless the Aura player is built.
void auraPlayerSync(void);
bool auraPlayerBuilt(void);          // the current scr_main is an Aura player
// Called whenever the art task publishes a cover colour (displayCompletedArt)
// and when the player shows no artwork (rgb = AURA_HEX_NEUTRAL). Starts the
// palette cross-fade for every theme that uses Aura screens.
// (Implemented in aura_palette.cpp.)
void auraOnCoverColour(uint32_t rgb);

// ── Persisted Aura preferences (aura_palette.cpp; NVS via wifiPrefs) ────────
// Settings > Appearance writes these through the setters, which persist and
// apply. LVGL thread only (NVS is not legal from PSRAM-stack tasks).
extern bool aura_colour_from_cover;   // NVS "au_cover", default true. false = neutral slate always
extern bool aura_player_clock;        // NVS "au_pclock", default true: the caption under the cover
                                      // shows time, date and weather instead of "Next"
void auraPrefsLoad(void);             // once in setup(), before any Aura screen is built
void auraSetColourFromCover(bool on);
void auraSetPlayerClock(bool on);     // also calls auraPlayerSync()
// Appearance > Home screen. true = the clock (a face with the player in it) is
// home: it comes up AURA_HOME_CLOCK_IDLE_MS after the last touch on the player,
// whatever is playing, whatever "Show the clock" says; a tap opens the player.
extern bool aura_home_clock;          // NVS "au_home", default false
#define AURA_HOME_CLOCK_IDLE_MS 15000
void auraSetHomeClock(bool on);

// ── Drawers (aura_drawers.cpp) ──────────────────────────────────────────────
// Built when opened, over whatever screen is active, and deleted when closed or
// when the screen changes - so nothing in them can outlive its parent.
// ── Lyrics reel (aura_lyrics.cpp) ───────────────────────────────────────────
void auraLyricsBuild(lv_obj_t* cover);   // once per player, inside the cover box
void auraLyricsAllow(bool on);           // the toggle and the mode: may lyrics show at all

bool auraShowRooms(void);
// The same Rooms list drawn into Settings > Speakers: attach when its screen
// loads (draws, then reads the topology and draws again), detach when it
// unloads, tick once a second while it shows (keeps the volume honest).
void auraRoomsAttach(lv_obj_t* list, lv_obj_t* sub, int w);
void auraRoomsDetach(lv_obj_t* list);
void auraRoomsTick(void);
bool auraShowQueue(void);
bool auraShowSleep(void);
void auraCloseDrawer(void);
bool auraDrawerOpen(void);
// From processUpdates(): something changed. Drawers refresh only what is open.
#define AURA_UPD_QUEUE   0x01
#define AURA_UPD_GROUPS  0x02
void auraDrawersNotify(uint32_t what);

// ── Library (aura_library.cpp) ──────────────────────────────────────────────
void createAuraLibrary(void);        // once at boot (assigns scr_sources/scr_browse)
void auraOpenLibrary(void);

// ── Settings (aura_settings*.cpp) ───────────────────────────────────────────
typedef enum {
    AURA_SET_APPEARANCE = 0,
    AURA_SET_SCREEN,
    AURA_SET_CLOCK,
    AURA_SET_SPEAKERS,
    AURA_SET_NETWORK,
    AURA_SET_SYSTEM,
    AURA_SET_COUNT
} AuraSection;
// Once at boot, in place of every legacy create*Screen() for settings. MUST run
// before the boot-OTA block in setup(): it assigns scr_ota, scr_wifi and every
// global the OTA and Wi-Fi code writes into, and loads ota_channel from NVS.
void createAuraSettings(void);
void auraOpenSettings(AuraSection s);
void auraOpenUpdate(void);           // the update page (toast tap, boot OTA)

// ── Clock faces (aura_faces.cpp) ────────────────────────────────────────────
// ClockFaceDef rows. Faces share one root each; see clock_face.h.
void buildAuraFace(lv_obj_t* parent);   void auraFaceTick(const struct tm* now);
lv_obj_t* auraFaceRoot(void);           void auraFaceBackdrop(lv_obj_t* root, bool over_photo);
void buildDuoFace(lv_obj_t* parent);    void duoFaceTick(const struct tm* now);
lv_obj_t* duoFaceRoot(void);            void duoFaceBackdrop(lv_obj_t* root, bool over_photo);
void buildDialFace(lv_obj_t* parent);   void dialFaceTick(const struct tm* now);
lv_obj_t* dialFaceRoot(void);           void dialFaceBackdrop(lv_obj_t* root, bool over_photo);
void buildQuietFace(lv_obj_t* parent);  void quietFaceTick(const struct tm* now);
lv_obj_t* quietFaceRoot(void);          void quietFaceBackdrop(lv_obj_t* root, bool over_photo);

#endif // AURA_UI_H
