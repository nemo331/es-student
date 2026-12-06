// platform.h — интерфейс платформы проекта 411-i2c-spi:
// чтение и запись одного байта регистра по I²C
#pragma once

#include <stdbool.h>
#include <stdint.h>

// инициализация: стандартный ввод-вывод и ведущий I²C0
void platform_master_init(void);

// записать значение в регистр устройства: адрес регистра и значение
// уходят за одно обращение; false — шина не ответила за таймаут
bool platform_i2c_write(uint8_t address, uint8_t reg, uint8_t value);

// прочитать регистр устройства: номер регистра передаётся отдельным
// обращением с повторным START, затем читается один байт
bool platform_i2c_read(uint8_t address, uint8_t reg, uint8_t *value);

// линии выбора SPI: 0x00 — датчик на GP16, 0x01 — учебное ведомое на GP5
#define PLATFORM_SPI_CS_COUNT 2

// передать управляющий байт и значение под одним сигналом выбора
void platform_spi_write(uint8_t cs, uint8_t command, uint8_t value);

// передать управляющий байт и принять ответ; пауза между ними —
// для устройств, которым нужно время на подготовку данных
uint8_t platform_spi_read(uint8_t cs, uint8_t command, uint8_t pause_us);

// запустить функцию на ядре 1, не возвращаясь
void platform_start_core1(void (*entry)(void));

// инициализация светодиода ведомого
void platform_slave_init(void);

// включить или выключить светодиод ведомого
void platform_led_set(bool on);

// миллисекунды с момента включения платы
uint32_t platform_time_ms(void);
