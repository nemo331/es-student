#pragma once

#include "pif/gpio-pif.h"
#include "pif/i2c-pif.h"
#include "pif/spi-pif.h"
#include "pif/time-pif.h"

typedef struct
{
    spi_pif_t spi;
    gpio_pif_t cs;
    gpio_pif_t dc;
    gpio_pif_t reset;
    gpio_pif_t backlight;
    time_pif_t time;
    i2c_pif_t i2c;   // добавлен для датчика BME280
} pif_t;
