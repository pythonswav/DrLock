#pragma once

#include "esp_err.h"

esp_err_t display_init(void);
esp_err_t display_clear(void);
esp_err_t display_show_test(void);
esp_err_t display_show_text(const char *text);