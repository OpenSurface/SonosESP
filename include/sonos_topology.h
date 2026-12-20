#pragma once
/**
 * Sonos ZoneGroupState parsing — pure, framework-free, allocation-free.
 *
 * Split out of sonos_controller.cpp so it can be compiled and tested on the host.
 * Nothing here touches Arduino, FreeRTOS, LVGL or the network: it is string
 * arithmetic over a buffer, which is exactly the part that shipped bugs.
 *
 * Two of the three defects in the v1.15.1/v1.15.2 group work lived in this logic:
 *   - UUIDs stored in the case the payload happened to use, then compared with ==
 *   - member counting that walked every uuid=" and so counted <Satellite> children
 * Both are now covered by test/test_topology.
 *
 * Caller supplies the buffers; this code never allocates.
 */

#include <stddef.h>
#include <stdint.h>

namespace sonos_topology {

// ---------------------------------------------------------------------------
// UUID comparison
// ---------------------------------------------------------------------------
// RINCON ids reach us in inconsistent case: the device description spells them
// uppercase, GetZoneGroupState is lowercased wholesale before parsing (firmware
// varies), and the x-rincon: transport URI carries whatever the speaker sent.
// ALWAYS compare through this, never with ==. Ids are [A-Za-z0-9_:] by
// construction, so plain ASCII folding is correct and locale-free.
inline bool uuidEquals(const char* a, size_t na, const char* b, size_t nb) {
    if (na != nb) return false;
    for (size_t i = 0; i < na; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return false;
    }
    return true;
}

inline size_t cstrLen(const char* s) {
    size_t n = 0;
    while (s && s[n]) n++;
    return n;
}

inline bool uuidEquals(const char* a, const char* b) {
    if (!a || !b) return false;
    return uuidEquals(a, cstrLen(a), b, cstrLen(b));
}

// ---------------------------------------------------------------------------
// Parsed shape
// ---------------------------------------------------------------------------
// Slices point INTO the caller's buffer; they are not null-terminated and do not
// outlive it.
struct Slice {
    const char* ptr;
    uint16_t    len;
};

struct Group {
    Slice coordinator;
    uint16_t firstMember;   // index into the members array
    uint16_t memberCount;
};

// One <ZoneGroupMember>, with enough to turn a member the panel has never met
// into a room: the household reply names every room and says where it lives,
// so the Rooms list does not have to wait for a broadcast search to fill.
//
// zoneName and host are only as good as the buffer they point into. Parse a
// buffer decoded WITHOUT lowercasing (decodeInPlace(buf, len, false)) and the
// name keeps the spelling the user gave the room; parse a lowercased one and it
// comes back lowercased. The name is still entity-encoded once ("Kitchen &amp;
// Lounge"): the payload is a document inside a document, and decodeInPlace only
// peels the outer layer.
struct Member {
    Slice   uuid;        // UUID="..."
    Slice   zoneName;    // ZoneName="..."; len 0 when absent
    Slice   host;        // the host in Location="http://HOST:1400/..."; len 0 when absent
    bool    invisible;   // Invisible="1": a stereo pair's second speaker, a bonded sub, a Boost
    uint8_t satellites;  // nested <Satellite> children (sub, surrounds) - never members
};

// ---------------------------------------------------------------------------
// Small pure helpers
// ---------------------------------------------------------------------------
inline char asciiLower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

inline bool asciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

// First index >= from at which the LOWERCASE `needle` occurs in buf, ignoring
// ASCII case in buf. (size_t)-1 when there is none.
inline size_t findFold(const char* buf, size_t len, size_t from,
                       const char* needle, size_t nlen) {
    if (!buf || nlen == 0 || from >= len || len - from < nlen) return (size_t)-1;
    for (size_t i = from; i + nlen <= len; i++) {
        size_t j = 0;
        while (j < nlen && asciiLower(buf[i + j]) == needle[j]) j++;
        if (j == nlen) return i;
    }
    return (size_t)-1;
}

// Room names compared the way discovery's dedup compares them: surrounding
// whitespace dropped, ASCII case ignored. Allocation-free, so it can run under
// a lock over every known room.
inline bool roomNameEquals(const char* a, size_t na, const char* b, size_t nb) {
    if (!a || !b) return false;
    while (na > 0 && asciiSpace(a[0]))      { a++; na--; }
    while (na > 0 && asciiSpace(a[na - 1])) { na--; }
    while (nb > 0 && asciiSpace(b[0]))      { b++; nb--; }
    while (nb > 0 && asciiSpace(b[nb - 1])) { nb--; }
    return uuidEquals(a, na, b, nb);   // length + ASCII-folded bytes; nothing id-specific
}

// Strict dotted quad: four decimal parts of 1-3 digits, each 0-255, nothing
// before, between or after. A host name, an IPv6 literal or a truncated
// address is refused rather than guessed at.
inline bool parseIPv4(const char* s, size_t n, uint8_t out[4]) {
    if (!s || !out) return false;
    size_t i = 0;
    for (int part = 0; part < 4; part++) {
        if (part > 0) {
            if (i >= n || s[i] != '.') return false;
            i++;
        }
        int v = 0, digits = 0;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            if (++digits > 3) return false;
            v = v * 10 + (s[i] - '0');
            i++;
        }
        if (digits == 0 || v > 255) return false;
        out[part] = (uint8_t)v;
    }
    return i == n;
}

// The host of a URL: what sits between "://" and the next ':' or '/'. With no
// scheme the host is taken from the start. Points into `url`.
inline Slice locationHost(const char* url, size_t n) {
    Slice out;
    out.ptr = url;
    out.len = 0;
    if (!url) return out;
    size_t s = 0;
    for (size_t i = 0; i + 2 < n; i++) {
        if (url[i] == ':' && url[i + 1] == '/' && url[i + 2] == '/') { s = i + 3; break; }
    }
    size_t e = s;
    while (e < n && url[e] != ':' && url[e] != '/') e++;
    out.ptr = url + s;
    out.len = (e - s) <= 0xFFFF ? (uint16_t)(e - s) : 0;
    return out;
}

// Reads the attributes of ONE <ZoneGroupMember> open tag into `m`: ZoneName,
// Location (kept as its host) and Invisible. `from` is the first character
// after the element name; nothing at or past `limit` is read.
//
// Walks name="value" pairs and honours the quotes, so a value is never searched
// for another attribute's name and a '>' inside a value does not end the tag.
// Returns the index of the '>' that closes the tag, or `limit` when the tag
// never closed (a response cut short) - whatever was read by then stays.
inline size_t readMemberAttrs(const char* buf, size_t from, size_t limit, Member& m) {
    auto nameIs = [&](size_t s, size_t e, const char* lit) -> bool {
        size_t n = cstrLen(lit);
        if (e - s != n) return false;
        for (size_t k = 0; k < n; k++) if (asciiLower(buf[s + k]) != lit[k]) return false;
        return true;
    };

    size_t i = from;
    while (i < limit) {
        char c = buf[i];
        if (c == '>') return i;
        if (asciiSpace(c) || c == '/') { i++; continue; }

        size_t ns = i;
        while (i < limit && buf[i] != '=' && buf[i] != '>' && !asciiSpace(buf[i])) i++;
        size_t ne = i;
        while (i < limit && asciiSpace(buf[i])) i++;
        if (i >= limit || buf[i] != '=') continue;   // a bare name: look again from here
        i++;
        while (i < limit && asciiSpace(buf[i])) i++;
        if (i >= limit) break;
        char q = buf[i];
        if (q != '"' && q != '\'') continue;         // unquoted values never occur here
        size_t vs = ++i;
        while (i < limit && buf[i] != q) i++;
        if (i >= limit) break;                       // the value never closed
        size_t ve = i++;

        if (nameIs(ns, ne, "zonename")) {
            m.zoneName.ptr = buf + vs;
            m.zoneName.len = (ve - vs) <= 0xFFFF ? (uint16_t)(ve - vs) : 0;
        } else if (nameIs(ns, ne, "location")) {
            m.host = locationHost(buf + vs, ve - vs);
        } else if (nameIs(ns, ne, "invisible")) {
            m.invisible = (ve - vs == 1 && buf[vs] == '1');
        }
    }
    return limit;
}

// ---------------------------------------------------------------------------
// parseZoneGroups
// ---------------------------------------------------------------------------
// `buf` must already be entity-decoded (see decodeInPlace). Element and
// attribute names are matched ignoring ASCII case, so the result is the same
// whether or not the caller also lowercased the buffer - which it must NOT do
// when it wants room names back in the spelling the user gave them.
//
// Members are the <ZoneGroupMember> elements only. A home-theatre member carries
// nested <Satellite UUID="..."/> children for its sub and surrounds; scanning for
// uuid=" instead counted those, which made a STANDALONE Beam + Sub + 2 surrounds
// report as a four-speaker group. Each element's attributes are read up to its
// first '>', so satellites are never mistaken for members.
//
// Two ways to ask, one implementation: `ids` receives each member's UUID alone,
// `details` the UUID plus its name, address and flags (see Member). Either may
// be null, not both.
//
// Returns the number of groups written (never more than maxGroups).
inline int parseZoneGroupsImpl(const char* buf, size_t len,
                               Group* groups, int maxGroups,
                               Slice* ids, Member* details, int maxMembers) {
    if (!buf || !groups || (!ids && !details) || maxGroups <= 0 || maxMembers <= 0) return 0;

    const char kGroupOpen[]   = "<zonegroup ";
    const char kGroupClose[]  = "</zonegroup>";
    const char kMemberOpen[]  = "<zonegroupmember ";
    const char kMemberClose[] = "</zonegroupmember>";
    const char kSatOpen[]     = "<satellite ";
    const char kCoordAttr[]   = "coordinator=\"";
    const char kUuidAttr[]    = "uuid=\"";

    auto find = [&](size_t from, const char* needle, size_t nlen) -> size_t {
        return findFold(buf, len, from, needle, nlen);
    };

    int groupCount = 0;
    int memberTotal = 0;
    size_t scan = 0;

    while (groupCount < maxGroups) {
        size_t gs = find(scan, kGroupOpen, sizeof(kGroupOpen) - 1);
        if (gs == (size_t)-1) break;
        size_t ge = find(gs, kGroupClose, sizeof(kGroupClose) - 1);
        if (ge == (size_t)-1) break;                 // truncated response
        scan = ge + sizeof(kGroupClose) - 1;

        // Coordinator attribute on the <ZoneGroup> tag.
        size_t cs = find(gs, kCoordAttr, sizeof(kCoordAttr) - 1);
        if (cs == (size_t)-1 || cs > ge) continue;
        cs += sizeof(kCoordAttr) - 1;
        size_t ce = cs;
        while (ce < ge && buf[ce] != '"') ce++;
        if (ce <= cs) continue;

        Group g;
        g.coordinator.ptr = buf + cs;
        g.coordinator.len = (uint16_t)(ce - cs);
        g.firstMember     = (uint16_t)memberTotal;
        g.memberCount     = 0;

        // <ZoneGroupMember> elements within this group only.
        size_t ms = gs;
        while (memberTotal < maxMembers) {
            size_t mstart = find(ms, kMemberOpen, sizeof(kMemberOpen) - 1);
            if (mstart == (size_t)-1 || mstart > ge) break;
            size_t mend = mstart;
            while (mend < ge && buf[mend] != '>') mend++;   // attributes end here
            ms = mend;

            size_t us = find(mstart, kUuidAttr, sizeof(kUuidAttr) - 1);
            if (us == (size_t)-1 || us > mend) continue;
            us += sizeof(kUuidAttr) - 1;
            size_t ue = us;
            while (ue < mend && buf[ue] != '"') ue++;
            if (ue <= us) continue;

            if (ids) {
                ids[memberTotal].ptr = buf + us;
                ids[memberTotal].len = (uint16_t)(ue - us);
            }
            if (details) {
                Member& d = details[memberTotal];
                d.uuid.ptr     = buf + us;
                d.uuid.len     = (uint16_t)(ue - us);
                d.zoneName.ptr = buf + mstart;
                d.zoneName.len = 0;
                d.host.ptr     = buf + mstart;
                d.host.len     = 0;
                d.invisible    = false;
                d.satellites   = 0;

                // Its own walk of the open tag, bounded by the group and not by
                // `mend`: `mend` is the first '>' of any kind, and a room named
                // "A > B" would cut the name short there.
                size_t tagEnd = readMemberAttrs(buf, mstart + sizeof(kMemberOpen) - 1, ge, d);

                // Satellites, counted for the log only. A self-closed member
                // ("... />") has none; otherwise they sit between the open tag
                // and its </ZoneGroupMember>.
                if (tagEnd < ge && tagEnd > mstart && buf[tagEnd - 1] != '/') {
                    size_t close = find(tagEnd, kMemberClose, sizeof(kMemberClose) - 1);
                    if (close == (size_t)-1 || close > ge) close = ge;
                    size_t ss = tagEnd;
                    while (true) {
                        size_t hit = find(ss, kSatOpen, sizeof(kSatOpen) - 1);
                        if (hit == (size_t)-1 || hit >= close) break;
                        if (d.satellites < 255) d.satellites++;
                        ss = hit + sizeof(kSatOpen) - 1;
                    }
                }
            }
            memberTotal++;
            g.memberCount++;
        }

        groups[groupCount++] = g;
    }
    return groupCount;
}

// UUIDs only - what group membership needs.
inline int parseZoneGroups(const char* buf, size_t len,
                           Group* groups, int maxGroups,
                           Slice* members, int maxMembers) {
    return parseZoneGroupsImpl(buf, len, groups, maxGroups, members, nullptr, maxMembers);
}

// UUID, room name, address and flags per member - see Member.
inline int parseZoneGroups(const char* buf, size_t len,
                           Group* groups, int maxGroups,
                           Member* members, int maxMembers) {
    return parseZoneGroupsImpl(buf, len, groups, maxGroups, nullptr, members, maxMembers);
}

// ---------------------------------------------------------------------------
// decodeInPlace
// ---------------------------------------------------------------------------
// The ZoneGroupState payload arrives entity-encoded inside the SOAP body.
// Decodes &lt; &gt; &quot; &amp; and ASCII-lowercases, in one left-to-right pass
// over the buffer. Returns the new length.
//
// One pass, not four String::replace() calls: &amp; MUST resolve last or "&amp;lt;"
// double-decodes into a tag that was never in the document. Scanning once removes
// the ordering hazard entirely rather than relying on the calls staying in order.
//
// lowercase = false keeps every character's case: the entity decoding is the
// same, but a room name read out of the result ("Living Room") is then the
// user's spelling and a RINCON id is the speaker's. parseZoneGroups() matches
// names ignoring case, so it reads either form.
inline size_t decodeInPlace(char* buf, size_t len, bool lowercase = true) {
    if (!buf) return 0;
    size_t w = 0;
    for (size_t r = 0; r < len; ) {
        if (buf[r] == '&') {
            size_t remain = len - r;
            if (remain >= 4 && buf[r+1] == 'l' && buf[r+2] == 't' && buf[r+3] == ';') {
                buf[w++] = '<'; r += 4; continue;
            }
            if (remain >= 4 && buf[r+1] == 'g' && buf[r+2] == 't' && buf[r+3] == ';') {
                buf[w++] = '>'; r += 4; continue;
            }
            if (remain >= 6 && buf[r+1] == 'q' && buf[r+2] == 'u' &&
                buf[r+3] == 'o' && buf[r+4] == 't' && buf[r+5] == ';') {
                buf[w++] = '"'; r += 6; continue;
            }
            if (remain >= 5 && buf[r+1] == 'a' && buf[r+2] == 'm' &&
                buf[r+3] == 'p' && buf[r+4] == ';') {
                buf[w++] = '&'; r += 5; continue;
            }
        }
        char c = buf[r++];
        if (lowercase && c >= 'A' && c <= 'Z') c += 32;
        buf[w++] = c;
    }
    return w;
}

// ---------------------------------------------------------------------------
// TopologyScanner — streaming read of GetZoneGroupState for discovery (#211)
// ---------------------------------------------------------------------------
// Discovery needs two facts per RINCON id, not the group structure:
//
//   - is it a group COORDINATOR (the IP that accepts commands for a stereo pair
//     or bonded room, so the dedup keeps that one), and
//   - is it a BONDED half that is not a room of its own: a <Satellite> (the sub,
//     Sub Mini or surrounds of a home theatre) or a <ZoneGroupMember> carrying
//     Invisible="1" (the second speaker of a stereo pair, or a sub bonded to a
//     non-theatre speaker). Those answer SSDP like any other player, and a sub's
//     device description can carry a room name of its own, so the room-name
//     dedup never caught it and it showed up in the picker as "Sub".
//
// It is fed the HTTP body in whatever pieces the socket delivers and keeps no
// copy of it: entity decoding (&lt; &gt; &quot; &amp;, the same single pass as
// decodeInPlace, so "&amp;lt;" still cannot fabricate a tag) and lowercasing
// happen one character at a time, and only the attributes it needs are held,
// truncated to kIdMax. The whole state is a few hundred bytes; the response
// itself, which runs to tens of KB on a large household, is never buffered.
// Entities and tags split across feed() calls are handled.
//
// Results go into a caller-supplied table, one entry per distinct id with the
// roles OR'd together, so the firmware can put it in PSRAM.
//
// isBonded() is deliberately one-sided: an id is hidden only if the topology
// called it a satellite or an invisible member AND never called it a
// coordinator or a visible member. Anything the scanner cannot place - table
// full, id too long, response cut short - stays visible. The cost of a wrong
// "hide" is a room the user cannot pick; the cost of a wrong "show" is the
// pre-#211 picker.

static const size_t kIdMax = 40;   // RINCON ids are 24 chars; headroom for odd ones

enum : uint8_t {
    kRoleCoordinator   = 1,   // Coordinator= on a <ZoneGroup>
    kRoleVisibleMember = 2,   // <ZoneGroupMember> without Invisible="1"
    kRoleBonded        = 4,   // <Satellite>, or <ZoneGroupMember Invisible="1">
};

struct TopologyEntry {
    char    id[kIdMax];   // lowercase, NOT null-terminated beyond len
    uint8_t len;
    uint8_t roles;
};

class TopologyScanner {
public:
    TopologyScanner(TopologyEntry* table, int capacity)
        : table_(table), cap_(table ? capacity : 0) {}

    void feed(const char* data, size_t n) {
        if (!data) return;
        for (size_t i = 0; i < n; i++) feed(data[i]);
    }

    // Entity decode, then lowercase, then the tag state machine.
    void feed(char c) {
        if (c == '&') {
            flushEntity();
            ent_[0] = '&';
            entLen_ = 1;
            return;
        }
        if (entLen_ == 0) { emit(c); return; }

        ent_[entLen_++] = c;
        static const char* const kNames[] = { "&lt;", "&gt;", "&quot;", "&amp;" };
        static const char kOut[] = { '<', '>', '"', '&' };
        bool prefix = false;
        for (int k = 0; k < 4; k++) {
            const char* e = kNames[k];
            size_t el = cstrLen(e);
            if (entLen_ > el) continue;
            size_t j = 0;
            while (j < entLen_ && ent_[j] == e[j]) j++;
            if (j != entLen_) continue;
            if (entLen_ == el) { entLen_ = 0; emit(kOut[k]); return; }
            prefix = true;
        }
        if (!prefix) flushEntity();
    }

    // Call once after the last feed(): releases a trailing '&' that never
    // became an entity. Harmless if nothing is pending.
    void finish() { flushEntity(); }

    // True once </ZoneGroups> has been seen - the response was read to the end
    // of the part that matters. A cut-short body leaves this false.
    bool complete()   const { return complete_; }
    bool overflowed() const { return overflow_; }
    int  groups()     const { return groups_; }
    int  members()    const { return members_; }
    int  satellites() const { return satellites_; }
    int  entryCount() const { return count_; }
    const TopologyEntry& entry(int i) const { return table_[i]; }

    int coordinatorCount() const {
        int n = 0;
        for (int i = 0; i < count_; i++) if (table_[i].roles & kRoleCoordinator) n++;
        return n;
    }

    const TopologyEntry* find(const char* id, size_t len) const {
        for (int i = 0; i < count_; i++) {
            if (uuidEquals(table_[i].id, table_[i].len, id, len)) return &table_[i];
        }
        return nullptr;
    }

    bool isCoordinator(const char* id, size_t len) const {
        const TopologyEntry* e = find(id, len);
        return e && (e->roles & kRoleCoordinator);
    }

    bool isBonded(const char* id, size_t len) const {
        const TopologyEntry* e = find(id, len);
        if (!e) return false;
        return (e->roles & kRoleBonded) &&
               !(e->roles & (kRoleCoordinator | kRoleVisibleMember));
    }

private:
    enum State : uint8_t {
        kText, kTagName, kSkipTag,
        kAttrSpace, kAttrName, kAttrAfterName, kAttrEq, kAttrValue,
    };
    enum Kind : uint8_t { kOther, kGroup, kMember, kSatellite, kGroupsClose };

    static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

    static bool eq(const char* a, size_t na, const char* b) {
        size_t nb = cstrLen(b);
        if (na != nb) return false;
        for (size_t i = 0; i < na; i++) if (a[i] != b[i]) return false;
        return true;
    }

    void flushEntity() {
        size_t n = entLen_;
        entLen_ = 0;
        for (size_t i = 0; i < n; i++) emit(ent_[i]);
    }

    void beginTag() {
        kind_ = kOther;
        nameLen_ = 0;
        nameOverflow_ = false;
        idLen_ = 0;
        idOverflow_ = false;
        haveId_ = false;
        invisible_ = false;
    }

    void classifyName() {
        kind_ = kOther;
        if (nameOverflow_) return;
        if      (eq(name_, nameLen_, "zonegroup"))       kind_ = kGroup;
        else if (eq(name_, nameLen_, "zonegroupmember")) kind_ = kMember;
        else if (eq(name_, nameLen_, "satellite"))       kind_ = kSatellite;
        else if (eq(name_, nameLen_, "/zonegroups"))     kind_ = kGroupsClose;
    }

    // The id attribute differs by element: Coordinator on a group, UUID on a
    // member or satellite. ZoneGroup also has an ID= attribute, which is the
    // group id, not a player, so it must not be taken.
    bool isIdAttr() const {
        if (kind_ == kGroup) return eq(attr_, attrLen_, "coordinator");
        return eq(attr_, attrLen_, "uuid");
    }

    void commitAttr() {
        if (attrOverflow_) return;
        if (isIdAttr()) {
            idLen_ = valLen_;
            idOverflow_ = valOverflow_;
            haveId_ = true;
            for (size_t i = 0; i < valLen_; i++) id_[i] = val_[i];
        } else if (kind_ == kMember && eq(attr_, attrLen_, "invisible")) {
            invisible_ = !valOverflow_ && eq(val_, valLen_, "1");
        }
    }

    void record(uint8_t role) {
        if (!haveId_ || idOverflow_ || idLen_ == 0) return;
        for (int i = 0; i < count_; i++) {
            if (uuidEquals(table_[i].id, table_[i].len, id_, idLen_)) {
                table_[i].roles |= role;
                return;
            }
        }
        if (count_ >= cap_) { overflow_ = true; return; }
        TopologyEntry& e = table_[count_++];
        for (size_t i = 0; i < idLen_; i++) e.id[i] = id_[i];
        e.len = (uint8_t)idLen_;
        e.roles = role;
    }

    void endTag() {
        switch (kind_) {
            case kGroup:
                groups_++;
                record(kRoleCoordinator);
                break;
            case kMember:
                members_++;
                record(invisible_ ? kRoleBonded : kRoleVisibleMember);
                break;
            case kSatellite:
                satellites_++;
                record(kRoleBonded);
                break;
            case kGroupsClose:
                complete_ = true;
                break;
            default:
                break;
        }
        state_ = kText;
    }

    void emit(char c) {
        if (c >= 'A' && c <= 'Z') c += 32;
        switch (state_) {
            case kText:
                if (c == '<') { beginTag(); state_ = kTagName; }
                break;

            case kTagName:
                // A leading '/' is part of the name ("/zonegroups"); a later
                // one is a self-close ("<satellite/>").
                if (isSpace(c) || c == '>' || (c == '/' && nameLen_ > 0)) {
                    classifyName();
                    if (c == '>') endTag();
                    else          state_ = (kind_ == kOther) ? kSkipTag : kAttrSpace;
                } else if (nameLen_ < sizeof(name_)) {
                    name_[nameLen_++] = c;
                } else {
                    nameOverflow_ = true;
                }
                break;

            case kSkipTag:
                if (c == '>') state_ = kText;
                break;

            case kAttrSpace:
                if (c == '>') { endTag(); break; }
                if (isSpace(c) || c == '/') break;
                attrLen_ = 0;
                attrOverflow_ = false;
                attr_[attrLen_++] = c;
                state_ = kAttrName;
                break;

            case kAttrName:
                if (c == '=')        { state_ = kAttrEq; }
                else if (c == '>')   { endTag(); }
                else if (isSpace(c)) { state_ = kAttrAfterName; }
                else if (attrLen_ < sizeof(attr_)) attr_[attrLen_++] = c;
                else attrOverflow_ = true;
                break;

            case kAttrAfterName:
                if (c == '=') { state_ = kAttrEq; break; }
                if (c == '>') { endTag(); break; }
                if (isSpace(c) || c == '/') break;
                // A bare attribute with no value; this one starts the next.
                attrLen_ = 0;
                attrOverflow_ = false;
                attr_[attrLen_++] = c;
                state_ = kAttrName;
                break;

            case kAttrEq:
                if (isSpace(c)) break;
                if (c == '"' || c == '\'') {
                    quote_ = c;
                    valLen_ = 0;
                    valOverflow_ = false;
                    state_ = kAttrValue;
                } else if (c == '>') {
                    endTag();
                } else {
                    state_ = kAttrSpace;   // unquoted values never occur here
                }
                break;

            case kAttrValue:
                if (c == quote_) {
                    commitAttr();
                    state_ = kAttrSpace;
                } else if (valLen_ < sizeof(val_)) {
                    val_[valLen_++] = c;
                } else {
                    valOverflow_ = true;
                }
                break;
        }
    }

    TopologyEntry* table_;
    int  cap_;
    int  count_ = 0;
    int  groups_ = 0;
    int  members_ = 0;
    int  satellites_ = 0;
    bool complete_ = false;
    bool overflow_ = false;

    State state_ = kText;
    Kind  kind_  = kOther;

    char   ent_[8];
    size_t entLen_ = 0;

    char   name_[24];
    size_t nameLen_ = 0;
    bool   nameOverflow_ = false;

    char   attr_[16];
    size_t attrLen_ = 0;
    bool   attrOverflow_ = false;

    char   val_[kIdMax];
    size_t valLen_ = 0;
    bool   valOverflow_ = false;
    char   quote_ = '"';

    char   id_[kIdMax];
    size_t idLen_ = 0;
    bool   idOverflow_ = false;
    bool   haveId_ = false;
    bool   invisible_ = false;
};

}  // namespace sonos_topology
