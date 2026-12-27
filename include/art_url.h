#pragma once
/**
 * Cover addresses - the text rules the art task needs that are not Sonos'.
 *
 * Three things live here:
 *
 *  1. serviceCoverURL(): a music service whose covers the speaker cannot
 *     serve. Telmore Musik (Denmark, sid=175) is the one known case: the
 *     speaker answers 404 to the very /getaa address it reports for the track,
 *     while it is playing it (#219). The service's own cover server has the
 *     picture under the track's number, so the panel asks there.
 *
 *  2. amazonCoverURL(): Amazon Music's cover server refuses plain HTTP with a
 *     403. An older Amazon server has the same pictures and does not.
 *
 *  3. redirectTarget(): where a 30x answer may send the art task. Covers are
 *     fetched over plain HTTP on purpose (TLS costs the internal memory the
 *     Wi-Fi link needs), so a redirect is only followed to another plain-HTTP
 *     address. The cover server above answers every request with one.
 *
 * Free of Arduino, FreeRTOS and LVGL on purpose, so `pio test -e native`
 * covers it (test/test_art_url). Nothing here allocates.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace art_url {

// ── small text helpers ──────────────────────────────────────────────────────

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }
inline bool isDigitCh(char c) { return c >= '0' && c <= '9'; }

// Does the text that ENDS at `end` (exclusive), and starts no earlier than
// `begin`, end with `tail`? Letters compare without case, for %2F against %2f.
inline bool endsWith(const char* begin, const char* end, const char* tail) {
    size_t n = strlen(tail);
    if ((size_t)(end - begin) < n) return false;
    const char* p = end - n;
    for (size_t i = 0; i < n; i++) {
        if (lower(p[i]) != lower(tail[i])) return false;
    }
    return true;
}

// Does the text at `p` start with `head`? Letters compare without case.
inline bool startsWith(const char* p, const char* head) {
    for (; *head; p++, head++) {
        if (*p == '\0' || lower(*p) != lower(*head)) return false;
    }
    return true;
}

// ── 1. A service the speaker has no covers for ──────────────────────────────

// The size asked for. The cover server scales to whatever is in the address;
// 600 is what the panel asks a speaker for too (maxWidth=600).
static const char kTelmoreCoverFmtHead[] = "http://artwork.cdn.247e.com/covers/";
static const char kTelmoreCoverFmtTail[] = "/600x600";

/**
 * If `url` is a speaker's /getaa address for a Telmore Musik track, write the
 * cover server's address for that track to `out` and return its length.
 * Returns 0, with out[0] = 0, for anything else: the caller then asks the
 * speaker as it always has.
 *
 * The track address inside /getaa looks like this (shown unescaped):
 *
 *     x-sonos-http:catalog:track@~catalog/1387/tracks/76657302.mp4?sid=175&flags=8224&sn=3
 *
 * and the number before ".mp4" is also the cover's number. It reaches the art
 * task either as the speaker wrote it (%3fsid%3d175, tracks%252f76657302) or
 * with one layer undone by SonosController::decodeHTML() (?sid=175), so both
 * spellings are matched.
 *
 * All three must hold, so no other service is touched:
 *   - it is a /getaa request,
 *   - the service id is exactly 175,
 *   - the track is ".../tracks/<digits>.mp4".
 */
inline size_t serviceCoverURL(const char* url, char* out, size_t out_len) {
    if (out && out_len) out[0] = '\0';
    if (!url || !out || out_len == 0) return 0;
    if (!strstr(url, "/getaa?")) return 0;

    // sid = 175, as a whole parameter: after '?' or '&' (plain or escaped),
    // and not the start of a longer number.
    bool sid_ok = false;
    for (const char* p = url; (p = strstr(p, "sid")) != nullptr; p += 3) {
        const char* v = nullptr;
        if (p[3] == '=') v = p + 4;
        else if (startsWith(p + 3, "%3d")) v = p + 6;
        if (!v || strncmp(v, "175", 3) != 0 || isDigitCh(v[3])) continue;
        const bool boundary = (p > url) &&
            (p[-1] == '?' || p[-1] == '&' || endsWith(url, p, "%3f") || endsWith(url, p, "%26"));
        if (boundary) { sid_ok = true; break; }
    }
    if (!sid_ok) return 0;

    // ".../tracks/<digits>.mp4" - the separator before the digits is '/',
    // escaped once (%2f) or twice (%252f).
    const char* dot = strstr(url, ".mp4");
    if (!dot) return 0;
    const char* id = dot;
    while (id > url && isDigitCh(id[-1])) id--;
    const size_t id_len = (size_t)(dot - id);
    if (id_len == 0 || id_len > 12) return 0;
    if (!(endsWith(url, id, "tracks/") || endsWith(url, id, "tracks%2f") || endsWith(url, id, "tracks%252f"))) {
        return 0;
    }

    const size_t head = sizeof(kTelmoreCoverFmtHead) - 1;
    const size_t tail = sizeof(kTelmoreCoverFmtTail) - 1;
    const size_t total = head + id_len + tail;
    if (total + 1 > out_len) return 0;
    memcpy(out, kTelmoreCoverFmtHead, head);
    memcpy(out + head, id, id_len);
    memcpy(out + head + id_len, kTelmoreCoverFmtTail, tail);
    out[total] = '\0';
    return total;
}

// ── 2. Amazon Music ─────────────────────────────────────────────────────────

/**
 * If `url` is a picture on one of Amazon's cover servers, write the address of
 * the same picture on ecx.images-amazon.com, at 600 px, to `out` and return its
 * length. Returns 0, with out[0] = 0, for anything else.
 *
 *     http://m.media-amazon.com/images/I/81kWMM+rpFL.jpg   (403 over HTTP)
 *  -> http://ecx.images-amazon.com/images/I/81kWMM+rpFL._SL600_.jpg
 *
 * The part between the picture's name and its ending is Amazon's size request;
 * one that is already there is replaced. The size matters: without it the
 * picture is the original, 2560x2560 for the one above.
 */
inline size_t amazonCoverURL(const char* url, char* out, size_t out_len) {
    static const char* const kHosts[] = { "m.media-amazon.com", "images-na.ssl-images-amazon.com",
        "images-eu.ssl-images-amazon.com", "images-fe.ssl-images-amazon.com", "ecx.images-amazon.com" };
    static const char kPath[] = "/images/I/";
    static const char kHead[] = "http://ecx.images-amazon.com/images/I/";
    static const char kSize[] = "._SL600_";
    if (out && out_len) out[0] = '\0';
    if (!url || !out || out_len == 0) return 0;

    const char* host = startsWith(url, "https://") ? url + 8 : startsWith(url, "http://") ? url + 7 : nullptr;
    if (!host) return 0;
    const char* name = nullptr;
    for (const char* h : kHosts) {
        const size_t n = strlen(h);
        if (startsWith(host, h) && strncmp(host + n, kPath, sizeof(kPath) - 1) == 0) name = host + n + sizeof(kPath) - 1;
    }
    if (!name) return 0;

    const char* end = name + strcspn(name, "?#");
    const char* dot = name;                       // end of the picture's name
    while (dot < end && *dot != '.' && *dot != '/') dot++;
    const char* ext = end;                        // the last '.', before "jpg"
    while (ext > dot && *ext != '.' && *ext != '/') ext--;
    if (dot == name || dot == end || *dot != '.' || *ext != '.' || end - ext < 2) return 0;

    const size_t head = sizeof(kHead) - 1, id = (size_t)(dot - name);
    const size_t size = sizeof(kSize) - 1, tail = (size_t)(end - ext);
    const size_t total = head + id + size + tail;
    if (total + 1 > out_len) return 0;
    memcpy(out, kHead, head);
    memcpy(out + head, name, id);
    memcpy(out + head + id, kSize, size);
    memcpy(out + head + id + size, ext, tail);
    out[total] = '\0';
    return total;
}

// ── 3. Redirects ────────────────────────────────────────────────────────────

inline bool isRedirect(int http_code) {
    return http_code == 301 || http_code == 302 || http_code == 303 || http_code == 307 || http_code == 308;
}

// Is the host of this http:// address written as a home-network number
// (or the device itself)? Only number literals are recognised: a name is
// taken to be out on the internet.
inline bool hostIsLan(const char* url) {
    if (!url || strncmp(url, "http://", 7) != 0) return false;
    const char* h = url + 7;
    if (strncmp(h, "10.", 3) == 0 || strncmp(h, "192.168.", 8) == 0 ||
        strncmp(h, "127.", 4) == 0 || strncmp(h, "169.254.", 8) == 0 || startsWith(h, "localhost")) {
        return true;
    }
    if (strncmp(h, "172.", 4) == 0 && isDigitCh(h[4]) && isDigitCh(h[5]) && h[6] == '.') {
        const int second = (h[4] - '0') * 10 + (h[5] - '0');
        return second >= 16 && second <= 31;
    }
    return false;
}

/**
 * Work out where a redirect from `from` to the Location header `location`
 * leads, and write it to `out`. Returns false, with out[0] = 0, when the art
 * task must NOT follow it:
 *
 *   - `from` is not plain http://,
 *   - the target is https:// (the reason covers are fetched over HTTP at all),
 *     or any form other than "http://..." and "/path",
 *   - the target is the address just asked (a loop),
 *   - a server on the internet points at an address inside the home network,
 *   - the host part carries a user name ("http://x@host/"), which would hide
 *     the real host from the check above,
 *   - it does not fit, or holds a space or control character.
 *
 * "/path" keeps the host and port of `from`.
 */
inline bool redirectTarget(const char* from, const char* location, char* out, size_t out_len) {
    if (out && out_len) out[0] = '\0';
    if (!from || !location || !out || out_len == 0) return false;
    if (strncmp(from, "http://", 7) != 0) return false;
    while (*location == ' ') location++;
    if (*location == '\0') return false;

    size_t n = 0;
    if (strncmp(location, "http://", 7) == 0) {
        n = strlen(location);
        if (n + 1 > out_len) return false;
        memcpy(out, location, n + 1);
    } else if (location[0] == '/' && location[1] != '/') {
        const char* auth = from + 7;
        size_t auth_len = strcspn(auth, "/?#");
        size_t loc_len = strlen(location);
        n = 7 + auth_len + loc_len;
        if (auth_len == 0 || n + 1 > out_len) return false;
        memcpy(out, "http://", 7);
        memcpy(out + 7, auth, auth_len);
        memcpy(out + 7 + auth_len, location, loc_len + 1);
    } else {
        return false;
    }

    bool ok = strcmp(out, from) != 0 && !(hostIsLan(out) && !hostIsLan(from));
    const size_t auth_end = 7 + strcspn(out + 7, "/?#");
    for (size_t i = 7; ok && i < auth_end; i++) {
        if (out[i] == '@') ok = false;
    }
    for (size_t i = 0; ok && i < n; i++) {
        const unsigned char c = (unsigned char)out[i];
        if (c <= 0x20 || c == 0x7f) ok = false;
    }
    if (!ok) out[0] = '\0';
    return ok;
}

// A short fingerprint of an address, so the art task can tell which cover a
// stored redirect belongs to without keeping a second copy of the address.
inline uint32_t key(const char* s) {
    uint32_t h = 2166136261u;
    if (s) {
        for (; *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; }
    }
    return h;
}

}  // namespace art_url
