#include "ili9341/ili9341-bus.h"

// CS низкий — контроллер слушает шину; D/C низкий — передаётся команда.
// CS остаётся низким: транзакцию завершает вызов ili9341_bus_end.
static bool begin_command(const ili9341_bus_t *bus, uint8_t command)
{
    bus->cs->set(bus->cs->context, false);
    bus->dc->set(bus->dc->context, false);

    return bus->spi->write(bus->spi->context, &command, 1) == 1;
}

// фаза данных: команда отправлена, D/C поднят, CS остаётся активным
bool ili9341_bus_begin_write(const ili9341_bus_t *bus, uint8_t command)
{
    if (!begin_command(bus, command))
    {
        ili9341_bus_end(bus);
        return false;
    }

    bus->dc->set(bus->dc->context, true);
    return true;
}

bool ili9341_bus_write_data(const ili9341_bus_t *bus,
                            const uint8_t *data, size_t size)
{
    // успех — только если все байты реально переданы
    return bus->spi->write(bus->spi->context, data, size) == size;
}

void ili9341_bus_end(const ili9341_bus_t *bus)
{
    bus->cs->set(bus->cs->context, true);
}

bool ili9341_bus_write_command(const ili9341_bus_t *bus, uint8_t command,
                               const uint8_t *data, size_t size)
{
    // короткая запись без данных: команда отправлена — транзакция закрыта
    if (size == 0)
    {
        bool sent = begin_command(bus, command);
        ili9341_bus_end(bus);
        return sent;
    }

    if (!ili9341_bus_begin_write(bus, command))
    {
        return false;
    }

    bool sent = ili9341_bus_write_data(bus, data, size);

    ili9341_bus_end(bus);
    return sent;
}

bool ili9341_bus_read_command(const ili9341_bus_t *bus, uint8_t command,
                              uint8_t *buffer, size_t length)
{
    if (!begin_command(bus, command))
    {
        ili9341_bus_end(bus);
        return false;
    }

    // при чтении D/C поднят: следующие байты шины — данные
    bus->dc->set(bus->dc->context, true);

    // CS остаётся активным между командой и чтением
    size_t got = bus->spi->read(bus->spi->context, buffer, length);

    ili9341_bus_end(bus);

    return got == length;
}
