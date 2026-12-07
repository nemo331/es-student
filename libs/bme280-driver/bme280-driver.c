#include "bme280-driver.h"
#include "bme280-regs.h"

// ---- внутренняя проверка ID ----

static bme280_status_t check_id(bme280_t *sensor)
{
    uint8_t id;
    if (!sensor->read(sensor->interface, REG_ID, &id, 1))
        return BME280_IO_ERROR;

    return id == CHIP_ID ? BME280_OK : BME280_WRONG_DEVICE;
}

// ---- запись одного байта ----

static bool write_byte(bme280_t *sensor, uint8_t reg, uint8_t value)
{
    return sensor->write(sensor->interface, reg, &value, 1);
}

// ---- ожидание готовности ----

enum { RESET_STARTUP_US = 2000, READY_TIMEOUT_US = 20000 };

static bme280_status_t wait_ready(bme280_t *sensor, bool resetting)
{
    uint64_t start = sensor->time_us(sensor->interface);

    if (resetting)
    {
        // время запуска из таблицы характеристик: 2 мс до начала ожидания
        while (sensor->time_us(sensor->interface) - start < RESET_STARTUP_US)
        {
        }
    }

    while (sensor->time_us(sensor->interface) - start < READY_TIMEOUT_US)
    {
        uint8_t regs[2] = {0};
        if (!sensor->read(sensor->interface, REG_STATUS, regs, resetting ? 1 : 2))
            return BME280_IO_ERROR;

        // ответ, полученный позже срока, не принимается
        if (sensor->time_us(sensor->interface) - start >= READY_TIMEOUT_US)
            break;

        // после сброса ждём сброса im_update (датчик скопировал коэффициенты),
        // после измерения — сброса measuring и битов режима (возврат в сон)
        if (resetting ? !(regs[0] & STATUS_IM_UPDATE)
                      : !(regs[0] & STATUS_MEASURING) && !(regs[1] & MODE_MASK))
            return BME280_OK;
    }

    if (sensor->log != NULL)
        sensor->log(sensor->interface, resetting
            ? "Истекло время ожидания после сброса"
            : "Истекло время ожидания измерения");

    return BME280_TIMEOUT;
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

    // при входе оба признака сбрасываются; при любой ошибке
    // они остаются сброшенными
    sensor->_init = false;
    sensor->ready = false;

    // обмен невозможен без любой из трёх функций платформы
    if (sensor->read == NULL)
        return BME280_BAD_ARGUMENT;

    bme280_status_t status = check_id(sensor);

    // диагностика только при сбое обмена: WRONG_DEVICE говорит сам за себя
    if (status == BME280_IO_ERROR && sensor->log != NULL)
        sensor->log(sensor->interface, "Не удалось прочитать регистр ID");

    if (status != BME280_OK)
        return status;

    // программный сброс и ожидание копирования коэффициентов
    if (!write_byte(sensor, REG_RESET, SOFT_RESET))
        return BME280_IO_ERROR;

    status = wait_ready(sensor, true);
    if (status != BME280_OK)
        return status;

    // настройка каналов: без фильтра, оверсемплинг ×1, режим сна;
    // ctrl_hum действует после следующей записи в ctrl_meas, поэтому он раньше
    if (!write_byte(sensor, REG_CONFIG, 0x00))
        return BME280_IO_ERROR;
    if (!write_byte(sensor, REG_CTRL_HUM, OSRS_X1))
        return BME280_IO_ERROR;
    if (!write_byte(sensor, REG_CTRL_MEAS, CTRL_MEAS_X1))
        return BME280_IO_ERROR;

    sensor->_init = true;
    sensor->ready = true;
    return BME280_OK;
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
    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->write == NULL)
        return BME280_BAD_ARGUMENT;

    // ручная запись могла изменить настройку датчика,
    // поэтому готовность к измерению сброшена до новой init
    sensor->ready = false;

    return write_byte(sensor, reg, value) ? BME280_OK : BME280_IO_ERROR;
}

// 20-битный отсчёт: старший байт, средний, старший полубайт младшего
static uint32_t read_adc20(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 12 | (uint32_t)bytes[1] << 4 | bytes[2] >> 4;
}

bme280_status_t bme280_measure_raw(bme280_t *sensor, bme280_raw_t *out)
{
    if (sensor == NULL)
        return BME280_BAD_ARGUMENT;
    if (!sensor->_init)
        return BME280_NOT_INITIALIZED;

    if (sensor->read == NULL || sensor->write == NULL ||
        sensor->time_us == NULL || out == NULL || !sensor->ready)
        return BME280_BAD_ARGUMENT;

    sensor->ready = false;

    // разовое измерение в режиме forced
    if (!write_byte(sensor, REG_CTRL_MEAS, CTRL_MEAS_X1 | MODE_FORCED))
        return BME280_IO_ERROR;

    bme280_status_t status = wait_ready(sensor, false);
    if (status != BME280_OK)
        return status;

    // один обмен на весь блок: давление, температура, влажность
    uint8_t buffer[8];
    if (!sensor->read(sensor->interface, REG_DATA, buffer, sizeof buffer))
        return BME280_IO_ERROR;

    *out = (bme280_raw_t){
        .pressure = read_adc20(buffer),
        .temperature = read_adc20(buffer + 3),
        .humidity = (uint16_t)((uint16_t)buffer[6] << 8 | buffer[7]),
    };

    sensor->ready = true;
    return BME280_OK;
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

    // заглушка до п4.2.3
    return BME280_UNIMPLEMENTED;
}
