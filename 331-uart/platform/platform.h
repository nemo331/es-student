#pragma once

#include <stdbool.h>
#include <stdint.h>

// инициализация периферии прибора
void platform_init(void);

// ---- светодиод ----

void platform_led_set(bool on);
void platform_led_toggle(void);

// ---- кнопка ----

// true — кнопка нажата; замыкание на землю, подтяжка к питанию
bool platform_button_read(void);

// ---- АЦП ----

// напряжение на входе АЦП, выводе GP26, в вольтах
float platform_voltage_read(void);

// ---- линия RC-цепи ----

// режим вывода GP22, который ведёт линию RC-цепи
typedef enum {
    PLATFORM_LINE_PUSH_PULL,
    PLATFORM_LINE_OPEN_DRAIN,
} platform_line_mode_t;

// единица или ноль на линии; в режиме открытого стока единица —
// отпущенная линия, которую поднимает внутренняя подтяжка
void platform_line_set(platform_line_mode_t mode, bool high);
