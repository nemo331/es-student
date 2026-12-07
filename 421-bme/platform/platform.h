#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t address;
} platform_bme_bus_t;

void platform_init(void);

// прочитать length байтов подряд с регистра reg; false — шина не ответила
bool platform_bme_read(void *interface, uint8_t reg, uint8_t *buffer, size_t length);

// вывести строку диагностики драйвера в стандартный вывод
void platform_bme_log(void *interface, const char *message);

// передать reg и size байтов данных за одно обращение; false — сбой обмена
bool platform_bme_write(void *interface, uint8_t reg, const uint8_t *data, size_t size);

// монотонные часы платформы в микросекундах
uint64_t platform_time_us(void *interface);
