/**
 * Host tests for include/sonos_topology.h
 *
 *     pio test -e native
 *
 * Every case here is a bug that actually shipped, or the boundary next to one.
 * The v1.15.1 group regression and the satellite miscount were both found by
 * reading code and reproduced in a throwaway Python model; these are that model,
 * made permanent and pointed at the real implementation.
 */

#include <unity.h>
#include <string.h>
#include <string>
#include "sonos_topology.h"

using namespace sonos_topology;

static const char* LIVING = "RINCON_C43875F1193A01400";
static const char* KITCHEN = "RINCON_B8E93700001400";
static const char* LOUNGE = "RINCON_B8E93700011400";

// ---------------------------------------------------------------------------
// uuidEquals — the v1.15.1 regression
// ---------------------------------------------------------------------------

void test_uuid_same_case(void) {
    TEST_ASSERT_TRUE(uuidEquals(LIVING, LIVING));
}

// The exact shape of the shipped bug: the topology parser lowercased its whole
// response, so the id it stored never matched the uppercase rinconID from the
// device description, and every membership test silently answered "no".
void test_uuid_differing_case(void) {
    std::string lower(LIVING);
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c += 32;
    TEST_ASSERT_FALSE(strcmp(lower.c_str(), LIVING) == 0);   // == would fail
    TEST_ASSERT_TRUE(uuidEquals(lower.c_str(), LIVING));     // uuidEquals holds
}

void test_uuid_different_ids(void) {
    TEST_ASSERT_FALSE(uuidEquals(KITCHEN, LOUNGE));
}

// A prefix must not compare equal to the longer id it is a prefix of.
void test_uuid_prefix_is_not_equal(void) {
    TEST_ASSERT_FALSE(uuidEquals("RINCON_B8E9370000", KITCHEN));
}

void test_uuid_empty_and_null(void) {
    TEST_ASSERT_TRUE(uuidEquals("", ""));
    TEST_ASSERT_FALSE(uuidEquals(KITCHEN, ""));
    TEST_ASSERT_FALSE(uuidEquals(nullptr, KITCHEN));
    TEST_ASSERT_FALSE(uuidEquals(KITCHEN, nullptr));
}

// ---------------------------------------------------------------------------
// decodeInPlace
// ---------------------------------------------------------------------------

static std::string decoded(const std::string& in) {
    std::string buf(in);
    size_t n = decodeInPlace(&buf[0], buf.size());
    buf.resize(n);
    return buf;
}

void test_decode_entities_and_lowercase(void) {
    TEST_ASSERT_EQUAL_STRING("<zonegroup id=\"a\">",
                             decoded("&lt;ZoneGroup ID=&quot;A&quot;&gt;").c_str());
}

// &amp; must resolve last. "&amp;lt;" is a literal "&lt;" in the document and
// must NOT become "<": that would fabricate a tag the payload never contained.
void test_decode_ampersand_does_not_double_decode(void) {
    TEST_ASSERT_EQUAL_STRING("&lt;", decoded("&amp;lt;").c_str());
}

void test_decode_leaves_plain_text(void) {
    TEST_ASSERT_EQUAL_STRING("kitchen & lounge", decoded("Kitchen &amp; Lounge").c_str());
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

static std::string member(const char* uuid, const char* zone, int satellites = 0) {
    std::string s = std::string("<ZoneGroupMember UUID=\"") + uuid +
                    "\" ZoneName=\"" + zone +
                    "\" Location=\"http://192.168.1.9:1400/xml/device_description.xml\""
                    " Configuration=\"1\" SoftwareVersion=\"83.1-61123\" WifiEnabled=\"1\"";
    if (satellites == 0) return s + "/>";
    s += ">";
    for (int i = 0; i < satellites; i++) {
        s += std::string("<Satellite UUID=\"") + uuid + ":SAT" + std::to_string(i) +
             "\" ZoneName=\"" + zone + " (sat)\" Configuration=\"1\"/>";
    }
    return s + "</ZoneGroupMember>";
}

static std::string group(const char* coord, const std::string& membersXml) {
    return std::string("<ZoneGroup Coordinator=\"") + coord + "\" ID=\"" + coord + ":1\">" +
           membersXml + "</ZoneGroup>";
}

static std::string wrap(const std::string& groupsXml) {
    return "<ZoneGroupState><ZoneGroups>" + groupsXml + "</ZoneGroups></ZoneGroupState>";
}

struct Parsed {
    std::string buf;
    Group groups[16];
    Slice members[64];
    int count = 0;
};

static void parse(Parsed& p, const std::string& xml) {
    p.buf = xml;
    size_t n = decodeInPlace(&p.buf[0], p.buf.size());
    p.buf.resize(n);
    p.count = parseZoneGroups(p.buf.c_str(), p.buf.size(),
                              p.groups, 16, p.members, 64);
}

static bool memberIs(const Parsed& p, int idx, const char* uuid) {
    return uuidEquals(p.members[idx].ptr, p.members[idx].len, uuid, cstrLen(uuid));
}

static bool coordIs(const Parsed& p, int g, const char* uuid) {
    return uuidEquals(p.groups[g].coordinator.ptr, p.groups[g].coordinator.len,
                      uuid, cstrLen(uuid));
}

// ---------------------------------------------------------------------------
// parseZoneGroups
// ---------------------------------------------------------------------------

void test_single_standalone_speaker(void) {
    Parsed p;
    parse(p, wrap(group(LIVING, member(LIVING, "Living Room"))));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(coordIs(p, 0, LIVING));
    TEST_ASSERT_TRUE(memberIs(p, 0, LIVING));
}

// The reported topology: everything in one group. Before the fix the Groups
// screen showed this as "12 speakers, 1 group" with the row reading Standalone.
// A real GetZoneGroupState body, captured verbatim from a Sonos Five on a live
// network (firmware 96.1-79270) rather than assembled by the fixtures above.
//
// The point is the attribute soup: Location, Icon, Configuration,
// SoftwareVersion, SWGen, MinCompatibleVersion, LegacyCompatibleVersion,
// BootSeq, TVConfigurationError, HdmiCecAvailable, VoiceConfigState and the
// rest, in the order and spelling Sonos actually emits. The hand-built member()
// helper carries five attributes; the real thing carries twenty-odd, and the
// parser has to find coordinator=" and uuid=" inside all of it.
void test_real_capture_single_speaker(void) {
    static const char kReal[] =
        "<ZoneGroups><ZoneGroup Coordinator=\"RINCON_C43875F1193A01400\" ID=\"RINCON_C43875F1193A"
        "01400:1328590192\"><ZoneGroupMember UUID=\"RINCON_C43875F1193A01400\" Location=\"http://"
        "192.168.2.36:1400/xml/device_description.xml\" ZoneName=\"Living Room\" Icon=\"\" Config"
        "uration=\"1\" SoftwareVersion=\"96.1-79270\" SWGen=\"2\" MinCompatibleVersion=\"95.0-000"
        "00\" LegacyCompatibleVersion=\"58.0-00000\" BootSeq=\"140\" TVConfigurationError=\"0\" H"
        "dmiCecAvailable=\"0\" WirelessMode=\"1\" ConnectionType=\"5\" ChannelFreq=\"5785\" Behin"
        "dWifiExtender=\"0\" WifiEnabled=\"1\" EthLink=\"0\" Orientation=\"0\" RoomCalibrationSta"
        "te=\"1\" SecureRegState=\"3\" VoiceConfigState=\"0\" MicEnabled=\"0\" HeadphoneSwapActiv"
        "e=\"0\" AirPlayEnabled=\"1\" IdleState=\"0\" MoreInfo=\"\" SSLPort=\"1443\" HHSSLPort=\""
        "1843\"/></ZoneGroup></ZoneGroups>";

    Parsed p;
    parse(p, std::string("<ZoneGroupState>") + kReal + "</ZoneGroupState>");

    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(coordIs(p, 0, LIVING));
    TEST_ASSERT_TRUE(memberIs(p, 0, LIVING));
}

void test_twelve_speakers_in_one_group(void) {
    std::string members;
    char uuid[64];
    for (int i = 0; i < 12; i++) {
        snprintf(uuid, sizeof(uuid), "RINCON_B8E937%02d01400", i);
        members += member(uuid, "Room");
    }
    Parsed p;
    parse(p, wrap(group("RINCON_B8E9370001400", members)));

    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(12, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(memberIs(p, 0, "RINCON_B8E9370001400"));
    TEST_ASSERT_TRUE(memberIs(p, 11, "RINCON_B8E9371101400"));
}

void test_mixed_grouped_and_standalone(void) {
    std::string xml = group(KITCHEN, member(KITCHEN, "Kitchen") + member(LOUNGE, "Lounge")) +
                      group(LIVING, member(LIVING, "Living Room"));
    Parsed p;
    parse(p, wrap(xml));

    TEST_ASSERT_EQUAL_INT(2, p.count);
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(coordIs(p, 0, KITCHEN));
    TEST_ASSERT_EQUAL_INT(1, p.groups[1].memberCount);
    TEST_ASSERT_TRUE(coordIs(p, 1, LIVING));

    // Members of group 1 start after group 0's, not at zero.
    TEST_ASSERT_EQUAL_INT(2, p.groups[1].firstMember);
    TEST_ASSERT_TRUE(memberIs(p, p.groups[1].firstMember, LIVING));
}

// A standalone home theatre: one ZoneGroupMember with nested <Satellite> children
// for its sub and surrounds. Counting every uuid=" made this a 4-speaker group,
// which put a standalone speaker onto the group volume path and printed
// "4 speakers in group" on screen.
void test_satellites_are_not_members(void) {
    Parsed p;
    parse(p, wrap(group(LIVING, member(LIVING, "Beam", /*satellites=*/3))));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(memberIs(p, 0, LIVING));
}

// The coordinator is identified by id, never by position, so a group whose
// coordinator is not its first member still resolves correctly.
void test_coordinator_need_not_be_first_member(void) {
    Parsed p;
    parse(p, wrap(group(LOUNGE, member(KITCHEN, "Kitchen") + member(LOUNGE, "Lounge"))));
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(coordIs(p, 0, LOUNGE));
    TEST_ASSERT_TRUE(memberIs(p, 0, KITCHEN));
    TEST_ASSERT_TRUE(memberIs(p, 1, LOUNGE));
}

// <ZoneGroups> (plural) must not be mistaken for a <ZoneGroup> - the open tag is
// matched with its trailing space and the close tag with its '>'.
void test_zonegroups_wrapper_is_not_a_group(void) {
    Parsed p;
    parse(p, wrap(""));
    TEST_ASSERT_EQUAL_INT(0, p.count);
}

// A response cut short mid-group must yield the groups that did close, not read
// past the buffer.
void test_truncated_response_is_safe(void) {
    std::string xml = wrap(group(KITCHEN, member(KITCHEN, "Kitchen")) +
                           group(LIVING, member(LIVING, "Living Room")));
    xml = xml.substr(0, xml.size() - 40);          // chop the tail
    Parsed p;
    parse(p, xml);
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_TRUE(coordIs(p, 0, KITCHEN));
}

void test_empty_input_is_safe(void) {
    Group g[2];
    Slice m[2];
    TEST_ASSERT_EQUAL_INT(0, parseZoneGroups("", 0, g, 2, m, 2));
    TEST_ASSERT_EQUAL_INT(0, parseZoneGroups(nullptr, 0, g, 2, m, 2));
}

// Caller buffers are honoured: a topology larger than the arrays must stop, not
// overrun. MAX_SONOS_DEVICES is 32, so a 40-speaker household is reachable.
void test_respects_buffer_limits(void) {
    std::string members;
    char uuid[64];
    for (int i = 0; i < 40; i++) {
        snprintf(uuid, sizeof(uuid), "RINCON_AAAA%02d01400", i);
        members += member(uuid, "Room");
    }
    std::string buf = wrap(group("RINCON_AAAA0001400", members));
    size_t n = decodeInPlace(&buf[0], buf.size());

    Group g[2];
    Slice m[8];
    int count = parseZoneGroups(buf.c_str(), n, g, 2, m, 8);
    TEST_ASSERT_EQUAL_INT(1, count);
    TEST_ASSERT_TRUE(g[0].memberCount <= 8);
}

// ---------------------------------------------------------------------------
// TopologyScanner — bonded subs and satellites in the speaker picker (#211)
// ---------------------------------------------------------------------------
// Reported by RoccoAncona: a Sub and a Sub Mini bonded to rooms were listed as
// speakers of their own after a scan. The firmware streams the HTTP body into
// the scanner in socket-sized pieces, so every fixture here is fed whole AND in
// awkward chunk sizes, down to one byte at a time - an entity or a tag split
// across two reads must land exactly as if it had arrived in one.

static const char* BEAM   = "RINCON_BEAM0000000001400";
static const char* SUB    = "RINCON_SUB00000000001400";
static const char* SUBMIN = "RINCON_SUBMINI00000001400";
static const char* SURR_L = "RINCON_SURRL000000001400";
static const char* PAIR_L = "RINCON_PAIRL000000001400";
static const char* PAIR_R = "RINCON_PAIRR000000001400";

static std::string attrs(const char* uuid, const char* zone, bool invisible) {
    std::string s = std::string(" UUID=\"") + uuid + "\" ZoneName=\"" + zone +
                    "\" Location=\"http://192.168.1.9:1400/xml/device_description.xml\""
                    " Configuration=\"1\" SoftwareVersion=\"83.1-61123\"";
    if (invisible) s += " Invisible=\"1\"";
    return s;
}

static std::string plainMember(const char* uuid, const char* zone, bool invisible = false) {
    return "<ZoneGroupMember" + attrs(uuid, zone, invisible) + "/>";
}

// A home theatre: the room's member with its bonded satellites nested inside,
// the way Sonos sends them (each satellite carries Invisible="1" too).
static std::string theatre(const char* uuid, const char* zone,
                           const char* const* sats, int nsats) {
    std::string s = "<ZoneGroupMember" + attrs(uuid, zone, false) + ">";
    for (int i = 0; i < nsats; i++) s += "<Satellite" + attrs(sats[i], zone, true) + "/>";
    return s + "</ZoneGroupMember>";
}

// The ZoneGroupState document as it really travels: entity-encoded inside a
// SOAP envelope whose own tags are literal.
static std::string soap(const std::string& innerXml) {
    std::string enc;
    for (char c : innerXml) {
        switch (c) {
            case '<': enc += "&lt;";   break;
            case '>': enc += "&gt;";   break;
            case '"': enc += "&quot;"; break;
            case '&': enc += "&amp;";  break;
            default:  enc += c;
        }
    }
    return "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
           " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
           "<u:GetZoneGroupStateResponse xmlns:u=\"urn:schemas-upnp-org:service:ZoneGroupTopology:1\">"
           "<ZoneGroupState>" + enc + "</ZoneGroupState>"
           "</u:GetZoneGroupStateResponse></s:Body></s:Envelope>";
}

struct Scan {
    TopologyEntry table[32];
    TopologyScanner s{table, 32};
};

static void scanChunked(Scan& sc, const std::string& body, size_t chunk) {
    for (size_t i = 0; i < body.size(); i += chunk) {
        size_t n = body.size() - i < chunk ? body.size() - i : chunk;
        sc.s.feed(body.data() + i, n);
    }
    sc.s.finish();
}

static bool bonded(const Scan& sc, const char* id) { return sc.s.isBonded(id, cstrLen(id)); }
static bool coord(const Scan& sc, const char* id)  { return sc.s.isCoordinator(id, cstrLen(id)); }

static const size_t kChunks[] = { 1, 2, 3, 5, 7, 13, 64, 1460, 1u << 20 };

// The reported case. Two theatre rooms, one with a Sub and a surround, one
// with a Sub Mini: the subs and the surround are hidden, both rooms are not.
void test_scanner_hides_bonded_subs(void) {
    const char* livingSats[] = { SUB, SURR_L };
    const char* denSats[]    = { SUBMIN };
    std::string inner = wrap(group(BEAM, theatre(BEAM, "Living Room", livingSats, 2)) +
                             group(LIVING, theatre(LIVING, "Den", denSats, 1)));
    for (size_t chunk : kChunks) {
        Scan sc;
        scanChunked(sc, soap(inner), chunk);
        TEST_ASSERT_TRUE_MESSAGE(sc.s.complete(), "complete");
        TEST_ASSERT_EQUAL_INT(2, sc.s.groups());
        TEST_ASSERT_EQUAL_INT(2, sc.s.members());
        TEST_ASSERT_EQUAL_INT(3, sc.s.satellites());
        TEST_ASSERT_TRUE(bonded(sc, SUB));
        TEST_ASSERT_TRUE(bonded(sc, SUBMIN));
        TEST_ASSERT_TRUE(bonded(sc, SURR_L));
        TEST_ASSERT_FALSE(bonded(sc, BEAM));
        TEST_ASSERT_FALSE(bonded(sc, LIVING));
        TEST_ASSERT_TRUE(coord(sc, BEAM));
        TEST_ASSERT_TRUE(coord(sc, LIVING));
        TEST_ASSERT_FALSE(coord(sc, SUB));
    }
}

// A stereo pair: the second speaker is an ordinary member with Invisible="1".
// It goes; the visible half, which is the coordinator, stays.
void test_scanner_hides_invisible_stereo_half(void) {
    std::string inner = wrap(group(PAIR_L, plainMember(PAIR_L, "Kitchen") +
                                           plainMember(PAIR_R, "Kitchen", true)));
    for (size_t chunk : kChunks) {
        Scan sc;
        scanChunked(sc, soap(inner), chunk);
        TEST_ASSERT_TRUE(sc.s.complete());
        TEST_ASSERT_TRUE(bonded(sc, PAIR_R));
        TEST_ASSERT_FALSE(bonded(sc, PAIR_L));
        TEST_ASSERT_TRUE(coord(sc, PAIR_L));
    }
}

// Two independent rooms grouped together must BOTH stay selectable - the
// non-coordinator member is not bonded, it is just grouped right now.
void test_scanner_keeps_grouped_rooms(void) {
    std::string inner = wrap(group(KITCHEN, plainMember(KITCHEN, "Kitchen") +
                                            plainMember(LOUNGE, "Lounge")));
    Scan sc;
    scanChunked(sc, soap(inner), 7);
    TEST_ASSERT_TRUE(sc.s.complete());
    TEST_ASSERT_EQUAL_INT(2, sc.s.members());
    TEST_ASSERT_FALSE(bonded(sc, KITCHEN));
    TEST_ASSERT_FALSE(bonded(sc, LOUNGE));
    TEST_ASSERT_TRUE(coord(sc, KITCHEN));
    TEST_ASSERT_FALSE(coord(sc, LOUNGE));
}

// One-sided by design: an id the topology also calls a coordinator or a
// visible member is never hidden, however else it is described.
void test_scanner_never_hides_a_coordinator(void) {
    std::string inner = wrap(group(PAIR_R, plainMember(PAIR_L, "Kitchen") +
                                           plainMember(PAIR_R, "Kitchen", true)));
    Scan sc;
    scanChunked(sc, soap(inner), 1);
    TEST_ASSERT_TRUE(coord(sc, PAIR_R));
    TEST_ASSERT_FALSE(bonded(sc, PAIR_R));
    TEST_ASSERT_FALSE(bonded(sc, PAIR_L));
}

// The firmware compares against the uppercase id from the device description;
// the scanner stores the lowercased payload.
void test_scanner_lookup_ignores_case(void) {
    const char* sats[] = { SUB };
    Scan sc;
    scanChunked(sc, soap(wrap(group(BEAM, theatre(BEAM, "TV", sats, 1)))), 3);
    std::string lower(SUB);
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c += 32;
    TEST_ASSERT_TRUE(bonded(sc, SUB));
    TEST_ASSERT_TRUE(bonded(sc, lower.c_str()));
}

// An un-encoded payload (some firmwares, and the shape the older parser also
// accepted) reads the same.
void test_scanner_accepts_unencoded_payload(void) {
    const char* sats[] = { SUB };
    Scan sc;
    scanChunked(sc, wrap(group(BEAM, theatre(BEAM, "TV", sats, 1))), 5);
    TEST_ASSERT_TRUE(sc.s.complete());
    TEST_ASSERT_TRUE(bonded(sc, SUB));
    TEST_ASSERT_FALSE(bonded(sc, BEAM));
}

// A room NAMED like markup is still one decode, not two: the inner document
// spells it &lt;Satellite UUID=&quot;..&quot;&gt; and the envelope encodes the
// ampersands again. If "&amp;lt;" double-decoded, a fake <Satellite> would
// appear and hide a real room.
void test_scanner_does_not_double_decode(void) {
    std::string zone = std::string("&lt;Satellite UUID=&quot;") + SUB + "&quot;/&gt;";
    std::string inner = wrap(group(KITCHEN, plainMember(KITCHEN, zone.c_str())));
    Scan sc;
    scanChunked(sc, soap(inner), 1);
    TEST_ASSERT_TRUE(sc.s.complete());
    TEST_ASSERT_EQUAL_INT(0, sc.s.satellites());
    TEST_ASSERT_FALSE(bonded(sc, SUB));
    TEST_ASSERT_EQUAL_INT(1, sc.s.entryCount());
}

// Cut short before </ZoneGroups>: complete() stays false, which is what makes
// the firmware fall back to showing everything.
void test_scanner_truncated_is_incomplete(void) {
    const char* sats[] = { SUB };
    std::string body = soap(wrap(group(BEAM, theatre(BEAM, "TV", sats, 1)) +
                                 group(KITCHEN, plainMember(KITCHEN, "Kitchen"))));
    body = body.substr(0, body.size() / 2);
    Scan sc;
    scanChunked(sc, body, 64);
    TEST_ASSERT_FALSE(sc.s.complete());
}

void test_scanner_empty_and_garbage(void) {
    Scan a;
    scanChunked(a, "", 1);
    TEST_ASSERT_FALSE(a.s.complete());
    TEST_ASSERT_EQUAL_INT(0, a.s.entryCount());

    Scan b;
    scanChunked(b, "&&&lt&gt;;<<>>\"'</zonegroup><zonegroups", 1);
    TEST_ASSERT_FALSE(b.s.complete());
    TEST_ASSERT_EQUAL_INT(0, b.s.entryCount());

    // A null table is a scanner that records nothing - the firmware passes
    // that when the PSRAM allocation fails.
    TopologyScanner none(nullptr, 32);
    std::string body = soap(wrap(group(KITCHEN, plainMember(KITCHEN, "Kitchen"))));
    none.feed(body.data(), body.size());
    none.finish();
    TEST_ASSERT_TRUE(none.complete());
    TEST_ASSERT_TRUE(none.overflowed());
    TEST_ASSERT_EQUAL_INT(0, none.entryCount());
    TEST_ASSERT_FALSE(none.isBonded(KITCHEN, cstrLen(KITCHEN)));
}

// More ids than table slots: it stops recording and says so, never overruns,
// and what it could not record is simply not hidden.
void test_scanner_table_overflow(void) {
    std::string members;
    char uuid[64];
    for (int i = 0; i < 10; i++) {
        snprintf(uuid, sizeof(uuid), "RINCON_CCCC%02d01400", i);
        members += plainMember(uuid, "Room", i > 0);
    }
    TopologyEntry table[4];
    TopologyScanner s(table, 4);
    std::string body = soap(wrap(group("RINCON_CCCC0001400", members)));
    s.feed(body.data(), body.size());
    s.finish();
    TEST_ASSERT_TRUE(s.overflowed());
    TEST_ASSERT_EQUAL_INT(4, s.entryCount());
    TEST_ASSERT_EQUAL_INT(10, s.members());
    TEST_ASSERT_FALSE(s.isBonded("RINCON_CCCC0901400", 18));
}

// The real Five capture from above, now entity-encoded in a real envelope and
// streamed: twenty-odd attributes, long values, one visible coordinator.
void test_scanner_real_capture(void) {
    static const char kReal[] =
        "<ZoneGroupState><ZoneGroups><ZoneGroup Coordinator=\"RINCON_C43875F1193A01400\" ID=\"RINCON_C43875F1193A"
        "01400:1328590192\"><ZoneGroupMember UUID=\"RINCON_C43875F1193A01400\" Location=\"http://"
        "192.168.2.36:1400/xml/device_description.xml\" ZoneName=\"Living Room\" Icon=\"\" Config"
        "uration=\"1\" SoftwareVersion=\"96.1-79270\" SWGen=\"2\" MinCompatibleVersion=\"95.0-000"
        "00\" LegacyCompatibleVersion=\"58.0-00000\" BootSeq=\"140\" TVConfigurationError=\"0\" H"
        "dmiCecAvailable=\"0\" WirelessMode=\"1\" ConnectionType=\"5\" ChannelFreq=\"5785\" Behin"
        "dWifiExtender=\"0\" WifiEnabled=\"1\" EthLink=\"0\" Orientation=\"0\" RoomCalibrationSta"
        "te=\"1\" SecureRegState=\"3\" VoiceConfigState=\"0\" MicEnabled=\"0\" HeadphoneSwapActiv"
        "e=\"0\" AirPlayEnabled=\"1\" IdleState=\"0\" MoreInfo=\"\" SSLPort=\"1443\" HHSSLPort=\""
        "1843\"/></ZoneGroup></ZoneGroups><VanishedDevices></VanishedDevices></ZoneGroupState>";
    for (size_t chunk : kChunks) {
        Scan sc;
        scanChunked(sc, soap(kReal), chunk);
        TEST_ASSERT_TRUE(sc.s.complete());
        TEST_ASSERT_EQUAL_INT(1, sc.s.entryCount());
        TEST_ASSERT_EQUAL_INT(1, sc.s.coordinatorCount());
        TEST_ASSERT_TRUE(coord(sc, LIVING));
        TEST_ASSERT_FALSE(bonded(sc, LIVING));
    }
}

int main(int, char**) {
    UNITY_BEGIN();

    RUN_TEST(test_uuid_same_case);
    RUN_TEST(test_uuid_differing_case);
    RUN_TEST(test_uuid_different_ids);
    RUN_TEST(test_uuid_prefix_is_not_equal);
    RUN_TEST(test_uuid_empty_and_null);

    RUN_TEST(test_decode_entities_and_lowercase);
    RUN_TEST(test_decode_ampersand_does_not_double_decode);
    RUN_TEST(test_decode_leaves_plain_text);

    RUN_TEST(test_single_standalone_speaker);
    RUN_TEST(test_real_capture_single_speaker);
    RUN_TEST(test_twelve_speakers_in_one_group);
    RUN_TEST(test_mixed_grouped_and_standalone);
    RUN_TEST(test_satellites_are_not_members);
    RUN_TEST(test_coordinator_need_not_be_first_member);
    RUN_TEST(test_zonegroups_wrapper_is_not_a_group);
    RUN_TEST(test_truncated_response_is_safe);
    RUN_TEST(test_empty_input_is_safe);
    RUN_TEST(test_respects_buffer_limits);

    RUN_TEST(test_scanner_hides_bonded_subs);
    RUN_TEST(test_scanner_hides_invisible_stereo_half);
    RUN_TEST(test_scanner_keeps_grouped_rooms);
    RUN_TEST(test_scanner_never_hides_a_coordinator);
    RUN_TEST(test_scanner_lookup_ignores_case);
    RUN_TEST(test_scanner_accepts_unencoded_payload);
    RUN_TEST(test_scanner_does_not_double_decode);
    RUN_TEST(test_scanner_truncated_is_incomplete);
    RUN_TEST(test_scanner_empty_and_garbage);
    RUN_TEST(test_scanner_table_overflow);
    RUN_TEST(test_scanner_real_capture);

    return UNITY_END();
}
