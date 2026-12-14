/**
 * The cover colour Aura builds its palette from.
 *
 * Runs on the ALBUM-ART TASK (core 0, PSRAM stack), on the decoded RGB565
 * pixels, once per cover. Pure arithmetic: no LVGL, no locks, no allocation,
 * no NVS - so it is safe on that task and costs well under a millisecond.
 *
 * Why not dominant_color: that is the average of the cover's EDGE pixels,
 * darkened to 40% for the old blurred backdrop. A sleeve with a white border
 * averages to grey and its real colour never shows. Aura wants the strongest
 * hue on the whole cover, weighted by how saturated each sample is, so a small
 * vivid shape on a pale ground still wins over the ground.
 */
#include "aura.h"

volatile uint32_t aura_cover_rgb = AURA_HEX_NEUTRAL;
uint32_t aura_art_gen = 0;

uint32_t auraCoverColour(const uint16_t* px, int size) {
    if (!px || size <= 0) return AURA_HEX_NEUTRAL;

    const int GRID = 32;          // 1024 samples, one per cell centre
    const int BUCKETS = 12;       // 30 degrees of hue each
    uint32_t w[BUCKETS] = {0}, rs[BUCKETS] = {0}, gs[BUCKETS] = {0}, bs[BUCKETS] = {0};
    uint32_t ar = 0, ag = 0, ab = 0, total_w = 0;

    for (int gy = 0; gy < GRID; gy++) {
        int y = (gy * size + size / 2) / GRID;
        for (int gx = 0; gx < GRID; gx++) {
            int x = (gx * size + size / 2) / GRID;
            uint16_t p = px[y * size + x];
            int r = ((p >> 11) & 0x1F) * 255 / 31;
            int g = ((p >> 5) & 0x3F) * 255 / 63;
            int b = (p & 0x1F) * 255 / 31;
            ar += r; ag += g; ab += b;

            int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
            int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            int chroma = mx - mn;
            // Near-grey, near-black and near-white samples carry no usable hue.
            if (chroma < 28 || mx < 40) continue;

            int hue;   // 0..359
            if (mx == r)      hue = (60 * (g - b) / chroma + 360) % 360;
            else if (mx == g) hue = 60 * (b - r) / chroma + 120;
            else              hue = 60 * (r - g) / chroma + 240;
            int k = (hue / 30) % BUCKETS;

            uint32_t wt = (uint32_t)chroma;   // vivid samples count for more
            w[k] += wt; rs[k] += r * wt; gs[k] += g * wt; bs[k] += b * wt;
            total_w += wt;
        }
    }

    const uint32_t n = GRID * GRID;
    // Too little colour anywhere: hand back the plain average, which is grey
    // enough that the palette falls back to its slate + cream.
    if (total_w < n * 10) return ((ar / n) << 16) | ((ag / n) << 8) | (ab / n);

    // The strongest bucket, merged with its two neighbours so a hue that sits on
    // a bucket edge is not split in half.
    int best = 0;
    uint32_t best_w = 0;
    for (int k = 0; k < BUCKETS; k++) {
        uint32_t s = w[k] + w[(k + 1) % BUCKETS] + w[(k + BUCKETS - 1) % BUCKETS];
        if (s > best_w) { best_w = s; best = k; }
    }
    uint32_t R = 0, G = 0, B = 0, W = 0;
    for (int d = -1; d <= 1; d++) {
        int k = (best + d + BUCKETS) % BUCKETS;
        R += rs[k]; G += gs[k]; B += bs[k]; W += w[k];
    }
    if (!W) return AURA_HEX_NEUTRAL;
    return ((R / W) << 16) | ((G / W) << 8) | (B / W);
}
