#include "api/api-commands.h"
#include "api-callbacks.h"
#include "api-parser/api-parser.h"

#include "clock/clock.h"
#include "weather/weather.h"

#include <stdio.h>

// обработчики работают с готовыми модулями weather и clock напрямую;
// заголовков драйверов здесь нет — так требует контракт раздела 4

bool api_init(void *context)
{
    if (context == NULL)
    {
        return false;
    }

    return true;
}

static void version_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    puts("OK 511-weather-station");
}

static void measure_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    if (!weather_available())
    {
        puts("ERR_SENSOR");
        return;
    }

    const weather_sample_t *sample = weather_sample();
    uint32_t centi = (uint32_t)sample->temperature_deci_c;
    bool negative = sample->temperature_deci_c < 0;

    if (negative)
        centi = 0u - centi;

    printf("OK %s%u.%u C, %u mm Hg, %u.%u %%RH\n",
           negative ? "-" : "",
           centi / 10u, centi % 10u,
           sample->pressure_mm_hg,
           sample->humidity_deci_pct / 10u, sample->humidity_deci_pct % 10u);
}

static void time_set_command(const command_t *command)
{
    clock_datetime_t datetime;

    // api-parser проверяет формат, clock_set — допустимость даты;
    // при ошибке прежний ход часов сохраняется
    if (!api_parse_datetime(command, &datetime) || !clock_set(&datetime))
    {
        puts("ERR_ARGS");
        return;
    }

    puts("OK");
}

const api_command_t api_commands[] = {
    {"version", "show firmware name", version_command},
    {"measure", "show last temperature, pressure and humidity", measure_command},
    {"time_set", "set date and time YYYY-MM-DD HH:MM:SS", time_set_command},
};

const uint32_t api_command_count = sizeof api_commands / sizeof api_commands[0];
