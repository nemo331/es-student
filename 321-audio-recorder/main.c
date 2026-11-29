#include "platform/platform.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "telemetry-task/telemetry-task.h"
#include "block-task/block-task.h"
#include "stream-task/stream-task.h"
#include "api/api.h"
#include "profiling/profiling.h"
#include "stdio-text-protocol/stdio-text-protocol.h"
#include "logging/log.h"
#include "firmware.h"

// номера секундомеров выбирает main.c; имена — из приложения Б
typedef enum {
    STOPWATCH_LOOP,
    STOPWATCH_COMMAND,
    STOPWATCH_LED,
    STOPWATCH_BUTTON,
    STOPWATCH_PI,
    STOPWATCH_TELEMETRY,
    STOPWATCH_BLOCK,
    STOPWATCH_STREAM,
} stopwatch_t;

int main()
{
    // платформа: причина прошлого сброса, стандартный ввод-вывод,
    // выводы, АЦП, каналы DMA и ШИМ
    platform_init();

    // задача светодиода: период 1000 мс, состояние «мигает»
    led_task_init();

    // задача расчёта π
    pi_task_init();

    // записи телеметрии печатает api
    telemetry_task_init(api_print_telemetry);

    // кадры потока отправляет api
    stream_task_init(api_send_frame);

    // протокол
    stdio_text_protocol_init();

    // заводим секундомеры
    profiling_stopwatch_init(STOPWATCH_LOOP, "loop");
    profiling_stopwatch_init(STOPWATCH_COMMAND, "command");
    profiling_stopwatch_init(STOPWATCH_LED, "led");
    profiling_stopwatch_init(STOPWATCH_BUTTON, "button");
    profiling_stopwatch_init(STOPWATCH_PI, "pi");
    profiling_stopwatch_init(STOPWATCH_TELEMETRY, "telemetry");
    profiling_stopwatch_init(STOPWATCH_BLOCK, "block");
    profiling_stopwatch_init(STOPWATCH_STREAM, "stream");

    LOG_INF("%s %s\n", FIRMWARE_NAME, FIRMWARE_VERSION);

    // связь кнопки с действием задаёт main.c:
    // нажатие переводит светодиод в следующее состояние
    button_task_init(led_task_next_state);

    while (1)
    {
        profiling_start(STOPWATCH_LOOP);

        // приём символа и выполнение команды — между стартом и остановкой
        profiling_start(STOPWATCH_COMMAND);
        const command_t *command = stdio_text_protocol_handle();
        if (command != NULL)
        {
            api_handle(command);
        }
        profiling_stop(STOPWATCH_COMMAND);

        // обработчик светодиода
        profiling_start(STOPWATCH_LED);
        led_task_handle();
        profiling_stop(STOPWATCH_LED);

        // обработчик кнопки
        profiling_start(STOPWATCH_BUTTON);
        button_task_handle();
        profiling_stop(STOPWATCH_BUTTON);

        // обработчик расчёта π
        profiling_start(STOPWATCH_PI);
        pi_task_handle();
        profiling_stop(STOPWATCH_PI);

        // обработчик телеметрии
        profiling_start(STOPWATCH_TELEMETRY);
        telemetry_task_handle();
        profiling_stop(STOPWATCH_TELEMETRY);

        // обработчик задачи блока
        profiling_start(STOPWATCH_BLOCK);
        block_task_handle();
        profiling_stop(STOPWATCH_BLOCK);

        // обработчик задачи потока: забирает готовые буферы и отдаёт кадрами
        profiling_start(STOPWATCH_STREAM);
        stream_task_handle();
        profiling_stop(STOPWATCH_STREAM);

        // все задачи вернули управление — суперцикл жив.
        // Пока сторожевой таймер не включён, обновление ничего не меняет;
        // в обработчике будильника индикатора его нет: тот срабатывает
        // и при зависшем суперцикле
        platform_watchdog_feed();

        profiling_stop(STOPWATCH_LOOP);
    }
}
