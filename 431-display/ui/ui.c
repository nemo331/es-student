#include "ui.h"

#include "display/display-geometry.h"
#include "display/display-text.h"

// три вертикальные полосы слева направо: красная, зелёная, синяя
bool ui_bands(const display_mif_t *display)
{
    const uint16_t band = display->width / 3;

    const display_mif_color_t red = 0xFF0000;
    const display_mif_color_t green = 0x00FF00;
    const display_mif_color_t blue = 0x0000FF;

    return display_frect(display, 0, 0,
                         band, display->height, red) &&
           display_frect(display, band, 0,
                         band, display->height, green) &&
           display_frect(display, band * 2, 0,
                         display->width - band * 2, display->height, blue);
}

// надпись при запуске: чёрная плашка с адресом курса поверх полос
bool ui_es(const display_mif_t *display)
{
    if (!display_frect(display, 0, 0, display->width, 34, 0x000000))
        return false;

    return disp_text(display, 6, 5, 0xFFEEDD, 0x000000, "es.ant-lab.ru") &&
           disp_text(display, 6, 20, 0xFFEEDD, 0x000000,
                     "Встроенные системы");
}
