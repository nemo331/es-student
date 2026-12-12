#include "api-parser/api-parser.h"

#include <string.h>

// разбор координаты: беззнаковое десятичное число
static bool coordinate(const char *text, uint16_t *value)
{
    uint32_t result = 0;

    if (text[0] == '\0')
        return false;

    for (int i = 0; text[i] != '\0'; i++)
    {
        if (text[i] < '0' || text[i] > '9')
            return false;

        result = result * 10 + (uint32_t)(text[i] - '0');
        if (result > UINT16_MAX)
            return false;
    }

    *value = (uint16_t)result;
    return true;
}

// разбор цвета 0xRRGGBB: префикс и шесть шестнадцатеричных цифр
static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

static bool read_color(const char *text, display_mif_color_t *rgb)
{
    if (strlen(text) != 8 || text[0] != '0' || text[1] != 'x')
        return false;

    uint32_t value = 0;

    for (int i = 2; i < 8; i++)
    {
        int digit = hex_digit(text[i]);
        if (digit < 0)
            return false;

        value = value * 16 + (uint32_t)digit;
    }

    *rgb = value;
    return true;
}

bool api_parse_backlight(const command_t *command, bool *enabled)
{
    if (command->argc != 1)
        return false;

    const char *arg = command->argv[0];
    if (strcmp(arg, "0") != 0 && strcmp(arg, "1") != 0)
        return false;

    *enabled = arg[0] == '1';
    return true;
}

bool api_parse_screen(const command_t *command, display_mif_color_t *rgb)
{
    if (command->argc != 1)
        return false;

    return read_color(command->argv[0], rgb);
}

bool api_parse_pixel(const command_t *command, uint16_t *x, uint16_t *y,
                     display_mif_color_t *rgb)
{
    if (command->argc != 3)
        return false;

    if (!coordinate(command->argv[0], x))
        return false;

    if (!coordinate(command->argv[1], y))
        return false;

    return read_color(command->argv[2], rgb);
}

bool api_parse_shape(const command_t *command, uint16_t *x, uint16_t *y,
                     uint16_t *a, uint16_t *b, display_mif_color_t *rgb)
{
    if (command->argc != 5)
        return false;

    if (!coordinate(command->argv[0], x))
        return false;

    if (!coordinate(command->argv[1], y))
        return false;

    if (!coordinate(command->argv[2], a))
        return false;

    if (!coordinate(command->argv[3], b))
        return false;

    return read_color(command->argv[4], rgb);
}

bool api_parse_text(const command_t *command, uint16_t *x, uint16_t *y,
                    display_mif_color_t *fg, display_mif_color_t *bg,
                    const char **text)
{
    if (command->argc != 5)
        return false;

    if (!coordinate(command->argv[0], x))
        return false;

    if (!coordinate(command->argv[1], y))
        return false;

    if (!read_color(command->argv[2], fg))
        return false;

    if (!read_color(command->argv[3], bg))
        return false;

    *text = command->argv[4];
    return true;
}
