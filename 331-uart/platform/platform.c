#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/adc.h"
#include "hardware/uart.h"
#include "hardware/irq.h"
#include "hardware/dma.h"

#include "platform.h"

// светодиод и кнопка, как в шаблоне курса
#define LED_PIN 25
#define BUTTON_PIN 15

// вход АЦП: вывод GP26, канал 0
#define ADC_PIN 26
#define ADC_CHANNEL 0

// опорное напряжение АЦП на плате Pico и число уровней 12-разрядного кода
#define ADC_VREF_V 3.3f
#define ADC_LEVELS 4096

// вывод, который через резистор 1 кОм ведёт линию RC-цепи
#define LINE_PIN 22

// выводы модуля UART0
#define UART0_TX_PIN 0
#define UART0_RX_PIN 1

// выводы модуля UART1
#define UART1_TX_PIN 8
#define UART1_RX_PIN 9

#define UART_BAUD 115200

// принятое обработчиком прерывания: блок длиннее очереди приёма
#define RX_BUFFER_SIZE 128

static uart_inst_t *uart_of(platform_uart_t uart)
{
    return uart == PLATFORM_UART0 ? uart0 : uart1;
}

// volatile: переменные меняет обработчик прерывания,
// а читает код платформы — компилятор не вправе кешировать их значения
static volatile uint8_t rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_count;

// обработчик UART0_IRQ: забирает из очереди приёма всё, что там есть.
// Цикл не ждёт — кончается, как только очередь опустела
static void on_uart0_rx(void)
{
    while (uart_is_readable(uart0))
    {
        uint8_t byte = uart_get_hw(uart0)->dr & 0xff;

        if (rx_count < RX_BUFFER_SIZE)
        {
            rx_buffer[rx_count++] = byte;
        }
    }
}

// ---- захват блока АЦП через DMA ----

// тактовая частота модуля АЦП
#define ADC_CLOCK_HZ 48000000

// канал DMA, который копирует отсчёты из FIFO АЦП
static int block_dma_channel;

// общие с обработчиком прерывания данные: qualifier volatile обязателен —
// обработчик меняет флаг, а код задач его читает
static volatile bool block_done;

// флаг «захват идёт»: пока он поднят, новый захват не начать
static bool block_running;

// функция результата, которую вызовет block-task, когда блок готов
static platform_block_done_t block_done_callback;

// АЦП: свободный режим — преобразования идут одно за другим
static void adc_free_running(void)
{
    // вход — канал 0, GP26: линия передатчика UART0
    adc_select_input(ADC_CHANNEL);

    // каждое преобразование — в FIFO, по каждому — запрос DMA
    adc_fifo_setup(true, true, 1, false, false);

    // делитель 0: следующее преобразование начинается сразу после прошлого,
    // отсчётов выходит ровно 500 000 в секунду. Формула из п3.2.3 дала бы 95,
    // но при нём запуск приходит, пока идёт прошлое преобразование, и
    // модуль его пропускает: отсчётов было бы вдвое меньше (RP2040 Datasheet,
    // раздел «4.9.2.2. Free-running Sampling»)
    adc_set_clkdiv(0);

    adc_run(true);
}

// АЦП: одиночные преобразования, как до захвата, — для platform_voltage_read()
static void adc_one_shot(void)
{
    adc_run(false);
    adc_fifo_drain();
    adc_fifo_setup(false, false, 0, false, false);
}

// обработчик прерывания DMA: не печатает и не ждёт —
// сбрасывает флаг канала и поднимает признак готовности
static void on_block_done(void)
{
    dma_hw->ints1 = 1u << block_dma_channel;
    block_running = false;
    block_done = true;
}

bool platform_block_start(uint16_t *samples, size_t count, platform_block_done_t on_done)
{
    if (block_running || samples == NULL || on_done == NULL ||
        count == 0 || count > PLATFORM_BLOCK_MAX)
    {
        return false;
    }

    block_done = false;
    block_running = true;
    block_done_callback = on_done;

    // канал копирует по 16 бит из FIFO АЦП в буфер, адрес записи растёт
    dma_channel_config config = dma_channel_get_default_config(block_dma_channel);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_16);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);
    // темп канала задаёт АЦП: отсчёт — берём, отсчёт — берём
    channel_config_set_dreq(&config, DREQ_ADC);

    dma_channel_configure(block_dma_channel, &config,
                          samples,            // куда писать
                          &adc_hw->fifo,      // откуда читать
                          count,              // сколько отсчётов
                          false);

    dma_channel_set_irq1_enabled(block_dma_channel, true);

    // старые отсчёты в FIFO не нужны: после них начнётся честный захват
    adc_fifo_drain();

    dma_channel_start(block_dma_channel);
    adc_free_running();
    return true;
}

bool platform_block_ready(void)
{
    return block_done;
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

    // UART1: выводы отдаём модулю сразу — петли у него нет
    uart_init(uart1, UART_BAUD);
    gpio_set_function(UART1_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(UART1_RX_PIN, GPIO_FUNC_UART);

    // обработчик назначают, но пока модуль не просит прерывания, он не вызывается:
    // просьба включается маской UARTIMSC функцией platform_uart_rx_irq_set()
    irq_set_exclusive_handler(UART0_IRQ, on_uart0_rx);
    irq_set_enabled(UART0_IRQ, true);

    // канал DMA для захвата: обработчик назначен, но канальная просьба
    // включается только при запуске захвата
    block_dma_channel = dma_claim_unused_channel(true);

    irq_set_exclusive_handler(DMA_IRQ_1, on_block_done);
    irq_set_enabled(DMA_IRQ_1, true);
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

// ---- UART ----

void platform_uart_loop_set(bool internal)
{
    uint function = internal ? GPIO_FUNC_NULL : GPIO_FUNC_UART;
    gpio_set_function(UART0_TX_PIN, function);
    gpio_set_function(UART0_RX_PIN, function);

    if (internal)
    {
        hw_set_bits(&uart_get_hw(uart0)->cr, UART_UARTCR_LBE_BITS);
    }
    else
    {
        hw_clear_bits(&uart_get_hw(uart0)->cr, UART_UARTCR_LBE_BITS);
    }
}

void platform_uart_clear(platform_uart_t uart)
{
    uart_inst_t *u = uart_of(uart);

    if (uart == PLATFORM_UART0)
    {
        rx_count = 0;
    }

    while (uart_is_readable(u))
    {
        (void)uart_get_hw(u)->dr;
    }

    // запись в UARTECR сбрасывает признаки ошибок
    uart_get_hw(u)->rsr = 0;
}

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

bool platform_uart_busy(platform_uart_t uart)
{
    return uart_get_hw(uart_of(uart))->fr & UART_UARTFR_BUSY_BITS;
}

size_t platform_uart_read(platform_uart_t uart, uint8_t *data, size_t size)
{
    uart_inst_t *u = uart_of(uart);
    size_t n = 0;

    // для UART0 сначала то, что забрал обработчик прерывания,
    // в порядке поступления: от rx_buffer[0] к rx_buffer[rx_count - 1]
    if (uart == PLATFORM_UART0)
    {
        uint32_t i = 0;

        while (n < size && i < rx_count)
        {
            data[n++] = rx_buffer[i++];
        }

        // остаток, если size не хватило, сдвигаем к началу буфера;
        // новые байты, которые обработчик примет посреди чтения,
        // останутся в буфере, а не потеряются
        uint32_t remaining = rx_count - i;

        for (uint32_t j = 0; j < remaining; j++)
        {
            rx_buffer[j] = rx_buffer[i + j];
        }

        rx_count = remaining;
    }

    // затем, как прежде, то, что осталось в очереди приёма
    while (uart_is_readable(u) && n < size)
    {
        data[n++] = uart_get_hw(u)->dr & 0xff;
    }

    return n;
}

uint32_t platform_uart_errors(platform_uart_t uart)
{
    return uart_get_hw(uart_of(uart))->rsr & 0xf;
}

uint32_t platform_uart_baud_set(platform_uart_t uart, uint32_t baud)
{
    // записывает делитель и возвращает скорость, которая из него получилась:
    // на 125 МГц делитель для 115 200 равен 67 + 52/64, выходит 115 207 бит/с.
    // Модуль на 15 битов выключается сам — скорость меняют, когда линия молчит
    return uart_set_baudrate(uart_of(uart), baud);
}

void platform_uart_parity_set(platform_uart_t uart, platform_parity_t parity)
{
    static const uart_parity_t parities[] = {
        UART_PARITY_NONE,
        UART_PARITY_EVEN,
        UART_PARITY_ODD,
    };

    uart_set_format(uart_of(uart), 8, 1, parities[parity]);
}

void platform_uart_rx_irq_set(bool on)
{
    // первое прерывание — по четырём байтам в очереди,
    // второе — по паузе на линии в 32 бита: оно забирает хвост,
    // если принятых байтов меньше четырёх
    uart_set_irqs_enabled(uart0, on, false);
}

// ---- захват блока АЦП: наружный доступ ----

void platform_adc_one_shot(void)
{
    adc_one_shot();
}
