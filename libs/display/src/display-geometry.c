#include "display/display.h"
#include "display/display-geometry.h"

// одна точка занимает одну ячейку: проверяем границы, затем заливаем
bool display_pixel(const display_mif_t *display, uint16_t x, uint16_t y,
                   display_mif_color_t color)
{
    if (!display_contains(display, x, y, 1, 1))
        return false;

    return display->fill(display->context, x, y, 1, 1, color);
}

// отрезок: после проверки концов алгоритм выбирает, когда продвинуть
// точку по X и по Y; обе конечные точки включены
bool display_line(const display_mif_t *display, uint16_t x0, uint16_t y0,
                  uint16_t x1, uint16_t y1, display_mif_color_t color)
{
    if (!display_contains(display, x0, y0, 1, 1) ||
        !display_contains(display, x1, y1, 1, 1))
        return false;

    int x = x0;
    int y = y0;
    int dx = (int)x1 - (int)x0;
    int dy = (int)y1 - (int)y0;
    int step_x = dx >= 0 ? 1 : -1;
    int step_y = dy >= 0 ? 1 : -1;

    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;

    int error = dx - dy;

    while (1)
    {
        if (!display->fill(display->context, (uint16_t)x, (uint16_t)y, 1, 1, color))
            return false;

        if (x == (int)x1 && y == (int)y1)
            break;

        const int doubled = error * 2;

        if (doubled > -dy)
        {
            error -= dy;
            x += step_x;
        }
        if (doubled < dx)
        {
            error += dx;
            y += step_y;
        }
    }

    return true;
}

// контур: две горизонтальные и две вертикальные заливки шириной в одну
// точку; углы исключены из вертикальных сторон — их уже нарисовали
// горизонтальные; при ширине или высоте в одну точку достаточно одной заливки
bool display_rect(const display_mif_t *display, uint16_t x, uint16_t y,
                  uint16_t width, uint16_t height, display_mif_color_t color)
{
    if (!display_contains(display, x, y, width, height))
        return false;

    if (width == 1)
        return display->fill(display->context, x, y, 1, height, color);

    if (height == 1)
        return display->fill(display->context, x, y, width, 1, color);

    if (!display->fill(display->context, x, y, width, 1, color))
        return false;

    if (!display->fill(display->context, x, y + height - 1, width, 1, color))
        return false;

    if (!display->fill(display->context, x, y + 1, 1, height - 2, color))
        return false;

    return display->fill(display->context, x + width - 1, y + 1, 1, height - 2,
                         color);
}

// залитый прямоугольник: проверяем всю область до первой записи
bool display_frect(const display_mif_t *display, uint16_t x, uint16_t y,
                   uint16_t width, uint16_t height, display_mif_color_t color)
{
    if (!display_contains(display, x, y, width, height))
        return false;

    return display->fill(display->context, x, y, width, height, color);
}
