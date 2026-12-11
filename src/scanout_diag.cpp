#include "scanout_diag.h"
#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_image_format.h>
#include "ui_common.h"       // ota_in_progress
#include "sonos_scanout.h"   // also what links lib/sonos_scanout in (lib_ldf_mode = deep)

// Microseconds as "16.7" ms, without dragging float formatting in.
static void printMs(uint32_t us) {
    Serial.printf("%u.%u ms", (unsigned)(us / 1000), (unsigned)((us % 1000) / 100));
}

static void printStats(const sonos_scanout_stats_t& s) {
    Serial.printf("[SCANOUT] frames=%u underruns=%u worst gap: ", (unsigned)s.dma_frames,
                  (unsigned)s.underruns);
    printMs(s.window_max_gap_us);
    Serial.print(" since last read, ");
    printMs(s.max_frame_gap_us);
    Serial.println(" since boot");
}

void scanoutLogBoot(void) {
    sonos_scanout_stats_t s;
    sonos_scanout_get_stats(&s, false);
    // The two flags the bench checks first. 0 is not a failure - the driver
    // fell back to the stock interrupt flags or allocation caps and the panel
    // runs exactly as it did before this library - but it does mean flash
    // writes can still blank it.
    Serial.printf("[SCANOUT] cache_safe_irqs=%d control_internal=%d%s\n",
                  s.cache_safe_irqs ? 1 : 0, s.control_internal ? 1 : 0,
                  s.cache_safe_irqs ? "" : " (stock fallback: flash writes may still flash blue)");
}

void scanoutCheck(void) {
    static uint32_t last_underruns = 0;
    sonos_scanout_stats_t s;
    sonos_scanout_get_stats(&s, false);
    DMA_LOG("[SCANOUT] frames=%u underruns=%u max_gap=%uus\n", (unsigned)s.dma_frames,
            (unsigned)s.underruns, (unsigned)s.max_frame_gap_us);
    // An underrun is a visibly blue frame, so it is worth a line even with
    // telemetry off. Called once a minute at most, and silent otherwise.
    if (s.underruns != last_underruns) {
        Serial.printf("[SCANOUT] %u new underrun(s), %u since boot - worst frame gap ",
                      (unsigned)(s.underruns - last_underruns), (unsigned)s.underruns);
        printMs(s.max_frame_gap_us);
        Serial.println(" since boot");
        last_underruns = s.underruns;
    }
}

// Bench test for the NVS half of the blue-flash problem. Writes a 512-byte
// blob 64 times into a scratch namespace and removes it again. Every pass
// changes the bytes, so NVS cannot skip the write as unchanged; ~17 entries a
// write against 126 per 4KB page means a page fills every ~7 writes, so the
// burst forces several page erases (tens of ms each, longer than a frame),
// which is what blanks a stock panel. Runs on mainAppTask, the internal-stack
// task NVS writes require. The UI freezes for the second or two it takes; the
// panel keeps scanning out the last frame, which is the thing being watched.
static void nvsBurst(void) {
    const size_t kLen = 512;
    const int kWrites = 64;
    uint8_t* buf = (uint8_t*)heap_caps_malloc(kLen, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) {
        Serial.println("[SCANOUT] nvs: no memory for the test buffer");
        return;
    }
    Preferences p;
    if (!p.begin("scanout_t", false)) {
        Serial.println("[SCANOUT] nvs: cannot open the scratch namespace");
        heap_caps_free(buf);
        return;
    }
    sonos_scanout_stats_t before;
    sonos_scanout_get_stats(&before, true);   // start a fresh gap window
    const uint32_t t0 = millis();
    int done = 0;
    for (int i = 0; i < kWrites; i++) {
        memset(buf, (uint8_t)(i + 1), kLen);
        if (p.putBytes("burst", buf, kLen) != kLen) break;   // NVS full: stop, nothing to undo
        done++;
        esp_task_wdt_reset();
    }
    p.clear();
    p.end();
    heap_caps_free(buf);

    sonos_scanout_stats_t after;
    sonos_scanout_get_stats(&after, true);
    Serial.printf("[SCANOUT] nvs: %d/%d writes in %lu ms, %u underrun(s) during the burst, worst frame gap ",
                  done, kWrites, (unsigned long)(millis() - t0),
                  (unsigned)(after.underruns - before.underruns));
    printMs(after.window_max_gap_us);
    Serial.println();
}

// Bench test for the OTA half (SIPQUEL_PORT_PLAN.md section 4, step 5.3).
// Arduino Update erases the target in 64 KB blocks, and a block erase holds
// the cache off for far longer than a 4 KB NVS page erase: this is the case in
// which Sipquel still saw blue with 0 underruns logged, and it decides whether
// a 4 KB OTA writer is needed. Running it on its own separates "the erases
// blank the panel" from anything else a full OTA does (network, TLS, writes).
//
// Erases the last kBlocks x 64 KB of the INACTIVE OTA slot, one block per call
// so each erase is a single long cache-off window. That slot can be the
// rollback image, so the blocks must lie past the end of any valid image in
// it; the command refuses otherwise. Erasing beyond image_len does not touch
// the bytes the bootloader hashes. Refuses during an OTA, which writes there.
static void eraseBurst(void) {
    const uint32_t kBlock = 64 * 1024;
    const int kBlocks = 4;
    if (ota_in_progress) {
        Serial.println("[SCANOUT] erase: an OTA is in progress, not touching its partition");
        return;
    }
    const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
    if (!part) {
        Serial.println("[SCANOUT] erase: no inactive OTA partition");
        return;
    }
    const uint32_t span = kBlock * kBlocks;
    if (part->size < span || (part->size % kBlock) != 0) {
        Serial.println("[SCANOUT] erase: inactive OTA partition too small or not 64 KB aligned");
        return;
    }
    const uint32_t first = part->size - span;   // offset within the partition

    esp_partition_pos_t pos = { .offset = part->address, .size = part->size };
    esp_image_metadata_t meta = {};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) == ESP_OK) {
        if (meta.image_len > first) {
            Serial.printf("[SCANOUT] erase: the image in %s ends at %u KB, past the %u KB it would erase from; refusing\n",
                          part->label, (unsigned)(meta.image_len / 1024), (unsigned)(first / 1024));
            return;
        }
        Serial.printf("[SCANOUT] erase: %s holds a valid %u KB image, erasing after it\n",
                      part->label, (unsigned)(meta.image_len / 1024));
    } else {
        Serial.printf("[SCANOUT] erase: %s holds no valid image\n", part->label);
    }
    esp_task_wdt_reset();   // the verify above hashes the whole image

    sonos_scanout_stats_t before;
    sonos_scanout_get_stats(&before, true);   // start a fresh gap window
    const uint32_t t0 = millis();
    uint32_t slowest = 0;
    int done = 0;
    for (int i = 0; i < kBlocks; i++) {
        const uint32_t tb = millis();
        if (esp_partition_erase_range(part, first + (uint32_t)i * kBlock, kBlock) != ESP_OK) break;
        const uint32_t took = millis() - tb;
        if (took > slowest) slowest = took;
        done++;
        esp_task_wdt_reset();
    }

    sonos_scanout_stats_t after;
    sonos_scanout_get_stats(&after, true);
    Serial.printf("[SCANOUT] erase: %d/%d x 64 KB blocks in %lu ms (slowest %lu ms), %u underrun(s), worst frame gap ",
                  done, kBlocks, (unsigned long)(millis() - t0), (unsigned long)slowest,
                  (unsigned)(after.underruns - before.underruns));
    printMs(after.window_max_gap_us);
    Serial.println();
}

bool scanoutSerialCommand(const char* cmd) {
    if (strncmp(cmd, "scanout", 7) != 0 || (cmd[7] != '\0' && cmd[7] != ' ')) return false;
    const char* arg = cmd + 7;
    while (*arg == ' ') arg++;

    if (*arg == '\0') {
        sonos_scanout_stats_t s;
        sonos_scanout_get_stats(&s, true);
        scanoutLogBoot();
        printStats(s);
    } else if (strcmp(arg, "nvs") == 0) {
        nvsBurst();
    } else if (strcmp(arg, "erase") == 0) {
        eraseBurst();
    } else {
        Serial.println("[SCANOUT] scanout | scanout nvs | scanout erase");
    }
    return true;
}
