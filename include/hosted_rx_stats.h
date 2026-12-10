// =============================================================================
//  hosted_rx_stats.h  —  counters from the patched esp-hosted SDIO receive path
//
//  src/esp_hosted_sdio/sdio_drv.c replaces the prebuilt one so that running
//  out of RX packet buffers drops a packet instead of asserting at
//  sdio_drv.c:928 and rebooting. A drop is silent by nature (TCP retransmits
//  it, or an RPC times out), and CONFIG_LOG_MAXIMUM_LEVEL=1 compiles
//  esp-hosted's own warnings out, so these counters are the only record that
//  it happened. main.cpp logHeapStatus() prints them.
//
//  Call from mainAppTask, never from an esp-hosted task: the pool walk takes
//  the pool's spinlock.
// =============================================================================
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Packets skipped because the pool had no buffer (the old :928 assert).
    uint32_t rx_drop_pkts;
    uint32_t rx_drop_bytes;
    // Of those, RPC (serial interface) packets: the ones TCP cannot recover.
    uint32_t rx_drop_serial;
    // Undecodable stream tails dropped whole. Upstream behaviour, unchanged;
    // counted because nothing else would show it.
    uint32_t rx_stream_errors;
    // Non-zero-copy sends (RPC requests, mostly) dropped for the same reason:
    // this pool is shared, and the TX side asserted on it too (sdio_drv.c:590).
    uint32_t tx_drop_pkts;
    // The esp-hosted packet pool. Grow-only, in internal DMA RAM: once a
    // burst has made it allocate a block, the block is never returned to the
    // heap. pool_in_use + pool_free is its permanent footprint in blocks.
    uint32_t pool_in_use;
    uint32_t pool_free;
    uint32_t pool_block_bytes;   // heap request per block
    uint8_t  pool_valid;         // 0 while the transport is down
} hosted_rx_stats_t;

void hosted_rx_stats_get(hosted_rx_stats_t *out);

#ifdef __cplusplus
}
#endif
