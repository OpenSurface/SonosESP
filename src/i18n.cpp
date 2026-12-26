// The language table and its lookup. See include/i18n.h.
#include "i18n.h"
#include <stdio.h>
#include <string.h>

// UI_LANG_COUNT, CODES, NAMES and ROWS, made from translations/*.json.
#include "i18n_table.inc"

static int s_lang = 0;

void i18nSetCode(const char* code) {
    s_lang = 0;
    for (int i = 0; code && i < UI_LANG_COUNT; i++)
        if (strcmp(code, CODES[i]) == 0) s_lang = i;
}

int i18nLang(void) { return s_lang; }
int i18nCount(void) { return UI_LANG_COUNT; }
const char* i18nCode(int lang) { return (lang >= 0 && lang < UI_LANG_COUNT) ? CODES[lang] : CODES[0]; }
const char* i18nName(int lang) { return (lang >= 0 && lang < UI_LANG_COUNT) ? NAMES[lang] : NAMES[0]; }

static const char* find(const char* key) {
    for (const I18nRow& r : ROWS)
        if (strcmp(r.s[0], key) == 0) return r.s[s_lang][0] ? r.s[s_lang] : nullptr;
    return nullptr;
}

const char* tr(const char* en) {
    if (s_lang == 0 || !en || !en[0]) return en;
    const char* t = find(en);
    return t ? t : en;
}

const char* trc(const char* ctx, const char* en) {
    if (s_lang == 0) return en;
    char key[48];
    snprintf(key, sizeof(key), "%s|%s", ctx, en);
    const char* t = find(key);
    return t ? t : en;
}

void i18nUpper(char* s) {
    for (; s && *s; s++) {
        const unsigned char c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') *s = (char)(c - 32);
        else if (c == 0xC3 && s[1]) {
            // U+00E0-U+00FE sit 0x20 above their capitals; U+00F7 is the division sign.
            const unsigned char d = (unsigned char)s[1];
            if (d >= 0xA0 && d <= 0xBE && d != 0xB7) s[1] = (char)(d - 0x20);
            s++;
        } else if ((c == 0xC4 || c == 0xC5) && s[1]) {
            // U+0100-U+017F: capital and small letter side by side, the small one
            // odd, except in two runs where it is even / odd the other way round.
            int cp = ((c & 0x1F) << 6) | ((unsigned char)s[1] & 0x3F);
            const bool even_small = (cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E);
            const bool pair = cp != 0x131 && cp != 0x138 && cp != 0x149 && cp != 0x178 && cp != 0x17F;
            if (pair && ((cp & 1) == 0) == even_small) cp--;
            s[0] = (char)(0xC0 | (cp >> 6));
            s[1] = (char)(0x80 | (cp & 0x3F));
            s++;
        }
    }
}
