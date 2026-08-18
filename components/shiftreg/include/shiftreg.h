#pragma once

#include <stdint.h>
#include "esp_err.h"

esp_err_t shiftreg_init(void);
void shiftreg_write(uint8_t value);