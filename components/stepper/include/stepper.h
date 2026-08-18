#pragma once

#include <stdint.h>
#include "esp_err.h"

esp_err_t stepper_init(void);

void stepper_move(int32_t steps);
void stepper_stop(void);