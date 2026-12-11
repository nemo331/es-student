#include "api-parser/api-parser.h"

#include <string.h>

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
