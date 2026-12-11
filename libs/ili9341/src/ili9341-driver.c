#include "ili9341/ili9341-driver.h"

// коды команд ILI9341 из даташита
enum {
    CMD_SLPOUT = 0x11,   // выход из сна, после команды пауза 120 мс
    CMD_DISPON = 0x29,   // включение вывода изображения
    CMD_CASET = 0x2A,    // диапазон столбцов окна
    CMD_PASET = 0x2B,    // диапазон строк окна
    CMD_RAMWR = 0x2C,    // запись пикселей в память
    CMD_MADCTL = 0x36,   // Memory Access Control, запись
    CMD_RDMADCTL = 0x0B, // чтение регистра ориентации
    CMD_COLMOD = 0x3A,   // формат пикселей
    CMD_RDID4 = 0xD3,    // фиктивный параметр, версия и два байта модели

    RESET_PULSE_MS = 1,    // даташит требует не менее 10 мкс
    RESET_STARTUP_MS = 120 // время выхода из сброса по даташиту
};

// COLMOD 0x55: формат RGB565 — 5 бит красного, 6 зелёного, 5 синего
#define COLMOD_RGB565 0x55

// ориентация по умолчанию, значение из п4.3.1
#define ORIENTATION_DEFAULT 0x48

// пикселей в одной порции записи: 64 цвета — 128 байт
#define WRITE_PORTION 64

// RGB888 в RGB565: старшие биты каналов, старший байт уходит первым
static uint16_t rgb565(display_mif_color_t color)
{
    const uint16_t red = (uint16_t)(color >> 19) & 0x1F;
    const uint16_t green = (uint16_t)(color >> 10) & 0x3F;
    const uint16_t blue = (uint16_t)(color >> 3) & 0x1F;

    return (uint16_t)((red << 11) | (green << 5) | blue);
}

// порция цветов упаковывается в байты RGB565
static void pack_portion(uint8_t *buffer, const display_mif_color_t *colors,
                         uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        const uint16_t value = rgb565(colors[i]);
        buffer[i * 2] = (uint8_t)(value >> 8);
        buffer[i * 2 + 1] = (uint8_t)value;
    }
}

// проверка границ и задание окна CASET/PASET; концы диапазонов входят в окно
static bool set_window(const ili9341_driver_t *driver, uint16_t x, uint16_t y,
                       uint16_t width, uint16_t height)
{
    if (width == 0 || height == 0)
        return false;

    if ((uint32_t)x + width > ILI9341_WIDTH ||
        (uint32_t)y + height > ILI9341_HEIGHT)
        return false;

    const uint16_t x_end = (uint16_t)(x + width - 1);
    const uint16_t y_end = (uint16_t)(y + height - 1);

    const uint8_t columns[4] = {(uint8_t)(x >> 8), (uint8_t)x,
                                (uint8_t)(x_end >> 8), (uint8_t)x_end};
    const uint8_t rows[4] = {(uint8_t)(y >> 8), (uint8_t)y,
                             (uint8_t)(y_end >> 8), (uint8_t)y_end};

    return ili9341_write_command(driver, CMD_CASET, columns, sizeof columns) &&
           ili9341_write_command(driver, CMD_PASET, rows, sizeof rows);
}

// запись окна: после RAMWR пиксели уходят порциями при активном CS;
// pixels == NULL означает заливку цветом single
static bool write_window(const ili9341_driver_t *driver, uint16_t x, uint16_t y,
                         uint16_t width, uint16_t height,
                         const display_mif_color_t *pixels,
                         display_mif_color_t single)
{
    if (!set_window(driver, x, y, width, height))
        return false;

    if (!ili9341_bus_begin_write(&driver->bus, CMD_RAMWR))
        return false;

    const uint32_t total = (uint32_t)width * height;
    uint8_t buffer[WRITE_PORTION * 2];
    uint32_t sent = 0;
    bool ok = true;

    // одноцветная порция готовится один раз и переиспользуется до конца окна
    if (pixels == NULL)
    {
        pack_portion(buffer, &single, 1);

        for (uint32_t i = 1; i < WRITE_PORTION; i++)
        {
            buffer[i * 2] = buffer[0];
            buffer[i * 2 + 1] = buffer[1];
        }
    }

    while (sent < total)
    {
        uint32_t count = total - sent;
        if (count > WRITE_PORTION)
            count = WRITE_PORTION;

        if (pixels != NULL)
            pack_portion(buffer, pixels + sent, count);

        if (!ili9341_bus_write_data(&driver->bus, buffer, count * 2))
        {
            ok = false;
            break;
        }

        sent += count;
    }

    // шину освобождаем в любом исходе, даже при сбое порции
    ili9341_bus_end(&driver->bus);
    return ok;
}

// операции общего контракта дисплея, контекст — указатель на драйвер
static bool mif_write(void *context, uint16_t x, uint16_t y,
                      uint16_t width, uint16_t height,
                      const display_mif_color_t *pixels)
{
    if (pixels == NULL)
        return false;

    return write_window(context, x, y, width, height, pixels, 0);
}

static bool mif_fill(void *context, uint16_t x, uint16_t y,
                     uint16_t width, uint16_t height,
                     display_mif_color_t color)
{
    return write_window(context, x, y, width, height, NULL, color);
}

void ili9341_init(ili9341_driver_t *driver, display_mif_t *display,
                  spi_pif_t *spi, gpio_pif_t *cs, gpio_pif_t *dc,
                  gpio_pif_t *reset, gpio_pif_t *backlight, time_pif_t *time)
{
    driver->bus.spi = spi;
    driver->bus.cs = cs;
    driver->bus.dc = dc;
    driver->reset = reset;
    driver->backlight = backlight;
    driver->time = time;

    // интерфейс дисплея: размеры из макросов, операции пишут пиксели
    display->width = ILI9341_WIDTH;
    display->height = ILI9341_HEIGHT;
    display->write = mif_write;
    display->fill = mif_fill;
    display->context = driver;
}

// запуск панели: аппаратный сброс, SLPOUT, RGB565, ориентация, DISPON
bool ili9341_start(const ili9341_driver_t *driver)
{
    driver->reset->set(driver->reset->context, false);
    driver->time->delay_ms(driver->time->context, RESET_PULSE_MS);
    driver->reset->set(driver->reset->context, true);
    driver->time->delay_ms(driver->time->context, RESET_STARTUP_MS);

    if (!ili9341_write_command(driver, CMD_SLPOUT, NULL, 0))
        return false;

    // SLPOUT: даташит требует выдержать 120 мс до следующих команд
    driver->time->delay_ms(driver->time->context, RESET_STARTUP_MS);

    const uint8_t format = COLMOD_RGB565;
    if (!ili9341_write_command(driver, CMD_COLMOD, &format, 1))
        return false;

    const uint8_t orientation = ORIENTATION_DEFAULT;
    if (!ili9341_write_command(driver, CMD_MADCTL, &orientation, 1))
        return false;

    if (!ili9341_write_command(driver, CMD_DISPON, NULL, 0))
        return false;

    // подсветка включается только после успешного запуска
    ili9341_set_backlight(driver, true);
    return true;
}

bool ili9341_write_command(const ili9341_driver_t *driver, uint8_t command,
                           const uint8_t *data, size_t size)
{
    return ili9341_bus_write_command(&driver->bus, command, data, size);
}

bool ili9341_read_command(const ili9341_driver_t *driver, uint8_t command,
                          uint8_t *buffer, size_t length)
{
    return ili9341_bus_read_command(&driver->bus, command, buffer, length);
}

// RDID4 возвращает четыре байта: [0] фиктивный, [1] версия,
// [2] и [3] — старший и младший байты модели
bool ili9341_read_id(const ili9341_driver_t *driver, uint16_t *id)
{
    uint8_t reply[4];

    if (!ili9341_read_command(driver, CMD_RDID4, reply, sizeof reply))
        return false;

    const uint16_t model = (uint16_t)reply[2] << 8 | reply[3];

    if (model == 0x0000 || model == 0xFFFF)
        return false;

    *id = model;
    return true;
}

// проверка шины на регистре ориентации MADCTL: два шаблона записываются
// и читаются обратно, затем восстанавливается исходное значение
bool ili9341_bus_test(const ili9341_driver_t *driver)
{
    uint8_t original;
    if (!ili9341_read_command(driver, CMD_RDMADCTL, &original, 1))
        return false;

    static const uint8_t patterns[2] = {0x48, 0xA8};

    bool ok = true;
    for (size_t i = 0; i < sizeof patterns; i++)
    {
        if (!ili9341_write_command(driver, CMD_MADCTL, &patterns[i], 1))
        {
            ok = false;
            break;
        }

        uint8_t got;
        if (!ili9341_read_command(driver, CMD_RDMADCTL, &got, 1) ||
            got != patterns[i])
        {
            ok = false;
            break;
        }
    }

    // исходное значение возвращаем даже при ошибке шаблонов
    uint8_t restored = 0;
    const bool restored_ok =
        ili9341_write_command(driver, CMD_MADCTL, &original, 1) &&
        ili9341_read_command(driver, CMD_RDMADCTL, &restored, 1) &&
        restored == original;

    return ok && restored_ok;
}

// подсветка — один вызов операции платформы
void ili9341_set_backlight(const ili9341_driver_t *driver, bool enabled)
{
    driver->backlight->set(driver->backlight->context, enabled);
}
