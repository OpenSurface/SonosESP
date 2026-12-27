/**
 * Host tests for include/art_url.h
 *
 *     pio test -e native
 *
 * Two rules, and each has a way to do harm:
 *
 *  - serviceCoverURL() must fire for a Telmore Musik track and for NOTHING
 *    else. A false match would send some other service's cover request to a
 *    server that has never heard of the track.
 *  - redirectTarget() must never hand the art task an https:// address (that
 *    is the TLS session covers avoid on purpose), never loop, and never let a
 *    server on the internet point the panel at the home network.
 */

#include <unity.h>
#include <string.h>
#include <string>
#include "art_url.h"

using namespace art_url;

static std::string cover(const char* url) {
    char out[96];
    size_t n = serviceCoverURL(url, out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT(n, strlen(out));
    return std::string(out);
}

static std::string redirect(const char* from, const char* loc) {
    char out[512];
    bool ok = redirectTarget(from, loc, out, sizeof(out));
    if (!ok) TEST_ASSERT_EQUAL_STRING("", out);
    return ok ? std::string(out) : std::string("<refused>");
}

void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// serviceCoverURL: the two spellings a Telmore track reaches the art task in
// ---------------------------------------------------------------------------

// As the art task sees it: SonosController::decodeHTML() has undone one layer
// (#219, the reporter's own track).
void test_telmore_decoded_form(void) {
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/covers/76657302/600x600",
        cover("http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%253atrack%2540%257ecatalog%252f1387"
              "%252ftracks%252f76657302.mp4?sid=175&flags=8224&sn=3").c_str());
}

// Exactly as the speaker writes it in GetPositionInfo.
void test_telmore_speaker_form(void) {
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/covers/76657302/600x600",
        cover("http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http%3acatalog%253atrack%2540%257ecatalog%252f1387"
              "%252ftracks%252f76657302.mp4%3fsid%3d175%26flags%3d8224%26sn%3d3").c_str());
}

// Upper-case escapes, and sid not the first parameter.
void test_telmore_other_spellings(void) {
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/covers/168649451/600x600",
        cover("http://192.168.1.20:1400/getaa?s=1&u=x-sonos-http%3Acatalog%253Atrack%2540%257Ecatalog%252F1387"
              "%252Ftracks%252F168649451.mp4%3Fflags%3D8224%26sid%3D175%26sn%3D3").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/covers/168649451/600x600",
        cover("http://192.168.1.20:1400/getaa?s=1&u=x-sonos-http:catalog%253atrack%2540%257ecatalog%252f1387"
              "%252ftracks%252f168649451.mp4?flags=8224&sid=175&sn=3").c_str());
    // The address as it would read with every layer undone.
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/covers/5/600x600",
        cover("http://10.0.0.2:1400/getaa?s=1&u=x-sonos-http:catalog:track@~catalog/1387/tracks/5.mp4?sid=175").c_str());
}

// ---------------------------------------------------------------------------
// serviceCoverURL: everything else goes to the speaker, as it always has
// ---------------------------------------------------------------------------

void test_other_services_untouched(void) {
    // Spotify
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://192.168.2.36:1400/getaa?s=1&u=x-sonos-spotify:spotify%253atrack%253a4uLU6hMCjMI75M1A2tKUQC"
        "?sid=12&flags=8232&sn=1").c_str());
    // YouTube Music (.mp4, another service)
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://192.168.2.36:1400/getaa?s=1&u=x-sonos-http:track%253aAbCdEfGhIjK.mp4?sid=284&flags=8232&sn=2").c_str());
    // Apple Music
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://192.168.2.36:1400/getaa?s=1&u=x-sonos-http:song%253a1440833098.mp4?sid=204&flags=8232&sn=4").c_str());
    // A service whose id only STARTS with 175, or ends with it
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f76657302.mp4?sid=1750&sn=3").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f76657302.mp4?sid=2175&sn=3").c_str());
    // Another parameter that merely ends in "sid"
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f76657302.mp4?rsid=175&sid=12").c_str());
}

void test_telmore_shape_required(void) {
    // Service 175 but not ".../tracks/<digits>.mp4": a radio stream, a
    // non-numeric id, no id at all, another file type.
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%253aradio%252f1387.mp4?sid=175&sn=3").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252fabc.mp4?sid=175&sn=3").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f.mp4?sid=175&sn=3").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f76657302.mp3?sid=175&sn=3").c_str());
    // An absurdly long number is not a track id.
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:catalog%252ftracks%252f1234567890123.mp4?sid=175").c_str());
}

void test_not_a_speaker_cover_address(void) {
    // sid=175 and the track shape, but not a /getaa request: a station logo, a
    // cover already on some server.
    TEST_ASSERT_EQUAL_STRING("", cover(
        "http://example.com/img/tracks/76657302.mp4?sid=175").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover("http://artwork.cdn.247e.com/covers/76657302/600x600").c_str());
    TEST_ASSERT_EQUAL_STRING("", cover("").c_str());
}

void test_cover_bad_arguments(void) {
    char out[96] = "x";
    TEST_ASSERT_EQUAL_UINT(0, serviceCoverURL(nullptr, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_EQUAL_UINT(0, serviceCoverURL("http://a/getaa?u=tracks/1.mp4?sid=175", nullptr, 10));
    // Too small to hold the answer: nothing, not a cut-off address.
    char tiny[20] = "x";
    TEST_ASSERT_EQUAL_UINT(0, serviceCoverURL(
        "http://10.0.1.25:1400/getaa?s=1&u=x-sonos-http:c%252ftracks%252f76657302.mp4?sid=175", tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_STRING("", tiny);
}

// ---------------------------------------------------------------------------
// redirectTarget
// ---------------------------------------------------------------------------

// What the Telmore cover server answers: a path on the same host.
void test_redirect_same_host_path(void) {
    TEST_ASSERT_EQUAL_STRING(
        "http://artwork.cdn.247e.com/internal/6RawBVEq-_x/129900740993913967/600x600?custom=False",
        redirect("http://artwork.cdn.247e.com/covers/76657302/600x600",
                 "/internal/6RawBVEq-_x/129900740993913967/600x600?custom=False").c_str());
    // The port of the first address is kept, and its own path and query are not.
    TEST_ASSERT_EQUAL_STRING(
        "http://media.example:8080/b.jpg",
        redirect("http://media.example:8080/a.jpg?x=1", "/b.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "http://media.example/b.jpg",
        redirect("http://media.example?x=1", "/b.jpg").c_str());
}

void test_redirect_absolute_http(void) {
    TEST_ASSERT_EQUAL_STRING(
        "http://cdn2.example/img/1.jpg",
        redirect("http://cdn1.example/img/1.jpg", "http://cdn2.example/img/1.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "http://cdn2.example/img/1.jpg",
        redirect("http://cdn1.example/img/1.jpg", "  http://cdn2.example/img/1.jpg").c_str());
}

// The case covers are fetched over HTTP to avoid (#204 stays as it is).
void test_redirect_to_https_refused(void) {
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://radio.example/logo.png", "https://radio.example/logo.png").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://radio.example/logo.png", "HTTPS://radio.example/logo.png").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://radio.example/logo.png", "//radio.example/logo.png").c_str());
    // ...and a request that was https to begin with is never redirected here.
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("https://radio.example/logo.png", "/other.png").c_str());
}

void test_redirect_other_forms_refused(void) {
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http://a.example/x/y.jpg", "z.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http://a.example/x/y.jpg", "").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http://a.example/x/y.jpg", "   ").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http://a.example/x/y.jpg", "ftp://a.example/y.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http://a.example/x/y.jpg", "/has space.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>", redirect("http:///x.jpg", "/y.jpg").c_str());
    char out[8];
    TEST_ASSERT_FALSE(redirectTarget(nullptr, "/y", out, sizeof(out)));
    TEST_ASSERT_FALSE(redirectTarget("http://a.example/x", nullptr, out, sizeof(out)));
    TEST_ASSERT_FALSE(redirectTarget("http://a.example/x", "/y", nullptr, 0));
}

void test_redirect_loop_refused(void) {
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://a.example/x.jpg", "http://a.example/x.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://a.example/x.jpg", "/x.jpg").c_str());
}

void test_redirect_into_home_network_refused(void) {
    // A server on the internet may not point the panel at a home address...
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://192.168.1.1/admin").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://10.0.0.5:1400/x").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://172.16.4.4/x").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://127.0.0.1/x").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://localhost/x").c_str());
    // ...nor hide one behind a user name...
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://x@192.168.1.1/admin").c_str());
    TEST_ASSERT_EQUAL_STRING("<refused>",
        redirect("http://cdn.example/a.jpg", "http://cdn.example@10.0.0.5/x").c_str());
    // (an '@' later in the address is just part of the path)
    TEST_ASSERT_EQUAL_STRING("http://cdn.example/img@2x.jpg",
        redirect("http://cdn.example/a.jpg", "/img@2x.jpg").c_str());
    // ...172.15 and 172.32 are ordinary internet addresses...
    TEST_ASSERT_EQUAL_STRING("http://172.15.4.4/x",
        redirect("http://cdn.example/a.jpg", "http://172.15.4.4/x").c_str());
    TEST_ASSERT_EQUAL_STRING("http://172.32.4.4/x",
        redirect("http://cdn.example/a.jpg", "http://172.32.4.4/x").c_str());
    // ...and a server at home (a speaker, a media server) may redirect at home.
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.9:32400/photo.jpg",
        redirect("http://192.168.1.9:32400/thumb", "/photo.jpg").c_str());
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.10/photo.jpg",
        redirect("http://192.168.1.9:1400/getaa?u=x", "http://192.168.1.10/photo.jpg").c_str());
}

void test_redirect_must_fit(void) {
    char small[24];
    TEST_ASSERT_FALSE(redirectTarget("http://a.example/x.jpg", "/a-path-that-is-too-long.jpg", small, sizeof(small)));
    TEST_ASSERT_EQUAL_STRING("", small);
    TEST_ASSERT_FALSE(redirectTarget("http://a.example/x.jpg", "http://b.example/too-long.jpg", small, sizeof(small)));
    TEST_ASSERT_EQUAL_STRING("", small);
    // One byte to spare for the terminator is enough.
    char exact[sizeof("http://a.example/y.jpg")];
    TEST_ASSERT_TRUE(redirectTarget("http://a.example/x.jpg", "/y.jpg", exact, sizeof(exact)));
    TEST_ASSERT_EQUAL_STRING("http://a.example/y.jpg", exact);
}

static void amazon(const char* url, const char* want) {
    char out[160];
    const size_t n = amazonCoverURL(url, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING(want, out);
    TEST_ASSERT_TRUE(n == strlen(want));
}

void test_amazon_cover(void) {
    const char* want = "http://ecx.images-amazon.com/images/I/81kWMM+rpFL._SL600_.jpg";
    amazon("http://m.media-amazon.com/images/I/81kWMM+rpFL.jpg", want);
    amazon("https://m.media-amazon.com/images/I/81kWMM+rpFL.jpg", want);
    amazon("https://images-na.ssl-images-amazon.com/images/I/81kWMM+rpFL._AC_SL1500_.jpg", want);
    amazon("https://m.media-amazon.com/images/I/81kWMM+rpFL.jpg?x=1.2", want);
    amazon(want, want);     // preparing an address twice changes nothing
}

void test_amazon_others_untouched(void) {
    amazon("http://i.scdn.co/image/ab67616d0000b273", "");
    amazon("http://m.media-amazon.com.example.org/images/I/a.jpg", "");
    amazon("http://example.org/?u=http://m.media-amazon.com/images/I/a.jpg", "");
    amazon("http://m.media-amazon.com/images/G/01/logo.jpg", "");
    amazon("http://m.media-amazon.com/images/I/", "");
    amazon("http://m.media-amazon.com/images/I/noending", "");
    amazon("http://m.media-amazon.com/images/I/.jpg", "");
    amazon("http://m.media-amazon.com/images/I/name.", "");
    amazon("http://m.media-amazon.com/images/I/a/b.jpg", "");
    char small[40];
    TEST_ASSERT_TRUE(amazonCoverURL("http://m.media-amazon.com/images/I/81kWMM+rpFL.jpg", small, sizeof(small)) == 0);
    TEST_ASSERT_EQUAL_STRING("", small);
    TEST_ASSERT_TRUE(amazonCoverURL(nullptr, small, sizeof(small)) == 0);
}

void test_is_redirect(void) {
    TEST_ASSERT_TRUE(isRedirect(301));
    TEST_ASSERT_TRUE(isRedirect(302));
    TEST_ASSERT_TRUE(isRedirect(303));
    TEST_ASSERT_TRUE(isRedirect(307));
    TEST_ASSERT_TRUE(isRedirect(308));
    TEST_ASSERT_FALSE(isRedirect(200));
    TEST_ASSERT_FALSE(isRedirect(304));   // not modified: nothing to follow
    TEST_ASSERT_FALSE(isRedirect(404));
    TEST_ASSERT_FALSE(isRedirect(-1));
}

void test_key(void) {
    TEST_ASSERT_TRUE(key("http://a.example/1") == key("http://a.example/1"));
    TEST_ASSERT_TRUE(key("http://a.example/1") != key("http://a.example/2"));
    TEST_ASSERT_TRUE(key("") == key(nullptr));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_telmore_decoded_form);
    RUN_TEST(test_telmore_speaker_form);
    RUN_TEST(test_telmore_other_spellings);
    RUN_TEST(test_other_services_untouched);
    RUN_TEST(test_telmore_shape_required);
    RUN_TEST(test_not_a_speaker_cover_address);
    RUN_TEST(test_cover_bad_arguments);
    RUN_TEST(test_redirect_same_host_path);
    RUN_TEST(test_redirect_absolute_http);
    RUN_TEST(test_redirect_to_https_refused);
    RUN_TEST(test_redirect_other_forms_refused);
    RUN_TEST(test_redirect_loop_refused);
    RUN_TEST(test_redirect_into_home_network_refused);
    RUN_TEST(test_redirect_must_fit);
    RUN_TEST(test_amazon_cover);
    RUN_TEST(test_amazon_others_untouched);
    RUN_TEST(test_is_redirect);
    RUN_TEST(test_key);
    return UNITY_END();
}
