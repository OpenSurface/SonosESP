// The language table and its lookup. See include/i18n.h.
#include "i18n.h"
#include <stdio.h>
#include <string.h>

typedef struct { const char* s[UI_LANG_COUNT]; } I18nRow;

#define S(en, nl, fr, de, da) { { en, nl, fr, de, da } },
static const I18nRow ROWS[] = {
#include "i18n_strings.inc"
};
#undef S

static const char* const CODES[UI_LANG_COUNT] = { "en", "nl", "fr", "de", "da" };
static const char* const NAMES[UI_LANG_COUNT] = { "English", "Nederlands", "Français", "Deutsch", "Dansk" };

static int s_lang = 0;

void i18nSetCode(const char* code) {
    s_lang = 0;
    for (int i = 0; code && i < UI_LANG_COUNT; i++)
        if (strcmp(code, CODES[i]) == 0) s_lang = i;
}

int i18nLang(void) { return s_lang; }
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
        }
    }
}
