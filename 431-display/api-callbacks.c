#include "api/api-commands.h"
#include "api-callbacks.h"
#include "api-parser/api-parser.h"

#include "display/display.h"
#include "middleware/middleware.h"

#include <stdio.h>

static const ili9341_driver_t *ili9341 = NULL;
static const display_mif_t *display = NULL;

bool api_init(void *context)
{
    if (context == NULL)
    {
        return false;
    }

    const middleware_t *middleware = context;
    ili9341 = &middleware->ili9341;

    // указатель на интерфейс дисплея сохраняется только после
    // успешной проверки шины
    if (!ili9341_bus_test(ili9341))
    {
        return false;
    }

    display = &middleware->display;
    return true;
}

static void version_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    puts("OK 431-display");
}

static void test_bus_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    if (!ili9341_bus_test(ili9341))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK MADCTL 0x48 0xA8 RESTORED");
}

static void read_id_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    uint16_t id;

    if (!ili9341_read_id(ili9341, &id))
    {
        puts("ERR_DISPLAY");
        return;
    }

    printf("OK ID 0x%04X\n", (unsigned)id);
}

static void size_command(const command_t *command)
{
    if (command->argc != 0)
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    printf("OK %u %u\n", (unsigned)display->width, (unsigned)display->height);
}

static void backlight_command(const command_t *command)
{
    bool enabled;

    if (!api_parse_backlight(command, &enabled))
    {
        puts("ERR_ARGS");
        return;
    }

    ili9341_set_backlight(ili9341, enabled);
    puts("OK");
}

static void screen_command(const command_t *command)
{
    display_mif_color_t rgb;

    // сначала аргументы, затем доступность дисплея
    if (!api_parse_screen(command, &rgb))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    if (!display_screen(display, rgb))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK");
}

const api_command_t api_commands[] = {
    {"version", "show firmware name", version_command},
    {"disp_test_bus", "check SPI connection", test_bus_command},
    {"disp_id", "read controller ID", read_id_command},
    {"disp_size", "screen size", size_command},
    {"disp_backlight", "<0|1>", backlight_command},
    {"disp_screen", "<0xRRGGBB>", screen_command},
};

const uint32_t api_command_count = sizeof api_commands / sizeof api_commands[0];
