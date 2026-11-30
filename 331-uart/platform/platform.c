#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/adc.h"
#include "hardware/uart.h"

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

// ---- модули UART ----

// выводы модуля UART0
#define UART0_TX_PIN 0
#define UART0_RX_PIN 1

#define UART_BAUD 115200

// имя модуля в указатель SDK; номер модуля знает только platform
static uart_inst_t *uart_of(platform_uart_t uart)
{
    return uart == PLATFORM_UART0 ? uart0 : uart1;
}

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

    // делитель, формат 8N1, очереди, включение модуля
    uart_init(uart0, UART_BAUD);
    platform_uart_loop_set(false);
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

// ---- UART: петля ----

// true — петля LBE внутри UART0, выводы модулю не отданы;
// false — петли нет, выводы отданы UART0
void platform_uart_loop_set(bool internal)
{
    // пока петля включена, выводы модулю не нужны: пустая функция
    uint function = internal ? GPIO_FUNC_NULL : GPIO_FUNC_UART;
    gpio_set_function(UART0_TX_PIN, function);
    gpio_set_function(UART0_RX_PIN, function);

    // бит LBE у SDK отдельной функции нет, его ставят в регистре UARTCR
    if (internal)
    {
        hw_set_bits(&uart_get_hw(uart0)->cr, UART_UARTCR_LBE_BITS);
    }
    else
    {
        hw_clear_bits(&uart_get_hw(uart0)->cr, UART_UARTCR_LBE_BITS);
    }
}

// ---- UART: обмен ----

// очередь приёма пуста, признаки ошибок сброшены
void platform_uart_clear(platform_uart_t uart)
{
    uart_inst_t *u = uart_of(uart);

    while (uart_is_readable(u))
    {
        (void)uart_get_hw(u)->dr;
    }

    // запись в UARTECR сбрасывает признаки ошибок
    uart_get_hw(u)->rsr = 0;
}

// кладёт байт в очередь передачи; false — очередь полна
bool platform_uart_put(platform_uart_t uart, uint8_t byte)
{
    uart_inst_t *u = uart_of(uart);

    if (!uart_is_writable(u))
    {
        return false;
    }

    // место в очереди есть, поэтому uart_putc_raw() не ждёт
    uart_putc_raw(u, byte);
    return true;
}

// передатчик ещё работает: байты в очереди или в сдвиговом регистре
bool platform_uart_busy(platform_uart_t uart)
{
    return uart_get_hw(uart_of(uart))->fr & UART_UARTFR_BUSY_BITS;
}

// всё принятое с прошлой очистки, не больше size байтов
size_t platform_uart_read(platform_uart_t uart, uint8_t *data, size_t size)
{
    uart_inst_t *u = uart_of(uart);
    size_t n = 0;

    while (uart_is_readable(u) && n < size)
    {
        data[n++] = uart_get_hw(u)->dr & 0xff;
    }

    return n;
}

// признаки ошибок приёма с прошлой очистки, биты PLATFORM_UART_*
uint32_t platform_uart_errors(platform_uart_t uart)
{
    return uart_get_hw(uart_of(uart))->rsr & 0xf;
}
