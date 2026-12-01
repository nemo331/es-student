#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/api.h"
#include "device/device.h"
#include "profiling/profiling.h"
#include "systime/systime.h"
#include "platform/platform.h"
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"
#include "block-task/block-task.h"
#include "firmware.h"

// тип обработчика: команда приходит целиком.
// Если этот тип уже объявлен в api.h, этот блок уберите, чтобы не было переопределения
typedef void (*api_callback_t)(const command_t *command);

// строка таблицы: имя, справка и обработчик
typedef struct
{
    const char *name;
    const char *help;
    api_callback_t callback;
} api_command_t;

// предел строки echo: очередь приёма держит 32 символа,
// а задача читает её только после конца передачи
#define ECHO_TEXT_MAX 32

// блок команды block — 64 байта, вдвое длиннее очереди приёма
#define BLOCK_SIZE 64

// осциллограмма команды scope: блок АЦП на 8,2 мс и текст,
// который помещается в него на самой медленной скорости
#define SCOPE_SAMPLES PLATFORM_BLOCK_MAX
#define SCOPE_BAUD_MIN 9600
#define SCOPE_TEXT_MAX 4

static uint8_t block_data[BLOCK_SIZE];

static bool scope_busy;
static uint32_t scope_baud;
static uint8_t scope_rx[SCOPE_TEXT_MAX];
static size_t scope_rx_size;
static uint32_t scope_rx_errors;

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

// ---- обмен UART: печать принятого ----

// байты подряд, непечатные (isprint() == 0) — точкой
static void print_bytes(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        uint8_t byte = data[i];

        if (isprint(byte))
        {
            putchar(byte);
        }
        else
        {
            putchar('.');
        }
    }
}

// err: none или err: и через пробел FE, PE, BE, OE по битам признаков
static void print_errors(uint32_t errors)
{
    if (errors == 0)
    {
        printf(" err: none");
        return;
    }

    printf(" err:");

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

// rx: <принятое> <признаки>, например rx: ping err: none
static void print_echo(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("rx: ");
    print_bytes(data, size);
    print_errors(errors);
    printf("\n");
}

// ---- паспорт и время ----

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

// ---- профилирование ----

// все секундомеры разом
static void cmd_profiling(const command_t *command)
{
#if PROFILING_ENABLED
    for (size_t i = 0; i < PROFILING_STOPWATCH_COUNT; i++)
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

// ---- расчёт π ----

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
        uint64_t spent_us = 0;

        if (pi_task_get_result(&value, &spent_us))
        {
            printf("pi: %.9f in %llu ms\n",
                   value, (unsigned long long)(spent_us / 1000));
        }

        break;
    }
    }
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
    }
}

// ---- команды UART ----

// аргумент internal или pins
static void cmd_loop(const command_t *command)
{
    if (command->argc == 1 && strcmp(command->argv[0], "internal") == 0)
    {
        platform_uart_loop_set(true);
        printf("loop: internal\n");
        return;
    }

    if (command->argc == 1 && strcmp(command->argv[0], "pins") == 0)
    {
        platform_uart_loop_set(false);
        printf("loop: pins\n");
        return;
    }

    printf("error: usage loop internal|pins\n");
}

// общая проверка строки-аргумента для echo и link
static bool text_check(const command_t *command)
{
    if (command->argc != 1)
    {
        printf("error: usage echo <text>\n");
        return false;
    }

    if (strlen(command->argv[0]) > ECHO_TEXT_MAX)
    {
        printf("error: text longer than 32\n");
        return false;
    }

    return true;
}

static void cmd_echo(const command_t *command)
{
    if (!text_check(command))
    {
        return;
    }

    const char *text = command->argv[0];

    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART0,
                         (const uint8_t *)text, strlen(text), print_echo))
    {
        printf("error: uart is busy\n");
    }
}

// строка команды text: ровно 32 символа, столько же мест в очереди приёма
static const char text_line[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";

// 1->0: <принятое> <признаки>
static void print_link_back(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("1->0: ");
    print_bytes(data, size);
    print_errors(errors);
    printf("\n");
}

// 0->1: <принятое> <признаки>, затем обмен обратно.
// Задача уже в состоянии IDLE, когда вызывает функцию,
// поэтому второй обмен она принимает сразу
static void print_link_forth(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("0->1: ");
    print_bytes(data, size);
    print_errors(errors);
    printf("\n");

    uart_task_start(PLATFORM_UART1, PLATFORM_UART0, data, size, print_link_back);
}

static void cmd_link(const command_t *command)
{
    if (!text_check(command))
    {
        return;
    }

    const char *text = command->argv[0];

    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART1,
                         (const uint8_t *)text, strlen(text), print_link_forth))
    {
        printf("error: uart is busy\n");
    }
}

// целое число со знаком из аргумента: strtol(), а не parse_u32()
static void cmd_baud_shift(const command_t *command)
{
    if (command->argc != 1)
    {
        printf("error: usage baud_shift <percent>\n");
        return;
    }

    errno = 0;
    char *end = NULL;
    long percent = strtol(command->argv[0], &end, 10);

    if (end == command->argv[0] || *end != '\0' || errno == ERANGE)
    {
        printf("error: usage baud_shift <percent>\n");
        return;
    }

    if (percent < -50 || percent > 50)
    {
        printf("error: percent must be -50..50\n");
        return;
    }

    // скорость UART1 = 115200 * (100 + процент) / 100; UART0 остаётся на месте
    uint32_t baud = 115200u * (100u + (uint32_t)percent) / 100u;
    uint32_t actual = platform_uart_baud_set(PLATFORM_UART1, baud);

    printf("baud_shift: uart1 %u baud\n", (unsigned)actual);
}

// text: <число байтов> chars <принятое> <признаки>
static void print_text(const uint8_t *data, size_t size, uint32_t errors)
{
    printf("text: %u chars ", (unsigned)size);
    print_bytes(data, size);
    print_errors(errors);
    printf("\n");
}

// обмен UART1 → UART0
static void cmd_text(const command_t *command)
{
    if (!uart_task_start(PLATFORM_UART1, PLATFORM_UART0,
                         (const uint8_t *)text_line, sizeof(text_line) - 1, print_text))
    {
        printf("error: uart is busy\n");
    }
}

// выбор значения по слову
static bool parity_from_word(const char *word, platform_parity_t *parity)
{
    if (strcmp(word, "none") == 0)
    {
        *parity = PLATFORM_PARITY_NONE;
        return true;
    }

    if (strcmp(word, "even") == 0)
    {
        *parity = PLATFORM_PARITY_EVEN;
        return true;
    }

    if (strcmp(word, "odd") == 0)
    {
        *parity = PLATFORM_PARITY_ODD;
        return true;
    }

    return false;
}

static void cmd_parity(const command_t *command)
{
    platform_parity_t parity0;
    platform_parity_t parity1;
    static const char *names[] = { "none", "even", "odd" };

    // первый аргумент — UART0, приёмник text; второй — UART1, передатчик text
    if (command->argc != 2 ||
        !parity_from_word(command->argv[0], &parity0) ||
        !parity_from_word(command->argv[1], &parity1))
    {
        printf("error: usage parity none|even|odd none|even|odd\n");
        return;
    }

    platform_uart_parity_set(PLATFORM_UART0, parity0);
    platform_uart_parity_set(PLATFORM_UART1, parity1);

    printf("parity: uart0 %s, uart1 %s\n", names[parity0], names[parity1]);
}

// флаг режима для print_block: poll или irq
static bool poll_block;

// прерывание приёма запретить; match — байты есть и совпадают
// с началом блока; ответ: block <irq|poll>: <принято>/64 <match|mismatch>, <признаки>
static void print_block(const uint8_t *data, size_t size, uint32_t errors)
{
    // приём кончился, обработчик больше не нужен
    platform_uart_rx_irq_set(false);

    bool match = size == BLOCK_SIZE && memcmp(data, block_data, BLOCK_SIZE) == 0;

    printf("block %s: %u/64 %s",
           poll_block ? "poll" : "irq",
           (unsigned)size,
           match ? "match" : "mismatch");
    print_errors(errors);
    printf("\n");
}



static void cmd_block(const command_t *command)
{
    if (command->argc != 1 ||
        (strcmp(command->argv[0], "irq") != 0 && strcmp(command->argv[0], "poll") != 0))
    {
        printf("error: usage block irq|poll\n");
        return;
    }

    // каждый байт равен своему номеру, от 0 до 63
    for (size_t i = 0; i < BLOCK_SIZE; i++)
    {
        block_data[i] = (uint8_t)i;
    }

    poll_block = strcmp(command->argv[0], "poll") == 0;

    // запустить обмен UART1 → UART0; очистка приёмника происходит
    // внутри uart_task_start(), поэтому прерывание включаем после неё
    if (!uart_task_start(PLATFORM_UART1, PLATFORM_UART0, block_data, BLOCK_SIZE, print_block))
    {
        printf("error: uart is busy\n");
        return;
    }

    // при poll прерывание остаётся выключенным — очередь приёма читает
    // только задача после конца передачи, и половина блока теряется
    if (!poll_block)
    {
        platform_uart_rx_irq_set(true);
    }
}

// запомнить принятое UART1 и признаки ошибок. Печатать здесь нельзя:
// передача кончается раньше захвата, ответ печатает функция блока
static void print_scope_rx(const uint8_t *data, size_t size, uint32_t errors)
{
    if (size > SCOPE_TEXT_MAX)
    {
        size = SCOPE_TEXT_MAX;
    }

    memcpy(scope_rx, data, size);
    scope_rx_size = size;
    scope_rx_errors = errors;
}

// печатается, когда захват кончился: передача давно в буфере задачи обмена
static void print_scope(const uint16_t *samples, size_t count)
{
    scope_busy = false;

    platform_adc_one_shot();
    platform_uart_baud_set(PLATFORM_UART0, 115200);
    platform_uart_baud_set(PLATFORM_UART1, 115200);

    printf("scope: %u samples, %u Hz, %u baud, uart1 ",
           (unsigned)count, PLATFORM_SAMPLE_RATE_HZ, (unsigned)scope_baud);
    print_bytes(scope_rx, scope_rx_size);
    print_errors(scope_rx_errors);
    printf("\n");

    for (size_t i = 0; i < count; i++)
    {
        printf("%u", samples[i]);

        if ((i + 1) % 16 == 0 || i + 1 == count)
        {
            printf("\n");
        }
        else
        {
            printf(" ");
        }
    }

    printf("scope: end\n");
}


static void cmd_scope(const command_t *command)
{
    uint32_t baud;

    if (command->argc != 2 || !parse_u32(command->argv[0], &baud) ||
        baud < SCOPE_BAUD_MIN || baud > 115200)
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }

    size_t text_size = strlen(command->argv[1]);

    if (text_size == 0 || text_size > SCOPE_TEXT_MAX)
    {
        printf("error: usage scope <baud> <text>\n");
        return;
    }

    // сначала захват: на графике нужен уровень покоя до старт-бита
    if (!block_task_start(print_scope))
    {
        printf("error: adc busy\n");
        return;
    }

    scope_busy = true;
    scope_baud = baud;

    // скорость обоим модулям: линия меняется, пока оба молчат
    platform_uart_baud_set(PLATFORM_UART0, baud);
    platform_uart_baud_set(PLATFORM_UART1, baud);

    // передача должна кончиться раньше захвата — на 9600 четыре символа
    // и пауза задачи обмена умещаются в 8,2 мс блока
    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART1,
                         (const uint8_t *)command->argv[1], text_size, print_scope_rx))
    {
        // обмен не принят: скорости возвращаем сразу,
        // захват дойдёт до конца и напечатает покой
        platform_uart_baud_set(PLATFORM_UART0, 115200);
        platform_uart_baud_set(PLATFORM_UART1, 115200);
        printf("error: uart is busy\n");
    }
}
// ---- таблица команд ----

// без static: api.c ссылается на неё через extern из api.h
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
    { "link",             "text from UART0 to UART1 and back: link <text>",     cmd_link },
    { "baud_shift",       "shift UART1 baud rate: baud_shift <percent>",        cmd_baud_shift },
    { "text",             "32 characters from UART1 to UART0",                  cmd_text },
    { "parity",           "parity of UART0 and UART1: parity <rx> <tx>",        cmd_parity },
    { "block",            "64 bytes from UART1 to UART0: block irq|poll",       cmd_block },
    { "scope",             "UART0 line on ADC: scope <baud> <text>",            cmd_scope },

};

// счётчик — переменная, а не макрос: так его ждёт api.c через extern.
// В файле ниже ничего больше нет: разбор команды живёт в api.c
const size_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
