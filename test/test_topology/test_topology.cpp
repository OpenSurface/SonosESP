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

// ---------------------------------------------------------------------------
// Member details — rooms learned from the household reply
// ---------------------------------------------------------------------------
// The firmware turns a member it has never met into a row in the Rooms list,
// so the name has to come back in the user's spelling and the address has to be
// the member's own. Parsed from a buffer decoded WITHOUT lowercasing; the same
// document lowercased must still give the same groups and members.

// One member with its own address, and whatever else the case calls for.
static std::string roomAt(const char* uuid, const char* zone, const char* ip,
                          const char* extra = "", bool selfClosed = true) {
    return std::string("<ZoneGroupMember UUID=\"") + uuid +
           "\" Location=\"http://" + ip + ":1400/xml/device_description.xml\""
           " ZoneName=\"" + zone + "\" Icon=\"\" Configuration=\"1\"" + extra +
           (selfClosed ? "/>" : ">");
}

struct Detailed {
    std::string buf;
    Group groups[16];
    Member members[64];
    int count = 0;
};

static void parseDetailed(Detailed& p, const std::string& xml, bool lowercase = false) {
    p.buf = xml;
    size_t n = decodeInPlace(&p.buf[0], p.buf.size(), lowercase);
    p.buf.resize(n);
    p.count = parseZoneGroups(p.buf.c_str(), p.buf.size(),
                              p.groups, 16, p.members, 64);
}

// Exact bytes, case included - uuidEquals would hide a lowercased name.
static bool sliceIs(const Slice& s, const char* want) {
    size_t n = strlen(want);
    return s.len == n && memcmp(s.ptr, want, n) == 0;
}

static bool hostIs(const Member& m, int a, int b, int c, int d) {
    uint8_t o[4] = { 0, 0, 0, 0 };
    if (!parseIPv4(m.host.ptr, m.host.len, o)) return false;
    return o[0] == a && o[1] == b && o[2] == c && o[3] == d;
}

void test_decode_can_keep_case(void) {
    std::string buf("&lt;ZoneGroup ID=&quot;A&quot; Name=&quot;Kitchen &amp;amp; Bar&quot;&gt;");
    size_t n = decodeInPlace(&buf[0], buf.size(), false);
    buf.resize(n);
    // One layer only: the name's own &amp; is still there for the caller.
    TEST_ASSERT_EQUAL_STRING("<ZoneGroup ID=\"A\" Name=\"Kitchen &amp; Bar\">", buf.c_str());
}

// Two rooms on their own: each member carries its own name and address.
void test_details_two_rooms(void) {
    Detailed p;
    parseDetailed(p, soap(wrap(group(LIVING, roomAt(LIVING, "Living Room", "192.168.1.21")) +
                               group(KITCHEN, roomAt(KITCHEN, "Kitchen", "192.168.1.22")))));
    TEST_ASSERT_EQUAL_INT(2, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_EQUAL_INT(1, p.groups[1].memberCount);
    TEST_ASSERT_EQUAL_INT(1, p.groups[1].firstMember);

    TEST_ASSERT_TRUE(sliceIs(p.members[0].uuid, LIVING));          // the speaker's own spelling
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Living Room"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 192, 168, 1, 21));
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_EQUAL_INT(0, p.members[0].satellites);

    TEST_ASSERT_TRUE(sliceIs(p.members[1].uuid, KITCHEN));
    TEST_ASSERT_TRUE(sliceIs(p.members[1].zoneName, "Kitchen"));
    TEST_ASSERT_TRUE(hostIs(p.members[1], 192, 168, 1, 22));

    // The coordinator slice keeps its case too, and still matches by uuidEquals.
    TEST_ASSERT_TRUE(sliceIs(p.groups[0].coordinator, LIVING));
    TEST_ASSERT_TRUE(uuidEquals(p.groups[1].coordinator.ptr, p.groups[1].coordinator.len,
                                KITCHEN, cstrLen(KITCHEN)));
}

// The same document lowercased first - what every caller did before - still
// yields the same structure. Only the spelling of the slices differs.
void test_details_same_structure_when_lowercased(void) {
    std::string xml = wrap(group(KITCHEN, roomAt(KITCHEN, "Kitchen", "10.0.0.5") +
                                          roomAt(LOUNGE, "Lounge", "10.0.0.6")) +
                           group(LIVING, roomAt(LIVING, "Living Room", "10.0.0.7")));
    Detailed kept, lowered;
    parseDetailed(kept, xml, false);
    parseDetailed(lowered, xml, true);

    TEST_ASSERT_EQUAL_INT(2, kept.count);
    TEST_ASSERT_EQUAL_INT(kept.count, lowered.count);
    for (int g = 0; g < kept.count; g++) {
        TEST_ASSERT_EQUAL_INT(kept.groups[g].memberCount, lowered.groups[g].memberCount);
        TEST_ASSERT_EQUAL_INT(kept.groups[g].firstMember, lowered.groups[g].firstMember);
        TEST_ASSERT_TRUE(uuidEquals(kept.groups[g].coordinator.ptr, kept.groups[g].coordinator.len,
                                    lowered.groups[g].coordinator.ptr, lowered.groups[g].coordinator.len));
    }
    for (int m = 0; m < 3; m++) {
        TEST_ASSERT_TRUE(uuidEquals(kept.members[m].uuid.ptr, kept.members[m].uuid.len,
                                    lowered.members[m].uuid.ptr, lowered.members[m].uuid.len));
        TEST_ASSERT_EQUAL_INT(kept.members[m].zoneName.len, lowered.members[m].zoneName.len);
        TEST_ASSERT_TRUE(hostIs(lowered.members[m], 10, 0, 0, 5 + m));
        TEST_ASSERT_TRUE(hostIs(kept.members[m], 10, 0, 0, 5 + m));
    }
    TEST_ASSERT_TRUE(sliceIs(kept.members[2].zoneName, "Living Room"));
    TEST_ASSERT_TRUE(sliceIs(lowered.members[2].zoneName, "living room"));

    // And the UUID-only form reads the case-kept buffer exactly as it reads
    // the lowercased one.
    Group g[4];
    Slice ids[8];
    TEST_ASSERT_EQUAL_INT(2, parseZoneGroups(kept.buf.c_str(), kept.buf.size(), g, 4, ids, 8));
    TEST_ASSERT_EQUAL_INT(2, g[0].memberCount);
    TEST_ASSERT_TRUE(uuidEquals(ids[1].ptr, ids[1].len, LOUNGE, cstrLen(LOUNGE)));
}

// The real Five capture: Location comes BEFORE ZoneName there, among twenty-odd
// other attributes, several of which end in "...Enabled", "...State" and so on.
void test_details_real_capture(void) {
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
    Detailed p;
    parseDetailed(p, soap(kReal));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].uuid, LIVING));
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Living Room"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 192, 168, 2, 36));
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_EQUAL_INT(0, p.members[0].satellites);
}

// A stereo pair: two members with the SAME room name, the second one flagged.
// The flag is what keeps it out of the Rooms list; each still has its address.
void test_details_stereo_pair_marks_hidden_half(void) {
    Detailed p;
    parseDetailed(p, soap(wrap(group(PAIR_L,
        roomAt(PAIR_L, "Kitchen", "192.168.1.30") +
        roomAt(PAIR_R, "Kitchen", "192.168.1.31", " Invisible=\"1\"")))));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_TRUE(p.members[1].invisible);
    TEST_ASSERT_TRUE(sliceIs(p.members[1].zoneName, "Kitchen"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 192, 168, 1, 30));
    TEST_ASSERT_TRUE(hostIs(p.members[1], 192, 168, 1, 31));
}

// Only Invisible="1" hides. "0", an empty value and a longer value do not.
void test_details_invisible_must_be_exactly_one(void) {
    Detailed p;
    parseDetailed(p, wrap(group(KITCHEN,
        roomAt(KITCHEN, "Kitchen", "10.0.0.1", " Invisible=\"0\"") +
        roomAt(LOUNGE, "Lounge", "10.0.0.2", " Invisible=\"\"") +
        roomAt(LIVING, "Living Room", "10.0.0.3", " Invisible=\"10\""))));
    TEST_ASSERT_EQUAL_INT(3, p.groups[0].memberCount);
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_FALSE(p.members[1].invisible);
    TEST_ASSERT_FALSE(p.members[2].invisible);
}

// A home theatre next to a plain room. The sub and surrounds are <Satellite>
// children: never members, and their Invisible="1", ZoneName and Location must
// not leak onto the room that owns them - or onto the member that follows.
void test_details_theatre_satellites_do_not_leak(void) {
    std::string theatreXml =
        roomAt(BEAM, "Living Room", "192.168.1.40", "", /*selfClosed=*/false) +
        "<Satellite UUID=\"" + SUB + "\" Location=\"http://192.168.1.41:1400/xml/device_description.xml\""
        " ZoneName=\"Sub\" Invisible=\"1\"/>"
        "<Satellite UUID=\"" + SURR_L + "\" Location=\"http://192.168.1.42:1400/xml/device_description.xml\""
        " ZoneName=\"Living Room\" Invisible=\"1\"/>"
        "</ZoneGroupMember>";
    Detailed p;
    parseDetailed(p, soap(wrap(group(BEAM, theatreXml + roomAt(KITCHEN, "Kitchen", "192.168.1.43")))));

    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);          // Beam + Kitchen, no satellites

    TEST_ASSERT_TRUE(sliceIs(p.members[0].uuid, BEAM));
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Living Room"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 192, 168, 1, 40));
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_EQUAL_INT(2, p.members[0].satellites);

    TEST_ASSERT_TRUE(sliceIs(p.members[1].uuid, KITCHEN));
    TEST_ASSERT_TRUE(sliceIs(p.members[1].zoneName, "Kitchen"));
    TEST_ASSERT_TRUE(hostIs(p.members[1], 192, 168, 1, 43));
    TEST_ASSERT_FALSE(p.members[1].invisible);
    TEST_ASSERT_EQUAL_INT(0, p.members[1].satellites);
}

// A theatre whose satellites belong to the FIRST of two theatre rooms must not
// be counted again for the second.
void test_details_satellites_counted_per_member(void) {
    const char* livingSats[] = { SUB, SURR_L };
    const char* denSats[]    = { SUBMIN };
    Detailed p;
    parseDetailed(p, soap(wrap(group(BEAM, theatre(BEAM, "Living Room", livingSats, 2) +
                                           plainMember(KITCHEN, "Kitchen") +
                                           theatre(LIVING, "Den", denSats, 1)))));
    TEST_ASSERT_EQUAL_INT(3, p.groups[0].memberCount);
    TEST_ASSERT_EQUAL_INT(2, p.members[0].satellites);
    TEST_ASSERT_EQUAL_INT(0, p.members[1].satellites);
    TEST_ASSERT_EQUAL_INT(1, p.members[2].satellites);
    TEST_ASSERT_FALSE(p.members[0].invisible);
    TEST_ASSERT_FALSE(p.members[2].invisible);
}

// The name is a document inside a document: one layer is decoded here, the
// name's own entities are left for the firmware's decodeHTML().
void test_details_name_keeps_inner_entities(void) {
    Detailed p;
    parseDetailed(p, soap(wrap(group(KITCHEN,
        roomAt(KITCHEN, "Kitchen &amp; Bar", "10.0.0.5") +
        roomAt(LOUNGE, "Raquel&apos;s Office", "10.0.0.6")))));
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Kitchen &amp; Bar"));
    TEST_ASSERT_TRUE(sliceIs(p.members[1].zoneName, "Raquel&apos;s Office"));
}

// A raw '>' in a room name ends up literal after the outer decode. The UUID
// search stops at the first '>' it sees; the attribute walk must not, and the
// member after it must still be found.
void test_details_gt_inside_name(void) {
    Detailed p;
    parseDetailed(p, soap(wrap(group(KITCHEN,
        roomAt(KITCHEN, "Up > Down", "10.0.0.5", " Invisible=\"1\"") +
        roomAt(LOUNGE, "Lounge", "10.0.0.6")))));
    TEST_ASSERT_EQUAL_INT(2, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Up > Down"));
    TEST_ASSERT_TRUE(p.members[0].invisible);                    // the attribute after the name
    TEST_ASSERT_TRUE(sliceIs(p.members[1].zoneName, "Lounge"));
    TEST_ASSERT_FALSE(p.members[1].invisible);
    TEST_ASSERT_TRUE(hostIs(p.members[1], 10, 0, 0, 6));
}

// Attribute NAMES are matched whole, and a value is never searched for a name:
// "XZoneName", "GroupLocation" and a MoreInfo that spells out other attributes
// must change nothing. Single quotes and spaces round '=' are read too.
void test_details_attribute_names_are_exact(void) {
    std::string m =
        std::string("<ZoneGroupMember UUID=\"") + KITCHEN + "\""
        " XZoneName=\"wrong\" GroupLocation=\"http://9.9.9.9:1400/x\""
        " MoreInfo=\"ZoneName=wrong Invisible=1 Location=http://8.8.8.8:1400/\""
        " zonename = 'Kitchen' LOCATION='http://10.1.2.3:1400/xml/device_description.xml'"
        " NotInvisible=\"1\"/>";
    Detailed p;
    parseDetailed(p, wrap(group(KITCHEN, m)));
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Kitchen"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 10, 1, 2, 3));
    TEST_ASSERT_FALSE(p.members[0].invisible);
}

// Nothing to go on: the member is still a member (group counts must not
// change), its name and host are simply empty and the firmware skips it.
void test_details_missing_name_and_location(void) {
    std::string m = std::string("<ZoneGroupMember UUID=\"") + KITCHEN + "\" Configuration=\"1\"/>";
    Detailed p;
    parseDetailed(p, wrap(group(KITCHEN, m)));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_EQUAL_INT(1, p.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].uuid, KITCHEN));
    TEST_ASSERT_EQUAL_INT(0, p.members[0].zoneName.len);
    TEST_ASSERT_EQUAL_INT(0, p.members[0].host.len);
    TEST_ASSERT_FALSE(p.members[0].invisible);
    uint8_t o[4];
    TEST_ASSERT_FALSE(parseIPv4(p.members[0].host.ptr, p.members[0].host.len, o));
}

// Cut short inside the second group: the first group's members are complete,
// and nothing is read past the buffer.
void test_details_truncated_response_is_safe(void) {
    std::string xml = wrap(group(KITCHEN, roomAt(KITCHEN, "Kitchen", "10.0.0.5")) +
                           group(LIVING, roomAt(LIVING, "Living Room", "10.0.0.6")));
    Detailed p;
    parseDetailed(p, xml.substr(0, xml.size() - 40));
    TEST_ASSERT_EQUAL_INT(1, p.count);
    TEST_ASSERT_TRUE(sliceIs(p.members[0].zoneName, "Kitchen"));
    TEST_ASSERT_TRUE(hostIs(p.members[0], 10, 0, 0, 5));

    // Cut inside a member's own attributes, with the group close still present
    // further on: whatever was read before the cut stays, the rest is empty.
    std::string broken = std::string("<ZoneGroups><ZoneGroup Coordinator=\"") + KITCHEN +
                         "\" ID=\"x\"><ZoneGroupMember UUID=\"" + KITCHEN +
                         "\" ZoneName=\"Kitchen\" Location=\"http://10.0.0.5:1400/xm</ZoneGroup></ZoneGroups>";
    Detailed q;
    parseDetailed(q, broken);
    TEST_ASSERT_EQUAL_INT(1, q.count);
    TEST_ASSERT_EQUAL_INT(1, q.groups[0].memberCount);
    TEST_ASSERT_TRUE(sliceIs(q.members[0].zoneName, "Kitchen"));
    TEST_ASSERT_EQUAL_INT(0, q.members[0].host.len);            // the value never closed
}

void test_details_respects_buffer_limits(void) {
    std::string members;
    char uuid[64], ip[32];
    for (int i = 0; i < 40; i++) {
        snprintf(uuid, sizeof(uuid), "RINCON_AAAA%02d01400", i);
        snprintf(ip, sizeof(ip), "10.0.1.%d", i + 1);
        members += roomAt(uuid, "Room", ip);
    }
    std::string buf = wrap(group("RINCON_AAAA0001400", members));
    size_t n = decodeInPlace(&buf[0], buf.size(), false);

    Group g[2];
    Member m[9];
    unsigned char canary[sizeof(Member)];
    memset(&m[8], 0x5A, sizeof(m[8]));                          // a canary past the limit
    memcpy(canary, &m[8], sizeof(canary));
    int count = parseZoneGroups(buf.c_str(), n, g, 2, m, 8);
    TEST_ASSERT_EQUAL_INT(1, count);
    TEST_ASSERT_EQUAL_INT(8, g[0].memberCount);
    TEST_ASSERT_TRUE(hostIs(m[7], 10, 0, 1, 8));
    TEST_ASSERT_EQUAL_INT(0, memcmp(canary, &m[8], sizeof(canary)));

    TEST_ASSERT_EQUAL_INT(0, parseZoneGroups(buf.c_str(), n, g, 2, (Member*)nullptr, 8));
    TEST_ASSERT_EQUAL_INT(0, parseZoneGroups(buf.c_str(), n, g, 2, m, 0));
}

void test_parse_ipv4(void) {
    uint8_t o[4] = { 9, 9, 9, 9 };
    TEST_ASSERT_TRUE(parseIPv4("192.168.1.9", 11, o));
    TEST_ASSERT_EQUAL_INT(192, o[0]);
    TEST_ASSERT_EQUAL_INT(168, o[1]);
    TEST_ASSERT_EQUAL_INT(1, o[2]);
    TEST_ASSERT_EQUAL_INT(9, o[3]);
    TEST_ASSERT_TRUE(parseIPv4("0.0.0.0", 7, o));
    TEST_ASSERT_TRUE(parseIPv4("255.255.255.255", 15, o));
    TEST_ASSERT_EQUAL_INT(255, o[3]);
    // Length-bounded, not null-terminated: only the first 8 characters count.
    TEST_ASSERT_TRUE(parseIPv4("10.0.0.7:1400", 8, o));
    TEST_ASSERT_EQUAL_INT(7, o[3]);

    TEST_ASSERT_FALSE(parseIPv4("", 0, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3", 5, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3.", 6, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3.4.5", 9, o));
    TEST_ASSERT_FALSE(parseIPv4("1..3.4", 6, o));
    TEST_ASSERT_FALSE(parseIPv4(".1.2.3", 6, o));
    TEST_ASSERT_FALSE(parseIPv4("256.1.1.1", 9, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3.999", 9, o));
    TEST_ASSERT_FALSE(parseIPv4("0001.2.3.4", 10, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3.4 ", 8, o));
    TEST_ASSERT_FALSE(parseIPv4(" 1.2.3.4", 8, o));
    TEST_ASSERT_FALSE(parseIPv4("10.0.0.7:1400", 13, o));
    TEST_ASSERT_FALSE(parseIPv4("sonos.local", 11, o));
    TEST_ASSERT_FALSE(parseIPv4("[fe80::1]", 9, o));
    TEST_ASSERT_FALSE(parseIPv4(nullptr, 7, o));
    TEST_ASSERT_FALSE(parseIPv4("1.2.3.4", 7, nullptr));
}

static bool hostOf(const char* url, const char* want) {
    Slice h = locationHost(url, strlen(url));
    return sliceIs(h, want);
}

void test_location_host(void) {
    TEST_ASSERT_TRUE(hostOf("http://192.168.1.9:1400/xml/device_description.xml", "192.168.1.9"));
    TEST_ASSERT_TRUE(hostOf("http://10.0.0.5/xml/device_description.xml", "10.0.0.5"));
    TEST_ASSERT_TRUE(hostOf("https://10.0.0.5:1443", "10.0.0.5"));
    TEST_ASSERT_TRUE(hostOf("http://10.0.0.5", "10.0.0.5"));
    TEST_ASSERT_TRUE(hostOf("10.0.0.5:1400/xml", "10.0.0.5"));      // no scheme
    TEST_ASSERT_TRUE(hostOf("http://", ""));
    TEST_ASSERT_TRUE(hostOf("", ""));
    Slice none = locationHost(nullptr, 5);
    TEST_ASSERT_EQUAL_INT(0, none.len);
}

// The dedup the firmware applies before it adds a room: same name as a room it
// already knows, the way discovery compares names.
void test_room_name_equals(void) {
    auto eq = [](const char* a, const char* b) {
        return roomNameEquals(a, strlen(a), b, strlen(b));
    };
    TEST_ASSERT_TRUE(eq("Kitchen", "Kitchen"));
    TEST_ASSERT_TRUE(eq("Kitchen", "kitchen"));
    TEST_ASSERT_TRUE(eq("  Living Room ", "living room"));
    TEST_ASSERT_TRUE(eq("Kitchen\t", "\r\nKITCHEN"));
    TEST_ASSERT_TRUE(eq("", "   "));
    TEST_ASSERT_FALSE(eq("Kitchen", "Kitchen 2"));
    TEST_ASSERT_FALSE(eq("Living Room", "LivingRoom"));               // inner space is kept
    TEST_ASSERT_FALSE(eq("Kitchen", ""));
    TEST_ASSERT_FALSE(roomNameEquals(nullptr, 0, "Kitchen", 7));
    // Bytes above ASCII are compared as they are: only A-Z folds, so an
    // accented capital is a different name from its small letter.
    TEST_ASSERT_TRUE(eq("K\xC3\xBC" "che", "k\xC3\xBC" "CHE"));
    TEST_ASSERT_FALSE(eq("K\xC3\xBC" "che", "K\xC3\x9C" "CHE"));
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

    RUN_TEST(test_decode_can_keep_case);
    RUN_TEST(test_details_two_rooms);
    RUN_TEST(test_details_same_structure_when_lowercased);
    RUN_TEST(test_details_real_capture);
    RUN_TEST(test_details_stereo_pair_marks_hidden_half);
    RUN_TEST(test_details_invisible_must_be_exactly_one);
    RUN_TEST(test_details_theatre_satellites_do_not_leak);
    RUN_TEST(test_details_satellites_counted_per_member);
    RUN_TEST(test_details_name_keeps_inner_entities);
    RUN_TEST(test_details_gt_inside_name);
    RUN_TEST(test_details_attribute_names_are_exact);
    RUN_TEST(test_details_missing_name_and_location);
    RUN_TEST(test_details_truncated_response_is_safe);
    RUN_TEST(test_details_respects_buffer_limits);
    RUN_TEST(test_parse_ipv4);
    RUN_TEST(test_location_host);
    RUN_TEST(test_room_name_equals);

    return UNITY_END();
}
