#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t bluetooth_init(void);
bool bluetooth_is_connected(void);

/* Sends one keypad character to the connected SPP client.
 * Returns ESP_ERR_INVALID_STATE if no client is connected or TX is busy.
 */
esp_err_t bluetooth_send_char(char c);

#ifdef __cplusplus
}
#endif
