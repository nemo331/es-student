#include "ui.h"

// три вертикальные полосы слева направо: красная, зелёная, синяя
bool ui_bands(const display_mif_t *display)
{
    const uint16_t band = display->width / 3;

    const display_mif_color_t red = 0xFF0000;
    const display_mif_color_t green = 0x00FF00;
    const display_mif_color_t blue = 0x0000FF;

    return display->fill(display->context, 0, 0,
                         band, display->height, red) &&
           display->fill(display->context, band, 0,
                         band, display->height, green) &&
           display->fill(display->context, band * 2, 0,
                         display->width - band * 2, display->height, blue);
}
