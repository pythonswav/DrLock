#include "display.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"

#define DISPLAY_SDA_GPIO       21
#define DISPLAY_SCL_GPIO       22

#define DISPLAY_I2C_ADDRESS    0x3C
#define DISPLAY_I2C_FREQ_HZ    400000

#define DISPLAY_WIDTH          128
#define DISPLAY_HEIGHT         64
#define DISPLAY_PAGES          8

static const char *TAG = "DISPLAY";

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_display;

static uint8_t framebuffer[DISPLAY_WIDTH * DISPLAY_PAGES];


/* -----------------------------------------------------------
 * I2C
 * ----------------------------------------------------------- */

static esp_err_t send_commands(const uint8_t *commands, size_t count)
{
    uint8_t buffer[32];

    if ((count + 1) > sizeof(buffer)) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* SSD1306 control byte:
       0x00 = following bytes are commands */
    buffer[0] = 0x00;

    memcpy(&buffer[1], commands, count);

    return i2c_master_transmit(
        s_display,
        buffer,
        count + 1,
        1000
    );
}


static esp_err_t send_data(const uint8_t *data, size_t count)
{
    uint8_t buffer[129];

    if ((count + 1) > sizeof(buffer)) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* SSD1306 control byte:
       0x40 = following bytes are display data */
    buffer[0] = 0x40;

    memcpy(&buffer[1], data, count);

    return i2c_master_transmit(
        s_display,
        buffer,
        count + 1,
        1000
    );
}


/* -----------------------------------------------------------
 * Frame buffer
 * ----------------------------------------------------------- */

static void set_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= DISPLAY_WIDTH ||
        y < 0 || y >= DISPLAY_HEIGHT) {
        return;
    }

    uint16_t index = x + (y / 8) * DISPLAY_WIDTH;
    uint8_t bit = 1 << (y & 7);

    if (on) {
        framebuffer[index] |= bit;
    } else {
        framebuffer[index] &= ~bit;
    }
}


static esp_err_t flush(void)
{
    for (int page = 0; page < DISPLAY_PAGES; page++) {

        uint8_t commands[] = {
            (uint8_t)(0xB0 | page),   // page address
            0x00,                     // column low nibble
            0x10                      // column high nibble
        };

        ESP_RETURN_ON_ERROR(
            send_commands(commands, sizeof(commands)),
            TAG,
            "Page setup failed"
        );

        ESP_RETURN_ON_ERROR(
            send_data(
                &framebuffer[page * DISPLAY_WIDTH],
                DISPLAY_WIDTH
            ),
            TAG,
            "Display data failed"
        );
    }

    return ESP_OK;
}


/* -----------------------------------------------------------
 * Tiny font only for DRLOCK test
 * ----------------------------------------------------------- */

static const uint8_t glyph_D[5] =
    {0x7F, 0x41, 0x41, 0x22, 0x1C};

static const uint8_t glyph_R[5] =
    {0x7F, 0x09, 0x19, 0x29, 0x46};

static const uint8_t glyph_L[5] =
    {0x7F, 0x40, 0x40, 0x40, 0x40};

static const uint8_t glyph_O[5] =
    {0x3E, 0x41, 0x41, 0x41, 0x3E};

static const uint8_t glyph_C[5] =
    {0x3E, 0x41, 0x41, 0x41, 0x22};

static const uint8_t glyph_K[5] =
    {0x7F, 0x08, 0x14, 0x22, 0x41};

static const uint8_t glyph_0[5] = {0x3E, 0x51, 0x49, 0x45, 0x3E};
static const uint8_t glyph_1[5] = {0x00, 0x42, 0x7F, 0x40, 0x00};
static const uint8_t glyph_2[5] = {0x42, 0x61, 0x51, 0x49, 0x46};
static const uint8_t glyph_3[5] = {0x21, 0x41, 0x45, 0x4B, 0x31};
static const uint8_t glyph_4[5] = {0x18, 0x14, 0x12, 0x7F, 0x10};
static const uint8_t glyph_5[5] = {0x27, 0x45, 0x45, 0x45, 0x39};
static const uint8_t glyph_6[5] = {0x3C, 0x4A, 0x49, 0x49, 0x30};
static const uint8_t glyph_7[5] = {0x01, 0x71, 0x09, 0x05, 0x03};
static const uint8_t glyph_8[5] = {0x36, 0x49, 0x49, 0x49, 0x36};
static const uint8_t glyph_9[5] = {0x06, 0x49, 0x49, 0x29, 0x1E};

static const uint8_t glyph_A[5] = {0x7E, 0x11, 0x11, 0x11, 0x7E};
static const uint8_t glyph_B[5] = {0x7F, 0x49, 0x49, 0x49, 0x36};

static const uint8_t glyph_STAR[5] = {0x14, 0x08, 0x3E, 0x08, 0x14};
static const uint8_t glyph_HASH[5] = {0x14, 0x7F, 0x14, 0x7F, 0x14};

static const uint8_t *get_glyph(char c)
{
    switch (c) {
        case '0': return glyph_0;
        case '1': return glyph_1;
        case '2': return glyph_2;
        case '3': return glyph_3;
        case '4': return glyph_4;
        case '5': return glyph_5;
        case '6': return glyph_6;
        case '7': return glyph_7;
        case '8': return glyph_8;
        case '9': return glyph_9;

        case 'A': return glyph_A;
        case 'B': return glyph_B;
        case 'C': return glyph_C;
        case 'D': return glyph_D;

        case '*': return glyph_STAR;
        case '#': return glyph_HASH;

        default: return NULL;
    }
}


static void draw_glyph(
    int x,
    int y,
    const uint8_t glyph[5],
    int scale)
{
    for (int column = 0; column < 5; column++) {

        for (int row = 0; row < 7; row++) {

            if (glyph[column] & (1 << row)) {

                for (int sx = 0; sx < scale; sx++) {
                    for (int sy = 0; sy < scale; sy++) {

                        set_pixel(
                            x + column * scale + sx,
                            y + row * scale + sy,
                            true
                        );
                    }
                }
            }
        }
    }
}


/* -----------------------------------------------------------
 * Public API
 * ----------------------------------------------------------- */

esp_err_t display_init(void)
{
    ESP_LOGI(TAG, "Initializing I2C");

    i2c_master_bus_config_t bus_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,

        .scl_io_num = DISPLAY_SCL_GPIO,
        .sda_io_num = DISPLAY_SDA_GPIO,

        .glitch_ignore_cnt = 7,

        .flags.enable_internal_pullup = true
    };

    ESP_RETURN_ON_ERROR(
        i2c_new_master_bus(&bus_config, &s_bus),
        TAG,
        "Cannot initialize I2C bus"
    );

    /*
     * First check whether something actually responds at 0x3C.
     */
    esp_err_t probe =
        i2c_master_probe(
            s_bus,
            DISPLAY_I2C_ADDRESS,
            500
        );

    if (probe != ESP_OK) {

        ESP_LOGE(
            TAG,
            "No I2C device found at address 0x%02X",
            DISPLAY_I2C_ADDRESS
        );

        return probe;
    }

    ESP_LOGI(
        TAG,
        "Display detected at I2C address 0x%02X",
        DISPLAY_I2C_ADDRESS
    );

    i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = DISPLAY_I2C_ADDRESS,
        .scl_speed_hz = DISPLAY_I2C_FREQ_HZ
    };

    ESP_RETURN_ON_ERROR(
        i2c_master_bus_add_device(
            s_bus,
            &device_config,
            &s_display
        ),
        TAG,
        "Cannot add display to I2C bus"
    );


    /*
     * SSD1306 128x64 initialization
     */
    const uint8_t init_commands[] = {

        0xAE,             // display OFF

        0xD5, 0x80,       // clock
        0xA8, 0x3F,       // multiplex 1/64
        0xD3, 0x00,       // display offset

        0x40,             // start line

        0x8D, 0x14,       // charge pump ON

        0x20, 0x02,       // page addressing mode

        0xA1,             // segment remap
        0xC8,             // COM scan direction

        0xDA, 0x12,       // COM hardware config

        0x81, 0x7F,       // contrast

        0xD9, 0xF1,       // precharge
        0xDB, 0x40,       // VCOM detect

        0xA4,             // use display RAM
        0xA6,             // normal display

        0x2E,             // scrolling OFF

        0xAF              // display ON
    };

    ESP_RETURN_ON_ERROR(
        send_commands(
            init_commands,
            sizeof(init_commands)
        ),
        TAG,
        "SSD1306 init failed"
    );

    ESP_LOGI(TAG, "SSD1306 initialized");

    return display_clear();
}


esp_err_t display_clear(void)
{
    memset(framebuffer, 0, sizeof(framebuffer));

    return flush();
}


esp_err_t display_show_test(void)
{
    memset(framebuffer, 0, sizeof(framebuffer));

    /* border */

    for (int x = 0; x < DISPLAY_WIDTH; x++) {
        set_pixel(x, 0, true);
        set_pixel(x, DISPLAY_HEIGHT - 1, true);
    }

    for (int y = 0; y < DISPLAY_HEIGHT; y++) {
        set_pixel(0, y, true);
        set_pixel(DISPLAY_WIDTH - 1, y, true);
    }


    /*
     * DRLOCK
     * scale = 2
     */

    int x = 25;
    int y = 24;

    draw_glyph(x, y, glyph_D, 2);
    x += 12;

    draw_glyph(x, y, glyph_R, 2);
    x += 12;

    draw_glyph(x, y, glyph_L, 2);
    x += 12;

    draw_glyph(x, y, glyph_O, 2);
    x += 12;

    draw_glyph(x, y, glyph_C, 2);
    x += 12;

    draw_glyph(x, y, glyph_K, 2);

    return flush();
}

esp_err_t display_show_text(const char *text)
{
    memset(framebuffer, 0, sizeof(framebuffer));

    int x = 4;
    const int y = 27;

    while (*text && x < 123) {

        const uint8_t *glyph = get_glyph(*text);

        if (glyph != NULL) {
            draw_glyph(x, y, glyph, 1);
        }

        x += 6;
        text++;
    }

    return flush();
}