/**
 * Host tests for include/title_tidy.h
 *
 *     pio test -e native
 *
 * Two ways to get this wrong, and the second is worse: leave the clutter on
 * (the title scrolls, as it does today), or cut something that names a
 * different recording or performer ("Live at ...", "feat. X", "Remix") - the
 * panel would then show the wrong song. Most cases below are the second kind.
 */

#include <unity.h>
#include <string.h>
#include <string>
#include "title_tidy.h"

using namespace title_tidy;

// What the panel shows for this title.
static std::string tidy(const char* s) {
    return std::string(s, tidyLength(s, strlen(s)));
}

void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// Removed: remaster / version / edition / edit / mono-stereo tags
// ---------------------------------------------------------------------------

void test_dash_remaster(void) {
    TEST_ASSERT_EQUAL_STRING("Here Comes the Sun", tidy("Here Comes the Sun - Remastered 2019").c_str());
    TEST_ASSERT_EQUAL_STRING("Let It Be", tidy("Let It Be - Remastered").c_str());
    TEST_ASSERT_EQUAL_STRING("Help!", tidy("Help! - Remastered 2009").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - 2015 Remastered Version").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Digital Remaster").c_str());
}

void test_bracket_remaster(void) {
    TEST_ASSERT_EQUAL_STRING("Wish You Were Here", tidy("Wish You Were Here (2011 Remaster)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Remastered)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song [Remastered 2011]").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Digitally Remastered '99)").c_str());
}

void test_versions_and_edits(void) {
    TEST_ASSERT_EQUAL_STRING("Waterloo", tidy("Waterloo - Single Version").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Radio Edit").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Album Version)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Original Version").c_str());
}

void test_editions(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Deluxe Edition)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song [Deluxe Edition]").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (25th Anniversary Edition)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Super Deluxe Edition").c_str());
}

void test_mono_stereo(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Mono)").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Mono / Remastered 2009").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - 2009 Stereo Mix").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Mono Version)").c_str());
}

void test_case_is_ignored(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - REMASTERED 2011").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (single version)").c_str());
}

void test_two_tags(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song (Deluxe Edition) - 2011 Remaster").c_str());
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Remastered 2011 (Mono)").c_str());
}

// The bracket goes first and leaves a dangling dash behind; that goes too.
void test_dash_then_bracket(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - (2011 Remaster)").c_str());
    // A bracket the dash tag opens and closes itself is still part of the tag.
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Remastered (2011)").c_str());
}

void test_trailing_space_after_tag(void) {
    TEST_ASSERT_EQUAL_STRING("Song", tidy("Song - Remastered  ").c_str());
}

void test_utf8_title(void) {
    TEST_ASSERT_EQUAL_STRING("Caf\xC3\xA9 del Mar", tidy("Caf\xC3\xA9 del Mar - Remastered").c_str());
}

// Only the tag goes: whatever else sits in the title stays.
void test_feat_survives_its_remaster_tag(void) {
    TEST_ASSERT_EQUAL_STRING("Song (feat. Someone)", tidy("Song (feat. Someone) - Remastered 2011").c_str());
}

// ---------------------------------------------------------------------------
// Kept: anything that names a different recording or performer
// ---------------------------------------------------------------------------

static void assertKept(const char* title) {
    TEST_ASSERT_EQUAL_STRING(title, tidy(title).c_str());
}

void test_live_is_kept(void) {
    assertKept("Song - Live at Wembley");
    assertKept("Song - Live");
    assertKept("Song (Live / Remastered)");
    assertKept("Song - Live Version");
    // Only the LAST " - " is looked at, and "Live" is not clutter.
    assertKept("Song - Remastered - Live");
}

void test_featuring_is_kept(void) {
    assertKept("Song (feat. Someone)");
    assertKept("Song - feat. Someone");
    assertKept("Song [ft. Someone]");
    assertKept("Song (with Someone)");
}

void test_other_recordings_are_kept(void) {
    assertKept("Song - Acoustic");
    assertKept("Song - Acoustic Version");
    assertKept("Song (Remix)");
    assertKept("Song - Extended Mix");
    assertKept("Song - Radio Mix");
    assertKept("Song - Remastered Mix");   // "Mix" alone needs mono or stereo
    assertKept("Song - Demo");
    assertKept("Song (Instrumental)");
    assertKept("Song - Instrumental Version");
    assertKept("Fearless (Taylor's Version)");
    assertKept("Song - Version 2");        // a bare number is not a year
    assertKept("Song (Take 3)");
}

void test_no_key_word_is_kept(void) {
    assertKept("Song - Single");
    assertKept("Song (Deluxe)");
    assertKept("Song (2011)");
    assertKept("Song ()");
}

void test_not_a_tag_shape_is_kept(void) {
    assertKept("Song-Remastered");          // no spaces round the dash
    assertKept("Song(Remastered)");         // no space before the bracket
    assertKept("Song (Mix (Remastered))");  // nested brackets
    assertKept("Song (Remastered");         // unclosed
    assertKept("Song (Remastered]");        // mismatched
    // The dash sits inside a bracket that is kept: never cut into the bracket.
    assertKept("Song (Live at Wembley - Remastered 2011)");
    assertKept("Song (feat. X - Radio Edit)");
    assertKept("Song [Live - Remastered]");
}

// A title that is nothing but clutter is a real title.
void test_whole_title_is_kept(void) {
    assertKept("Remastered");
    assertKept("(Remastered)");
    assertKept("Stereo");
    assertKept(" - Remastered");
    assertKept("- (Remastered)");           // would leave only "-"
    TEST_ASSERT_EQUAL_STRING("1999", tidy("1999 (Remastered)").c_str());
}

// Nothing cut means the length handed in comes back, trailing space included,
// so the caller can tell "unchanged" from "tidied" by length alone.
void test_unchanged_returns_full_length(void) {
    TEST_ASSERT_EQUAL_UINT((unsigned)strlen("Song  "), (unsigned)tidyLength("Song  ", strlen("Song  ")));
    TEST_ASSERT_EQUAL_UINT((unsigned)strlen("Song - Live"), (unsigned)tidyLength("Song - Live", strlen("Song - Live")));
}

void test_empty_and_null(void) {
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)tidyLength("", 0));
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)tidyLength(nullptr, 0));
    TEST_ASSERT_EQUAL_STRING("", tidy("").c_str());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_dash_remaster);
    RUN_TEST(test_bracket_remaster);
    RUN_TEST(test_versions_and_edits);
    RUN_TEST(test_editions);
    RUN_TEST(test_mono_stereo);
    RUN_TEST(test_case_is_ignored);
    RUN_TEST(test_two_tags);
    RUN_TEST(test_dash_then_bracket);
    RUN_TEST(test_trailing_space_after_tag);
    RUN_TEST(test_utf8_title);
    RUN_TEST(test_feat_survives_its_remaster_tag);
    RUN_TEST(test_live_is_kept);
    RUN_TEST(test_featuring_is_kept);
    RUN_TEST(test_other_recordings_are_kept);
    RUN_TEST(test_no_key_word_is_kept);
    RUN_TEST(test_not_a_tag_shape_is_kept);
    RUN_TEST(test_whole_title_is_kept);
    RUN_TEST(test_unchanged_returns_full_length);
    RUN_TEST(test_empty_and_null);
    return UNITY_END();
}
