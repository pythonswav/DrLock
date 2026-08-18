#pragma once

#include "esp_err.h"

esp_err_t keypad_init(void);

/* Zwraca znak klawisza lub 0 gdy nic nie naciśnięto */
char keypad_get_key(void);