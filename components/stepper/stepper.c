#include "stepper.h"

#include <stdlib.h>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_rom_sys.h"

#define STEPPER_IN1 GPIO_NUM_16
#define STEPPER_IN2 GPIO_NUM_17
#define STEPPER_IN3 GPIO_NUM_25
#define STEPPER_IN4 GPIO_NUM_26

    #define STEP_DELAY_US 1500

static const gpio_num_t motor_gpio[4] = {
    STEPPER_IN1,
    STEPPER_IN2,
    STEPPER_IN3,
    STEPPER_IN4
};

/*
 * Half-step sequence:
 *
 * IN1 IN2 IN3 IN4
 */
static const uint8_t sequence[8][4] = {
    {1, 0, 0, 0},
    {1, 1, 0, 0},
    {0, 1, 0, 0},
    {0, 1, 1, 0},
    {0, 0, 1, 0},
    {0, 0, 1, 1},
    {0, 0, 0, 1},
    {1, 0, 0, 1}
};

static void apply_step(int step)
{
    for (int i = 0; i < 4; i++) {
        gpio_set_level(motor_gpio[i], sequence[step][i]);
    }
}

esp_err_t stepper_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask =
            (1ULL << STEPPER_IN1) |
            (1ULL << STEPPER_IN2) |
            (1ULL << STEPPER_IN3) |
            (1ULL << STEPPER_IN4),

        .mode = GPIO_MODE_OUTPUT,

        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,

        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t ret = gpio_config(&cfg);

    if (ret != ESP_OK) {
        return ret;
    }

    stepper_stop();

    return ESP_OK;
}

void stepper_stop(void)
{
    for (int i = 0; i < 4; i++) {
        gpio_set_level(motor_gpio[i], 0);
    }
}

void stepper_move(int32_t steps)
{
    int direction = (steps >= 0) ? 1 : -1;

    int32_t count = abs(steps);

    int sequence_index =
        (direction > 0) ? 0 : 7;

    for (int32_t i = 0; i < count; i++) {

        apply_step(sequence_index);

        esp_rom_delay_us(STEP_DELAY_US);

        sequence_index += direction;

        if (sequence_index > 7) {
            sequence_index = 0;
        }

        if (sequence_index < 0) {
            sequence_index = 7;
        }
    }

    stepper_stop();
}