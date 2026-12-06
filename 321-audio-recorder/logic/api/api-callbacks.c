#include "api/api.h"
#include "api/api-commands.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "device/device.h"
#include "profiling/profiling.h"
#include "systime/systime.h"
#include "platform/platform.h"
#include "telemetry-task/telemetry-task.h"
#include "stream-task/stream-task.h"

#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "block-task/block-task.h"
#include "firmware.h"
#include <math.h>

// период телеметрии по умолчанию
#define TELEMETRY_DEFAULT_PERIOD_MS 100

// минимальный период захвата, микросекунды
#define CAPTURE_MIN_PERIOD_US 10

// кодов в одной строке cap_dump
#define CAP_PRINT_PER_LINE 16

// период индикатора записи во время потока
#define STREAM_BLINK_PERIOD_MS 250

// наибольший таймаут сторожевого таймера RP2040 (RP2040-E1);
// тот же предел знает platform
#define WATCHDOG_MAX_MS 8388

// окно mic_level по умолчанию, мс
#define MIC_DEFAULT_WINDOW_MS 100

// частота потока микрофона: из неё считаются отсчёты окон mic_*
#define MIC_SAMPLE_RATE_HZ 44100

// наибольшее число отсчётов окна: буфер захвата
#define MIC_WINDOW_MAX_SAMPLES 8192

// захват уже запускали: для ответа error: no capture на cap_dump
static bool capture_was_started;

// разбирает десятичное число: только цифры, от 0 до 4 294 967 295.
// Знак, посторонние символы и переполнение — ошибка записи
static bool parse_u32(const char *text, uint32_t *value)
{
    if (text == NULL || *text == '\0')
    {
        return false;
    }

    // только цифры: strtoul сам принимает знак и пробелы, а этого нельзя
    for (const char *p = text; *p != '\0'; p++)
    {
        if (*p < '0' || *p > '9')
        {
            return false;
        }
    }

    errno = 0;
    char *end = NULL;
    unsigned long number = strtoul(text, &end, 10);

    // переполнение: число не влезло в unsigned long
    if (errno == ERANGE)
    {
        return false;
    }

    *value = (uint32_t)number;
    return true;
}

// ---- обработчики ----

static void cmd_info(const command_t *command)
{
    (void)command;

    device_info_t info;
    device_get_info(&info);

    // восемь строк в порядке таблицы приложения Б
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
    (void)command;
    printf("uptime: %llu ms\n", (unsigned long long)systime_ms());
}

// ---- команды светодиода: единый формат ответа ----

// имя состояния для ответа
static const char *led_state_name(led_state_t state)
{
    switch (state)
    {
    case LED_STATE_OFF:
        return "off";

    case LED_STATE_ON:
        return "on";

    case LED_STATE_BLINK:
        return "blink";
    }

    return "?";
}

// печатает состояние светодиода: led: <состояние>, period <N> ms
static void print_led(void)
{
    printf("led: %s, period %u ms\n",
           led_state_name(led_task_get_state()),
           (unsigned)led_task_get_period_ms());
}

static void cmd_led_enable(const command_t *command)
{
    (void)command;

    led_task_set_state(LED_STATE_ON);
    print_led();
}

static void cmd_led_disable(const command_t *command)
{
    (void)command;

    led_task_set_state(LED_STATE_OFF);
    print_led();
}

static void cmd_led_blink(const command_t *command)
{
    (void)command;

    led_task_set_state(LED_STATE_BLINK);
    print_led();
}

static void cmd_led_period(const command_t *command)
{
    // период в миллисекундах — обязательный аргумент
    if (command->argc != 1)
    {
        printf("error: usage led_period <period_ms>\n");
        return;
    }

    uint32_t period;

    if (!parse_u32(command->argv[0], &period))
    {
        // знак, посторонние символы или переполнение — ошибка записи
        printf("error: usage led_period <period_ms>\n");
        return;
    }

    if (period == 0)
    {
        printf("error: period_ms must be greater than 0\n");
        return;
    }

    led_task_set_period_ms(period);
    print_led();
}

// ---- команда кнопки ----

static void cmd_button(const command_t *command)
{
    (void)command;
    printf("button: %s, presses %u\n",
           button_task_is_pressed() ? "pressed" : "released",
           (unsigned)button_task_get_press_count());
}

// ---- команды расчёта π ----

static void cmd_pi_start(const command_t *command)
{
    // число членов ряда — необязательный аргумент; argc считает только
    // аргументы, имя команды в них не входит
    uint32_t terms = PI_TASK_DEFAULT_TERMS;

    if (command->argc > 1)
    {
        printf("error: usage pi_start [<terms>]\n");
        return;
    }

    if (command->argc == 1)
    {
        if (!parse_u32(command->argv[0], &terms))
        {
            printf("error: usage pi_start [<terms>]\n");
            return;
        }

        if (terms == 0)
        {
            printf("error: terms must be greater than 0\n");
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
    (void)command;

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
        double result;
        uint64_t elapsed_us;

        if (pi_task_get_result(&result, &elapsed_us))
        {
            printf("pi: %.9f in %llu ms\n",
                   result,
                   (unsigned long long)(elapsed_us / 1000));
        }
        break;
    }
    }
}

// ---- команды телеметрии ----

static void cmd_tm_start(const command_t *command)
{
    // пока АЦП занят, телеметрию не запускать
    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }

    // период — необязательный аргумент
    uint32_t period = TELEMETRY_DEFAULT_PERIOD_MS;

    if (command->argc > 1)
    {
        printf("error: usage tm_start [<period_ms>]\n");
        return;
    }

    if (command->argc == 1 && !parse_u32(command->argv[0], &period))
    {
        printf("error: usage tm_start [<period_ms>]\n");
        return;
    }

    // период отклоняет сама задача — проверка принадлежит ей
    if (!telemetry_task_start(period))
    {
        printf("error: period_ms must be at least 10\n");
        return;
    }

    printf("telemetry: started, period %u ms\n",
           (unsigned)telemetry_task_get_period_ms());
}

static void cmd_tm_stop(const command_t *command)
{
    (void)command;

    telemetry_task_stop();
    printf("telemetry: stopped\n");
}

// печатает запись телеметрии: tm: <время> <напряжение> <температура>
void api_print_telemetry(const telemetry_record_t *record)
{
    printf("tm: %llu %.3f %.1f\n",
           (unsigned long long)record->time_us,
           (double)record->voltage_v,
           (double)record->temp_c);
}

// ---- команды измерений ----

// напряжение на GP26 у platform, ответ voltage: <напряжение> V
static void cmd_get_voltage(const command_t *command)
{
    (void)command;

    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }

    printf("voltage: %.3f V\n", platform_voltage_read());
}

// температура кристалла у platform, ответ temp: <температура> C
static void cmd_get_temp(const command_t *command)
{
    (void)command;

    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }

    printf("temp: %.1f C\n", platform_temp_read());
}

// ---- команды заряда RC-цепи ----

// заряд RC-цепи у platform, ответ charge: on | off
static void cmd_charge_on(const command_t *command)
{
    (void)command;

    platform_charge_set(true);
    printf("charge: on\n");
}

static void cmd_charge_off(const command_t *command)
{
    (void)command;

    platform_charge_set(false);
    printf("charge: off\n");
}

// ---- команды мигания по будильнику ----

static void cmd_timer_blink_start(const command_t *command)
{
    // период в миллисекундах — обязательный аргумент
    if (command->argc != 1)
    {
        printf("error: usage timer_blink_start <period_ms>\n");
        return;
    }

    uint32_t period;

    if (!parse_u32(command->argv[0], &period))
    {
        printf("error: usage timer_blink_start <period_ms>\n");
        return;
    }

    // период отклоняет сам platform
    if (!platform_blink_start(period))
    {
        printf("error: period_ms must be 10..60000\n");
        return;
    }

    // светодиод теперь мигает по будильнику; чтобы задача светодиода
    // не спорила с ним, переводим её в состояние «выключен»
    led_task_set_state(LED_STATE_OFF);

    printf("timer_blink: started, period %u ms\n", (unsigned)period);
}

static void cmd_timer_blink_stop(const command_t *command)
{
    (void)command;

    uint32_t toggles = platform_blink_stop();
    printf("timer_blink: stopped, %u toggles\n", (unsigned)toggles);
}

// ---- команды захвата ----

static void cmd_cap_start(const command_t *command)
{
    // аргументов не два или не числа — ошибка записи
    if (command->argc != 2)
    {
        printf("error: usage cap_start <N> <period_us>\n");
        return;
    }

    uint32_t count;
    uint32_t period_us;

    if (!parse_u32(command->argv[0], &count) || !parse_u32(command->argv[1], &period_us))
    {
        printf("error: usage cap_start <N> <period_us>\n");
        return;
    }

    if (count == 0 || count > PLATFORM_CAPTURE_MAX || period_us < CAPTURE_MIN_PERIOD_US)
    {
        printf("error: N must be 1..%u, period_us at least %u\n",
               (unsigned)PLATFORM_CAPTURE_MAX, (unsigned)CAPTURE_MIN_PERIOD_US);
        return;
    }

    // cap_start не запускается и во время телеметрии
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN || !platform_capture_start(count, period_us))
    {
        printf("error: adc busy\n");
        return;
    }

    capture_was_started = true;

    printf("capture: started, %u samples, period %u us\n", (unsigned)count, (unsigned)period_us);
}

static void cmd_cap_dump(const command_t *command)
{
    (void)command;

    if (!capture_was_started)
    {
        printf("error: no capture\n");
        return;
    }

    platform_capture_t capture;
    platform_capture_get(&capture);

    // первой строкой интервалы и доля обработчика
    printf("capture: %u samples, period %u us, interval %u..%u us, handler %.1f %%\n",
           (unsigned)capture.count,
           (unsigned)capture.period_us,
           (unsigned)capture.min_interval_us,
           (unsigned)capture.max_interval_us,
           (double)capture.handler_percent);

    // затем коды строками cap: по 16
    for (uint32_t i = 0; i < capture.count; i += CAP_PRINT_PER_LINE)
    {
        // в последней строке кодов меньше
        uint32_t in_line = capture.count - i;

        if (in_line > CAP_PRINT_PER_LINE)
        {
            in_line = CAP_PRINT_PER_LINE;
        }

        printf("cap:");

        for (uint32_t j = 0; j < in_line; j++)
        {
            printf(" %u", (unsigned)capture.samples[i + j]);
        }

        printf("\n");
    }
}

// ---- команды захвата блока через DMA и микрофона ----

// запуск захвата, общий для dma_cap, mic_bias и mic_level.
// Проверка телеметрии переехала сюда из cmd_dma_cap(): она нужна всем трём
static bool start_block(uint32_t count, block_task_callback_t on_done)
{
    // идёт телеметрия или задача не приняла захват
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN || !block_task_start(count, on_done))
    {
        printf("error: adc busy\n");
        return false;
    }

    return true;
}

// наименьший, наибольший и средний код блока
static void print_dma_cap(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    uint16_t min_code = 4095;
    uint16_t max_code = 0;
    uint32_t sum = 0;

    for (uint32_t i = 0; i < count; i++)
    {
        uint16_t code = samples[i];

        if (code < min_code)
        {
            min_code = code;
        }

        if (code > max_code)
        {
            max_code = code;
        }

        sum += code;
    }

    // расчёт времени захвата, в uint64_t, чтобы не переполнить
    uint64_t expected_us = (uint64_t)count * 1000000 / PLATFORM_SAMPLE_RATE_HZ;

    printf("dma_cap: %u samples in %lu us, expected %llu us, min %u max %u mean %.1f\n",
           (unsigned)count,
           (unsigned long)time_us,
           (unsigned long long)expected_us,
           (unsigned)min_code,
           (unsigned)max_code,
           (double)((float)sum / count));
}

static void cmd_dma_cap(const command_t *command)
{
    // аргумент не один или не число — ошибка записи
    if (command->argc != 1)
    {
        printf("error: usage dma_cap <N>\n");
        return;
    }

    uint32_t count;

    if (!parse_u32(command->argv[0], &count))
    {
        printf("error: usage dma_cap <N>\n");
        return;
    }

    if (count == 0 || count > PLATFORM_BLOCK_MAX)
    {
        printf("error: N must be 1..%u\n", (unsigned)PLATFORM_BLOCK_MAX);
        return;
    }

    // ответ придёт, когда блок будет готов
    start_block(count, print_dma_cap);
}

// среднее и отклонение от среднего в кодах АЦП: среднеквадратичное и наибольшее
static void block_stats(const uint16_t *samples, uint32_t count, float *mean, float *rms, float *peak)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        sum += samples[i];
    }
    int32_t center = (int32_t)(sum / count);

    // в целых числах: в float на 8192 отсчётах ядро считало бы в 24 раза дольше
    uint64_t squares = 0;
    uint32_t largest = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        int32_t deviation = (int32_t)samples[i] - center;
        uint32_t size = deviation < 0 ? -deviation : deviation;
        squares += (uint64_t)(deviation * deviation);
        if (size > largest)
        {
            largest = size;
        }
    }

    *mean = (float)sum / count;
    *rms = sqrtf((float)squares / count);
    *peak = (float)largest;
}

static void print_mic_bias(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    (void)time_us;

    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);

    // среднее блока в вольтах
    printf("mic: bias %.3f V\n", (double)platform_adc_volts(mean));
}

static void print_mic_level(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    (void)time_us;

    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);

    // окно в миллисекундах: отсчёты × 1000 / частота микрофонного потока
    uint32_t window_ms = (uint32_t)((uint64_t)count * 1000 / MIC_SAMPLE_RATE_HZ);

    printf("mic: level %.1f mV rms, peak %.1f mV, %u ms\n",
           (double)(platform_adc_volts(rms) * 1000.0f),
           (double)(platform_adc_volts(peak) * 1000.0f),
           (unsigned)window_ms);
}

static void cmd_mic_bias(const command_t *command)
{
    (void)command;

    // окно mic_bias: 100 мс по 44100 Гц — 4410 отсчётов
    start_block(MIC_SAMPLE_RATE_HZ * MIC_DEFAULT_WINDOW_MS / 1000, print_mic_bias);
}

static void cmd_mic_level(const command_t *command)
{
    // окно — необязательный аргумент, по умолчанию 100 мс
    uint32_t ms = MIC_DEFAULT_WINDOW_MS;

    if (command->argc > 1)
    {
        printf("error: usage mic_level [<ms>]\n");
        return;
    }

    if (command->argc == 1 && !parse_u32(command->argv[0], &ms))
    {
        printf("error: usage mic_level [<ms>]\n");
        return;
    }

    // произведение не влезает в 32 бита, если аргумент большой, — считаем в uint64_t
    uint64_t count = (uint64_t)ms * MIC_SAMPLE_RATE_HZ / 1000;

    if (count == 0 || count > MIC_WINDOW_MAX_SAMPLES)
    {
        printf("error: ms must be 1..185\n");
        return;
    }

    start_block((uint32_t)count, print_mic_level);
}

// ---- команды потока ----

// отправляет кадр: байты заголовка и отсчётов как они лежат в памяти,
// без замены \n на \r\n — в данных такой байт встречается свободно
void api_send_frame(const stream_header_t *header, const uint8_t *data, uint32_t bytes)
{
    platform_write(header, sizeof(*header));
    platform_write(data, bytes);
}

static void cmd_stream_start(const command_t *command)
{
    // разрядность — необязательный аргумент, по умолчанию 16
    uint32_t bits_value = 16;

    if (command->argc > 1)
    {
        printf("error: usage stream_start [8|16]\n");
        return;
    }

    if (command->argc == 1 && (!parse_u32(command->argv[0], &bits_value)
                               || (bits_value != 8 && bits_value != 16)))
    {
        printf("error: usage stream_start [8|16]\n");
        return;
    }

    // идёт телеметрия или задача не начала поток
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN || !stream_task_start((uint8_t)bits_value))
    {
        printf("error: adc busy\n");
        return;
    }

    // индикатор записи: мигание по будильнику, задачу светодиода — в «выключен»
    platform_blink_start(STREAM_BLINK_PERIOD_MS);
    led_task_set_state(LED_STATE_OFF);

    printf("stream: started, 44100 Hz, %u bit\n", (unsigned)bits_value);
}

static void cmd_stream_stop(const command_t *command)
{
    (void)command;

    if (stream_task_get_state() == STREAM_STATE_RUN)
    {
        stream_task_stop();
        platform_blink_stop();
    }

    printf("stream: stopped, %u frames, %u samples, %u overruns\n",
           (unsigned)stream_task_get_frames(),
           (unsigned)stream_task_get_samples(),
           (unsigned)stream_task_get_overruns());
}

// ---- команда тона ----

static void cmd_generate_tone(const command_t *command)
{
    // частота в герцах — обязательный аргумент
    if (command->argc != 1)
    {
        printf("error: usage generate_tone <Hz>\n");
        return;
    }

    uint32_t freq_hz;

    if (!parse_u32(command->argv[0], &freq_hz))
    {
        printf("error: usage generate_tone <Hz>\n");
        return;
    }

    // частоту отклоняет сам platform
    if (!platform_tone_set(freq_hz))
    {
        printf("error: Hz must be 0 or 20..20000\n");
        return;
    }

    if (freq_hz == 0)
    {
        printf("tone: off\n");
    }
    else
    {
        printf("tone: %u Hz\n", (unsigned)freq_hz);
    }
}

// ---- команды сторожевого таймера ----

static void cmd_wdt_enable(const command_t *command)
{
    // таймаут в миллисекундах — обязательный аргумент
    if (command->argc != 1)
    {
        printf("error: usage wdt_enable <timeout_ms>\n");
        return;
    }

    uint32_t timeout_ms;

    if (!parse_u32(command->argv[0], &timeout_ms))
    {
        printf("error: usage wdt_enable <timeout_ms>\n");
        return;
    }

    // таймаут отклоняет сам platform
    if (!platform_watchdog_enable(timeout_ms))
    {
        printf("error: timeout_ms must be 1..%u\n", (unsigned)WATCHDOG_MAX_MS);
        return;
    }

    printf("wdt: enabled, timeout %u ms\n", (unsigned)timeout_ms);
}

static void cmd_hang(const command_t *command)
{
    printf("hang: superloop stopped\n");

    // суперцикл больше не идёт, прерывания приходят как прежде;
    // это то зависание, от которого защищает сторожевой таймер,
    // только вызванное нарочно
    while (1)
    {
    }
}

static void cmd_reset_reason(const command_t *command)
{
    (void)command;

    uint32_t restarts;

    if (platform_watchdog_caused_reset(&restarts))
    {
        printf("reset: watchdog, restarts %u\n", (unsigned)restarts);
    }
    else
    {
        printf("reset: other, restarts %u\n", (unsigned)restarts);
    }
}

// ---- команды профилирования ----

static void cmd_profiling(const command_t *command)
{
    (void)command;

#if PROFILING_ENABLED
    for (uint32_t i = 0; i < PROFILING_STOPWATCH_COUNT; i++)
    {
        profiling_result_t result;

        if (profiling_get(i, &result))
        {
            printf("%-10s count %-10u mean %.2f us  max %u us\n",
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
    (void)command;

#if PROFILING_ENABLED
    profiling_reset();
    printf("profiling reset\n");
#else
    printf("profiling is disabled in this build\n");
#endif
}

// ---- таблица команд ----

static void cmd_help(const command_t *command)
{
    // перечень печатает механизм в api.c, эта запись только для перечня
    (void)command;
}

// справки help и info взяты из примера приложения Б дословно;
// остальные — в том же стиле
const api_command_t api_commands[] = {
    { "help",              "list of commands",               cmd_help },
    { "info",              "device passport",                cmd_info },
    { "uptime",            "time since reset",               cmd_uptime },
    { "led_enable",        "set led to on",                  cmd_led_enable },
    { "led_disable",       "set led to off",                 cmd_led_disable },
    { "led_blink",         "set led to blink",               cmd_led_blink },
    { "led_period",        "set blink period in ms",         cmd_led_period },
    { "button",            "button state and press count",   cmd_button },
    { "pi_start",          "start pi calculation",           cmd_pi_start },
    { "pi",                "pi result or calculation state", cmd_pi },
    { "profiling",         "stopwatch results",              cmd_profiling },
    { "profiling_reset",   "reset stopwatch results",        cmd_profiling_reset },
    { "get_voltage",       "voltage on GP26, ADC input 0",   cmd_get_voltage },
    { "get_temp",          "chip temperature, degrees Celsius", cmd_get_temp },
    { "tm_start",          "start telemetry: tm_start [<period_ms>]", cmd_tm_start },
    { "tm_stop",           "stop telemetry",                 cmd_tm_stop },
    { "charge_on",         "set charge output high",         cmd_charge_on },
    { "charge_off",        "set charge output low",          cmd_charge_off },
    { "timer_blink_start", "blink led by timer: timer_blink_start <period_ms>", cmd_timer_blink_start },
    { "timer_blink_stop",  "stop timer blink, number of toggles", cmd_timer_blink_stop },
    { "cap_start",         "capture ADC samples: cap_start <N> <period_us>", cmd_cap_start },
    { "cap_dump",          "print capture result and samples", cmd_cap_dump },
    { "dma_cap",           "capture block by DMA: dma_cap <N>", cmd_dma_cap },
    { "mic_bias",          "microphone DC offset",           cmd_mic_bias },
    { "mic_level",         "microphone level: mic_level [<ms>]", cmd_mic_level },
    { "stream_start",      "start sample stream: stream_start [8|16]", cmd_stream_start },
    { "stream_stop",       "stop sample stream",             cmd_stream_stop },
    { "generate_tone",     "generate tone on GP20: generate_tone <Hz>", cmd_generate_tone },
    { "wdt_enable",        "enable watchdog: wdt_enable <timeout_ms>", cmd_wdt_enable },
    { "hang",              "stop the superloop on purpose",  cmd_hang },
    { "reset_reason",      "last reset cause and watchdog restarts", cmd_reset_reason },
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
