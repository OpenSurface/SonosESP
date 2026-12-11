#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "Arduino.h"

#include "esp_lcd_st7701.h"
#include "st7701_lcd.h"

#define LCD_H_RES 480
#define LCD_V_RES 800

#define MIPI_DPI_PX_FORMAT (LCD_COLOR_PIXEL_FORMAT_RGB565)
#define LCD_BIT_PER_PIXEL (16)

// “VDD_MIPI_DPHY”应供电 2.5V，可从内部 LDO 稳压器或外部 LDO 芯片获取电源
#define EXAMPLE_MIPI_DSI_PHY_PWR_LDO_CHAN 3 // LDO_VO3 连接至 VDD_MIPI_DPHY
#define EXAMPLE_MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV 2500
#define EXAMPLE_LCD_BK_LIGHT_ON_LEVEL 1
#define EXAMPLE_LCD_BK_LIGHT_OFF_LEVEL          (0)
#define EXAMPLE_PIN_NUM_BK_LIGHT GPIO_NUM_23

#define BSP_LCD_BACKLIGHT   GPIO_NUM_23
#define LCD_LEDC_CH         LEDC_CHANNEL_0

static const char *TAG = "example";
esp_lcd_panel_handle_t panel_handle = NULL;
esp_lcd_panel_io_handle_t io_handle = NULL;

st7701_lcd::st7701_lcd(int8_t lcd_rst)
{
    _lcd_rst = lcd_rst;
}

void st7701_lcd::example_bsp_enable_dsi_phy_power()
{
    // 打开 MIPI DSI PHY 的电源，使其从“无电”状态进入“关机”状态
    esp_ldo_channel_handle_t ldo_mipi_phy = NULL;
#ifdef EXAMPLE_MIPI_DSI_PHY_PWR_LDO_CHAN
    esp_ldo_channel_config_t ldo_mipi_phy_config = {
        .chan_id = EXAMPLE_MIPI_DSI_PHY_PWR_LDO_CHAN,
        .voltage_mv = EXAMPLE_MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV,
    };
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo_mipi_phy_config, &ldo_mipi_phy));
    ESP_LOGI(TAG, "MIPI DSI PHY Powered on");
#endif
}
      
void st7701_lcd::example_bsp_init_lcd_backlight()
{
#if EXAMPLE_PIN_NUM_BK_LIGHT >= 0
    // Configure LEDC for PWM brightness control
    ledc_timer_config_t ledc_timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,  // 10-bit resolution (0-1023)
        .timer_num = LEDC_TIMER_0,
        // 25 kHz, not 5 kHz: at 5 kHz the backlight inductor is audible at any
        // brightness below 100%, which on a bedside panel is the one place it
        // matters most. Above ~20 kHz it is out of hearing range. Reported with
        // the rev3 work in #203; applies to every revision.
        //
        // 10-bit duty at 25 kHz needs a 25.6 MHz timer clock, far inside what
        // LEDC_AUTO_CLK can source, so dimming resolution is unchanged.
        .freq_hz = 25000,
        .clk_cfg = LEDC_AUTO_CLK
    };
    ESP_ERROR_CHECK(ledc_timer_config(&ledc_timer));

    ledc_channel_config_t ledc_channel = {
        .gpio_num = EXAMPLE_PIN_NUM_BK_LIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LCD_LEDC_CH,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 1023,  // Start at full brightness (100%)
        .hpoint = 0,
        .flags = {.output_invert = 0}
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ledc_channel));
    ESP_LOGI(TAG, "LCD Backlight PWM initialized on GPIO %d", EXAMPLE_PIN_NUM_BK_LIGHT);
#endif
}

void st7701_lcd::example_bsp_set_lcd_backlight(uint32_t level)
{
#if EXAMPLE_PIN_NUM_BK_LIGHT >= 0
    // level is 0-100 (percentage)
    // Convert to 10-bit duty cycle (0-1023)
    uint32_t duty = (level * 1023) / 100;
    if (duty > 1023) duty = 1023;

    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LCD_LEDC_CH, duty));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LCD_LEDC_CH));
#endif
}

void st7701_lcd::begin()
{   
    example_bsp_enable_dsi_phy_power();
    example_bsp_init_lcd_backlight();
    // example_bsp_set_lcd_backlight(EXAMPLE_LCD_BK_LIGHT_OFF_LEVEL);

    // 首先创建 MIPI DSI 总线，它还将初始化 DSI PHY
    esp_lcd_dsi_bus_handle_t mipi_dsi_bus;
    esp_lcd_dsi_bus_config_t bus_config = ST7701_PANEL_BUS_DSI_2CH_CONFIG();
#if !CONFIG_ESP32P4_SELECTS_REV_LESS_V3
    // ESP32-P4 rev >= 3: the DSI PHY PLL reference clock must be set explicitly,
    // or esp_lcd_new_dsi_bus() calls abort() and the panel never lights (#203).
    //
    // The macro above sets .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT, which in
    // IDF 5.5 resolves to MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT_LEGACY = PLL_F20M.
    // The rev3 HAL accepts only XTAL/APLL/CPLL/SPLL/MPLL and aborts on anything
    // else (hal/esp32p4/include/hal/mipi_dsi_ll.h, default: abort()).
    // ..._PLLREF_CLK_SRC_DEFAULT is XTAL, which it accepts.
    //
    // GUARDED, deliberately, rather than set unconditionally. Pre-rev3 boards
    // work today on PLL_F20M and the PHY PLL derives its lane bit rate from
    // this reference; changing it on hardware that already works, to save one
    // conditional, is a bad trade. The flag comes from the board choice:
    // chip_variant esp32p4_es sets CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y
    // (pioarduino builder/frameworks/espidf.py).
    //
    // Reported, diagnosed and fixed by @Insanityforawhile in #203, who decoded
    // it with addr2line on the only rev3 board anyone has.
    bus_config.phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT;
#endif
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &mipi_dsi_bus));

    ESP_LOGI(TAG, "Install MIPI DSI LCD control panel");
    // 我们使用DBI接口发送LCD命令和参数
    esp_lcd_dbi_io_config_t dbi_config = ST7701_PANEL_IO_DBI_CONFIG();

    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(mipi_dsi_bus, &dbi_config, &io_handle));

    // 创建JD9365控制面板 - Use portrait configuration for 480×800
    esp_lcd_dpi_panel_config_t dpi_config = ST7701_480_800_PORTRAIT_PANEL_60HZ_DPI_CONFIG(MIPI_DPI_PX_FORMAT);

   st7701_vendor_config_t vendor_config = {
        // .init_cmds = lcd_cmd,
        // .init_cmds_size = sizeof(lcd_cmd) / sizeof(st7701_lcd_init_cmd_t),
        .mipi_config = {
            .dsi_bus = mipi_dsi_bus,
            .dpi_config = &dpi_config,
        },
        .flags = {
            .use_mipi_interface = 1,
        }
    };

    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = GPIO_NUM_5,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_config,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7701(io_handle, &panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));

    // If this is ever re-enabled: lib/sonos_scanout runs the scan-out
    // interrupts with the cache off when it can, and then refuses a callback
    // that is not IRAM_ATTR (or a context outside internal RAM) with
    // ESP_ERR_INVALID_ARG. Make the callback IRAM_ATTR and do not wrap the
    // call in ESP_ERROR_CHECK, or a refusal becomes an abort() at boot.
    // esp_lcd_dpi_panel_event_callbacks_t cbs = {0};
    //     if (dsi_cfg->flags.avoid_tearing) {
    //         cbs.on_refresh_done = lvgl_port_flush_dpi_vsync_ready_callback;
    //     } else {
    //         cbs.on_color_trans_done = lvgl_port_flush_dpi_panel_ready_callback;
    //     }
    //     /* Register done callback */
    //     esp_lcd_dpi_panel_register_event_callbacks(disp_ctx->panel_handle, &cbs, &disp_ctx->disp_drv);

    // 打开背光 - Set to 100% brightness
    example_bsp_set_lcd_backlight(100);
}

void st7701_lcd::lcd_draw_bitmap(uint16_t x_start, uint16_t y_start, uint16_t x_end, uint16_t y_end, uint16_t *color_data)
{
    esp_lcd_panel_draw_bitmap(panel_handle, x_start, y_start, x_end, y_end, color_data);
}

void st7701_lcd::draw16bitbergbbitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t *color_data)
{
    uint16_t x_start = x;
    uint16_t y_start = y;
    uint16_t x_end = w + x;
    uint16_t y_end = h + y;

    esp_lcd_panel_draw_bitmap(panel_handle, x_start, y_start, x_end, y_end, color_data);
}

uint16_t st7701_lcd::width()
{
    return LCD_H_RES;
}

uint16_t st7701_lcd::height()
{
    return LCD_V_RES;
}

void st7701_lcd::get_handle(bsp_lcd_handles_t *ret_handles)
{
    ret_handles->io = io_handle;
    ret_handles->mipi_dsi_bus = NULL;
    ret_handles->panel = panel_handle;
    ret_handles->control = NULL;
}
