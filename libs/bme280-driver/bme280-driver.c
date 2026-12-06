#include "bme280-driver.h"

// ---- внутренняя проверка ID ----

static bme280_status_t check_id(bme280_t *sensor)
{
    uint8_t id;
    if (!sensor->read(sensor->interface, 0xD0, &id, 1))
        return BME280_IO_ERROR;

    return id == 0x60 ? BME280_OK : BME280_WRONG_DEVICE;
}

// ---- публичные функции ----

bme280_status_t bme280_check_id(bme280_t *sensor)
{
    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->read == NULL)
        return BME280_BAD_ARGUMENT;

    return check_id(sensor);
}

bme280_status_t bme280_init(bme280_t *sensor)
{
     if (sensor == NULL)
        return BME280_BAD_ARGUMENT;

    sensor->_init = false;
    sensor->ready = false;

    if (sensor->read == NULL)
        return BME280_BAD_ARGUMENT;

    bme280_status_t status = check_id(sensor);

    // диагностика только при сбое обмена: WRONG_DEVICE говорит сам за себя
    if (status == BME280_IO_ERROR && sensor->log != NULL)
        sensor->log(sensor->interface, "Не удалось прочитать регистр ID");

    if (status == BME280_OK)
        sensor->_init = true;

    // ready остаётся сброшенным: в этом задании настройка каналов ещё не сделана
    return status;
}

bme280_status_t bme280_read_reg(bme280_t *sensor, uint8_t reg,
                                uint8_t *buffer, size_t length)
{
    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->read == NULL || buffer == NULL)
        return BME280_BAD_ARGUMENT;
    if (length < 1 || reg + length > 0x100)
        return BME280_BAD_ARGUMENT;

    // успех — только если получены все запрошенные байты
    return sensor->read(sensor->interface, reg, buffer, length)
        ? BME280_OK : BME280_IO_ERROR;
}

bme280_status_t bme280_write_reg(bme280_t *sensor, uint8_t reg, uint8_t value)
{
    (void)reg;
    (void)value;

    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->write == NULL)
        return BME280_BAD_ARGUMENT;

    // заглушка: обмена нет, поэтому ready не трогаем
    return BME280_UNIMPLEMENTED;
}

bme280_status_t bme280_measure_raw(bme280_t *sensor, bme280_raw_t *out)
{
    (void)out;

    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->read == NULL || sensor->write == NULL ||
        sensor->time_us == NULL || out == NULL || !sensor->ready)
        return BME280_BAD_ARGUMENT;

    return BME280_UNIMPLEMENTED;
}

bme280_status_t bme280_measure(bme280_t *sensor, bme280_sample_t *out)
{
    (void)out;

    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->read == NULL || sensor->write == NULL ||
        sensor->time_us == NULL || out == NULL || !sensor->ready)
        return BME280_BAD_ARGUMENT;

    return BME280_UNIMPLEMENTED;
}
