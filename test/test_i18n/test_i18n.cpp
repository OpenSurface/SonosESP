/**
 * Host tests for src/i18n.cpp
 *
 *     pio test -e native
 *
 * The rows themselves (placeholders, glyphs, widths) are checked by
 * tools/i18n_check.py; this covers the lookup.
 */

#include <unity.h>
#include "../../src/i18n.cpp"

void setUp(void) { i18nSetCode(""); }
void tearDown(void) {}

static void test_english_is_the_default(void) {
    TEST_ASSERT_EQUAL_INT(0, i18nLang());
    TEST_ASSERT_EQUAL_STRING("Settings", tr("Settings"));
    TEST_ASSERT_EQUAL_STRING("Clear", trc("weather", "Clear"));
}

static void test_unknown_code_is_english(void) {
    i18nSetCode("xx");
    TEST_ASSERT_EQUAL_INT(0, i18nLang());
    i18nSetCode(nullptr);
    TEST_ASSERT_EQUAL_INT(0, i18nLang());
}

static void test_every_code_round_trips(void) {
    for (int i = 0; i < UI_LANG_COUNT; i++) {
        i18nSetCode(i18nCode(i));
        TEST_ASSERT_EQUAL_INT(i, i18nLang());
    }
}

static void test_translates_and_falls_back(void) {
    i18nSetCode("da");
    TEST_ASSERT_EQUAL_STRING("Indstillinger", tr("Settings"));
    TEST_ASSERT_EQUAL_STRING("no such row", tr("no such row"));
    TEST_ASSERT_EQUAL_STRING("", tr(""));
    TEST_ASSERT_NULL(tr(nullptr));
}

static void test_empty_column_is_english(void) {
    i18nSetCode("nl");   // Dutch dates are written as the English are here
    TEST_ASSERT_EQUAL_STRING("%s %d %s", tr("%s %d %s"));
}

static void test_context_picks_the_right_word(void) {
    i18nSetCode("de");
    TEST_ASSERT_EQUAL_STRING("Leeren", tr("Clear"));
    TEST_ASSERT_EQUAL_STRING("Klar", trc("weather", "Clear"));
    TEST_ASSERT_EQUAL_STRING("Clear", trc("nowhere", "Clear"));
}

static void test_upper_covers_accents(void) {
    char a[] = "søndag 1. août";
    i18nUpper(a);
    TEST_ASSERT_EQUAL_STRING("SØNDAG 1. AOÛT", a);
    char b[] = "Straße ÷";          // no capital sharp s; the sign is not a letter
    i18nUpper(b);
    TEST_ASSERT_EQUAL_STRING("STRAßE ÷", b);
}

static void test_upper_covers_central_europe(void) {
    char a[] = "środa żółć";
    i18nUpper(a);
    TEST_ASSERT_EQUAL_STRING("ŚRODA ŻÓŁĆ", a);
    char b[] = "čšžřňťěůőľŀ";      // ŀ and its capital differ in both bytes
    i18nUpper(b);
    TEST_ASSERT_EQUAL_STRING("ČŠŽŘŇŤĚŮŐĽĿ", b);
    char c[] = "ŁŹČŇŸı";            // capitals stay, and so does the dotless i
    i18nUpper(c);
    TEST_ASSERT_EQUAL_STRING("ŁŹČŇŸı", c);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_english_is_the_default);
    RUN_TEST(test_unknown_code_is_english);
    RUN_TEST(test_every_code_round_trips);
    RUN_TEST(test_translates_and_falls_back);
    RUN_TEST(test_empty_column_is_english);
    RUN_TEST(test_context_picks_the_right_word);
    RUN_TEST(test_upper_covers_accents);
    RUN_TEST(test_upper_covers_central_europe);
    return UNITY_END();
}
