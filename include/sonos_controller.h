#ifndef SONOS_CONTROLLER_H
#define SONOS_CONTROLLER_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "config.h"   // SOAP_TIMEOUT_MS, the sendSOAP() default

#define MAX_SONOS_DEVICES 32
#define QUEUE_ITEMS_MAX 50  // Keep at 50 for stable performance

// Command queue for network task
typedef enum {
    CMD_PLAY,
    CMD_PAUSE,
    CMD_NEXT,
    CMD_PREV,
    CMD_SET_VOLUME,
    CMD_SET_MUTE,
    CMD_SET_SHUFFLE,
    CMD_SET_REPEAT,
    CMD_SEEK,
    CMD_PLAY_QUEUE_ITEM,
    CMD_SET_DEVICE_VOLUME,   // value = level, value2 = device index
    CMD_SET_ROOM_VOLUME,     // value = level, value2 = device index; that room only, even in a group
    CMD_READ_ROOM_VOLUMES,   // reads ONE room of roomVolPending, then queues itself again
    CMD_CLEAR_QUEUE,
    CMD_SET_SLEEP_TIMER      // value = seconds; 0 turns the timer off (issue #173)
} SonosCommand_e;

typedef struct {
    SonosCommand_e type;
    int32_t value;
    int32_t value2;  // Secondary value for group commands (target device index)
} CommandRequest_t;

// UI update notifications
typedef enum {
    UPDATE_TRACK_INFO,
    UPDATE_PLAYBACK_STATE,
    UPDATE_VOLUME,
    UPDATE_TRANSPORT,
    UPDATE_QUEUE,
    UPDATE_GROUPS
} UIUpdateType_e;

typedef struct {
    UIUpdateType_e type;
    char message[128];
} UIUpdate_t;

struct QueueItem {
    String title;
    String artist;
    String album;
    String duration;
    int trackNumber;
    String albumArtURL;
};

struct SonosDevice {
    IPAddress ip;
    // The other half of a stereo pair. Discovery keeps one speaker per room and
    // drops its twin; this keeps the twin's address so a portable pair's second
    // battery can still be read (issue #165). 0.0.0.0 when there is none.
    IPAddress pairIP;
    String roomName;
    String rinconID;

    // Playback state
    bool isPlaying;
    int volume;
    bool isMuted;
    bool shuffleMode;
    String repeatMode;       // "NONE", "ONE", "ALL"
    
    // Track info
    String currentTrack;
    // currentTrack as the screens show it: the same text, less a trailing
    // " - Remastered 2011" style tag while "Tidy song titles" is on
    // (include/title_tidy.h). Written together with currentTrack, under
    // deviceMutex, and empty exactly when it is. Display only: the lyrics
    // lookup, track-change detection and anything sent to the speaker keep
    // using currentTrack.
    String displayTrack;
    String currentArtist;
    String currentAlbum;
    String albumArtURL;
    String relTime;          // Current position "0:02:15"
    String trackDuration;    // Total duration "0:03:47"
    int relTimeSeconds;      // Current position in seconds
    int durationSeconds;     // Total duration in seconds
    // millis() when relTimeSeconds was last written. The UI interpolates
    // between readings to move the progress bar and cue lyrics smoothly
    // (include/position_estimate.h), and for that it has to know how old a
    // reading is and whether it is new - RelTime alone cannot say, since two
    // polls 300ms apart legitimately report the same second. Written by the
    // polling task under deviceMutex, read lock-free by the UI: a single
    // 32-bit word, like every other scalar here. 0 means never read.
    volatile uint32_t posReadMs;

    // Radio station info
    bool isRadioStation;          // True if playing radio (detected by URI pattern)
    bool isLineIn;                // True if playing from line-in (x-rincon-stream: URI)
    bool hasLineIn;               // Player HAS a physical line-in (Five/Amp/Port/Beam; not One/SL)
    bool isTvAudio;               // True if playing TV audio (x-sonos-htastream: URI)
    String currentURI;            // Track URI (needed for radio detection)
    String radioStationName;      // Station name from GetMediaInfo's CurrentURIMetaData
    String radioStationArtURL;    // Station logo URL (fallback when song has no art)
    String streamContent;         // Current song from r:streamContent (if available)

    // Queue
    int currentTrackNumber;
    int totalTracks;
    QueueItem queue[QUEUE_ITEMS_MAX];
    int queueSize;
    
    // Connection state
    bool connected;
    uint32_t errorCount;

    // Group info
    String groupCoordinatorUUID;  // RINCON ID of the group coordinator (empty if standalone)
    bool isGroupCoordinator;      // True if this device is the coordinator of its group
    int groupMemberCount;         // Number of members in this device's group (1 if standalone)
};

namespace sonos_topology { class TopologyScanner; struct Member; }   // include/sonos_topology.h

class SonosController {
private:
    // Allocated in PSRAM to preserve DMA-capable SRAM for SDIO WiFi ring buffers.
    // MAX_SONOS_DEVICES × ~3.5KB = ~112KB - too large for DMA SRAM (~160KB total free).
    SonosDevice* devices;
    int deviceCount;
    int currentDeviceIndex;
    // True while discoverDevices() rewrites devices[] (issue #165). The battery
    // poll on the polling task reads the list and has to stay out meanwhile.
    volatile bool discovering = false;

    // One bit per devices[] slot: this room was learned from the household
    // topology (refreshGroupTopology), so nobody has read its device description
    // and its hasLineIn is the safe default, not an answer. cacheSelectedDevice()
    // reads it so that default is never written to NVS as "no line-in".
    // Written under deviceMutex; cleared whole when a search rebuilds the list,
    // because a search does read every description.
    //
    // Bit 0 is also set by tryLoadCachedDevice() when the boot-time read of the
    // remembered speaker's description fails: the same state, nobody has the
    // answer. That write takes no lock - no Sonos task exists yet on that path.
    //
    // The battery poll reads it too, through isRoomUnprobed().
    uint32_t lineInUnknownMask = 0;

    // Sleep timer (issue #173). The speaker holds the countdown; these hold the
    // last reading of it. Written by the Sonos tasks, read by the UI - each a
    // single 32-bit word, so no lock: the worst a torn read can do is show a
    // minute that is corrected at the next second's refresh.
    volatile int32_t  sleepLeftAtRead = -1;   // seconds left when read; -1 unknown, 0 none
    volatile uint32_t sleepReadMs     = 0;    // millis() of that reading
    volatile uint32_t sleepForIp      = 0;    // the selected speaker it was read for
    volatile uint32_t sleepPolledMs   = 0;    // last GetRemainingSleepTimerDuration attempt
    volatile uint32_t sleepSetMs      = 0;    // last setSleepTimer() from the UI
    volatile bool     sleepPollNow    = true; // read at the next chance: boot, room change, sheet

    // millis() of the panel's last mute command: stamped by setMute() on the UI
    // thread and again by the network task around the SOAP call. The polling
    // task leaves isMuted alone for MUTE_SET_SETTLE_MS after it (updateMute()).
    // One 32-bit word, no lock, like the sleep timer fields above. 0 = never.
    volatile uint32_t muteSetMs       = 0;

    // Each room's own volume inside the selected group, for the Rooms drawer.
    // Only ever read on request (readRoomVolumes()), never by the polling task.
    // A level is kept with the address it was read from, so a search that
    // re-indexes devices[] makes it unknown rather than someone else's.
    // roomVolPending and both arrays are written under deviceMutex.
    // roomVolQueuedMs: millis() when a CMD_READ_ROOM_VOLUMES was put in the
    // command queue, 0 when none is there, so at most one is queued at a time.
    uint32_t          roomVolPending  = 0;    // device-index bits still to read
    uint32_t          roomVolBatchMs  = 0;    // when the current reads were asked for
    volatile uint32_t roomVolQueuedMs = 0;
    uint32_t          roomVolIp[MAX_SONOS_DEVICES] = {};   // 0 = not known
    uint8_t           roomVolVal[MAX_SONOS_DEVICES] = {};
    // The address whose last read got no answer (connect failed or timed out).
    // An unreachable room costs HTTPClient's 5s connect timeout with
    // network_mutex held, so only a drawer opening (forget) asks it again.
    uint32_t          roomVolFailIp[MAX_SONOS_DEVICES] = {};
    void readNextRoomVolume();       // CMD_READ_ROOM_VOLUMES: one GetVolume
    void queueRoomVolumeRead();      // put CMD_READ_ROOM_VOLUMES in the queue unless it is there

    // Settings > Appearance > "Tidy song titles". Set by the UI, read by
    // updateTrackInfo() when it writes displayTrack. One byte, no lock, like
    // the fields above. On unless the user has turned it off.
    volatile bool     tidyTitles      = true;
    WiFiUDP udp;
    Preferences prefs;

    // FreeRTOS synchronization
    SemaphoreHandle_t deviceMutex;
    QueueHandle_t commandQueue;
    QueueHandle_t uiUpdateQueue;
    TaskHandle_t  networkTaskHandle;
    TaskHandle_t  pollingTaskHandle;
    StaticTask_t  networkTaskTCB;           // TCB in internal SRAM (~88 bytes)
    StaticTask_t  pollingTaskTCB;           // TCB in internal SRAM (~88 bytes)
    StackType_t*  networkTaskStack = nullptr;  // Stack in PSRAM — allocated once in startTasks()
    StackType_t*  pollingTaskStack = nullptr;  // Stack in PSRAM — allocated once in startTasks()
    
    // Internal methods
    String sendSOAP(const char* service, const char* action, const char* args);
    // H-7: explicit-target overload — addresses a specific device without mutating the
    // shared currentDeviceIndex that the polling task reads concurrently.
    // out_code, when given, receives this call's HTTP result: the only way to tell a
    // refusal (500) from a timeout, since both return "" (issue #169).
    // timeout_ms: SOAP_TIMEOUT_MS unless the call is a single user transport
    // command - see SOAP_TRANSPORT_TIMEOUT_MS for why only those.
    String sendSOAP(SonosDevice* dev, const char* service, const char* action,
                    const char* args, int* out_code = nullptr,
                    uint32_t timeout_ms = SOAP_TIMEOUT_MS);
    // Waits for the queue to stop being empty, polling Browse Q:0 once a second
    // with the mutex released between calls. Returns the track count, or 0 if it
    // never filled. Only meaningful when the caller emptied the queue
    // immediately beforehand.
    int waitForQueueToFill(uint32_t timeout_ms);
    // The one AddURIToQueue behind enqueuePlaylist/Container/URI. `meta` is
    // DECODED DIDL. Returns one of the ENQUEUE_* codes below.
    int enqueueOne(const String& uri, const String& meta, bool as_next, const char* tag);
    // Returns false when the device description could not be fetched or parsed,
    // in which case dev->hasLineIn is a DEFAULT (false) and not a result. Callers
    // that persist the flag must check this, or one timed-out 3s fetch is cached
    // as "this speaker has no line-in" for good.
    bool getRoomName(SonosDevice* dev);
    // Streams GetZoneGroupState from `ip` into `topo`. False when the request
    // was skipped or failed; `topo` may then hold a partial read and must not
    // be trusted for hiding anything.
    bool fetchZoneTopology(IPAddress ip, sonos_topology::TopologyScanner& topo);
    // Appends one topology member to devices[] as a room, if it is one and is
    // not already there. No network. The CALLER HOLDS deviceMutex. Returns what
    // it did, as one of the TOPO_* codes in sonos_controller.cpp.
    uint8_t learnRoomFromTopology(const sonos_topology::Member& m);
    bool fetchDevicePlayingState(SonosDevice* dev);
    int timeToSeconds(const String& time);
    void notifyUI(UIUpdateType_e type);
    bool updateSleepTimer();         // GetRemainingSleepTimerDuration -> sleepLeftAtRead
    bool sleepPollDue();
    bool muteSettling();             // the panel's own mute command is still settling

    // Task functions
    static void networkTaskFunction(void* parameter);
    static void pollingTaskFunction(void* parameter);
    void processCommand(CommandRequest_t* cmd);
    
public:
    // sendSOAP() returns "" for EVERY failure, and the HTTP code is how callers
    // tell them apart. A request that never left the panel - the network mutex
    // timed out before it was built - used to leave the PREVIOUS call's code
    // standing, so enqueueShouldRetry() judged it on an unrelated number.
    // Distinct from any HTTPClient error, which are small negatives.
    static constexpr int SOAP_NOT_SENT = -50;

    SonosController();
    ~SonosController();
    
    // Initialization
    void begin();
    void startTasks();
    
    // Discovery
    int discoverDevices();
    bool tryLoadCachedDevice();        // Try to load cached device from NVS (fast boot)
    // Whether NVS holds the speaker tryLoadCachedDevice() would try (cached_ip
    // and cached_room). Read-only, on its own handle, so it works before
    // begin(); no network. setup() asks it once, to decide whether the boot
    // screen should wait for that speaker.
    static bool hasCachedDevice();
    void cacheSelectedDevice();        // Save selected device to NVS
    int getDeviceCount() { return deviceCount; }
    bool isDiscovering() const { return discovering; }
    // True while nobody has read this room's device description: it was learned
    // from the household topology (refreshGroupTopology), not found by a search
    // (or, for slot 0 only, the boot-time read of the remembered speaker failed).
    // Such a room costs no request of its own until it is selected or a search
    // is run - batteryPollStep() asks this so that learning the household does
    // not turn into a battery GET per room. Read it under deviceMutex.
    bool isRoomUnprobed(int index) const {
        return index >= 0 && index < deviceCount && index < MAX_SONOS_DEVICES &&
               (lineInUnknownMask & (1UL << index)) != 0;
    }
    SonosDevice* getDevice(int index);
    SonosDevice* getCurrentDevice();
    SemaphoreHandle_t getDeviceMutex() { return deviceMutex; }  // CR-1: let UI snapshot device fields under the lock
    void selectDevice(int index);
    
    // Playback control (non-blocking, queued)
    void play();
    void pause();
    void next();
    void previous();
    void seek(int seconds);
    void setShuffle(bool enable);
    void setRepeat(const char* mode);  // "NONE", "ONE", "ALL"
    void playQueueItem(int index);     // Play specific track from queue (1-based)
    String browseContent(const char* objectID, int startIndex = 0, int count = 100);  // Browse ContentDirectory
    bool playURI(const char* uri, const char* metadata = "");  // Play URI with optional metadata
    bool playPlaylist(const char* playlistID, const char* title = "Playlist");  // Play a Sonos playlist by ID (e.g., "SQ:25")
    bool playContainer(const char* containerURI, const char* metadata = "");  // Play a container URI with DIDL metadata

    // Play next / Add to queue, from the Library. Each takes exactly what the
    // play call above it takes, and sends ONE AddURIToQueue (up to three only
    // when the speaker refuses it outright). Unlike the play calls they do not
    // empty the queue, do not touch the transport and start nothing: whatever
    // is playing - a queue, radio, TV - keeps playing.
    //   as_next false: at the end of the queue (EnqueueAsNext 0).
    //   as_next true:  straight after the current track (EnqueueAsNext 1, at
    //                  currentTrackNumber + 1). Only meaningful while the queue
    //                  is what plays and shuffle is off; the caller checks.
    // Blocking, like the play calls: UI task only (it feeds that task's watchdog).
    // ENQUEUE_UNSURE: the speaker did not answer in time. Not repeated, because
    // AddURIToQueue is not idempotent (issue #169); it has usually landed.
    static constexpr int ENQUEUE_FAILED = 0;
    static constexpr int ENQUEUE_DONE   = 1;
    static constexpr int ENQUEUE_UNSURE = 2;
    int enqueuePlaylist(const char* playlistID, const char* title, bool as_next);
    int enqueueContainer(const char* containerURI, const char* metadata, bool as_next);
    int enqueueURI(const char* uri, const char* metadata, bool as_next);
    // Is the queue what the speaker's transport plays? One GetMediaInfo to the
    // transport target: true only when its CurrentURI is x-rincon-queue:. The
    // polled TrackURI cannot tell (a single track set on the transport looks
    // like a queue track). No answer counts as no. UI task, Play next only.
    bool isQueueTransport();
    String listMusicServices();  // List available music services

    // Helper methods (public for UI)
    String extractXML(const String& xml, const char* tag);
    String extractXMLRange(const String& xml, const char* tag, int rangeStart, int rangeEnd);
    String decodeHTML(String text);

    // Volume control (non-blocking, queued)
    void setVolume(int volume);

    // Volume for a speaker that is NOT the current one — the per-row sliders on
    // Speakers, Groups and the Rooms overlay.
    //
    // Queued like every other command, so the SOAP call happens on the Sonos
    // task and never on the LVGL thread. Group semantics match setVolume():
    // a member of a multi-speaker group is moved through its coordinator's
    // GroupRenderingControl, not its own RenderingControl.
    void setDeviceVolume(int deviceIndex, int volume);

    // Each room's own volume inside a group - the Rooms drawer's per-room
    // sliders. setDeviceVolume() above stays group-aware (Amber's Rooms row
    // relies on that); this is the other half.
    //
    // setRoomVolume(): RenderingControl::SetVolume to that room alone, even
    // when it is grouped. Queued like every command. The group's own level
    // then moves on the speaker, and the volume poll reads it as it always does.
    void setRoomVolume(int deviceIndex, int volume);
    // readRoomVolumes(): one RenderingControl::GetVolume per bit of `mask`
    // (device indexes), one room at a time on the network task, each through
    // sendSOAP() and its spacing. A new call replaces what is still waiting.
    // `forget` drops the levels already held for those rooms first, so nothing
    // older than this request is shown, and asks again a room that gave no
    // answer last time; without it, such a room is skipped (its slider stays
    // off). UI thread; takes deviceMutex briefly.
    void readRoomVolumes(uint32_t mask, bool forget);
    // That room's own level, 0-100, as last read or set; -1 when not known
    // (never read, the read failed, or the list was re-indexed since).
    // Read it under deviceMutex.
    int roomVolume(int index) const {
        if (index < 0 || index >= deviceCount || index >= MAX_SONOS_DEVICES) return -1;
        const uint32_t ip = roomVolIp[index];
        if (ip == 0 || ip != (uint32_t)devices[index].ip) return -1;
        return roomVolVal[index];
    }

    // Empties the current queue (AVTransport::RemoveAllTracksFromQueue).
    void clearQueue();

    // Sleep timer (issue #173). Queued like every command, and sent to the
    // group's coordinator, which owns the countdown. seconds <= 0 turns it off.
    void setSleepTimer(int seconds);

    // Seconds left on the selected room's timer: 0 when none is running, -1 when
    // not known yet (just booted, or the room just changed). Safe from the UI.
    int sleepTimerRemaining();

    // Ask the speaker at the next poll rather than the next scheduled one. The
    // sleep sheet calls this as it opens, so it shows what is true now.
    void refreshSleepTimer() { sleepPollNow = true; }

    void setMute(bool mute);

    // "Tidy song titles": whether displayTrack drops trailing remaster /
    // version / edition tags. No network; takes effect at the next poll.
    void setTidyTitles(bool on) { tidyTitles = on; }
    bool tidyTitlesOn() const { return tidyTitles; }
    
    // State queries (thread-safe)
    bool updateTrackInfo();
    bool updateMediaInfo();          // Get station name for radio from GetMediaInfo
    bool updatePlaybackState();
    bool updateVolume();
    // Reads mute from the speaker - or from the group, exactly as updateVolume()
    // chooses - into isMuted. False, with isMuted untouched, when the speaker
    // did not answer or the reply made no sense. Polling task only.
    bool updateMute();
    bool updateQueue(int startIndex = 0);  // startIndex: 0-based SOAP StartingIndex for windowed fetch

    // How many tracks the speaker says are in the queue, without fetching any
    // of them. Browse Q:0 with RequestedCount 0 returns TotalMatches alone, so
    // this is a small fixed-size response rather than updateQueue()'s ~20KB
    // DIDL parse. Returns -1 when the speaker did not answer.
    // Network task only - takes network_mutex via sendSOAP().
    int queueTrackCount();
    bool updateTransportSettings();
    
    // Queue access
    QueueHandle_t getUIUpdateQueue() { return uiUpdateQueue; }

    // Task handles for stack monitoring
    TaskHandle_t getNetworkTaskHandle() { return networkTaskHandle; }
    TaskHandle_t getPollingTaskHandle() { return pollingTaskHandle; }
    
    // Group management
    bool joinGroup(int deviceIndex, int coordinatorIndex);   // Join device to coordinator's group

    // Join a device to a coordinator, bringing its own group with it. Plain joinGroup()
    // repoints one speaker; if that speaker was itself coordinating others, they would be
    // left following a coordinator that has moved. Returns the number of speakers moved.
    int joinGroupCascade(int deviceIndex, int coordinatorIndex);
    bool leaveGroup(int deviceIndex);                        // Remove device from its group (make standalone)
    void updateGroupInfo();                                  // Refresh group membership info for all devices

    // Refresh group membership for EVERY device from a single GetZoneGroupState call.
    // updateGroupInfo() costs one GetMediaInfo per device (N SOAPs, 50ms apart); this
    // costs one, and is authoritative rather than inferred from transport URIs.
    // Throttled internally — call it freely. Returns true if the topology was parsed.
    //
    // The same reply names every room in the household, so a room that is not in
    // the device list yet is APPENDED to it here (never reordered, never removed):
    // getDeviceCount() can grow across this call. No extra request is made for it.
    bool refreshGroupTopology(bool force = false);

    // Compare two RINCON UUIDs. ALWAYS use this instead of ==; RINCON case is not
    // stable across the sources we read it from, and a case-sensitive compare is what
    // broke the Groups screen in v1.15.1. Allocation-free, so it is safe in render loops.
    static bool uuidEquals(const String& a, const String& b);

    // Canonical spelling of a RINCON UUID: the discovered device's own rinconID when we
    // know that speaker, else the input unchanged. Group UUIDs are stored through this so
    // the data is clean at rest; uuidEquals() is what makes reads safe regardless.
    String canonicalUuid(const String& uuid);

    // The device that owns group state for `dev` — itself when it coordinates, else the
    // coordinator it follows. Returns `dev` when the coordinator is not in our list.
    SonosDevice* groupCoordinatorFor(SonosDevice* dev);

    // Where an AVTransport command belongs. AVTransport is a coordinator-level
    // service: addressing a group MEMBER does not merely fail, SetAVTransportURI
    // makes that speaker LEAVE the group and start playing on its own. That is
    // "it removes that speaker from the sonos group and starts playing on that
    // speaker only" (issue #140).
    //
    // Reads route here too. A member reports its OWN transport state rather than
    // the group's, which is how a paused group came back showing as playing.
    //
    // Group management - joinGroup, BecomeCoordinatorOfStandaloneGroup and the
    // topology fetch - deliberately addresses one specific speaker and keeps
    // using the explicit-target sendSOAP() overload instead.
    SonosDevice* transportTarget();

    // "x-rincon-queue:<RINCON>#0" for the queue the group actually plays: the
    // transportTarget()'s, never a member's own. The clear/add SOAP calls already
    // go to the coordinator, so pointing it at a member's queue played whatever
    // stale list that member held. Empty when there is no device.
    String transportQueueURI();

    // True when dev participates in a multi-speaker group (as coordinator or member),
    // i.e. when GroupRenderingControl should be used instead of RenderingControl.
    bool isInMultiSpeakerGroup(SonosDevice* dev);

    // Task management for OTA
    void suspendTasks();  // Delete polling/network tasks for OTA (frees WiFi buffers immediately)
    void resumeTasks();   // Recreate polling/network tasks after OTA (only on failure)
};

#endif // SONOS_CONTROLLER_H