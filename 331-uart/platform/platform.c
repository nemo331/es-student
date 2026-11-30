#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/adc.h"

#include "platform.h"

// светодиод и кнопка, как в шаблоне курса
#define LED_PIN 25
#define BUTTON_PIN 15

// вход АЦП: вывод GP26, канал 0 (RP2040 Datasheet, раздел 4.9:
// входы АЦП 0–3 стоят на GPIO26–GPIO29)
#define ADC_PIN 26
#define ADC_CHANNEL 0

// опорное напряжение АЦП на плате Pico и число уровней 12-разрядного кода
#define ADC_VREF_V 3.3f
#define ADC_LEVELS 4096

// вывод, который через резистор 1 кОм ведёт линию RC-цепи
#define LINE_PIN 22

void platform_init(void)
{
    // светодиод: выход
    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    platform_led_set(false);

    // кнопка: вход с подтяжкой к питанию
    gpio_init(BUTTON_PIN);
    gpio_set_dir(BUTTON_PIN, GPIO_IN);
    gpio_pull_up(BUTTON_PIN);

    // АЦП: модуль и аналоговый вход GP26
    adc_init();
    adc_gpio_init(ADC_PIN);

    // линия RC-цепи: начинает с нуля
    gpio_init(LINE_PIN);
    platform_line_set(PLATFORM_LINE_PUSH_PULL, false);
}

// ---- светодиод ----

void platform_led_set(bool on)
{
    gpio_put(LED_PIN, on);
}

void platform_led_toggle(void)
{
    gpio_xor_mask(1u << LED_PIN);
}

// ---- кнопка ----

bool platform_button_read(void)
{
    // нажатая кнопка замыкает вывод на землю и даёт ноль
    return gpio_get(BUTTON_PIN) == 0;
}

// ---- АЦП ----

float platform_voltage_read(void)
{
    // канал выбирается перед каждым чтением: замер не зависит от того,
    // какой канал оставил другой код
    adc_select_input(ADC_CHANNEL);
    return adc_read() * ADC_VREF_V / ADC_LEVELS;
}

// ---- линия RC-цепи ----

void platform_line_set(platform_line_mode_t mode, bool high)
{
    if (mode == PLATFORM_LINE_PUSH_PULL)
    {
        // драйвер включён и сам задаёт уровень, подтяжка выключена —
        // она не должна помогать драйверу
        gpio_disable_pulls(LINE_PIN);
        gpio_put(LINE_PIN, high);
        gpio_set_dir(LINE_PIN, GPIO_OUT);
        return;
    }

    // открытый сток: в регистре выхода ноль всегда, уровень задаёт направление.
    // Вывод на выход — замкнут нижний ключ, на линии ноль.
    // Вывод на вход — оба ключа разомкнуты, линию поднимает подтяжка.
    // Единицу в регистр выхода в этом режиме не пишут
    gpio_pull_up(LINE_PIN);
    gpio_put(LINE_PIN, 0);
    gpio_set_dir(LINE_PIN, high ? GPIO_IN : GPIO_OUT);
}
