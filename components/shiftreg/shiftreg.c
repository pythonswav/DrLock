#include "shiftreg.h"

#include "driver/gpio.h"
#include "esp_rom_sys.h"

/*
 * 74HC595 pin 14 - SER / DS
 */
#define SHIFT_SER       GPIO_NUM_32

/*
 * 74HC595 pin 11 - SRCLK / SH_CP
 */
#define SHIFT_SRCLK     GPIO_NUM_33

/*
 * 74HC595 pin 12 - RCLK / ST_CP
 */
#define SHIFT_RCLK      GPIO_NUM_4


static void pulse(gpio_num_t gpio)
{
    gpio_set_level(gpio, 1);
    esp_rom_delay_us(2);

    gpio_set_level(gpio, 0);
    esp_rom_delay_us(2);
}


esp_err_t shiftreg_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask =
            (1ULL << SHIFT_SER) |
            (1ULL << SHIFT_SRCLK) |
            (1ULL << SHIFT_RCLK),

        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t ret = gpio_config(&cfg);

    if (ret != ESP_OK) {
        return ret;
    }

    gpio_set_level(SHIFT_SER, 0);
    gpio_set_level(SHIFT_SRCLK, 0);
    gpio_set_level(SHIFT_RCLK, 0);

    shiftreg_write(0x00);

    return ESP_OK;
}


void shiftreg_write(uint8_t value)
{
    for (int bit = 7; bit >= 0; bit--) {

        gpio_set_level(
            SHIFT_SER,
            (value >> bit) & 0x01
        );

        /*
         * Impuls na 74HC595 pin 11 - SRCLK
         */
        pulse(SHIFT_SRCLK);
    }

    /*
     * Impuls na 74HC595 pin 12 - RCLK
     * przepisuje rejestr na Q0..Q7
     */
    pulse(SHIFT_RCLK);
}