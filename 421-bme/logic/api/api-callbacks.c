#include "api/api-commands.h"
#include "bme280-driver.h"
#include "platform/platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

// экземпляр датчика живёт здесь; не указанные поля получили нули,
// поэтому _init изначально сброшен
static platform_bme_bus_t bus = {.address = 0x76};
static bme280_t sensor = {
    .interface = &bus,
    .read = platform_bme_read,
    .write = platform_bme_write,
    .time_us = platform_time_us,
    .log = platform_bme_log,
};


// ---- разбор аргументов ----

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static bool read_byte(const char *text, uint8_t *byte)
{
    if (strlen(text) != 4 || text[0] != '0' || text[1] != 'x')
        return false;

    int high = hex_digit(text[2]);
    int low = hex_digit(text[3]);
    if (high < 0 || low < 0)
        return false;

    *byte = (uint8_t)(high * 16 + low);
    return true;
}

// десятичное число с пределом; strtoul принимает минус,
// поэтому знак отвергаем заранее
static bool read_decimal(const char *text, uint32_t max, uint32_t *value)
{
    if (*text == '+' || *text == '-')
        return false;

    char *end;
    errno = 0;
    unsigned long result = strtoul(text, &end, 10);
    if (end == text || *end != '\0' || errno == ERANGE || result > max)
        return false;

    *value = (uint32_t)result;
    return true;
}

static const char *status_name(bme280_status_t status)
{
    // назначение по индексу: порядок строк не зависит от порядка в перечислении
    static const char *const names[] = {
        [BME280_OK] = "BME280_OK",
        [BME280_BAD_ARGUMENT] = "BME280_BAD_ARGUMENT",
        [BME280_IO_ERROR] = "BME280_IO_ERROR",
        [BME280_WRONG_DEVICE] = "BME280_WRONG_DEVICE",
        [BME280_TIMEOUT] = "BME280_TIMEOUT",
        [BME280_UNIMPLEMENTED] = "BME280_UNIMPLEMENTED",
        [BME280_NOT_INITIALIZED] = "BME280_NOT_INITIALIZED",
    };
    return names[status];
}

// ---- команды ----

static void cmd_help(const command_t *command)
{
    (void)command;
}

static void bme_init(const command_t *command)
{
    uint8_t address = bus.address;

    if (command->argc == 1)
    {
        if (!read_byte(command->argv[0], &address) ||
            (address != 0x76 && address != 0x77))
        {
            puts(status_name(BME280_BAD_ARGUMENT));
            return;
        }
    }
    else if (command->argc > 1)
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }

    // без аргументов берётся последний сохранённый адрес
    bus.address = address;

    puts(status_name(bme280_init(&sensor)));
}

static void bme_id(const command_t *command)
{
    if (command->argc != 0)
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }

    puts(status_name(bme280_check_id(&sensor)));
}

static void read_regs(const command_t *command)
{
    uint8_t reg;
    uint32_t length;

    if (command->argc != 2 || !read_byte(command->argv[0], &reg) ||
        !read_decimal(command->argv[1], 256 - reg, &length) || length == 0)
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }

    uint8_t buffer[256];
    bme280_status_t status = bme280_read_reg(&sensor, reg, buffer, length);

    // имя статуса без перевода строки, байты добавляются за ним
    printf("%s", status_name(status));

    if (status == BME280_OK)
    {
        for (uint32_t i = 0; i < length; i++)
        {
            printf(" 0x%02X", buffer[i]);
        }
    }

    puts("");
}

static void write_reg(const command_t *command)
{
    uint8_t reg, value;
    if (command->argc != 2 || !read_byte(command->argv[0], &reg) ||
        !read_byte(command->argv[1], &value))
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }

    puts(status_name(bme280_write_reg(&sensor, reg, value)));
}

static void bme_raw(const command_t *command)
{
    if (command->argc != 0)
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }

    bme280_raw_t raw;
    bme280_status_t status = bme280_measure_raw(&sensor, &raw);

    printf("%s", status_name(status));
    if (status == BME280_OK)
    {
        // порядок печати: температура, давление, влажность
        printf(" %" PRIu32 " %" PRIu32 " %" PRIu32,
               raw.temperature, raw.pressure, (uint32_t)raw.humidity);
    }
    puts("");

}

// печать результата: знак температуры отдельно, иначе от −1 до 0 °C минус потеряется
static void print_sample(bme280_status_t status, const bme280_sample_t *sample)
{
    printf("%s", status_name(status));
    if (status == BME280_OK)
    {
        int32_t t = sample->temperature_centi_c;
        uint32_t magnitude = (uint32_t)(t < 0 ? -(int64_t)t : t);
        uint32_t h = sample->humidity_milli_pct;

        printf(" %s%" PRIu32 ".%02" PRIu32 " °C, %" PRIu32
               " Pa, %" PRIu32 ".%03" PRIu32 " %%RH",
               t < 0 ? "-" : "", magnitude / 100, magnitude % 100,
               sample->pressure_pa, h / 1000, h % 1000);
    }

    puts("");
}

static void measure(const command_t *command)
{
    if (command->argc != 0)
    {
        print_sample(BME280_BAD_ARGUMENT, NULL);
        return;
    }

    bme280_sample_t sample;
    print_sample(bme280_measure(&sensor, &sample), &sample);
}


// ---- таблица команд ----

const api_command_t api_commands[] = {
    { "help",          "list of commands",             cmd_help },
    {"bme_init", "[address]", bme_init},
    {"bme_id", "check chip ID", bme_id},
    {"read_regs", "<register> <count>", read_regs},
    {"write_reg", "<register> <value>", write_reg},
    {"bme_raw", "raw T, P and H", bme_raw},
    {"measure", "T, P and H", measure},

};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
