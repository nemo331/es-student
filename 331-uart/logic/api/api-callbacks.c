#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>

#include "api.h"
#include "device/device.h"
#include "profiling/profiling.h"
#include "systime/systime.h"
#include "platform/platform.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"
#include "firmware.h"

// предел строки echo: очередь приёма UART держит 32 символа
#define ECHO_MAX_LEN 32

// тип обработчика: команда приходит целиком
typedef void (*api_callback_t)(const command_t *command);

// строка таблицы: имя, справка и обработчик
typedef struct
{
    const char *name;
    const char *help;
    api_callback_t callback;
} api_command_t;

// ---- разбор числа ----

// разбирает десятичное число целиком: без хвоста, без переполнения, без пустой строки
static bool parse_u32(const char *text, uint32_t *value)
{
    if (text == NULL || *text == '\0')
    {
        return false;
    }

    errno = 0;
    char *end = NULL;
    unsigned long number = strtoul(text, &end, 10);

    // ничего не разобрано, после числа остался мусор или число не влезло в long
    if (end == text || *end != '\0' || errno == ERANGE)
    {
        return false;
    }

    *value = (uint32_t)number;
    return true;
}

// ---- обработчики ----

// паспорт печатает обработчик, модуль только отдаёт данные
static void cmd_info(const command_t *command)
{
    device_info_t info;
    device_get_info(&info);

    printf("name: %s\n", FIRMWARE_NAME);
    printf("version: %s\n", FIRMWARE_VERSION);
    printf("project: %s\n", FIRMWARE_PROJECT);
    printf("repo: %s\n", FIRMWARE_REPO);
    printf("board: %s\n", info.board);
    printf("serial: %s\n", info.serial);
    printf("chip: manufacturer 0x%03x, part 0x%04x, revision %u\n",
           (unsigned)info.manufacturer, (unsigned)info.part, (unsigned)info.revision);
    printf("pico-sdk: %s\n", info.sdk);
}

static void cmd_uptime(const command_t *command)
{
    // монотонное время с момента сброса, в миллисекундах
    printf("uptime: %llu ms\n", (unsigned long long)systime_ms());
}

static void cmd_pi_start(const command_t *command)
{
    uint32_t terms = 1000000;

    if (command->argc > 1)
    {
        printf("error: usage pi_start [terms]\n");
        return;
    }

    if (command->argc == 1)
    {
        if (!parse_u32(command->argv[0], &terms))
        {
            printf("error: usage pi_start [terms]\n");
            return;
        }

        if (terms == 0)
        {
            printf("error: terms must be greater than zero\n");
            return;
        }
    }

    if (!pi_task_start(terms))
    {
        printf("error: pi is busy\n");
        return;
    }

    printf("pi: started, %u terms\n", (unsigned)terms);
}

static void cmd_pi(const command_t *command)
{
    switch (pi_task_get_state())
    {
    case PI_TASK_NOT_STARTED:
        printf("pi: not started\n");
        break;

    case PI_TASK_CALCULATING:
        printf("pi: running\n");
        break;

    case PI_TASK_DONE:
    {
        double value = 0.0;
        uint64_t elapsed_us = 0;

        if (pi_task_get_result(&value, &elapsed_us))
        {
            printf("pi: %.9f in %llu ms\n",
                   value,
                   (unsigned long long)(elapsed_us / 1000));
        }

        break;
    }
    }
}

// все секундомеры разом
static void cmd_profiling(const command_t *command)
{
#if PROFILING_ENABLED
    for (uint32_t i = 0; i < PROFILING_STOPWATCH_COUNT; i++)
    {
        profiling_result_t result;

        if (profiling_get(i, &result))
        {
            printf("%-9s count %-9u mean %.2f us  max %u us\n",
                   result.name,
                   (unsigned)result.count,
                   result.mean_us,
                   (unsigned)result.max_us);
        }
    }
#else
    printf("profiling is disabled in this build\n");
#endif
}

static void cmd_profiling_reset(const command_t *command)
{
#if PROFILING_ENABLED
    profiling_reset();
    printf("profiling reset\n");
#else
    printf("profiling is disabled in this build\n");
#endif
}

// ---- команды светодиода ----

// ответ всех команд светодиода: led: blink, period 1000 ms
static void print_led(void)
{
    const char *name;

    switch (led_task_get_state())
    {
    case LED_STATE_OFF:
        name = "off";
        break;

    case LED_STATE_ON:
        name = "on";
        break;

    case LED_STATE_BLINK:
        name = "blink";
        break;

    default:
        name = "?";
        break;
    }

    printf("led: %s, period %u ms\n", name, (unsigned)led_task_get_period_ms());
}

static void cmd_led_enable(const command_t *command)
{
    led_task_set_state(LED_STATE_ON);
    print_led();
}

static void cmd_led_disable(const command_t *command)
{
    led_task_set_state(LED_STATE_OFF);
    print_led();
}

static void cmd_led_blink(const command_t *command)
{
    led_task_set_state(LED_STATE_BLINK);
    print_led();
}

static void cmd_led_period(const command_t *command)
{
    uint32_t period_ms;

    if (command->argc != 1 || !parse_u32(command->argv[0], &period_ms))
    {
        printf("error: usage led_period <period_ms>\n");
        return;
    }

    if (period_ms == 0)
    {
        printf("error: period must be greater than zero\n");
        return;
    }

    led_task_set_period_ms(period_ms);
    print_led();
}

// ---- команда кнопки ----

static void cmd_button(const command_t *command)
{
    printf("button: %s, presses %u\n",
           button_task_is_pressed() ? "pressed" : "released",
           (unsigned)button_task_get_press_count());
}

// ---- команда edge ----

// ответ в конце замера; печатается функцией, которую задача вызывает сама
static void print_edge(platform_line_mode_t mode, bool ok, uint32_t rise_us, uint32_t fall_us)
{
    const char *name = (mode == PLATFORM_LINE_PUSH_PULL) ? "pp" : "od";

    if (!ok)
    {
        printf("edge %s: timeout\n", name);
        return;
    }

    // время в миллисекундах с одним знаком после точки
    printf("edge %s: rise %.1f ms, fall %.1f ms\n",
           name, rise_us / 1000.0f, fall_us / 1000.0f);
}

// аргумент pp или od выбирает режим
static void cmd_edge(const command_t *command)
{
    platform_line_mode_t mode;

    if (command->argc == 1 && strcmp(command->argv[0], "pp") == 0)
    {
        mode = PLATFORM_LINE_PUSH_PULL;
    }
    else if (command->argc == 1 && strcmp(command->argv[0], "od") == 0)
    {
        mode = PLATFORM_LINE_OPEN_DRAIN;
    }
    else
    {
        printf("error: usage edge pp|od\n");
        return;
    }

    if (!edge_task_start(mode, print_edge))
    {
        printf("error: edge is busy\n");
        return;
    }
}

// ---- команды UART: петля и эхо ----

// байты подряд, непечатные (isprint() == 0) — точкой
static void print_bytes(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        uint8_t byte = data[i];
        putchar(isprint(byte) ? byte : '.');
    }
}

// err: none или err: и через пробел FE, PE, BE, OE по битам признаков
static void print_errors(uint32_t errors)
{
    if (errors == 0)
    {
        printf("err: none");
        return;
    }

    printf("err:");

    if (errors & PLATFORM_UART_FE)
    {
        printf(" FE");
    }

    if (errors & PLATFORM_UART_PE)
    {
        printf(" PE");
    }

    if (errors & PLATFORM_UART_BE)
    {
        printf(" BE");
    }

    if (errors & PLATFORM_UART_OE)
    {
        printf(" OE");
    }
}

// команду вызывает задача обмена, когда передача кончилась и линия помолчала
static void print_echo(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("rx: ");
    print_bytes(data, size);
    printf(" ");
    print_errors(errors);
    printf("\n");
}

// петля UART0: внутренняя через бит LBE или через выводы GP0 — GP1
static void cmd_loop(const command_t *command)
{
    if (command->argc != 1 ||
        (strcmp(command->argv[0], "internal") != 0 && strcmp(command->argv[0], "pins") != 0))
    {
        printf("error: usage loop internal|pins\n");
        return;
    }

    bool internal = strcmp(command->argv[0], "internal") == 0;
    platform_uart_loop_set(internal);

    printf("loop: %s\n", command->argv[0]);
}

// строка через UART0 и обратно
static void cmd_echo(const command_t *command)
{
    if (command->argc != 1)
    {
        printf("error: usage echo <text>\n");
        return;
    }

    size_t size = strlen(command->argv[0]);

    if (size > ECHO_MAX_LEN)
    {
        printf("error: text longer than %u\n", (unsigned)ECHO_MAX_LEN);
        return;
    }

    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART0,
                         (const uint8_t *)command->argv[0], size, print_echo))
    {
        printf("error: uart is busy\n");
        return;
    }

    // ответ придёт, когда передача кончится и линия помолчит
}

// ---- таблица команд: её читает api.c ----

const api_command_t api_commands[] = {
    { "info",             "print device passport",                              cmd_info },
    { "uptime",           "print milliseconds since reset",                     cmd_uptime },
    { "pi_start",         "start pi computation; optional arg: terms",          cmd_pi_start },
    { "pi",               "report pi computation result or state",              cmd_pi },
    { "profiling",        "print all stopwatches: count, mean, max",            cmd_profiling },
    { "profiling_reset",  "reset all stopwatches",                              cmd_profiling_reset },
    { "led_enable",       "turn the led on",                                    cmd_led_enable },
    { "led_disable",      "turn the led off",                                   cmd_led_disable },
    { "led_blink",        "blink the led",                                      cmd_led_blink },
    { "led_period",       "set blink period in ms; arg: period_ms > 0",         cmd_led_period },
    { "button",           "report button state and press count",                cmd_button },
    { "edge",             "rise and fall of the RC line: edge pp|od",           cmd_edge },
    { "loop",             "UART0 loopback: loop internal|pins",                 cmd_loop },
    { "echo",             "text through UART0 and back: echo <text>",           cmd_echo },
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
