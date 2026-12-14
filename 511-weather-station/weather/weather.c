#include "weather/weather.h"

#include "bme280-driver.h"

static bme280_t *sensor = NULL;
static weather_sample_t current;
static bool available = false;

static weather_sample_t to_weather_sample(const bme280_sample_t *raw)
{
    bool negative = raw->temperature_centi_c < 0;
    uint32_t centi = (uint32_t)raw->temperature_centi_c;
    uint32_t deci = ((negative ? 0u - centi : centi) + 5u) / 10u;

    return (weather_sample_t){
        .temperature_deci_c = negative ? -(int32_t)deci : (int32_t)deci,
        .pressure_mm_hg = (raw->pressure_pa * 1000u + 66661u) / 133322u,
        .humidity_deci_pct = raw->humidity_milli_pct / 100u +
                             (raw->humidity_milli_pct % 100u >= 50u),
    };
}

void weather_init(void *driver)
{
    sensor = driver;
    available = false;
}

void weather_measure(void)
{
    if (sensor == NULL)
        return;

    // после сбоя или при первом опросе сначала инициализация
    if (!available && bme280_init(sensor) != BME280_OK)
        return;

    bme280_sample_t raw;

    if (bme280_measure(sensor, &raw) != BME280_OK)
    {
        available = false;
        return;
    }

    current = to_weather_sample(&raw);
    available = true;
}

const weather_sample_t *weather_sample(void)
{
    return &current;
}

bool weather_available(void)
{
    return available;
}
