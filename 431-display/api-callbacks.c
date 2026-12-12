#include "api/api-commands.h"
#include "api-callbacks.h"
#include "api-parser/api-parser.h"

#include "display/display.h"
#include "display/display-geometry.h"
#include "middleware/middleware.h"

#include <stdio.h>
#include "display/display-text.h"   // рядом с остальными include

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

static void pixel_command(const command_t *command)
{
    uint16_t x;
    uint16_t y;
    display_mif_color_t rgb;

    if (!api_parse_pixel(command, &x, &y, &rgb))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

        if (!display_pixel(display, x, y, rgb))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK");
}

static void line_command(const command_t *command)
{
    uint16_t x;
    uint16_t y;
    uint16_t end_x;
    uint16_t end_y;
    display_mif_color_t rgb;

    if (!api_parse_shape(command, &x, &y, &end_x, &end_y, &rgb))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    if (!display_line(display, x, y, end_x, end_y, rgb))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK");
}

// контур как образец обработчика: сначала аргументы, затем доступность
// дисплея и рисование; сбой заливки — ERR_DISPLAY
static void rect_command(const command_t *command)
{
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    display_mif_color_t rgb;

    if (!api_parse_shape(command, &x, &y, &width, &height, &rgb))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    if (!display_rect(display, x, y, width, height, rgb))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK");
}

static void frect_command(const command_t *command)
{
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    display_mif_color_t rgb;

    if (!api_parse_shape(command, &x, &y, &width, &height, &rgb))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    if (!display_frect(display, x, y, width, height, rgb))
    {
        puts("ERR_DISPLAY");
        return;
    }

    puts("OK");
}

static void text_command(const command_t *command)
{
    uint16_t x;
    uint16_t y;
    display_mif_color_t fg;
    display_mif_color_t bg;
    const char *text;

    if (!api_parse_text(command, &x, &y, &fg, &bg, &text))
    {
        puts("ERR_ARGS");
        return;
    }

    if (display == NULL)
    {
        puts("ERR_DISPLAY");
        return;
    }

    if (!disp_text(display, x, y, fg, bg, text))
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
    {"disp_px", "<x> <y> <0xRRGGBB>", pixel_command},
    {"disp_line", "<x1> <y1> <x2> <y2> <0xRRGGBB>", line_command},
    {"disp_rect", "<x> <y> <w> <h> <0xRRGGBB>", rect_command},
    {"disp_frect", "<x> <y> <w> <h> <0xRRGGBB>", frect_command},
    {"disp_text", "<x> <y> <fg> <bg> <text>", text_command},

};

const uint32_t api_command_count = sizeof api_commands / sizeof api_commands[0];
