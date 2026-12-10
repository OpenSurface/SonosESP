# esp-hosted SDIO receive: drop instead of assert

`sdio_drv.c` here is Espressif's esp-hosted **2.12.3**
`host/drivers/transport/sdio/sdio_drv.c` with one behaviour change. It is
compiled into the app, so the linker uses it instead of `sdio_drv.c.obj` from
the prebuilt `libespressif__esp_hosted.a` in the pinned Arduino libs.

## The crash it removes

```
assert failed: sdio_push_data_to_queue sdio_drv.c:928 (pkt_rxbuff)
```

In SDIO streaming mode the P4 reads a burst from the C6 into a double buffer,
then cuts it into packets, each copied into a buffer from esp-hosted's packet
pool. The pool is grow-only and mallocs a new block from **internal DMA RAM**
whenever its free list is empty. If that malloc fails, 2.12.3 asserts and the
P4 reboots. It is a host-side abort: the C6 is fine.

Upstream fixed it in 2.12.13 by skipping that one packet and decoding the rest
of the stream. This copy does exactly that. The skipped packet is a lost frame:
TCP retransmits WiFi data, and a lost RPC fragment makes the waiting
`esp_wifi_*` call time out instead of rebooting the device.

## What changed (every hunk is marked `SonosESP:`)

- `sdio_push_data_to_queue()` (streaming): skip one packet on allocation
  failure, as upstream 2.12.13. Also frees the buffer on the "packet longer
  than the stream" error path, which leaked (also fixed upstream).
- `sdio_write_task()`: the `assert(sendbuf)` on the same pool (original line
  590) is gone, as in upstream 2.12.13. The `!sendbuf` drop right after it
  was already there. Without this, an RPC sent during the same DMA shortage
  would have moved the reboot from :928 to :590.
- Counters for `include/hosted_rx_stats.h`: packets/bytes dropped, RPC packets
  dropped, undecodable stream tails, TX drops, and the pool's size. Printed by
  `logHeapStatus()` in `main.cpp` as `[HOSTED]` whenever they move.
- `sdio_mempool_destroy()` clears the pool pointer under a lock before freeing
  it, so the stats reader cannot walk a freed pool.
- Version gates: `#error` on any esp-hosted other than 2.12.3, with a
  "delete this override" message from 2.12.13 on.
- `SONOS_HOSTED_RX_FAULT_EVERY_N` (default 0, compiled out): bench-only fault
  injection that fails every Nth RX buffer.

Deliberately NOT changed: the two double-buffer asserts
(`assert(*buf)` in `sdio_rx_get_buffer()` and `assert(rxbuff)` in
`sdio_read_task()`; upstream 2.12.13 changed both, with a retry loop in the
read task). They can fire only when a burst is larger than every burst
before it (the two stream buffers only ever grow, and are never freed while
the transport runs), so they stop allocating once the largest burst size has
been seen. No field crash has pointed at either, and the retry loop is new
control flow in the SDIO read task. The other upstream 2.12.13 changes
(pre-allocated pool, bus-fault detection, OOM log lines) are not ported
either. The pool itself is untouched: no trim, no `--wrap`.

So this is the known remaining gap: a device short of DMA RAM at the moment a
new largest burst arrives (mostly early after boot, or after a transport
restart) can still abort, now at `sdio_drv.c:1010` (`*buf`) or
`sdio_drv.c:1313` (`rxbuff`) instead of `:928`. If a tester reports either,
port upstream 2.12.13's allocate-before-free in `sdio_rx_get_buffer()` and its
drop-the-read path in `sdio_read_task()`.

## Pins

`scripts/hosted_sdio_override.py` fails the build if any of these change.

| What | SHA-256 |
|---|---|
| Registry component `espressif/esp_hosted` 2.12.3 (`component_hash` in both variants' `dependencies.lock`) | `e23eb702781c804a62909e5394da0641a2bff9adccec6673a7bff60ce8c8b756` |
| Original `host/drivers/transport/sdio/sdio_drv.c` | `2d995b6a74652b02b81a5ed612586b2e7cdda180e2afadaef3f969ffade965cb` |
| `esp32p4_es/lib/libespressif__esp_hosted.a` (v1.x/v2.x silicon) | `38f5369166cd96129449e0e764e4862adeba51eed7a641b2d4c2e751d7fa3894` |
| `esp32p4/lib/libespressif__esp_hosted.a` (rev3 silicon) | `55d60a24ec5d6557f0328997f8cb1b164bb55f0ad068a525dd87617bfb2ba8b7` |
| `sdio_drv.c.obj` in the es archive | `c1ed138cc6cf2259825ec234444dc48e3574adcb8d5a92fd6dbb30a5346d4ce8` |
| `sdio_drv.c.obj` in the rev3 archive | `27f977f873bf9a44f948964353de1819553f46447452da8ff24c26744053fc35` |

The five headers here are unmodified copies of `common/` headers from the same
2.12.3 archive (the SDK does not ship them):

| File | Original path | SHA-256 |
|---|---|---|
| `esp_hosted_log.h` | `common/log/` | `2dffd52777d5ab2fd1da4ca9013e273abfdbbee20e0fe89a1887f8f0ed02cac5` |
| `esp_hosted_transport_init.h` | `common/transport/` | `4b2386ee1c77667aba3c460ea639524ab15efd8f3555f2bb7ded8303132e106e` |
| `esp_hosted_transport.h` | `common/transport/` | `c2ab2707882e1fd01f09a365a7e5d3924701024e72dd3b5b04456af6dd111e89` |
| `esp_hosted_header.h` | `common/` | `0b1c053e0f1f1008fc94b5558fd85a2bc7c0f6b44a8eebe81a78a035f6a36cfe` |
| `esp_hosted_interface.h` | `common/` | `e310b9c7b1cda5153c1f5f89acbe238bbf8434bf94dfcdfa18aed5770f8039b9` |

(Hashes are of the LF files as published. A Windows checkout with
`core.autocrlf` shows CRLF copies that hash differently.)

## When the framework moves

- **esp-hosted >= 2.12.13**: delete this directory and
  `scripts/hosted_sdio_override.py` (and its line in `platformio.ini`).
  Upstream has the fix; the `#error` says so.
- **Any other version**: re-port the `SonosESP:` hunks onto that release's
  `sdio_drv.c` and re-pin, or delete the override.

## How the override is checked

After every link, `scripts/hosted_sdio_override.py` reads the linker map and
fails the build unless `bus_init_internal` comes from this directory's object
and no `sdio_drv.c.obj` was pulled from the archive. So a build where the
override silently stopped applying cannot go green.

Ported from the same fix in the sister project Sipquel (same board), changed to
upstream's skip-one-packet behaviour. Licence: Apache-2.0, see `LICENSE`.
