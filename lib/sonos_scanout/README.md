# sonos_scanout - cache-safe MIPI-DSI scan-out

Ported from **Sipquel**'s `lib/sipquel_scanout` (same GUITION ESP32-P4
hardware, same pinned SDK). The idea, the choice of the two files and the
linking trick are Sipquel's; the differences below are SonosESP's.

## What it fixes

Both panels are driven by a DPI frame buffer in PSRAM. A DW-GDMA channel copies
one frame to the DSI bridge, and its "transfer done" interrupt restarts it for
the next frame (`mipi_dsi_dma_trans_done_cb`). The shipped Arduino libraries
allocate that interrupt, and the bridge's, WITHOUT `ESP_INTR_FLAG_IRAM`. ESP-IDF
masks every such interrupt while flash is written or erased. If the write takes
longer than a frame (16.7 ms; a 4 KB NVS page erase or OTA's erases do), the
DMA is not restarted, the bridge FIFO underruns and the panel shows blue until
the write finishes.

The `ota-flicker-verdict` memory note blamed the cache being off and the DMA
reading bad data. The Sipquel port research says the masked restart interrupt
is the mechanism instead. That the DMA keeps reading PSRAM while the cache is
suspended is supported by Sipquel's clean counters, not found in the TRM; the
bench run is what settles it for this firmware.

This library compiles the SDK's own two drivers with the cache-safe branches
ESP-IDF already has (`LCD_DSI_ISR_CACHE_SAFE`, `DW_GDMA_ISR_IRAM_SAFE`,
`DW_GDMA_OBJ_DRAM_SAFE`), which the prebuilt libraries were built without:
handlers and their callees in IRAM, the objects they touch in internal RAM,
and both interrupts allocated with `ESP_INTR_FLAG_IRAM`.

Expected: no blue on NVS/settings saves. Not proven: OTA. Sipquel logged blue
during Arduino `Update` 64 KB erases with 0 underruns, and also switched to a
4 KB OTA writer, which is deliberately NOT ported here. The bench decides.

## How it replaces the SDK drivers

`platformio.ini` has `lib_archive = false` (and `library.json` says so for this
library too), so these objects go to the linker as plain `.o` files. They
define every global symbol of the SDK's `libesp_lcd.a(esp_lcd_panel_dpi.c.obj)`
and `libesp_hw_support.a(dw_gdma.c.obj)` (checked with `nm`), so the linker
never needs those archive members and never pulls them. If a future SDK adds a
symbol only the archive defines, the member is pulled and the link fails with
duplicate definitions - loudly, not silently.

The library is linked because `src/scanout_diag.cpp` includes `sonos_scanout.h`
(`lib_ldf_mode = deep`). The panel drivers in `lib/st7701_lcd` and
`lib/jd9165_lcd` call `esp_lcd_new_panel_dpi()` as before and get this one.

## Files

| File | Origin |
|---|---|
| `src/esp_lcd_panel_dpi.c` | ESP-IDF 5.5.4 `components/esp_lcd/dsi/`, modified |
| `src/dw_gdma.c` | ESP-IDF 5.5.4 `components/esp_hw_support/dma/`, modified |
| `src/mipi_dsi_priv.h`, `src/esp_async_fbcpy.h` | ESP-IDF 5.5.4, unmodified (private headers the SDK does not ship) |
| `src/scanout_config.h`, `src/scanout_priv.h`, `src/sonos_scanout.h` | new |
| `LICENSE` | ESP-IDF's Apache-2.0, unmodified |

`upstream.json` has the URL and SHA-256 of each original. Every local change in
the two `.c` files is marked `sonos_scanout:`.

## Local changes to upstream

1. `scanout_config.h` turns on the three cache-safe Kconfig branches for these
   two files only. It `#error`s on any IDF other than 5.5.4, without
   `LCD_DSI_OBJ_FORCE_INTERNAL` / `LCD_DSI_ISR_HANDLER_IN_IRAM`, or with flash
   auto-suspend (which upstream forbids with this option).
2. `IRAM_ATTR` on the two DPI handlers, the DW-GDMA ISR and the four DW-GDMA
   functions the frame-done callback calls. The SDK places them in IRAM with
   linker fragments that match its archives only.
3. Those four functions return their error codes without logging: the
   `ESP_RETURN_ON_FALSE(_ISR)` logs read a format string and TAG from flash.
4. **The bridge ISR no longer logs an underrun; it counts it.** Upstream calls
   `ESP_DRAM_LOGE(TAG, ...)` with `TAG` = the flash literal `"lcd.dsi"`.
   Harmless while the interrupt is masked during flash writes; a read of flash
   with the cache off once it is not. **Sipquel's copy still has this bug.**
   `dw_gdma.c`'s TAG is also moved to DRAM, as Sipquel did.
5. **Fail safe instead of abort.** Upstream, with these options, fails panel
   creation if the IRAM interrupt cannot be allocated or a callback/context is
   not IRAM-safe, and both panel drivers wrap creation in `ESP_ERROR_CHECK`, so
   that would be an `abort()` at boot on 10K devices with only the 60 s OTA
   rollback as a net. Here:
   - each interrupt is allocated with `ESP_INTR_FLAG_IRAM` first and, if that
     fails, again with the stock flags;
   - DW-GDMA objects come from internal RAM and fall back to the stock caps;
   - the IRAM flag is only asked for when everything the ISR dereferences is
     actually in internal RAM (checked with `esp_ptr_internal` on the real
     pointers, including the DPI panel's link lists, which the DW-GDMA driver
     cannot see on its own - `sonos_scanout_dw_allow_iram_isr`);
   - `esp_lcd_dpi_panel_register_event_callbacks` refuses a non-IRAM callback
     (or a context outside internal RAM) only when the interrupt that would
     call it really was allocated cache-safe: `on_refresh_done` - the bridge
     VSYNC interrupt on rev3, the DW-GDMA one on es; `on_color_trans_done` -
     the SDK's DMA2D interrupt, cache-safe only with
     `CONFIG_DMA2D_ISR_IRAM_SAFE`, which neither SDK sets. After a fallback it
     accepts what the stock driver accepts. SonosESP registers none today.
   The worst case is the stock behaviour, reported as `cache_safe_irqs=0`.
6. Counters, in DRAM, updated with lock-free atomics from the ISRs and read in
   task context (`sonos_scanout_get_stats`): DMA frames, max frame gap since
   boot and since the last read, bridge underruns, and the two placement flags.
   No logging, locking or allocation per frame.
7. `-DSONOS_SCANOUT_CACHE_SAFE=0` builds the same files on the stock branches
   (a bisect switch; counters still work).

Not taken from Sipquel: the frame-receipt protocol and atomic `cur_fb_index`
(they serve Sipquel's own presentation code), the 4 KB OTA writer, mbedTLS in
PSRAM and the `--wrap=mempool_free` trim.

## Both chip variants

`board = esp32-p4` builds against `esp32p4_es`, `esp32-p4_r3` against
`esp32p4`. The sources are unchanged in every `#if`: the HAL headers pick the
register layouts (`HAL_CONFIG(CHIP_SUPPORT_MIN_REV) >= 300`). The one
behavioural difference in this path: on rev3 the bridge has a VSYNC interrupt,
and `on_refresh_done` is delivered from the bridge ISR instead of the DMA one.
SonosESP registers no panel callbacks, so on both variants the DMA ISR restarts
frames and the bridge ISR only counts underruns. The rev3 path is compiled and
gate-checked in CI but has not run on rev3 hardware.

## Verification

- `tools/check_isr_placement.py` disassembles the linked ELF and fails if
  anything reachable from the three ISR entry points is in flash or PSRAM, or
  references a flash/PSRAM address. It runs after the build in `build.yml`
  (every matrix env) and, for all four envs, in `nightly-release.yml` and
  `auto-release.yml`, before anything is uploaded. (`deploy-pages.yml` builds
  nothing: it serves the release's binaries, which passed it there.)
  Before dispatching a nightly from a branch whose workflows predate that,
  run it by hand on all four ELFs.
- Boot log: `[SCANOUT] cache_safe_irqs=1 control_internal=1`.
- In a dev build (`pio run -e esp32_4inch_dev` or `esp32_7inch_dev`, see
  `src/dev/README.md`; the firmware people install has no serial commands):
  serial `scanout` prints the counters; `scanout nvs` runs an NVS write burst
  and reports underruns and the worst frame gap during it; `scanout erase`
  erases 4 x 64 KB blocks at the end of the inactive OTA slot (refusing if a
  valid image there reaches that far, or during an OTA) and reports the same,
  plus the slowest block. That is the case Sipquel saw blue with 0 underruns;
  run it before a full OTA so an OTA failure has one cause left, not two.

## Updating ESP-IDF

`scanout_config.h` stops the build. Re-copy the two `.c` files from the new
tag, re-apply the marked changes, update `upstream.json`, confirm with `nm`
that the global symbol sets still match the SDK archive members, and run the
gate.
