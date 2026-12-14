#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    int32_t temperature_deci_c;  // температура, десятые доли °C
    uint32_t pressure_mm_hg;     // давление, мм рт. ст.
    uint32_t humidity_deci_pct;  // влажность, десятые доли %
} weather_sample_t;

// driver — указатель на bme280_t от middleware; тип скрыт в указателе,
// чтобы ui и обработчики команд не тянули заголовок драйвера
void weather_init(void *driver);

// один цикл измерения; при сбое показания помечаются недоступными,
// на следующем опросе повторяются инициализация и измерение
void weather_measure(void);

// последние показания и признак доступности; читаются готовыми,
// без пересчёта, и экраном, и обработчиком measure
const weather_sample_t *weather_sample(void);
bool weather_available(void);
