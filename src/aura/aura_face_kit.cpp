/**
 * Aura clock faces - shared parts. See aura_face_kit.h.
 *
 * Threading: everything here runs on the LVGL thread (the face builders at boot
 * or from Settings, the ticks from clock_tick_cb, the key handlers from LVGL
 * events). The only cross-task data are the SonosDevice fields, copied under
 * deviceMutex, and the weather globals, which clockBgTask writes lock-free by
 * design (a torn read is cosmetic).
 */
#include <Arduino.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "aura_face_kit.h"
#include "ui_common.h"
#include "clock_screen.h"
#include "config.h"

// Not palette colours, so they live here as plain styles: the photo scrim and
// the night screen's black ground and its two dim reds.
#define AF_HEX_NIGHT_DIM   0x5C2C22   // ClockFaces.py NIGHT_DIM: the caption under the night digits
#define AF_PHOTO_SCRIM_OPA 92         // 36 %: ClockPhoto's flat veil over the daily photo
#define AF_OPTIMISTIC_MS   2500       // how long a tapped play/pause outranks the last poll

static lv_style_t s_st_scrim, s_st_night_bg, s_st_night_ink, s_st_night_dim;
static bool s_inited = false;

static void afInit(void) {
    if (s_inited) return;
    s_inited = true;
    // The faces are built from createClockScreen() whatever the player theme
    // is, so the shared role styles may not exist yet. Idempotent.
    auraInit();
    lv_style_init(&s_st_scrim);
    lv_style_set_bg_color(&s_st_scrim, lv_color_hex(AURA_HEX_SCRIM));
    lv_style_set_bg_opa(&s_st_scrim, AF_PHOTO_SCRIM_OPA);
    lv_style_init(&s_st_night_bg);
    lv_style_set_bg_color(&s_st_night_bg, lv_color_hex(AURA_HEX_SCRIM));
    lv_style_set_bg_opa(&s_st_night_bg, LV_OPA_COVER);
    lv_style_init(&s_st_night_ink);
    lv_style_set_text_color(&s_st_night_ink, lv_color_hex(AURA_HEX_NIGHT));
    lv_style_init(&s_st_night_dim);
    lv_style_set_text_color(&s_st_night_dim, lv_color_hex(AF_HEX_NIGHT_DIM));
}

// ── session ─────────────────────────────────────────────────────────────────
// Two kinds of session (clock_art_live, set when the clock triggers):
//  - live (no photo background): the art task keeps running, so the face shows
//    whatever cover the player holds and re-binds each time it changes;
//  - frozen (photo background): the art task is stopped (SDIO defence), so the
//    cover in art_dsc is the one that was up when the clock came on. Remember
//    which track that was; the face shows it only while it is still that track.
static uint32_t s_sess_gen = 1;
static char     s_sess_title[160];
static bool     s_sess_art = false;
static bool     s_sess_live = false;

static void afSessionStart(void) {
    s_sess_gen++;
    // ui_title is updateUI()'s copy of the track, written on this thread.
    strlcpy(s_sess_title, ui_title.c_str(), sizeof(s_sess_title));
    // The player shows img_album only while it holds this track's cover; when
    // the track has no art, art_dsc still holds the PREVIOUS cover's pixels.
    s_sess_art = art_dsc.data != nullptr && img_album && !lv_obj_is_hidden(img_album);
    s_sess_live = clock_art_live;
}

// ── text ────────────────────────────────────────────────────────────────────
void afSet(lv_obj_t* l, const char* s) {
    if (!l) return;
    const char* cur = lv_label_get_text(l);
    if (cur && strcmp(cur, s) == 0) return;
    lv_label_set_text(l, s);
}

void afShow(lv_obj_t* o, bool show) {
    if (!o) return;
    if (lv_obj_is_hidden(o) != show) return;
    lv_obj_set_hidden(o, !show);
}

lv_obj_t* afText(lv_obj_t* parent, const lv_font_t* f, AuraInk ink, const char* txt,
                 int x, int y, int w, int h, lv_text_align_t al) {
    lv_obj_t* l = auraLabel(parent, f, ink, txt, w);
    if (w > 0 && al != LV_TEXT_ALIGN_LEFT) lv_obj_set_style_text_align(l, al, LV_PART_MAIN);
    lv_obj_set_pos(l, SX(x), SY(y) + (SY(h) - lv_font_get_line_height(f)) / 2);
    return l;
}

void afFit(lv_obj_t* l, const char* s, int max_w) {
    if (!l) return;
    const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
    lv_point_t sz;
    lv_text_get_size(&sz, s, f, lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t w = sz.x + 1;                     // +1: exactly the text width can wrap on rounding
    if (w > SX(max_w)) w = SX(max_w);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_label_set_text(l, s);
}

lv_obj_t* afRow(lv_obj_t* parent, int x, int y, int w, int h, int gap, lv_flex_align_t main) {
    lv_obj_t* r = auraBox(parent, x, y, w, h, AU_FILL_NONE, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, main, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, SX(gap), LV_PART_MAIN);
    return r;
}

// ── digits ──────────────────────────────────────────────────────────────────
void afDigitsBuild(AfDigits* d, lv_obj_t* parent, int size, int x, int line_y, int w, AfAlign al,
                   AuraInk digits, AuraInk colon) {
    afInit();
    memset(d, 0, sizeof(*d));
    int ink;
    if (size >= 240)      { d->font = AF_FONT_240; ink = AF_INK_240; }
    else if (size >= 175) { d->font = AF_FONT_175; ink = AF_INK_175; }
    else                  { d->font = AF_FONT_140; ink = AF_INK_140; }
    d->x = x;
    d->w = w;
    d->top = line_y + ink;
    d->align = al;
    // Three labels so the colon can take its own ink (the accent, as designed).
    d->hh    = auraLabel(parent, d->font, digits, "", 0);
    d->colon = auraLabel(parent, d->font, colon, ":", 0);
    d->mm    = auraLabel(parent, d->font, digits, "", 0);
    d->suf   = auraLabel(parent, &font_text_32, AU_TEXT2, "", 0);
    lv_obj_t* all[] = { d->hh, d->colon, d->mm, d->suf };
    for (lv_obj_t* o : all) lv_obj_set_hidden(o, true);
}

// Places the run "hh:mm[ PM]" in its line box. Measured, not guessed: the face
// is proportional ('1' is 94 px at 240, '0' 163), so the row must re-centre
// whenever the digits change.
static void digitsLayout(AfDigits* d) {
    lv_point_t a, b, c, s = { 0, 0 };
    lv_text_get_size(&a, d->t_hh, d->font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&b, ":", d->font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&c, d->t_mm, d->font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int32_t gap = 0;
    if (d->t_suf[0]) {
        lv_text_get_size(&s, d->t_suf, &font_text_32, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        gap = SX(14);
    }
    const int32_t total = a.x + b.x + c.x + gap + s.x;
    int32_t x0 = SX(d->x);
    if (d->align == AF_CENTRE) x0 += (SX(d->w) - total) / 2;
    const int32_t y = SY(d->top);
    lv_obj_set_pos(d->hh, x0, y);
    lv_obj_set_pos(d->colon, x0 + a.x, y);
    lv_obj_set_pos(d->mm, x0 + a.x + b.x, y);
    // The suffix sits on the digits' baseline, as in Clock12h.
    const int32_t base = y + lv_font_get_line_height(d->font) - d->font->base_line;
    const int32_t sy = base - (lv_font_get_line_height(&font_text_32) - font_text_32.base_line);
    lv_obj_set_pos(d->suf, x0 + a.x + b.x + c.x + gap, sy);
}

static void digitsVisible(AfDigits* d) {
    const bool on = d->ready && !d->off;
    afShow(d->hh, on);
    afShow(d->colon, on);
    afShow(d->mm, on);
    afShow(d->suf, on && d->t_suf[0]);
}

void afDigitsSet(AfDigits* d, const struct tm* t) {
    if (!d->hh || !t) return;
    char hh[4], mm[4];
    auraTimeParts(t, hh, sizeof(hh), mm, sizeof(mm));
    const char* suf = clock_12h ? (t->tm_hour < 12 ? "AM" : "PM") : "";
    if (strcmp(hh, d->t_hh) || strcmp(mm, d->t_mm) || strcmp(suf, d->t_suf) || !d->ready) {
        strlcpy(d->t_hh, hh, sizeof(d->t_hh));
        strlcpy(d->t_mm, mm, sizeof(d->t_mm));
        strlcpy(d->t_suf, suf, sizeof(d->t_suf));
        lv_label_set_text(d->hh, d->t_hh);
        lv_label_set_text(d->mm, d->t_mm);
        lv_label_set_text(d->suf, d->t_suf);
        digitsLayout(d);
    }
    d->ready = true;
    digitsVisible(d);
}

void afDigitsShow(AfDigits* d, bool show) {
    d->off = !show;
    digitsVisible(d);
}

// ── weather ─────────────────────────────────────────────────────────────────
void afWxNowBuild(AfWxNow* w, lv_obj_t* parent, int x, int y, int width, bool right) {
    w->row  = afRow(parent, x, y, width, 32, 10, right ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START);
    w->icon = auraIcon(w->row, &font_aura_24, AU_TEXT2, AU_IC_CLOUD);
    w->temp = auraLabel(w->row, &font_text_20, AU_TEXT, "", 0);
    w->cond = auraLabel(w->row, &font_text_16, AU_TEXT2, "", 0);
    lv_obj_set_hidden(w->row, true);
}

void afWxNowSet(AfWxNow* w, const struct tm* now) {
    if (!w->row) return;
    if (!auraWeatherValid()) { afShow(w->row, false); return; }
    char buf[16];
    afSet(w->icon, auraWxGlyph(clock_wx_wmo, now ? auraIsNightHour(now->tm_hour) : false));
    snprintf(buf, sizeof(buf), "%d°", clock_wx_temp);
    afSet(w->temp, buf);
    afSet(w->cond, auraWxCondition(clock_wx_wmo));
    afShow(w->row, true);
}

void afForecastBuild(AfForecast* f, lv_obj_t* parent, int x, int y, int width, bool cols) {
    const int slot = width / 6;
    const int h = cols ? 76 : 32;
    f->box = auraBox(parent, x, y, width, h, AU_FILL_NONE, 0);
    for (int i = 0; i < 6; i++) {
        lv_obj_t* cell;
        if (cols) {
            cell = auraBox(f->box, i * slot, 0, slot, h, AU_FILL_NONE, 0);
            lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_row(cell, SY(6), LV_PART_MAIN);
        } else {
            cell = afRow(f->box, i * slot, 0, slot, h, 8, LV_FLEX_ALIGN_CENTER);
        }
        f->hr[i]  = auraLabel(cell, &font_text_14, AU_TEXT3, "", 0);
        f->ic[i]  = auraIcon(cell, &font_aura_24, AU_TEXT2, AU_IC_CLOUD);
        f->tmp[i] = auraLabel(cell, &font_text_16, AU_TEXT, "", 0);
    }
    lv_obj_set_hidden(f->box, true);
}

void afForecastSet(AfForecast* f) {
    if (!f->box) return;
    if (!auraWeatherValid()) { afShow(f->box, false); return; }
    char buf[12];
    for (int i = 0; i < 6; i++) {
        // .hour is the forecast location's own hour (Open-Meteo timezone=auto).
        const int h = clock_wx_hourly[i].hour;
        if (clock_12h) snprintf(buf, sizeof(buf), "%dh", (h % 12) ? h % 12 : 12);
        else           snprintf(buf, sizeof(buf), "%02dh", h);
        afSet(f->hr[i], buf);
        afSet(f->ic[i], auraWxGlyph(clock_wx_hourly[i].wmo, auraIsNightHour(h)));
        snprintf(buf, sizeof(buf), "%d°", clock_wx_hourly[i].temp);
        afSet(f->tmp[i], buf);
    }
    afShow(f->box, true);
}

void afSunText(const char* hhmm, char* out, size_t n) {
    int h, m;
    if (!clock_12h || !hhmm || sscanf(hhmm, "%d:%d", &h, &m) != 2 || h < 0 || h > 23) {
        snprintf(out, n, "%s", hhmm ? hhmm : "");
        return;
    }
    snprintf(out, n, "%d:%02d %s", (h % 12) ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
}

// ── now playing ─────────────────────────────────────────────────────────────
static AfNow    s_np;
static uint32_t s_opt_until = 0;     // a tapped play/pause, until the poll agrees
static bool     s_opt_playing = false;

// Copies at most n-1 bytes without leaving half a UTF-8 sequence at the end
// (a cut multi-byte character would draw as a box). True when dst changed.
static bool copyText(char* dst, size_t n, const String& s) {
    char tmp[160];
    size_t cap = n < sizeof(tmp) ? n : sizeof(tmp);
    size_t len = s.length();
    if (len >= cap) {
        len = cap - 1;
        size_t k = len;
        while (k > 0 && ((uint8_t)s[k] & 0xC0) == 0x80) k--;   // back to the lead byte
        len = k;
    }
    memcpy(tmp, s.c_str(), len);
    tmp[len] = 0;
    if (strcmp(tmp, dst) == 0) return false;
    memcpy(dst, tmp, len + 1);
    return true;
}

static bool optimistic(void) {
    return s_opt_until && (int32_t)(s_opt_until - millis()) > 0;
}

const AfNow* afNowRead(void) {
    SonosDevice* d = sonos.getCurrentDevice();
    SemaphoreHandle_t m = sonos.getDeviceMutex();
    if (!d || !m) {
        if (s_np.dev || s_np.title[0]) s_np.gen++;
        memset(&s_np, 0, offsetof(AfNow, gen));
        s_np.title[0] = s_np.artist[0] = s_np.album[0] = s_np.room[0] = 0;
        return &s_np;
    }
    s_np.dev = true;
    if (xSemaphoreTake(m, pdMS_TO_TICKS(30)) == pdTRUE) {
        String t = d->currentTrack, a = d->currentArtist, al = d->currentAlbum, r = d->roomName;
        xSemaphoreGive(m);
        bool ch = copyText(s_np.title, sizeof(s_np.title), t);
        ch |= copyText(s_np.artist, sizeof(s_np.artist), a);
        ch |= copyText(s_np.album, sizeof(s_np.album), al);
        ch |= copyText(s_np.room, sizeof(s_np.room), r);
        if (ch) s_np.gen++;
    }
    // Lock busy: the text above stays as it was; scalars are single-word reads.
    s_np.track = s_np.title[0] != 0;
    const bool polled = d->isPlaying;
    if (optimistic() && polled != s_opt_playing) s_np.playing = s_opt_playing;
    else { s_np.playing = polled; s_opt_until = 0; }

    int dur = d->durationSeconds, pos = d->relTimeSeconds;
    const uint32_t read_ms = d->posReadMs;
    // Between polls the position runs on from the last reading, so the bar
    // keeps moving through the gaps the SDIO defence puts between polls.
    if (polled && read_ms) pos += (int)((millis() - read_ms) / 1000);
    if (dur < 0) dur = 0;
    if (pos < 0) pos = 0;
    if (dur > 0 && pos > dur) pos = dur;
    s_np.dur = dur;
    s_np.pos = pos;
    return &s_np;
}

void afFmtTime(int secs, char* out, size_t n) {
    if (secs < 0) secs = 0;
    if (secs >= 3600) snprintf(out, n, "%d:%02d:%02d", secs / 3600, (secs / 60) % 60, secs % 60);
    else              snprintf(out, n, "%d:%02d", secs / 60, secs % 60);
}

// ── cover ───────────────────────────────────────────────────────────────────
void afCoverBuild(AfCover* c, lv_obj_t* parent, int x, int y, int size, const lv_font_t* note_font) {
    c->box = auraBox(parent, x, y, -1, -1, AU_FILL_RAISED, 0);
    lv_obj_set_size(c->box, SMIN(size), SMIN(size));     // square on both panels
    c->note = auraIcon(c->box, note_font, AU_TEXT3, AU_IC_MUSIC);
    lv_obj_center(c->note);
    // No src yet: art_dsc is all zeroes until the first cover is decoded, and
    // binding it then makes LVGL cache an unusable descriptor (ui_sidebar.cpp).
    // A scaled image has no rounded clip, which is why the design keeps these
    // covers square.
    c->img = lv_image_create(c->box);
    lv_image_set_scale(c->img, (LV_SCALE_NONE * SMIN(size)) / ART_PX);
    lv_obj_set_size(c->img, SMIN(size), SMIN(size));
    lv_obj_center(c->img);
    lv_obj_set_hidden(c->img, true);
    c->bound_gen = 0;
}

void afCoverSync(AfCover* c, const AfNow* np) {
    if (!c->img) return;
    bool show;
    uint32_t gen;
    if (s_sess_live) {
        // The player's own rule: img_album is visible only while it holds the
        // current track's cover.
        show = art_dsc.data != nullptr && img_album && !lv_obj_is_hidden(img_album) && np->track;
        gen  = (s_sess_gen << 16) ^ aura_art_gen;
    } else {
        show = s_sess_art && art_dsc.data != nullptr && np->track &&
               strcmp(np->title, s_sess_title) == 0;
        gen  = s_sess_gen << 16;
    }
    if (show && c->bound_gen != gen) {
        // displayCompletedArt() rewrites art_dsc in place and only re-points
        // img_album; re-binding is what makes this view notice new pixels.
        lv_image_set_src(c->img, &art_dsc);
        lv_obj_invalidate(c->img);
        c->bound_gen = gen;
    }
    afShow(c->img, show);
    afShow(c->note, !show);
}

// ── progress bar ────────────────────────────────────────────────────────────
void afBarBuild(AfBar* b, lv_obj_t* parent, int x, int y, int w, int h) {
    b->track = auraBox(parent, x, y, w, h, AU_FILL_RAISED, 999);
    b->fill  = auraBox(b->track, 0, 0, w, h, AU_FILL_ACCENT, 999);
    b->w = w;
    b->fw = -1;
    lv_obj_set_hidden(b->track, true);
}

void afBarWidth(AfBar* b, int w) {
    if (!b->track || b->w == w) return;
    b->w = w;
    b->fw = -1;
    lv_obj_set_width(b->track, SX(w));
}

void afBarSet(AfBar* b, const AfNow* np) {
    if (!b->track) return;
    // A live stream has no length: the bar goes rather than sitting empty.
    if (!np->track || np->dur <= 0) { afShow(b->track, false); return; }
    afShow(b->track, true);
    const int32_t fw = (int32_t)((int64_t)SX(b->w) * np->pos / np->dur);
    if (fw == b->fw) return;
    b->fw = fw;
    if (fw <= 0) { afShow(b->fill, false); return; }
    lv_obj_set_width(b->fill, fw);
    afShow(b->fill, true);
}

// ── transport ───────────────────────────────────────────────────────────────
// The tap that wakes a dark bedside screen must not also skip or pause: the
// same grace scr_clock's own handler gives it (issue #172). Consumed here, so
// the next tap works normally.
static bool afTapAllowed(void) {
    if (night_wake_ms && millis() - night_wake_ms < NIGHT_WAKE_GRACE_MS) {
        night_wake_ms = 0;
        return false;
    }
    return sonos.getCurrentDevice() != nullptr;
}

static void afKeyClicked(lv_event_t* e) {
    if (!afTapAllowed()) return;
    SonosDevice* d = sonos.getCurrentDevice();
    const AfKey k = (AfKey)(intptr_t)lv_event_get_user_data(e);
    if (k == AF_PREV) { sonos.previous(); return; }
    if (k == AF_NEXT) { sonos.next(); return; }
    // Queued, non-blocking. The glyph flips now and holds until the next poll
    // agrees, so the button answers the tap instead of a second later.
    const bool playing = optimistic() ? s_opt_playing : d->isPlaying;
    if (playing) sonos.pause();
    else         sonos.play();
    s_opt_playing = !playing;
    s_opt_until = millis() + AF_OPTIMISTIC_MS;
    if (!s_opt_until) s_opt_until = 1;
    lv_obj_t* btn = (lv_obj_t*)lv_event_get_current_target(e);
    afSet(lv_obj_get_child(btn, 0), s_opt_playing ? AU_IC_PAUSE : AU_IC_PLAY);
}

lv_obj_t* afKey(lv_obj_t* parent, AfKey k, int x, int y, int size) {
    const bool disc = (k == AF_PLAY);
    const char* g = (k == AF_PREV) ? AU_IC_PREV : (k == AF_NEXT) ? AU_IC_NEXT : AU_IC_PLAY;
    lv_obj_t* b = auraIconBtn(parent, x, y, size, disc ? AU_FILL_ACCENT : AU_FILL_NONE, &font_aura_32,
                              disc ? AU_ON_ACCENT : AU_TEXT, g, afKeyClicked, (void*)(intptr_t)k);
    lv_obj_add_flag(b, LV_OBJ_FLAG_USER_1);   // afInert() leaves it clickable
    return b;
}

void afKeySync(lv_obj_t* btn, AfKey k, const AfNow* np) {
    if (!btn) return;
    lv_obj_t* g = lv_obj_get_child(btn, 0);
    if (k == AF_PLAY) afSet(g, np->playing ? AU_IC_PAUSE : AU_IC_PLAY);
    const bool on = np->dev && np->track;
    // CLICKABLE doubles as the "styled as enabled" state, so the styles are
    // only swapped on a change, not re-added every second.
    if (lv_obj_has_flag(btn, LV_OBJ_FLAG_CLICKABLE) == on) return;
    if (on) lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    else    lv_obj_remove_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    if (k == AF_PLAY) {
        auraSetFill(btn, on ? AU_FILL_ACCENT : AU_FILL_RAISED);
        auraSetInk(g, on ? AU_ON_ACCENT : AU_TEXT3);
    } else {
        auraSetInk(g, on ? AU_TEXT : AU_LINE);
    }
}

// ── root ────────────────────────────────────────────────────────────────────
lv_obj_t* afRoot(lv_obj_t* parent, lv_obj_t** day) {
    afInit();
    lv_obj_t* r = auraBox(parent, 0, 0, 800, 480, AU_FILL_BG, 0);
    lv_obj_set_hidden(r, true);              // applyClockStyle() reveals the active face
    *day = auraBox(r, 0, 0, 800, 480, AU_FILL_NONE, 0);
    return r;
}

void afBackdrop(lv_obj_t* root, bool over_photo) {
    if (!root) return;
    lv_obj_remove_style(root, &s_st_scrim, LV_PART_MAIN);
    if (over_photo) {
        auraSetFill(root, AU_FILL_NONE);
        lv_obj_add_style(root, &s_st_scrim, LV_PART_MAIN);
    } else {
        auraSetFill(root, AU_FILL_BG);
    }
    afSessionStart();
}

void afInert(lv_obj_t* root) {
    if (!root) return;
    if (!lv_obj_has_flag(root, LV_OBJ_FLAG_USER_1)) lv_obj_remove_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    const uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; i++) afInert(lv_obj_get_child(root, i));
}

// ── night ───────────────────────────────────────────────────────────────────
// Swaps a label's role ink for a fixed night ink: the night screen must not
// follow the cover colour.
static void nightInk(lv_obj_t* l, lv_style_t* st) {
    auraSetInk(l, AU_TEXT);                              // drops whatever role it had
    lv_obj_remove_style(l, &aura_st_text, LV_PART_MAIN);
    lv_obj_add_style(l, st, LV_PART_MAIN);
}

void afNightBuild(AfNight* n, lv_obj_t* root) {
    afInit();
    n->layer = auraBox(root, 0, 0, 800, 480, AU_FILL_NONE, 0);
    lv_obj_add_style(n->layer, &s_st_night_bg, LV_PART_MAIN);
    afDigitsBuild(&n->dg, n->layer, 240, 0, 104, 800, AF_CENTRE, AU_TEXT, AU_TEXT);
    // One dim ink for the whole screen and no accent: nothing on it should
    // light a dark bedroom more than the digits have to.
    nightInk(n->dg.hh, &s_st_night_ink);
    nightInk(n->dg.colon, &s_st_night_ink);
    nightInk(n->dg.mm, &s_st_night_ink);
    nightInk(n->dg.suf, &s_st_night_dim);
    lv_obj_t* row = afRow(n->layer, 0, 372, 800, 24, 10, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* moon = auraIcon(row, &font_aura_24, AU_TEXT, AU_IC_MOON);
    nightInk(moon, &s_st_night_dim);
    n->cap = auraLabel(row, &font_text_16, AU_TEXT, "", 0);
    nightInk(n->cap, &s_st_night_dim);
    lv_obj_set_hidden(n->layer, true);
}

bool afNightSync(AfNight* n, lv_obj_t* day, const struct tm* t) {
    if (!n->layer) return false;
    const bool night = nightNow();
    afShow(n->layer, night);
    afShow(day, !night);
    if (!night) return false;
    afDigitsSet(&n->dg, t);
    struct tm end = {};
    end.tm_hour = (night_to_min / 60) % 24;
    end.tm_min = night_to_min % 60;
    char hhmm[8], ap[4], buf[48];
    auraTimeText(&end, hhmm, sizeof(hhmm), ap, sizeof(ap));
    if (ap[0]) snprintf(buf, sizeof(buf), "Night mode until %s %s", hhmm, ap);
    else       snprintf(buf, sizeof(buf), "Night mode until %s", hhmm);
    afSet(n->cap, buf);
    return true;
}
