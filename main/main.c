#include <string.h>

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "buzzer.h"
#include "display.h"
#include "keypad.h"
#include "stepper.h"
#include "shiftreg.h"
#include "bluetooth.h"


static const char *TAG = "DRLOCK";

void app_main(void)
{
    ESP_LOGI(TAG, "DrLock starting...");
    ESP_ERROR_CHECK(bluetooth_init());

    ESP_ERROR_CHECK(buzzer_init());
    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(keypad_init());
    
    
    ESP_LOGI(TAG, "Initializing stepper...");
    ESP_ERROR_CHECK(stepper_init());

    buzzer_beep(30);
    ESP_LOGI(TAG, "Stepper forward");
    stepper_move(4096);

    vTaskDelay(pdMS_TO_TICKS(500));

    buzzer_beep(30);
    ESP_LOGI(TAG, "Stepper backward");
    stepper_move(-4096);

    ESP_LOGI(TAG, "Stepper test complete");


    ESP_ERROR_CHECK(shiftreg_init());

    shiftreg_write(0x01);   // Q0 pin 15 -> LED1
    vTaskDelay(pdMS_TO_TICKS(500));

    shiftreg_write(0x02);   // Q1 pin 1 -> LED2
    vTaskDelay(pdMS_TO_TICKS(500));

    shiftreg_write(0x04);   // Q2 pin 2 -> LED3
    vTaskDelay(pdMS_TO_TICKS(500));

    shiftreg_write(0x07);   // LED1 + LED2 + LED3
    vTaskDelay(pdMS_TO_TICKS(1000));

    shiftreg_write(0x00);   // wszystkie OFF


    ESP_LOGI(TAG, "Keypad initialized");

    display_clear();

    char input[21] = {0};
    int length = 0;

    while (1) {

        char key = keypad_get_key();

        if (key != 0) {

            ESP_LOGI(TAG, "Key pressed: %c", key);

            buzzer_beep(30);

            if (length < 20) {

                input[length++] = key;
                input[length] = '\0';

            } else {

                /* przesuwamy tekst o jeden znak w lewo */
                memmove(input, input + 1, 19);

                input[19] = key;
                input[20] = '\0';
            }

            display_show_text(input);
            
            if (bluetooth_is_connected()) {
                esp_err_t bt_ret = bluetooth_send_char(key);
                if (bt_ret != ESP_OK && bt_ret != ESP_ERR_INVALID_STATE) {
                    ESP_LOGW(TAG, "Bluetooth send failed: %s", esp_err_to_name(bt_ret));
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}