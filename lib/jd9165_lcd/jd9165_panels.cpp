#include "sdkconfig.h"
#include "jd9165_panels.h"

/*
 * Old_Panel init sequence, verbatim from GUITION's own demo package
 * (JC1060P470C_I_W_Y.zip -> 1-Demo/Demo_Arduino/JC1060P470C_I_W_Y_Old_Panel).
 * The New_Panel sequence is the driver's built-in default table in
 * esp_lcd_jd9165.c, also verbatim from GUITION, so it is referenced as NULL.
 */
static const jd9165_lcd_init_cmd_t jd9165_init_old[] = {
//  {cmd, { data }, data_size, delay_ms}
    //{0x11, (uint8_t []){0x00}, 1, 120},
    //{0x29, (uint8_t []){0x00}, 1, 20},
    
    {0x30, (uint8_t[]){0x00}, 1, 0},
    {0xF7, (uint8_t[]){0x49,0x61,0x02,0x00}, 4, 0},
    {0x30, (uint8_t[]){0x01}, 1, 0},
    {0x04, (uint8_t[]){0x0C}, 1, 0},
    {0x05, (uint8_t[]){0x00}, 1, 0},
    {0x06, (uint8_t[]){0x00}, 1, 0},
    {0x0B, (uint8_t[]){0x11}, 1, 0},
    {0x17, (uint8_t[]){0x00}, 1, 0},
    {0x20, (uint8_t[]){0x04}, 1, 0},
    {0x1F, (uint8_t[]){0x05}, 1, 0},
    {0x23, (uint8_t[]){0x00}, 1, 0},
    {0x25, (uint8_t[]){0x19}, 1, 0},
    {0x28, (uint8_t[]){0x18}, 1, 0},
    {0x29, (uint8_t[]){0x04}, 1, 0},
    {0x2A, (uint8_t[]){0x01}, 1, 0},
    {0x2B, (uint8_t[]){0x04}, 1, 0},
    {0x2C, (uint8_t[]){0x01}, 1, 0},
    {0x30, (uint8_t[]){0x02}, 1, 0},
    {0x01, (uint8_t[]){0x22}, 1, 0},
    {0x03, (uint8_t[]){0x12}, 1, 0},
    {0x04, (uint8_t[]){0x00}, 1, 0},
    {0x05, (uint8_t[]){0x64}, 1, 0},
    {0x0A, (uint8_t[]){0x08}, 1, 0},
    {0x0B, (uint8_t[]){0x0A,0x1A,0x0B,0x0D,0x0D,0x11,0x10,0x06,0x08,0x1F,0x1D}, 11, 0},
    {0x0C, (uint8_t[]){0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D}, 11, 0},
    {0x0D, (uint8_t[]){0x16,0x1B,0x0B,0x0D,0x0D,0x11,0x10,0x07,0x09,0x1E,0x1C}, 11, 0},
    {0x0E, (uint8_t[]){0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D}, 11, 0},
    {0x0F, (uint8_t[]){0x16,0x1B,0x0D,0x0B,0x0D,0x11,0x10,0x1C,0x1E,0x09,0x07}, 11, 0},
    {0x10, (uint8_t[]){0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D}, 11, 0},
    {0x11, (uint8_t[]){0x0A,0x1A,0x0D,0x0B,0x0D,0x11,0x10,0x1D,0x1F,0x08,0x06}, 11, 0},
    {0x12, (uint8_t[]){0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D,0x0D}, 11, 0},
    {0x14, (uint8_t[]){0x00,0x00,0x11,0x11}, 4, 0},
    {0x18, (uint8_t[]){0x99}, 1, 0},
    {0x30, (uint8_t[]){0x06}, 1, 0},
    {0x12, (uint8_t[]){0x36,0x2C,0x2E,0x3C,0x38,0x35,0x35,0x32,0x2E,0x1D,0x2B,0x21,0x16,0x29}, 14, 0},
    {0x13, (uint8_t[]){0x36,0x2C,0x2E,0x3C,0x38,0x35,0x35,0x32,0x2E,0x1D,0x2B,0x21,0x16,0x29}, 14, 0},
    
    // {0x30, (uint8_t[]){0x08}, 1, 0},
    // {0x05, (uint8_t[]){0x01}, 1, 0},
    // {0x0C, (uint8_t[]){0x1A}, 1, 0},
    // {0x0D, (uint8_t[]){0x0E}, 1, 0},

    // {0x30, (uint8_t[]){0x07}, 1, 0},
    // {0x01, (uint8_t[]){0x04}, 1, 0},

    {0x30, (uint8_t[]){0x0A}, 1, 0},
    {0x02, (uint8_t[]){0x4F}, 1, 0},
    {0x0B, (uint8_t[]){0x40}, 1, 0},
    {0x12, (uint8_t[]){0x3E}, 1, 0},
    {0x13, (uint8_t[]){0x78}, 1, 0},
    {0x30, (uint8_t[]){0x0D}, 1, 0},
    {0x0D, (uint8_t[]){0x04}, 1, 0},
    {0x10, (uint8_t[]){0x0C}, 1, 0},
    {0x11, (uint8_t[]){0x0C}, 1, 0},
    {0x12, (uint8_t[]){0x0C}, 1, 0},
    {0x13, (uint8_t[]){0x0C}, 1, 0},
    {0x30, (uint8_t[]){0x00}, 1, 0},

        {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x11, (uint8_t[]){0x00}, 1, 120},
    {0x29, (uint8_t[]){0x00}, 1, 50},
};

// ---------------------------------------------------------------------------
// The registry. Adding a panel revision is ONE row.
// Timings are GUITION's, per variant.
// ---------------------------------------------------------------------------
const JD9165PanelDef JD9165_PANELS[] = {
#if !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
    // ESP32-P4 rev 3.x (esp32_7inch_r3): GUITION's P4V3X boards carry the same
    // New_Panel glass and init table, but a v3 chip cannot make 52 MHz from its
    // DPI clock source and lands on 48 MHz, which gave stripes and flicker. So
    // ask for 48 MHz and shorten the horizontal front porch 160 -> 96 to keep
    // ~59 Hz: (1024+24+136+96) x (600+2+21+12) = 1280 x 635, 48e6 / 812800 =
    // 59.06 Hz. Tessera JC1060P470C issue #21 (a v3.2 board, stable like this),
    // as adopted by the sister project Sipquel. Not yet run on a rev3 7" here.
    {   "Newer screen",
        "Screens bought recently. Try this first.",
        nullptr, 0,                       // driver's built-in New_Panel table
        48,  24, 136,  96,  2, 21, 12 },
#else
    {   "Newer screen",
        "Screens bought recently. Try this first.",
        nullptr, 0,                       // driver's built-in New_Panel table
        52,  24, 136, 160,  2, 21, 12 },
#endif

    {   "Older screen",
        "Earlier batch, before the panel was changed.",
        jd9165_init_old,
        (uint16_t)(sizeof(jd9165_init_old) / sizeof(jd9165_init_old[0])),
        52,  20, 160, 160, 10, 23, 12 },
};

const uint8_t JD9165_PANEL_COUNT =
    (uint8_t)(sizeof(JD9165_PANELS) / sizeof(JD9165_PANELS[0]));

uint8_t jd9165PanelClamp(int idx) {
    if (idx < 0 || idx >= (int)JD9165_PANEL_COUNT) return 0;
    return (uint8_t)idx;
}
