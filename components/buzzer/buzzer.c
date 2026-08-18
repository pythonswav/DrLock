#include "buzzer.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BUZZER_GPIO GPIO_NUM_2

esp_err_t buzzer_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BUZZER_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t ret = gpio_config(&cfg);

    if (ret != ESP_OK) {
        return ret;
    }

    return gpio_set_level(BUZZER_GPIO, 0);
}

esp_err_t buzzer_on(void)
{
    return gpio_set_level(BUZZER_GPIO, 1);
}

esp_err_t buzzer_off(void)
{
    return gpio_set_level(BUZZER_GPIO, 0);
}

esp_err_t buzzer_beep(uint32_t duration_ms)
{
    esp_err_t ret = buzzer_on();

    if (ret != ESP_OK) {
        return ret;
    }

    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    return buzzer_off();
}