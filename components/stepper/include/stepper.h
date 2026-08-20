#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t stepper_init(void);

/*
 * Non-blocking start. Returns immediately.
 * ESP_ERR_INVALID_STATE if the motor is already running.
 */
esp_err_t stepper_move_async(int32_t steps);

/*
 * Compatibility wrapper:
 * starts the move and sleeps the calling FreeRTOS task until the GPTimer ISR
 * reports completion. It does NOT busy-wait and does NOT poll.
 */
esp_err_t stepper_move(int32_t steps);

/* Stops motion immediately and de-energizes all phases. */
esp_err_t stepper_stop(void);

bool stepper_is_busy(void);

#ifdef __cplusplus
}
#endif
