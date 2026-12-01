#include "pico/stdlib.h"
#include "platform/platform.h"
#include "logging/log.h"
#include "profiling/profiling.h"
#include "stdio-text-protocol/stdio-text-protocol.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"
#include "api/api.h"
#include "block-task/block-task.h"
#include "firmware.h"

// номера секундомеров выбирает main.c; имена — из приложения Б
typedef enum {
    STOPWATCH_LOOP,
    STOPWATCH_COMMAND,
    STOPWATCH_LED,
    STOPWATCH_BUTTON,
    STOPWATCH_PI,
    STOPWATCH_EDGE,
    STOPWATCH_UART,
} stopwatch_t;

int main()
{
    // инициализируем стандартный ввод-вывод и периферию
    stdio_init_all();

    platform_init();

    // задачи прибора
    led_task_init();

    // связь кнопки с действием задаёт main.c:
    // нажатие переводит светодиод в следующее состояние
    button_task_init(led_task_next_state);

    pi_task_init();

    stdio_text_protocol_init();

    // заводим секундомеры
    profiling_stopwatch_init(STOPWATCH_LOOP, "loop");
    profiling_stopwatch_init(STOPWATCH_COMMAND, "command");
    profiling_stopwatch_init(STOPWATCH_LED, "led");
    profiling_stopwatch_init(STOPWATCH_BUTTON, "button");
    profiling_stopwatch_init(STOPWATCH_PI, "pi");
    profiling_stopwatch_init(STOPWATCH_EDGE, "edge");
    profiling_stopwatch_init(STOPWATCH_UART, "uart");

    // имя и версию прошивки выводит main.c; строку в терминале
    // скорее всего не видно — порт ещё не открыт
    LOG_INF("%s %s\n", FIRMWARE_NAME, FIRMWARE_VERSION);

    while (1)
    {
        profiling_start(STOPWATCH_LOOP);

        // приём символа и выполнение команды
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

        // обработчик замера фронтов
        profiling_start(STOPWATCH_EDGE);
        edge_task_handle();
        profiling_stop(STOPWATCH_EDGE);

        // обработчик обмена по UART
        profiling_start(STOPWATCH_UART);
        uart_task_handle();
        block_task_handle();

        profiling_stop(STOPWATCH_UART);

        profiling_stop(STOPWATCH_LOOP);
    }
}
