#include "ili9341/ili9341-driver.h"

// коды команд ILI9341 из даташита
enum {
    CMD_MADCTL = 0x36,   // Memory Access Control, запись
    CMD_RDMADCTL = 0x0B, // чтение регистра ориентации
    CMD_RDID4 = 0xD3,    // фиктивный параметр, версия и два байта модели

    RESET_PULSE_MS = 1,    // даташит требует не менее 10 мкс
    RESET_STARTUP_MS = 120 // время выхода из сброса по даташиту
};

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

    // размеры экрана и операции write/fill назначаются в п4.3.2
    display->context = driver;
}

// аппаратный сброс: удерживаем RESET на низком уровне, поднимаем
// и ждём запуска контроллера
bool ili9341_start(const ili9341_driver_t *driver)
{
    driver->reset->set(driver->reset->context, false);
    driver->time->delay_ms(driver->time->context, RESET_PULSE_MS);
    driver->reset->set(driver->reset->context, true);
    driver->time->delay_ms(driver->time->context, RESET_STARTUP_MS);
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

    uint16_t model = (uint16_t)reply[2] << 8 | reply[3];

    if (model == 0x0000 || model == 0xFFFF)
        return false;

    *id = model;
    return true;
}

// проверка шины на регистре ориентации MADCTL: два шаблона
// записываются и читаются обратно, затем восстанавливается исходное значение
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
    bool restored_ok =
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
