#include "esp_log.h"

#include "buzzer.h"
#include "display.h"

static const char *TAG = "DRLOCK";

void app_main(void)
{
    ESP_LOGI(TAG, "DrLock starting...");

    ESP_ERROR_CHECK(buzzer_init());

    ESP_LOGI(TAG, "Buzzer OK");
    ESP_ERROR_CHECK(buzzer_beep(100));

    ESP_LOGI(TAG, "Initializing display...");

    ESP_ERROR_CHECK(display_init());

    ESP_LOGI(TAG, "Display OK");

    ESP_ERROR_CHECK(display_show_test());

    ESP_LOGI(TAG, "System initialization complete");
}