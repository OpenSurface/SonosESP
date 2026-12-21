/**
 * Sonos Device Discovery - SSDP/UPnP Implementation
 * Handles multicast/broadcast discovery and device metadata fetching
 */

#include "sonos_controller.h"
#include "sonos_topology.h"   // TopologyScanner, under host test (test/test_topology)
#include "ui_common.h"
#include <esp_task_wdt.h>
#include <esp_heap_caps.h>

// ============================================================================
// Discovery
// ============================================================================
int SonosController::discoverDevices() {
    // Set before deviceCount goes to 0, cleared on every return by the guard's
    // destructor. batteryPollStep() checks it and leaves devices[] alone while
    // this rewrites it from the UI task (issue #165).
    struct DiscoveringFlag {
        volatile bool& flag;
        explicit DiscoveringFlag(volatile bool& f) : flag(f) { flag = true; }
        ~DiscoveringFlag() { flag = false; }
    } discovering_guard(discovering);

    if (!devices) { Serial.println("[SONOS] devices array not allocated"); return 0; }
    Serial.printf("[SONOS] Starting discovery...\n");

    // Remember WHICH speaker is selected, not just its slot number.
    //
    // This function empties devices[] and refills it in SSDP-reply order, which it
    // documents further down as non-deterministic — but currentDeviceIndex was
    // never touched, and no caller re-selects afterwards (selection only happens
    // on a row tap). So if the rooms came back in a different order, index 0 was
    // still "selected" while now pointing at a different speaker: transport
    // commands, the volume slider and the sleep timer all silently moved to
    // another room, and the devices screen highlighted that room as the chosen
    // one. A reboot restored the old choice from NVS, which is what made it look
    // intermittent rather than reproducible.
    //
    // Captured by identity here and matched back after dedup below.
    String prev_rincon;
    String prev_room;
    IPAddress prev_ip;
    if (SonosDevice* cur = getCurrentDevice()) {
        prev_rincon = cur->rinconID;
        prev_room   = cur->roomName;
        prev_ip     = cur->ip;
    }
    // Under the lock: the polling task holds pointers into devices[] and reads
    // them against deviceCount. Dropping it to 0 unlocked meant getCurrentDevice()
    // could hand back a slot this function was about to overwrite.
    //
    // lineInUnknownMask goes with it: the bits are per slot, and every slot this
    // scan fills has its description read (getRoomName), which is the line-in
    // answer a room learned from the topology was missing.
    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(200))) {
        deviceCount = 0;
        lineInUnknownMask = 0;
        xSemaphoreGive(deviceMutex);
    } else {
        deviceCount = 0;   // proceed anyway; a scan the user asked for must not stall
        lineInUnknownMask = 0;
    }

    udp.stop();
    vTaskDelay(pdMS_TO_TICKS(50));

    IPAddress multicast(239, 255, 255, 250);
    // Bind a UDP socket to receive unicast SSDP responses (replies go to the sender's source port)
    if (!udp.begin(1900)) {
        Serial.printf("[SONOS] UDP begin failed on port 1900\n");
        return 0;
    }

    const char* msg =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 1\r\n"
        "ST: urn:schemas-upnp-org:device:ZonePlayer:1\r\n\r\n";

    // Send discovery to both multicast (239.255.255.250) AND broadcast (255.255.255.255)
    // This ensures discovery works even if routers don't properly handle multicast
    // Send 5 bursts with 500ms spacing for balance between coverage and speed
    IPAddress broadcast(255, 255, 255, 255);

    for (int burst = 0; burst < 5; burst++) {
        // Held only across the two sends, never across the listen window below:
        // the receive loop runs for 15s and holding the link that long would
        // starve polling and the art task into the SDIO idle/clock-gate state
        // the cooldowns exist to avoid.
        const bool locked = network_mutex &&
            xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS)) == pdTRUE;

        // Send to multicast address (standard UPnP)
        udp.beginPacket(multicast, 1900);
        udp.write((const uint8_t*)msg, strlen(msg));
        udp.endPacket();

        // Also send to broadcast address (for networks with multicast issues)
        udp.beginPacket(broadcast, 1900);
        udp.write((const uint8_t*)msg, strlen(msg));
        udp.endPacket();

        if (locked) {
            last_network_end_ms = millis();
            xSemaphoreGive(network_mutex);
        }

        Serial.printf("[SONOS] Sent discovery burst %d/5 (multicast + broadcast)\n", burst + 1);

        // Progress, for the search bar (ui_common.h): the five bursts are the
        // first 10%, the 15s listen up to 80, room names to 92, states to 100.
        uiBusyProgress((burst + 1) * 2);
        if (burst < 4) {
            vTaskDelay(pdMS_TO_TICKS(500));  // 500ms between bursts - balance between coverage and speed
            if (ui_busy_progress) { lv_tick_inc(10); lv_refr_now(NULL); }
        }
    }

    int rawDeviceCount = 0;  // Count of IPs found before dedup
    unsigned long start = millis();
    unsigned long lastUIUpdate = 0;
    while (millis() - start < 15000) {  // 15 seconds total (5 bursts * 0.5s = 2.5s send + 12.5s listen)
        int size = udp.parsePacket();
        if (size > 0) {
            char buf[1025];  // 1024 + 1 for null terminator
            int len = udp.read(buf, sizeof(buf) - 1);
            if (len > 0 && len < (int)sizeof(buf)) {  // Safety check
                buf[len] = 0;
                String resp = buf;
                resp.toLowerCase();
                if (resp.indexOf("sonos") >= 0 || resp.indexOf("zoneplayer") >= 0) {
                    IPAddress ip = udp.remoteIP();

                    bool exists = false;
                    for (int i = 0; i < deviceCount; i++) {
                        if (devices[i].ip == ip) { exists = true; break; }
                    }

                    // Initialising a slot writes several Strings (roomName,
                    // rinconID, repeatMode, groupCoordinatorUUID). A String
                    // assignment frees the previous buffer, so this has to be
                    // closed to the polling task and the UI, both of which read
                    // those fields.
                    const bool slot_locked =
                        !exists && deviceCount < MAX_SONOS_DEVICES &&
                        xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(200)) == pdTRUE;

                    if (!exists && deviceCount < MAX_SONOS_DEVICES) {
                        devices[deviceCount].ip = ip;
                        devices[deviceCount].pairIP = IPAddress();
                        devices[deviceCount].roomName = ip.toString();
                        // Identity MUST be cleared with the rest of the slot. deviceCount
                        // was reset to 0 at the top of this scan, so slot 0 is very often
                        // the fast-boot cached speaker — and getRoomName() below leaves
                        // rinconID untouched when the description fetch fails. Without this
                        // line an unidentified responder inherits the previous occupant's
                        // RINCON, two entries then claim the same id, and the Groups screen
                        // renders a phantom speaker named by its bare IP.
                        devices[deviceCount].rinconID = "";
                        devices[deviceCount].isPlaying = false;
                        devices[deviceCount].volume = 50;
                        devices[deviceCount].isMuted = false;
                        devices[deviceCount].shuffleMode = false;
                        devices[deviceCount].repeatMode = "NONE";
                        devices[deviceCount].connected = false;
                        devices[deviceCount].errorCount = 0;
                        devices[deviceCount].currentTrackNumber = 0;
                        devices[deviceCount].totalTracks = 0;
                        devices[deviceCount].queueSize = 0;
                        devices[deviceCount].groupCoordinatorUUID = "";
                        devices[deviceCount].isGroupCoordinator = true;  // Standalone by default
                        devices[deviceCount].groupMemberCount = 1;

                        Serial.printf("[SONOS] SSDP Response #%d: %s\n", deviceCount + 1, ip.toString().c_str());
                        deviceCount++;
                        rawDeviceCount++;
                        if (slot_locked) xSemaphoreGive(deviceMutex);
                    } else if (exists) {
                        Serial.printf("[SONOS] Ignoring duplicate SSDP response from: %s\n", ip.toString().c_str());
                    }

                    if (deviceCount >= MAX_SONOS_DEVICES) {
                        Serial.printf("[SONOS] Reached MAX_SONOS_DEVICES limit (%d)\n", MAX_SONOS_DEVICES);
                    }
                }
            }
        }

        // Update UI periodically to keep spinner animating
        if (millis() - lastUIUpdate > 20) {
            uiBusyProgress(10 + (int)((millis() - start) * 70UL / 15000UL));
            lv_tick_inc(20);
            lv_refr_now(NULL);  // Force display refresh
            lastUIUpdate = millis();
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }

    udp.stop();

    Serial.printf("[SONOS] Discovery window closed. Found %d raw IP(s) before deduplication.\n", rawDeviceCount);

    if (deviceCount == 0) {
        Serial.printf("[SONOS] No Sonos devices responded to discovery. Check network connectivity and ensure devices are powered on.\n");
        return 0;
    }

    if (deviceCount == 1 && rawDeviceCount == 1) {
        Serial.printf("[SONOS] Only 1 device found. If you have more speakers, try scanning again or check:\n");
        Serial.printf("[SONOS]   - All speakers are powered on and connected to WiFi\n");
        Serial.printf("[SONOS]   - ESP32 and Sonos devices are on the same network/VLAN\n");
        Serial.printf("[SONOS]   - Router allows multicast/UPnP traffic\n");
    }

    // Fetch room names for all discovered devices.
    //
    // The result is CHECKED, and a failure is retried (issue #182).
    //
    // v2.1.1 gave getRoomName() a network_mutex gate, and that gate gives up and
    // returns false when the mutex is busy — without ever sending the request.
    // The compaction below then drops any device still carrying its placeholder
    // name and no RINCON. Before v2.1.1 there was no gate, so the GET was always
    // attempted and a device was only dropped when the speaker itself failed to
    // answer. Afterwards, a speaker could be dropped merely because the radio was
    // busy at the moment we reached it — and the art task holds network_mutex for
    // the length of a cover download, so "busy" is the normal state during a scan
    // with music playing. A real speaker vanished from the list.
    //
    // A skipped probe is a local scheduling accident, not a property of the
    // speaker, so it must not be terminal. Retry each failure a couple of times
    // with a short gap; by then an art download will usually have finished.
    // Genuine failures (speaker off, wrong VLAN, no HTTP) still fall through to
    // the drop, exactly as they did before.
    Serial.printf("[SONOS] Fetching room names for %d device(s)...\n", deviceCount);
    for (int i = 0; i < deviceCount; i++) {
        Serial.printf("[SONOS] Fetching room name %d/%d from %s\n", i + 1, deviceCount, devices[i].ip.toString().c_str());
        esp_task_wdt_reset();  // Each getRoomName() takes ~1-2s; 17 devices × 2s = 34s > 30s WDT

        bool ok = getRoomName(&devices[i]);
        for (int attempt = 1; !ok && attempt <= DISCOVERY_ROOMNAME_RETRIES; attempt++) {
            Serial.printf("[SONOS]   Retry %d/%d for %s\n",
                          attempt, DISCOVERY_ROOMNAME_RETRIES, devices[i].ip.toString().c_str());
            // Let whoever holds network_mutex finish. Short enough that the worst
            // case stays inside the watchdog window, which is fed each iteration.
            vTaskDelay(pdMS_TO_TICKS(DISCOVERY_ROOMNAME_RETRY_MS));
            esp_task_wdt_reset();
            ok = getRoomName(&devices[i]);
        }
        if (!ok) {
            Serial.printf("[SONOS]   -> %s did not answer its description after %d attempts\n",
                          devices[i].ip.toString().c_str(), DISCOVERY_ROOMNAME_RETRIES + 1);
        }
        Serial.printf("[SONOS]   -> Room name: '%s'\n", devices[i].roomName.c_str());

        // Update UI while fetching room names
        uiBusyProgress(80 + (i + 1) * 12 / deviceCount);
        lv_tick_inc(10);
        lv_refr_now(NULL);
    }

    // Drop anything that answered SSDP but never resolved into a real speaker.
    //
    // udp.begin(1900) binds the SSDP multicast port, so this socket also receives
    // unsolicited NOTIFY/ssdp:alive traffic from the whole LAN, not just replies to our
    // M-SEARCH. Anything whose payload merely contains "sonos" or "zoneplayer" is accepted
    // above. A real ZonePlayer answers /xml/device_description.xml with a room name and a
    // UDN; something that answers neither is not a speaker we can drive — every group,
    // queue and favourite URI is built from the RINCON id.
    //
    // Conservative on purpose: a device is only dropped when it has NO RINCON *and*
    // getRoomName() never replaced the placeholder name (roomName is still the raw IP).
    // A speaker that names itself but loses its UDN to a transient failure is kept.
    {
        // `devices[kept] = devices[i]` copies a struct holding ten-odd Strings:
        // the destination's buffers are freed and reallocated. Compaction runs
        // while the polling task may be reading the very slots being shuffled,
        // so the whole pass is closed to it. Released BEFORE the early return
        // below - returning while holding it would strand the mutex for good.
        const bool compact_locked =
            xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(500)) == pdTRUE;
        int kept = 0;
        for (int i = 0; i < deviceCount; i++) {
            bool identified = devices[i].rinconID.length() > 0 ||
                              devices[i].roomName != devices[i].ip.toString();
            if (identified) {
                if (i != kept) devices[kept] = devices[i];
                kept++;
            } else {
                Serial.printf("[SONOS]   [DROPPED] %s answered SSDP but has no room name or "
                              "RINCON — not a controllable ZonePlayer\n",
                              devices[i].ip.toString().c_str());
            }
        }
        if (kept != deviceCount) {
            Serial.printf("[SONOS] Dropped %d unidentified responder(s)\n", deviceCount - kept);
            deviceCount = kept;
        }
        if (compact_locked) xSemaphoreGive(deviceMutex);
        if (deviceCount == 0) {
            Serial.println("[SONOS] No identifiable Sonos devices after filtering");
            return 0;
        }
    }

    // Fetch zone group topology to identify coordinator IPs for stereo pairs / bonded zones.
    // Both speakers in a stereo pair respond to SSDP with the same room name, but only the
    // coordinator IP accepts commands. SSDP response order is non-deterministic, so we must
    // explicitly identify the coordinator rather than just keeping the first-seen IP.
    //
    // The same response says which players are bonded halves rather than rooms
    // (#211): a home theatre's sub, Sub Mini and surrounds, the second speaker of
    // a stereo pair. They answer SSDP like any player, and a sub can describe
    // itself under a room name of its own, so the room-name dedup below never
    // caught it and the picker listed "Sub" next to the room it belongs to.
    //
    // The table lives in PSRAM and only for this scan. If it cannot be had, the
    // scanner records nothing and discovery behaves exactly as it did before.
    const int TOPOLOGY_TABLE_SIZE = MAX_SONOS_DEVICES * 2;
    sonos_topology::TopologyEntry* topoTable = (sonos_topology::TopologyEntry*)heap_caps_calloc(
        TOPOLOGY_TABLE_SIZE, sizeof(sonos_topology::TopologyEntry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    sonos_topology::TopologyScanner topo(topoTable, topoTable ? TOPOLOGY_TABLE_SIZE : 0);
    bool topoOk = false;
    if (deviceCount > 0) {
        esp_task_wdt_reset();  // getRoomName loop may have consumed most of the WDT window
        Serial.printf("[SONOS] Fetching zone topology from %s...\n", devices[0].ip.toString().c_str());
        topoOk = fetchZoneTopology(devices[0].ip, topo);
        if (!topoOk || topo.coordinatorCount() == 0) {
            Serial.printf("[SONOS] Topology unavailable - falling back to first-seen deduplication\n");
        }
    }

    // Hiding is all-or-nothing on a clean read: the request succeeded, the body
    // ran to </ZoneGroups>, and it named at least one group. Anything less and
    // every responder stays in the list, as it did before #211.
    const bool hideBonded = topoOk && topo.complete() && topo.coordinatorCount() > 0;
    if (topoOk && !hideBonded) {
        Serial.println("[SONOS] Topology read incomplete - bonded speakers will NOT be hidden");
    }

    // Helper: returns true if dev's RINCON ID appears in the coordinator list
    auto isCoordinator = [&](const SonosDevice& dev) -> bool {
        if (dev.rinconID.length() == 0) return false;
        return topo.isCoordinator(dev.rinconID.c_str(), dev.rinconID.length());
    };

    // A sub, surround or invisible stereo half - never a coordinator or a
    // visible member (TopologyScanner::isBonded is one-sided on purpose).
    auto isBonded = [&](const SonosDevice& dev) -> bool {
        if (!hideBonded || dev.rinconID.length() == 0) return false;
        return topo.isBonded(dev.rinconID.c_str(), dev.rinconID.length());
    };

    // Which of two entries for the same room to keep: the coordinator, else a
    // visible player, else whatever came first. The middle rung matters when a
    // stereo pair is itself grouped with another room - neither half is then the
    // group coordinator, and keeping the first-seen half could keep the invisible
    // one, which the bonded filter below would then remove, taking the room with it.
    auto keepRank = [&](const SonosDevice& dev) -> int {
        if (isCoordinator(dev)) return 2;
        return isBonded(dev) ? 0 : 1;
    };

    // Coordinator-aware deduplication by room name.
    // When two IPs share the same room name (stereo pair / bonded zone), keep the coordinator.
    Serial.printf("[SONOS] Starting coordinator-aware deduplication...\n");
    // Same reasoning as compaction above: this pass both reads every slot's
    // Strings and overwrites slots wholesale. No network or LVGL call happens
    // inside it, so holding the lock for the pass is safe - and it has no early
    // return, so there is nothing to strand.
    const bool dedup_locked = xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(500)) == pdTRUE;
    int uniqueCount = 0;
    for (int i = 0; i < deviceCount; i++) {
        String normalizedCurrent = devices[i].roomName;
        normalizedCurrent.trim();
        normalizedCurrent.toLowerCase();
        bool iIsCoord = isCoordinator(devices[i]);

        bool isDuplicate = false;
        int replaceIdx = -1;  // index in unique list to swap (if i is coordinator and j is not)
        int keptIdx = -1;     // the entry i duplicates
        bool twin = false;    // a stereo pair: same room, different speaker

        for (int j = 0; j < uniqueCount; j++) {
            String normalizedExisting = devices[j].roomName;
            normalizedExisting.trim();
            normalizedExisting.toLowerCase();

            // Same room name OR same RINCON. Name alone was not enough: an entry that
            // failed its description fetch keeps the placeholder IP as its name, so it
            // never collided with the real speaker it was duplicating.
            bool sameName = (normalizedExisting == normalizedCurrent);
            bool sameUuid = devices[i].rinconID.length() > 0 &&
                            SonosController::uuidEquals(devices[j].rinconID, devices[i].rinconID);

            if (sameName || sameUuid) {
                if (sameUuid && !sameName) {
                    Serial.printf("[SONOS]   [SAME RINCON] '%s' (%s) and '%s' (%s) share %s\n",
                        devices[i].roomName.c_str(), devices[i].ip.toString().c_str(),
                        devices[j].roomName.c_str(), devices[j].ip.toString().c_str(),
                        devices[i].rinconID.c_str());
                }
                isDuplicate = true;
                keptIdx = j;
                twin = sameName && !sameUuid;
                if (keepRank(devices[i]) > keepRank(devices[j])) {
                    // Current (i) outranks the kept entry (j): the coordinator over
                    // a slave, or a visible player over a bonded one — swap
                    replaceIdx = j;
                    Serial.printf("[SONOS]   [%s SWAP] '%s': %s → %s\n",
                        iIsCoord ? "COORD" : "VISIBLE",
                        devices[i].roomName.c_str(),
                        devices[j].ip.toString().c_str(),
                        devices[i].ip.toString().c_str());
                } else {
                    Serial.printf("[SONOS]   [DUPLICATE] '%s' (%s) filtered (keeping %s%s)\n",
                        devices[i].roomName.c_str(), devices[i].ip.toString().c_str(),
                        devices[j].ip.toString().c_str(),
                        isCoordinator(devices[j]) ? " [coord]" : "");
                }
                break;
            }
        }

        if (!isDuplicate) {
            Serial.printf("[SONOS]   [UNIQUE] '%s' (%s)%s\n",
                devices[i].roomName.c_str(), devices[i].ip.toString().c_str(),
                iIsCoord ? " [coord]" : "");
            if (i != uniqueCount) {
                devices[uniqueCount] = devices[i];
            }
            uniqueCount++;
        } else if (replaceIdx >= 0) {
            const IPAddress slaveIP = devices[replaceIdx].ip;
            devices[replaceIdx] = devices[i];  // Replace slave with coordinator
            if (twin) devices[replaceIdx].pairIP = slaveIP;
        } else if (twin && keptIdx >= 0 && devices[keptIdx].pairIP == IPAddress()) {
            // The dropped half of a stereo pair still has a battery if it is a
            // portable (issue #165). Keep its address so it can be read. First
            // twin wins: a home-theatre room drops several, none of them portable.
            devices[keptIdx].pairIP = devices[i].ip;
        }
    }

    int filteredCount = deviceCount - uniqueCount;
    if (filteredCount > 0) {
        Serial.printf("[SONOS] Filtered %d duplicate(s) from stereo pairs / bonded zones\n", filteredCount);
    } else {
        Serial.printf("[SONOS] No duplicates found - all %d devices are unique\n", uniqueCount);
    }
    deviceCount = uniqueCount;

    // Drop bonded halves the dedup did not already fold into their room (#211):
    // a sub or surround whose description carried a name of its own. Same lock
    // and same reasons as the dedup pass it continues.
    //
    // Never to an empty list. If the topology claims every responder is bonded
    // it is describing a different household from the one that answered SSDP,
    // and a picker with nothing in it is worse than one with a sub in it.
    if (hideBonded) {
        int visible = 0;
        for (int i = 0; i < deviceCount; i++) if (!isBonded(devices[i])) visible++;
        if (visible == 0) {
            Serial.println("[SONOS] Topology marks every speaker as bonded - not hiding any");
        } else if (visible < deviceCount) {
            int kept = 0;
            for (int i = 0; i < deviceCount; i++) {
                if (isBonded(devices[i])) {
                    Serial.printf("[SONOS]   [BONDED/HIDDEN] '%s' (%s) excluded by topology\n",
                        devices[i].roomName.c_str(), devices[i].ip.toString().c_str());
                    continue;
                }
                if (i != kept) devices[kept] = devices[i];
                kept++;
            }
            Serial.printf("[SONOS] Hid %d bonded speaker(s) (subs, surrounds, stereo halves)\n",
                          deviceCount - kept);
            deviceCount = kept;
        }
    }
    if (dedup_locked) xSemaphoreGive(deviceMutex);

    // Done with the topology; the lambdas above must not be called past here.
    heap_caps_free(topoTable);
    topoTable = nullptr;

    // Re-point the selection at the same speaker, wherever it landed.
    //
    // RINCON first — it is the stable identity and survives a DHCP lease change;
    // IP as a fallback for a speaker whose description fetch failed and left the
    // id empty. Only runs when something was selected before: prev_rincon and
    // prev_ip are both empty on a first scan, so a fresh boot is unaffected and
    // nothing here auto-selects anything that was not already chosen.
    //
    // -1 when the old speaker is genuinely gone is the correct answer, not a
    // regression: getCurrentDevice() returns nullptr for it and the UI already
    // handles that with the "Device Not Connected" state. Silently driving
    // whichever room happens to occupy the old slot is the worse outcome.
    if (prev_rincon.length() > 0 || (uint32_t)prev_ip != 0) {
        int restored = -1;
        for (int i = 0; i < deviceCount; i++) {
            if ((prev_rincon.length() > 0 && uuidEquals(devices[i].rinconID, prev_rincon)) ||
                devices[i].ip == prev_ip) {
                restored = i;
                break;
            }
        }
        // Last resort, the room. The dedup above now prefers the visible half of
        // a stereo pair over the invisible one, so a pair whose invisible half
        // was kept (and selected) by an older scan comes back under the other
        // half's RINCON and IP. Room names are unique after the dedup, so this
        // cannot land on a different room. A selected sub that is now hidden
        // lands on its room if it carried the room's name, and is otherwise
        // cleared like any vanished speaker.
        if (restored < 0 && prev_room.length() > 0) {
            String want = prev_room;
            want.trim();
            want.toLowerCase();
            for (int i = 0; i < deviceCount; i++) {
                String have = devices[i].roomName;
                have.trim();
                have.toLowerCase();
                if (have == want && have != devices[i].ip.toString()) {
                    restored = i;
                    break;
                }
            }
        }
        if (restored != currentDeviceIndex) {
            if (restored >= 0) {
                Serial.printf("[SONOS] Selected speaker '%s' moved to slot %d - selection followed it\n",
                              devices[restored].roomName.c_str(), restored);
            } else {
                Serial.println("[SONOS] Previously selected speaker is no longer present - selection cleared");
            }
            currentDeviceIndex = restored;
        }
    }

    // Fetch playing state for each unique zone so the devices screen shows which rooms are active
    Serial.printf("[SONOS] Fetching playing state for %d zone(s)...\n", deviceCount);
    for (int i = 0; i < deviceCount; i++) {
        // Same reason as the room-name loop above: fetchDevicePlayingState() blocks
        // for up to its 3s HTTP timeout, and MAX_SONOS_DEVICES is 32 — 11 slow zones
        // already exceeds the 30s WDT, and this runs on the WDT-subscribed mainAppTask.
        esp_task_wdt_reset();
        devices[i].isPlaying = fetchDevicePlayingState(&devices[i]);
        Serial.printf("[SONOS]   '%s' (%s): %s\n",
            devices[i].roomName.c_str(), devices[i].ip.toString().c_str(),
            devices[i].isPlaying ? "PLAYING" : "stopped");
        // Keep UI alive during the SOAP calls
        uiBusyProgress(92 + (i + 1) * 8 / deviceCount);
        lv_tick_inc(10);
        lv_refr_now(NULL);
    }

    Serial.printf("[SONOS] Discovery complete: %d visible zone(s)\n", deviceCount);
    return deviceCount;
}

// Feeds an HTTP body straight into a TopologyScanner. HTTPClient::writeToStream()
// does the reading - including chunked transfer decoding, which a raw read of
// getStreamPtr() would hand to the parser as stray "1f40\r\n" lines mid-tag - and
// we only ever see it in its own small read-sized pieces.
namespace {
class TopologySink : public Stream {
public:
    explicit TopologySink(sonos_topology::TopologyScanner& t) : t_(t) {}
    size_t write(uint8_t c) override { t_.feed((char)c); return 1; }
    size_t write(const uint8_t* buf, size_t n) override {
        t_.feed((const char*)buf, n);
        return n;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
private:
    sonos_topology::TopologyScanner& t_;
};
}  // namespace

// Fetch zone group topology via GetZoneGroupState SOAP: who coordinates each
// group, and which players are bonded halves rather than rooms (#211). See
// TopologyScanner in sonos_topology.h for the parsing.
//
// Streamed, not getString(): the body is tens of KB on a large household and
// used to be held whole in a String, then copied by four replace() passes. The
// scanner keeps a few hundred bytes of state and the caller's table (PSRAM).
//
// NOTE: /status/topology was deprecated and no longer returns coordinator info on modern
// Sonos firmware. GetZoneGroupState (ZoneGroupTopology service) is the correct API.
// The ZoneGroupState inner XML may be HTML-entity-encoded inside the SOAP response.
bool SonosController::fetchZoneTopology(IPAddress ip, sonos_topology::TopologyScanner& topo) {
    HTTPClient http;
    char url[128];
    snprintf(url, sizeof(url), "http://%s:1400/ZoneGroupTopology/Control", ip.toString().c_str());

    static const char soapBody[] =
        "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:GetZoneGroupState xmlns:u=\"urn:schemas-upnp-org:service:ZoneGroupTopology:1\">"
        "</u:GetZoneGroupState>"
        "</s:Body></s:Envelope>";

    // Serialised on network_mutex like every other network call in the firmware.
    //
    // Discovery used to be the ONE path that skipped it. Every other caller -
    // sendSOAP(), the album art download, the lyrics fetch, the clock's weather,
    // the battery probe - takes this mutex, because the C6 SDIO link asserts when
    // two TCP conversations fill pkt_rxbuff at the same time. That is the whole
    // reason the mutex exists (see the SDIO defence notes). A scan fired one of
    // these per speaker straight past all eight defence layers, while the polling
    // task was mid-SOAP and the art task could be mid-download.
    if (!network_mutex ||
        xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        Serial.println("[SONOS] Topology fetch skipped - network busy");
        return false;
    }

    http.begin(url);
    http.setTimeout(3000);
    http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
    http.addHeader("SOAPAction", "\"urn:schemas-upnp-org:service:ZoneGroupTopology:1#GetZoneGroupState\"");

    esp_task_wdt_reset();  // belt-and-suspenders: http.setTimeout(3000) bounds this call
                           // but WDT reset ensures no 30s window overrun even if timeout
                           // fires at the edge of the window (e.g. 17 × 2s = 34s loop)
    bool ok = false;
    int code = http.POST((uint8_t*)soapBody, strlen(soapBody));
    if (code == 200) {
        TopologySink sink(topo);
        int read = http.writeToStream(&sink);
        topo.finish();
        ok = read > 0;
        Serial.printf("[SONOS] Topology: %d byte(s), %d group(s), %d member(s), "
                      "%d satellite(s), %d coordinator(s)%s%s\n",
                      read, topo.groups(), topo.members(), topo.satellites(),
                      topo.coordinatorCount(),
                      topo.complete() ? "" : " - INCOMPLETE",
                      topo.overflowed() ? " - TABLE FULL" : "");
    } else {
        Serial.printf("[SONOS] GetZoneGroupState failed (HTTP %d)\n", code);
    }
    http.end();
    // Same bookkeeping sendSOAP() does, so the art and lyrics cooldowns can see
    // that the link was busy just now.
    last_network_end_ms = millis();
    xSemaphoreGive(network_mutex);
    return ok;
}

// Send a GetTransportInfo SOAP request directly to a device's IP and return true if playing.
// Used during discovery to populate isPlaying for all zones (not just the selected one).
bool SonosController::fetchDevicePlayingState(SonosDevice* dev) {
    HTTPClient http;
    char url[128];
    snprintf(url, sizeof(url), "http://%s:1400/MediaRenderer/AVTransport/Control",
             dev->ip.toString().c_str());

    static const char soapBody[] =
        "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:GetTransportInfo xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
        "<InstanceID>0</InstanceID></u:GetTransportInfo>"
        "</s:Body></s:Envelope>";

    // Serialised - see the note in fetchZoneTopology(). This one runs once
    // per discovered zone, so on a large system it was the biggest offender.
    if (!network_mutex ||
        xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        Serial.printf("[SONOS]   Playing-state fetch skipped for %s - network busy\n",
                      dev->ip.toString().c_str());
        return false;
    }

    http.begin(url);
    http.setTimeout(3000);
    http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
    http.addHeader("SOAPAction", "\"urn:schemas-upnp-org:service:AVTransport:1#GetTransportInfo\"");

    bool playing = false;
    int code = http.POST((uint8_t*)soapBody, strlen(soapBody));
    if (code == 200) {
        String resp = http.getString();
        playing = (resp.indexOf("PLAYING") >= 0);
    }
    http.end();
    last_network_end_ms = millis();
    xSemaphoreGive(network_mutex);
    return playing;
}

bool SonosController::getRoomName(SonosDevice* dev) {
    // Whether the description was actually fetched AND parsed. Returned so a
    // caller that persists hasLineIn can tell a real "no line-in" from a failed
    // request; see the cache write in tryLoadCachedDevice().
    bool parsed = false;
    HTTPClient http;
    char url[128];
    snprintf(url, sizeof(url), "http://%s:1400/xml/device_description.xml", dev->ip.toString().c_str());

    // Serialised - see the note in fetchZoneTopology(). Like the
    // playing-state probe, this runs once per responder, so a scan of a large
    // system used to put a dozen unserialised TCP conversations onto the SDIO
    // link while the polling task was using it.
    if (!network_mutex ||
        xSemaphoreTake(network_mutex, pdMS_TO_TICKS(NETWORK_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        Serial.printf("[SONOS]   Room name fetch skipped for %s - network busy\n",
                      dev->ip.toString().c_str());
        return false;
    }

    http.begin(url);
    http.setTimeout(3000);  // Increased from 2s to 3s for slower networks

    int code = http.GET();
    String xml;
    if (code == 200) xml = http.getString();  // Keep String for XML parsing (indexOf/substring)
    http.end();
    last_network_end_ms = millis();
    xSemaphoreGive(network_mutex);

    if (code != 200) {
        Serial.printf("[SONOS]   HTTP GET failed with code %d for %s (keeping IP as name)\n",
                      code, dev->ip.toString().c_str());
        if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
            dev->hasLineIn = false;   // default off: a failed fetch must not offer a dead row
            xSemaphoreGive(deviceMutex);
        }
        return false;
    }

    // Parse into locals first, then publish under deviceMutex.
    //
    // roomName and rinconID are Strings that the polling task and the UI both
    // read. Assigning a String frees the old heap buffer and allocates a new
    // one, so writing them straight into the shared slot - which is what this
    // used to do - could free a buffer another task was still reading from.
    String roomName, rincon;
    const bool hasLineIn = (xml.indexOf("AudioIn") >= 0);

    int start = xml.indexOf("<roomName>");
    int end   = xml.indexOf("</roomName>");
    if (start > 0 && end > start) {
        // Decode XML entities (&apos;) and UTF-8 smart punctuation (e.g. U+2019
        // curly apostrophe in "Raquel's Office") so they don't render as tofu in
        // the ASCII-only Montserrat label font.
        roomName = decodeHTML(xml.substring(start + 10, end));
        parsed = true;
    } else {
        Serial.printf("[SONOS]   Failed to parse room name from XML for %s\n", dev->ip.toString().c_str());
    }

    start = xml.indexOf("<UDN>uuid:");
    end   = xml.indexOf("</UDN>", start);
    if (start > 0 && end > start) {
        rincon = xml.substring(start + 10, end);
    } else {
        Serial.printf("[SONOS]   Failed to parse RINCON ID from XML for %s\n", dev->ip.toString().c_str());
    }

    if (xSemaphoreTake(deviceMutex, pdMS_TO_TICKS(100))) {
        // Line-in is not browsable content — ObjectID "AI:" returns nothing on
        // S2 — so the only way to know a player has a physical input is whether
        // it advertises the AudioIn service here. Five/Amp/Port/Beam do; One
        // and SL do not, and offering them a Line-In source would be a dead row.
        dev->hasLineIn = hasLineIn;
        if (roomName.length() > 0) dev->roomName = roomName;
        if (rincon.length()   > 0) dev->rinconID = rincon;
        xSemaphoreGive(deviceMutex);
    } else {
        Serial.printf("[SONOS]   Parsed %s but deviceMutex busy - not published\n",
                      dev->ip.toString().c_str());
        return false;
    }

    if (parsed) Serial.printf("[SONOS]   Room name fetched successfully: '%s'\n", roomName.c_str());
    Serial.printf("[SONOS]   Line-in: %s\n", hasLineIn ? "yes" : "no");
    if (rincon.length() > 0) Serial.printf("[SONOS]   RINCON ID: %s\n", rincon.c_str());
    return parsed;
}

void SonosController::cacheSelectedDevice() {
    SonosDevice* dev = getCurrentDevice();
    if (!dev) {
        Serial.println("[SONOS] Cannot cache - no device selected");
        return;
    }

    prefs.putString("cached_ip", dev->ip.toString());
    prefs.putString("cached_room", dev->roomName);
    prefs.putString("cached_rincon", dev->rinconID);
    // Line-in capability is discovered from device_description.xml and is NOT
    // re-derivable on the fast-boot path, so it has to be cached with the rest
    // or the Sources screen loses its Line-In row on every reboot.
    //
    // Unless nobody ever asked. A room learned from the household topology
    // (refreshGroupTopology) has had no description read, so its hasLineIn is a
    // default, and writing it would cache "no line-in" for a Five or an Amp for
    // good. Clear the key instead: tryLoadCachedDevice() treats a missing key as
    // unknown and resolves it once, on the next boot, from the description.
    const int cur_idx = currentDeviceIndex;
    const bool linein_unknown = cur_idx >= 0 && cur_idx < MAX_SONOS_DEVICES &&
                                (lineInUnknownMask & (1UL << cur_idx)) != 0;
    if (linein_unknown) {
        if (prefs.isKey("cached_linein")) prefs.remove("cached_linein");
        Serial.println("[SONOS] Line-in not known for this room yet - will be read on the next boot");
    } else {
        prefs.putInt("cached_linein", dev->hasLineIn ? 1 : 0);
    }

    Serial.printf("[SONOS] Cached device: %s (%s) [%s]\n",
                  dev->roomName.c_str(),
                  dev->ip.toString().c_str(),
                  dev->rinconID.c_str());
}

bool SonosController::hasCachedDevice() {
    Preferences p;
    if (!p.begin("sonos", true)) return false;   // no namespace yet: nothing was ever cached
    const bool have = p.getString("cached_ip", "").length() > 0 &&
                      p.getString("cached_room", "").length() > 0;
    p.end();
    return have;
}

bool SonosController::tryLoadCachedDevice() {
    if (!devices) { Serial.println("[SONOS] devices array not allocated"); return false; }
    String cachedIP = prefs.getString("cached_ip", "");
    String cachedRoom = prefs.getString("cached_room", "");
    String cachedRincon = prefs.getString("cached_rincon", "");

    if (cachedIP.length() == 0 || cachedRoom.length() == 0) {
        Serial.println("========================================");
        Serial.println("[SONOS] No cached device in NVS");
        Serial.println("[SONOS] Running full SSDP discovery (~15 seconds)...");
        Serial.println("========================================");
        return false;
    }

    Serial.printf("[SONOS] Found cached device: %s (%s)\n", cachedRoom.c_str(), cachedIP.c_str());

    // Parse IP address
    IPAddress ip;
    if (!ip.fromString(cachedIP)) {
        Serial.printf("[SONOS] Invalid cached IP: %s - will run discovery\n", cachedIP.c_str());
        return false;
    }

    // Quick HTTP check to verify device is reachable (with short timeout)
    HTTPClient http;
    char url[128];
    snprintf(url, sizeof(url), "http://%s:1400/xml/device_description.xml", cachedIP.c_str());

    http.begin(url);
    http.setTimeout(5000);  // 5s timeout - speaker may take a few seconds to respond after WiFi join

    Serial.printf("[SONOS] Verifying cached device is reachable at %s...\n", cachedIP.c_str());
    int code = http.GET();
    http.end();

    if (code != 200) {
        Serial.println("========================================");
        Serial.printf("[SONOS] Cached device '%s' unreachable (HTTP %d)\n", cachedRoom.c_str(), code);
        Serial.println("[SONOS] Running full SSDP discovery (~15 seconds)...");
        Serial.println("========================================");
        return false;
    }

    // Device is reachable - add it to the device list.
    // decodeHTML the cached name so legacy NVS values written before the discovery-side
    // decode (with raw U+2019 / &apos; etc.) render cleanly on first boot after upgrade.
    deviceCount = 1;
    devices[0].ip = ip;
    devices[0].roomName = decodeHTML(cachedRoom);
    devices[0].rinconID = cachedRincon;
    devices[0].isPlaying = false;
    devices[0].volume = 50;
    devices[0].isMuted = false;
    devices[0].shuffleMode = false;
    devices[0].repeatMode = "NONE";
    devices[0].connected = false;
    devices[0].errorCount = 0;
    devices[0].currentTrackNumber = 0;
    devices[0].totalTracks = 0;
    devices[0].queueSize = 0;
    devices[0].groupCoordinatorUUID = "";
    devices[0].isGroupCoordinator = true;
    devices[0].groupMemberCount = 1;
    devices[0].pairIP = IPAddress();

    // -1 = cached by a build that did not store this yet. Resolve it once from
    // the device description (the device was just confirmed reachable above), and
    // cacheSelectedDevice() will persist it from then on.
    int cachedLineIn = prefs.getInt("cached_linein", -1);
    if (cachedLineIn < 0) {
        Serial.println("[SONOS]   Line-in unknown in cache - resolving once");
        // Persist ONLY on a successful fetch. getRoomName() defaults the flag to
        // false and only raises it on HTTP 200, so writing unconditionally would
        // cache one timed-out request as "no line-in" permanently — and the
        // sentinel below means it would never be retried. Leaving the key unset
        // costs one GET on the next boot instead.
        if (getRoomName(&devices[0])) {
            prefs.putInt("cached_linein", devices[0].hasLineIn ? 1 : 0);
        } else {
            // Not writing the key here is only half of it: the caller goes
            // straight on to selectDevice(0), and cacheSelectedDevice() would
            // write hasLineIn - false, from the failed fetch - as the answer.
            // Mark slot 0 unknown so it leaves the key unset instead, and the
            // next boot really does retry. No lock: no Sonos task exists yet
            // (this runs before startTasks(), on setup() or the deferred task).
            lineInUnknownMask |= 1UL;
            Serial.println("[SONOS]   Line-in fetch failed - not caching, will retry");
        }
    } else {
        devices[0].hasLineIn = (cachedLineIn == 1);
    }

    Serial.println("========================================");
    Serial.println("[SONOS] ✓ FAST BOOT: Device loaded from NVS cache");
    Serial.printf("[SONOS]   Speaker: %s\n", cachedRoom.c_str());
    Serial.printf("[SONOS]   IP: %s\n", cachedIP.c_str());
    Serial.printf("[SONOS]   RINCON: %s\n", cachedRincon.c_str());
    Serial.printf("[SONOS]   Line-in: %s\n", devices[0].hasLineIn ? "yes" : "no");
    Serial.println("[SONOS]   Boot time saved: ~13 seconds");
    Serial.println("[SONOS]   To scan for other devices: Settings → Speakers → Scan");
    Serial.println("========================================");

    return true;
}
