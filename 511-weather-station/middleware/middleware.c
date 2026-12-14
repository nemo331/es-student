#include "middleware/middleware.h"

// обработка ошибок датчика сводится к недоступности показаний
// — weather помечает их и на следующем опросе повторяет init

bool middleware_init(middleware_t *middleware, pif_t *pif)
{
    if (middleware == NULL || pif == NULL)
        return false;

    // датчик: сигнатуры i2c_pif_t совпадают с bme280_read_fn/write_fn,
    // поэтому функции платформы передаются напрямую, а в interface —
    // контекст с адресом на шине
    middleware->bme280 = (bme280_t){
        .interface = pif->i2c.context,
        .read = pif->i2c.read,
        .write = pif->i2c.write,
        .time_us = pif->time.time_us,
        .log = NULL,  // диагностика драйвера в USB не выводится
    };

    // дисплей: init сам заполняет и драйвер, и display_mif_t
    ili9341_init(&middleware->ili9341, &middleware->display, &pif->spi,
                 &pif->cs, &pif->dc, &pif->reset, &pif->backlight, &pif->time);

    if (!ili9341_start(&middleware->ili9341))
        return false;

    middleware->time = &pif->time;
    return true;
}
