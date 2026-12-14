#pragma once

#include "bme280-driver.h"
#include "ili9341/ili9341-driver.h"
#include "mif/display-mif.h"
#include "pif.h"

typedef struct
{
    ili9341_driver_t ili9341;
    display_mif_t display;
    bme280_t bme280;      // экземпляр датчика для weather
    time_pif_t *time;     // время для clock
} middleware_t;

bool middleware_init(middleware_t *middleware, pif_t *pif);
