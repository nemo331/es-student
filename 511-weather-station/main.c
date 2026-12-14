#include "api/api.h"
#include "api-callbacks.h"
#include "clock/clock.h"
#include "middleware/middleware.h"
#include "platform/platform.h"
#include "stdio-text-protocol/stdio-text-protocol.h"
#include "ui/ui.h"
#include "weather/weather.h"

#include <stdio.h>


#define GITHUB_USER "nemo331"

static middleware_t middleware;
static ui_t ui;

int main(void)
{
    pif_t *pif = platform_init();

    if (!middleware_init(&middleware, pif))
        return 1;

    if (!api_init(&middleware))
        return 1;

    stdio_text_protocol_init();
    clock_init(&pif->time);
    weather_init(&middleware.bme280);

    if (!ui_init(&ui, &middleware.display, GITHUB_USER))
        return 1;

    // первое измерение выполняется сразу при запуске
    weather_measure();
    ui_draw_measurements(&ui, weather_available() ? weather_sample() : NULL);

    uint64_t last_measure = 0;

    while (true)
    {
        // приём команд без ожидания подключения компьютера
        const command_t *command = stdio_text_protocol_handle();

        if (command != NULL)
        {
            // незакрытые кавычки — ERR_ARGS (ТЗ п3);
            // truncated, help и unknown разыгрывает api_handle
            if (stdio_text_protocol_error())
                puts("ERR_ARGS");
            else
                api_handle(command);
        }

        uint64_t now = pif->time.now_ms(pif->time.context);

        // опрос датчика раз в секунду; суперцикл не ждёт
        if (now - last_measure >= 1000)
        {
            last_measure = now;

            weather_measure();
            ui_draw_measurements(&ui, weather_available() ? weather_sample() : NULL);

            clock_datetime_t datetime;

            if (clock_get(&datetime))
            {
                char date[32];
                char time[12];

                clock_format(&datetime, date, sizeof date, time, sizeof time);
                ui_draw_clock(&ui, date, time);
            }
        }
    }
}
