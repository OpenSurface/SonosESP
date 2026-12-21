#pragma once
/**
 * Tidy song titles - the text rules.
 *
 * Streaming services hang release clutter off the end of a title:
 *
 *     "Here Comes the Sun - Remastered 2019"
 *     "Wish You Were Here (2011 Remaster)"
 *     "Waterloo - Single Version"
 *     "Song [Deluxe Edition]"
 *
 * On a panel read from across the room that pushes the big title into
 * scrolling. tidyLength() says how much of the title to SHOW: it only ever
 * drops a trailing tag, so the result is always a prefix of the input and
 * nothing is allocated.
 *
 * Conservative on purpose. A tag is dropped only when EVERY word in it is on
 * the short list below and at least one of them is a remaster / version /
 * edition / edit / mono / stereo word. Anything else - "Live at Wembley",
 * "feat. X", "Acoustic", "Remix", "Demo", "Instrumental", "Taylor's Version",
 * "Extended Mix" - names a different recording or performer and stays, because
 * at least one of its words is not on the list.
 *
 * Display only. The raw title is what the lyrics lookup, track-change
 * detection and anything sent to the speaker use.
 *
 * Free of Arduino, FreeRTOS and LVGL on purpose, so `pio test -e native`
 * covers it (test/test_title_tidy).
 */
#include <stddef.h>

namespace title_tidy {

// A title is looked at from the end at most this many times, so
// "Song (Deluxe Edition) - 2011 Remaster" loses both tags.
constexpr int MAX_TAGS = 4;

inline char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

inline bool isSpace(char c) { return c == ' ' || c == '\t'; }

// What separates words inside a tag: "Remastered 2011 / Mono", "2009 - Remaster".
inline bool isSep(char c) {
    return isSpace(c) || c == '/' || c == ',' || c == '-' || c == '&' || c == '+' ||
           c == '(' || c == ')' || c == '[' || c == ']' || c == ';' || c == ':';
}

// w[0..n) equals `lit` (lower case), ignoring ASCII case. (Not named `word`:
// Arduino.h defines a word() macro.)
inline bool wordIs(const char* w, size_t n, const char* lit) {
    size_t i = 0;
    for (; i < n; i++) {
        if (lit[i] == '\0' || lowerAscii(w[i]) != lit[i]) return false;
    }
    return lit[i] == '\0';
}

// w[0..n) starts with `prefix` (lower case), ignoring ASCII case.
inline bool wordStarts(const char* w, size_t n, const char* prefix) {
    for (size_t i = 0; prefix[i] != '\0'; i++) {
        if (i >= n || lowerAscii(w[i]) != prefix[i]) return false;
    }
    return true;
}

// A year or an ordinal: "2011", "'99", "50th", "1st". A bare "2" is not one:
// "Version 2" can be a different take, so it stays.
inline bool isNumberWord(const char* w, size_t n) {
    size_t i = 0;
    const bool apostrophe = (n > 0 && w[0] == '\'');
    if (apostrophe) i++;
    const size_t first = i;
    while (i < n && w[i] >= '0' && w[i] <= '9') i++;
    const size_t digits = i - first;
    if (digits == 0) return false;
    if (i == n) return apostrophe ? digits == 2 : digits == 4;
    if (apostrophe) return false;
    const char* t = w + i;
    const size_t tn = n - i;
    return wordIs(t, tn, "st") || wordIs(t, tn, "nd") || wordIs(t, tn, "rd") || wordIs(t, tn, "th");
}

// Words that may stand around a key word without changing what the tag means.
inline bool isFillerWord(const char* w, size_t n) {
    static const char* const FILLER[] = {
        "album", "single", "radio", "original", "digital", "digitally", "deluxe", "expanded",
        "special", "anniversary", "collector's", "collectors", "legacy", "super", "bonus",
        "track", "the", "and", "hd", "lp", "ep",
    };
    for (size_t k = 0; k < sizeof(FILLER) / sizeof(FILLER[0]); k++) {
        if (wordIs(w, n, FILLER[k])) return true;
    }
    return isNumberWord(w, n);
}

// True when tag[0..n) is release clutter and nothing else.
inline bool isClutter(const char* tag, size_t n) {
    bool key = false, monoStereo = false, mix = false;
    size_t i = 0;
    while (i < n) {
        while (i < n && isSep(tag[i])) i++;
        const size_t b = i;
        while (i < n && !isSep(tag[i])) i++;
        if (i == b) break;
        const char* w = tag + b;
        const size_t wn = i - b;
        if (wordStarts(w, wn, "remaster") || wordIs(w, wn, "version") || wordIs(w, wn, "edition") ||
            wordIs(w, wn, "edit")) {
            key = true;
        } else if (wordIs(w, wn, "mono") || wordIs(w, wn, "stereo")) {
            key = true;
            monoStereo = true;
        } else if (wordIs(w, wn, "mix")) {
            mix = true;                       // only as "Mono Mix" / "Stereo Mix", checked below
        } else if (!isFillerWord(w, wn)) {
            return false;                     // a word we do not know: keep the tag
        }
    }
    // "Remix" is one word and never matches; a bare "Mix" ("Extended Mix",
    // "Radio Mix") may be a different recording, so it needs mono or stereo.
    return key && (!mix || monoStereo);
}

inline size_t trimRight(const char* s, size_t e) {
    while (e > 0 && isSpace(s[e - 1])) e--;
    return e;
}

// s[0..e) ends in " (Tag)" or " [Tag]" with a clutter tag: where to cut. e if not.
inline size_t bracketCut(const char* s, size_t e) {
    if (e < 2) return e;
    const char closer = s[e - 1];
    if (closer != ')' && closer != ']') return e;
    const char opener = (closer == ')') ? '(' : '[';
    size_t k = e - 1;
    while (k > 0) {
        k--;
        if (s[k] == closer) return e;         // nested brackets: leave them alone
        if (s[k] == opener) {
            if (k == 0 || !isSpace(s[k - 1])) return e;
            return isClutter(s + k + 1, (e - 1) - (k + 1)) ? k : e;
        }
    }
    return e;
}

// s[0..e) ends in " - Tag" with a clutter tag: where to cut. e if not. Only the
// LAST " - " is looked at, so "Song - Remastered - Live" keeps everything.
// A tag that closes a bracket it never opened means the dash sits inside a
// bracket - "Song (Live at Wembley - Remastered 2011)" - so it is kept whole.
inline size_t dashCut(const char* s, size_t e) {
    if (e < 4) return e;
    for (size_t k = e - 3; k > 0; k--) {
        if (s[k] == ' ' && s[k + 1] == '-' && s[k + 2] == ' ') {
            int depth = 0;
            for (size_t j = k + 3; j < e; j++) {
                if (s[j] == '(' || s[j] == '[') depth++;
                else if (s[j] == ')' || s[j] == ']') { if (depth == 0) return e; depth--; }
            }
            return isClutter(s + k + 3, e - (k + 3)) ? k : e;
        }
    }
    return e;
}

// Something worth showing: a letter or digit, or any non-ASCII byte (UTF-8).
inline bool hasWordChar(const char* s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return true;
    }
    return false;
}

// How many bytes of title[0..n) to show. n when nothing is dropped, so the
// caller can keep the original untouched; never 0 for a non-empty title - if
// the rules would leave nothing worth showing, the whole title is kept.
inline size_t tidyLength(const char* s, size_t n) {
    if (!s) return 0;
    size_t end = n;
    bool cut = false;
    for (int pass = 0; pass < MAX_TAGS; pass++) {
        const size_t e = trimRight(s, end);
        size_t c = bracketCut(s, e);
        if (c == e) c = dashCut(s, e);
        if (c == e) break;
        end = c;
        cut = true;
    }
    if (!cut) return n;
    end = trimRight(s, end);
    // "Song - (2011 Remaster)" leaves "Song -" once the bracket goes.
    if (end >= 2 && s[end - 1] == '-' && isSpace(s[end - 2])) end = trimRight(s, end - 1);
    return (end > 0 && hasWordChar(s, end)) ? end : n;
}

} // namespace title_tidy
