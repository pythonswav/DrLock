#include <string.h>

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "buzzer.h"
#include "display.h"
#include "keypad.h"
#include "stepper.h"
#include "shiftreg.h"
#include "bluetooth.h"


static const char *TAG = "DRLOCK";

#define LOCK_MOVE_STEPS 2048

#define LED_LEFT_MASK   0x01    // Q0
#define LED_RIGHT_MASK  0x02    // Q1


typedef enum {
    LOCK_MOVE_LEFT,
    LOCK_MOVE_RIGHT
} lock_move_cmd_t;


static QueueHandle_t lock_move_queue;


/* ============================================================
 * LOCK MOTOR TASK
 * ============================================================
 */

static void lock_move_task(void *arg)
{
    lock_move_cmd_t cmd;

    while (1) {

        /*
         * Task śpi aż pojawi się komenda.
         * Brak pollingu.
         */
        if (xQueueReceive(
                lock_move_queue,
                &cmd,
                portMAX_DELAY
            ) == pdTRUE) {

            if (cmd == LOCK_MOVE_LEFT) {

                ESP_LOGI("LOCK", "Moving LEFT");

                /*
                 * Q0 ON
                 * Q1 OFF
                 */
                shiftreg_write(LED_LEFT_MASK);

                stepper_move(-LOCK_MOVE_STEPS);

            } else {

                ESP_LOGI("LOCK", "Moving RIGHT");

                /*
                 * Q0 OFF
                 * Q1 ON
                 */
                shiftreg_write(LED_RIGHT_MASK);

                stepper_move(LOCK_MOVE_STEPS);
            }

            /*
             * Ruch zakończony.
             */
            shiftreg_write(0x00);

            ESP_LOGI("LOCK", "Movement completed");
        }
    }
}


/* ============================================================
 * MAIN
 * ============================================================
 */

void app_main(void)
{
    ESP_LOGI(TAG, "DrLock starting...");


    /* --------------------------------------------------------
     * Hardware initialization
     * --------------------------------------------------------
     */

    ESP_ERROR_CHECK(bluetooth_init());

    ESP_ERROR_CHECK(buzzer_init());
    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(keypad_init());

    ESP_LOGI(TAG, "Initializing stepper...");
    ESP_ERROR_CHECK(stepper_init());

    ESP_LOGI(TAG, "Initializing shift register...");
    ESP_ERROR_CHECK(shiftreg_init());


    /* --------------------------------------------------------
     * Movement command queue
     * --------------------------------------------------------
     */

    lock_move_queue = xQueueCreate(
        1,
        sizeof(lock_move_cmd_t)
    );

    ESP_ERROR_CHECK(
        lock_move_queue != NULL
            ? ESP_OK
            : ESP_ERR_NO_MEM
    );


    BaseType_t task_result = xTaskCreate(
        lock_move_task,
        "lock_move",
        3072,
        NULL,
        5,
        NULL
    );

    if (task_result != pdPASS) {
        ESP_LOGE(TAG, "Cannot create lock_move task");
        return;
    }


    /* --------------------------------------------------------
     * Startup LED test
     * --------------------------------------------------------
     */

    shiftreg_write(0x01);
    vTaskDelay(pdMS_TO_TICKS(250));

    shiftreg_write(0x02);
    vTaskDelay(pdMS_TO_TICKS(250));

    shiftreg_write(0x04);
    vTaskDelay(pdMS_TO_TICKS(250));

    shiftreg_write(0x07);
    vTaskDelay(pdMS_TO_TICKS(500));

    shiftreg_write(0x00);


    /* --------------------------------------------------------
     * Input buffer
     * --------------------------------------------------------
     *
     * UWAGA:
     * musi być POZA pętlą while().
     */

    char input[21] = {0};
    size_t input_length = 0;


    display_clear();

    ESP_LOGI(TAG, "DrLock ready");


    /* ========================================================
     * MAIN LOOP
     * ========================================================
     */

    while (1) {

        char key = keypad_get_key();


        if (key != 0) {

            ESP_LOGI(TAG, "Key pressed: %c", key);

            buzzer_beep(30);


            /* ------------------------------------------------
             * '#' = execute code
             * ------------------------------------------------
             */

            if (key == '#') {

                ESP_LOGI(TAG, "Entered code: %s", input);


                /*
                 * 123# -> LEFT
                 */
                if (strcmp(input, "123") == 0) {

                    ESP_LOGI(TAG, "Command: LEFT");

                    lock_move_cmd_t cmd = LOCK_MOVE_LEFT;

                    if (xQueueSend(
                            lock_move_queue,
                            &cmd,
                            0
                        ) != pdTRUE) {

                        ESP_LOGW(
                            TAG,
                            "Motor command queue busy"
                        );
                    }
                }


                /*
                 * 321# -> RIGHT
                 */
                else if (strcmp(input, "321") == 0) {

                    ESP_LOGI(TAG, "Command: RIGHT");

                    lock_move_cmd_t cmd = LOCK_MOVE_RIGHT;

                    if (xQueueSend(
                            lock_move_queue,
                            &cmd,
                            0
                        ) != pdTRUE) {

                        ESP_LOGW(
                            TAG,
                            "Motor command queue busy"
                        );
                    }
                }


                /*
                 * Invalid code
                 */
                else {

                    ESP_LOGW(TAG, "Unknown code");

                    buzzer_beep(100);
                    vTaskDelay(pdMS_TO_TICKS(80));
                    buzzer_beep(100);
                }


                /*
                 * Clear input after '#'
                 */
                input_length = 0;
                input[0] = '\0';

                display_clear();
            }


            /* ------------------------------------------------
             * '*' = clear input
             * ------------------------------------------------
             */

            else if (key == '*') {

                input_length = 0;
                input[0] = '\0';

                display_clear();

                ESP_LOGI(TAG, "Input cleared");
            }


            /* ------------------------------------------------
             * Add character
             * ------------------------------------------------
             */

            else {

                if (input_length < sizeof(input) - 1) {

                    input[input_length++] = key;
                    input[input_length] = '\0';

                    display_show_text(input);
                }
            }


            /* ------------------------------------------------
             * Send key to Bluetooth
             * ------------------------------------------------
             */

            if (bluetooth_is_connected()) {
                bluetooth_send_char(key);
            }
        }


        vTaskDelay(pdMS_TO_TICKS(10));
    }
}