#include "keypad.h"

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define ROWS 4
#define COLS 4

static const gpio_num_t row_gpio[ROWS] = {
    GPIO_NUM_27,
    GPIO_NUM_14,
    GPIO_NUM_12,
    GPIO_NUM_13
};

static const gpio_num_t col_gpio[COLS] = {
    GPIO_NUM_5,
    GPIO_NUM_23,
    GPIO_NUM_19,
    GPIO_NUM_18
};

static const char keymap[ROWS][COLS] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};

esp_err_t keypad_init(void)
{
    /* Wiersze jako wyjścia */
    for (int r = 0; r < ROWS; r++) {

        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << row_gpio[r],
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE
        };

        ESP_ERROR_CHECK(gpio_config(&cfg));

        /* stan spoczynkowy HIGH */
        gpio_set_level(row_gpio[r], 1);
    }

    /* Kolumny jako wejścia z pull-up */
    for (int c = 0; c < COLS; c++) {

        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << col_gpio[c],
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE
        };

        ESP_ERROR_CHECK(gpio_config(&cfg));
    }

    return ESP_OK;
}


static char keypad_scan_raw(void)
{
    for (int r = 0; r < ROWS; r++) {

        /* wszystkie wiersze HIGH */
        for (int i = 0; i < ROWS; i++) {
            gpio_set_level(row_gpio[i], 1);
        }

        /* aktualnie badany wiersz LOW */
        gpio_set_level(row_gpio[r], 0);

        /* chwila na ustalenie poziomów */
        esp_rom_delay_us(5);

        for (int c = 0; c < COLS; c++) {

            if (gpio_get_level(col_gpio[c]) == 0) {
                return keymap[r][c];
            }
        }
    }

    return 0;
}


char keypad_get_key(void)
{
    char key = keypad_scan_raw();

    if (key == 0) {
        return 0;
    }

    /* prosty debounce */
    vTaskDelay(pdMS_TO_TICKS(20));

    if (keypad_scan_raw() != key) {
        return 0;
    }

    /* czekamy na puszczenie klawisza */
    while (keypad_scan_raw() != 0) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    return key;
}