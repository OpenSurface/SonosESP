/**
 * The panel's language (issue #237).
 *
 * tr("English text") gives the text in the chosen language, or the English
 * itself when there is no translation. The rows are in src/i18n_strings.inc.
 *
 * The language is read once at boot, before the first screen is built, and
 * never changes while the panel runs: most screens are built once at boot, so
 * Settings > System > Language saves the choice and restarts. That also makes
 * tr() safe to call from any task.
 *
 * Text that is compared, logged or stored stays English; only what is written
 * to a label goes through tr(). Never pass it a song, room or network name.
 */
#ifndef I18N_H
#define I18N_H

#define UI_LANG_COUNT 5   // English first, then the columns of i18n_strings.inc

// From the stored code ("nl"); anything unknown is English.
void        i18nSetCode(const char* code);
int         i18nLang(void);          // 0 = English
const char* i18nCode(int lang);      // "nl": what is stored
const char* i18nName(int lang);      // "Nederlands": the language's own name

const char* tr(const char* en) __attribute__((format_arg(1)));
// For an English word that needs two translations: row "ctx|en".
const char* trc(const char* ctx, const char* en);
// Marks a text that is translated later, where it is shown (constant tables).
#define TR_N(s) s

// Upper case in place: ASCII and the accented Latin-1 letters.
void i18nUpper(char* s);

#endif // I18N_H
