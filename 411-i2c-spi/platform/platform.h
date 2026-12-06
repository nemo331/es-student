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
