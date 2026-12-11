#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "mif/display-mif.h"

// фигура целиком внутри экрана
bool display_contains(const display_mif_t *display, uint16_t x, uint16_t y,
                      uint16_t width, uint16_t height);

// заливка экрана целиком, от (0, 0) до края
bool display_screen(const display_mif_t *display, display_mif_color_t color);
