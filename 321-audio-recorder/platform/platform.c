#include "platform/platform.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/timer.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"

// выводы прибора: их знает только этот файл
#define PLATFORM_LED_PIN    PICO_DEFAULT_LED_PIN
#define PLATFORM_BUTTON_PIN 15

// вывод, через резистор заряжающий конденсатор RC-цепи
#define CHARGE_PIN 22

// вывод тона, его меандр делает модуль ШИМ
#define TONE_PIN 20

// счёт ШИМ тона: делитель приводит clk_sys к 1 МГц, счётчик считает микросекунды
#define TONE_COUNT_HZ 1000000

// вход АЦП: вывод GP26, канал 0
#define ADC_PIN 26
#define ADC_CHANNEL 0

// встроенный датчик температуры — канал 4
#define ADC_TEMP_CHANNEL 4

// опорное напряжение АЦП на плате Pico и число уровней 12-разрядного кода
#define ADC_VREF_V 3.3f
#define ADC_LEVELS 4096

// при 27 °C напряжение на датчике около 0,706 В и падает
// на 1,721 мВ на каждый градус (RP2040 Datasheet, 4.9.5)
#define TEMP_SENSOR_27C_V 0.706f
#define TEMP_SENSOR_SLOPE_V 0.001721f

// состояние мигания по будильнику; переменные, общие с обработчиком
// прерывания, объявлены с volatile: компилятор иначе вправе держать
// их копии в регистрах
static repeating_timer_t blink_timer;
static bool blink_running;
static volatile bool blink_on;
static volatile uint32_t blink_toggles;

// кто сейчас работает с АЦП; меняют и функции, и обработчики прерываний
typedef enum {
    ADC_FREE,
    ADC_CAPTURE,
    ADC_BLOCK,
    ADC_STREAM,
} adc_user_t;

static volatile adc_user_t adc_user;

// ---- захват отсчётов по будильнику ----

static repeating_timer_t capture_timer;
static uint16_t capture_samples[PLATFORM_CAPTURE_MAX];
static uint32_t capture_times[PLATFORM_CAPTURE_MAX];
static uint32_t capture_count;
static uint32_t capture_period_us;
static volatile uint32_t capture_index;
static volatile uint32_t capture_handler_us;
static volatile bool capture_finished;

// ---- захват блока через DMA ----

// частота clk_adc, от неё делитель отсчитывает шаг
#define ADC_CLOCK_HZ 48000000.0f

static int block_channel;
static uint16_t block_samples[PLATFORM_BLOCK_MAX];
static uint32_t block_start_us;
static volatile uint32_t block_end_us;
static volatile bool block_ready;

// ---- поток отсчётов, двойная буферизация ----

static int stream_channels[2];
static uint8_t stream_buffers[2][PLATFORM_STREAM_BYTES] __attribute__((aligned(4)));
static volatile bool stream_ready[2];
static volatile uint32_t stream_overruns;
// отсчётов в одном буфере: зависит от разрядности потока
static uint32_t stream_samples;
static uint32_t stream_next;

// ---- сторожевой таймер ----

// наибольший таймаут сторожевого таймера RP2040 (RP2040-E1):
// счётчик убывает на два за тик, SDK удваивает заданное значение
#define WATCHDOG_MAX_MS 8388

static bool watchdog_reset;
static uint32_t watchdog_restarts;

// обработчик будильника захвата: время и отсчёт, затем время своей работы
static bool on_capture(repeating_timer_t *timer)
{
    uint32_t start_us = time_us_32();
    capture_times[capture_index] = start_us;
    capture_samples[capture_index] = adc_read();
    capture_index++;
    capture_handler_us += time_us_32() - start_us;

    if (capture_index < capture_count)
    {
        return true;
    }

    // захват окончен: АЦП свободен, будильник снимается
    adc_user = ADC_FREE;
    capture_finished = true;
    return false;
}

// АЦП в непрерывном режиме с шагом 44,1 кГц, буфер АЦП с запросом DMA
// на каждый отсчёт; bits8 — модуль сам отбрасывает четыре младших
// разряда: в буфер идут старшие 8 бит кода, ядро в сдвиге не участвует
// (RP2040 Datasheet, раздел «4.9.2.4. Sample FIFO», поле SHIFT регистра FCS)
static void adc_free_running(bool bits8)
{
    adc_select_input(ADC_CHANNEL);
    adc_fifo_setup(true, true, 1, false, bits8);
    adc_set_clkdiv(ADC_CLOCK_HZ / PLATFORM_SAMPLE_RATE_HZ - 1);
}

// АЦП обратно в режим отсчётов по команде, чтобы get_voltage
// и телеметрия работали дальше; сдвиг здесь всегда выключен —
// обычные преобразования читают полные 12 бит
static void adc_one_shot(void)
{
    adc_run(false);
    adc_fifo_drain();
    adc_fifo_setup(false, false, 0, false, false);
    adc_set_clkdiv(0);
}

// обработчик прерывания DMA_IRQ_1: блок захвачен
static void on_block_done(void)
{
    dma_channel_acknowledge_irq1(block_channel);
    block_end_us = time_us_32();
    adc_one_shot();
    block_ready = true;
    adc_user = ADC_FREE;
}

// обработчик прерывания DMA_IRQ_0: канал заполнил свой буфер
static void on_stream_buffer(void)
{
    for (int i = 0; i < 2; i++)
    {
        if (dma_channel_get_irq0_status(stream_channels[i]))
        {
            dma_channel_acknowledge_irq0(stream_channels[i]);

            // адрес записи дошёл до конца буфера, вернуть его к началу
            dma_channel_set_write_addr(stream_channels[i], stream_buffers[i], false);

            // в следующий буфер уже идёт запись, а его ещё не отправили
            if (stream_ready[(i + 1) % 2])
            {
                stream_overruns++;
            }
            stream_ready[i] = true;
        }
    }
}

void platform_init(void)
{
    // причина прошлого сброса; счётчик сбросов подряд хранит scratch-регистр 0,
    // его не стирает сброс по сторожевому таймеру; узнать причину нужно
    // до того, как прошивка что-нибудь изменит
    watchdog_reset = watchdog_enable_caused_reboot();
    if (watchdog_reset)
    {
        watchdog_hw->scratch[0]++;
    }
    else
    {
        watchdog_hw->scratch[0] = 0;
    }
    watchdog_restarts = watchdog_hw->scratch[0];

    // инициализируем стандартный ввод-вывод
    stdio_init_all();

    // светодиод: направление — выход, уровень — ноль
    gpio_init(PLATFORM_LED_PIN);
    gpio_set_dir(PLATFORM_LED_PIN, GPIO_OUT);
    gpio_put(PLATFORM_LED_PIN, false);

    // кнопка: замыкание на землю, поэтому подтяжка к питанию
    gpio_init(PLATFORM_BUTTON_PIN);
    gpio_set_dir(PLATFORM_BUTTON_PIN, GPIO_IN);
    gpio_pull_up(PLATFORM_BUTTON_PIN);

    // заряд RC-цепи: GP22 на выход, на выводе ноль
    gpio_init(CHARGE_PIN);
    gpio_set_dir(CHARGE_PIN, GPIO_OUT);
    gpio_put(CHARGE_PIN, false);

    // тон: GP20 отдан модулю ШИМ, делитель приводит счёт к 1 МГц,
    // порог 0 — пока тон не нужен, на выводе держится ноль при любом TOP,
    // поэтому TOP здесь не задают; его назначит platform_tone_set()
    gpio_set_function(TONE_PIN, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(TONE_PIN);
    pwm_set_clkdiv(slice, (float)clock_get_hz(clk_sys) / TONE_COUNT_HZ);
    pwm_set_chan_level(slice, pwm_gpio_to_channel(TONE_PIN), 0);
    pwm_set_enabled(slice, true);

    // АЦП: сброс и включение модуля, затем отдача вывода аналоговому
    // входу — она отключает у вывода цифровую часть и подтяжки,
    // которые иначе исказили бы напряжение
    adc_init();
    adc_gpio_init(ADC_PIN);

    // питание датчика температуры включают отдельным битом TS_EN
    adc_set_temp_sensor_enabled(true);

    // канал блока сообщает о конце через DMA_IRQ_1; канал и его
    // прерывание заводятся один раз; DMA_IRQ_0 останется потоку
    block_channel = dma_claim_unused_channel(true);
    dma_channel_set_irq1_enabled(block_channel, true);
    irq_set_exclusive_handler(DMA_IRQ_1, on_block_done);
    irq_set_enabled(DMA_IRQ_1, true);

    // два канала потока сообщают о заполненном буфере через DMA_IRQ_0;
    // прерывание каждого канала разрешает platform_stream_start()
    stream_channels[0] = dma_claim_unused_channel(true);
    stream_channels[1] = dma_claim_unused_channel(true);
    irq_set_exclusive_handler(DMA_IRQ_0, on_stream_buffer);
    irq_set_enabled(DMA_IRQ_0, true);
}

void platform_led_set(bool on)
{
    gpio_put(PLATFORM_LED_PIN, on);
}

void platform_charge_set(bool on)
{
    // 3,3 В на GP22 или ноль
    gpio_put(CHARGE_PIN, on);
}

bool platform_button_read(void)
{
    // нажатая кнопка замыкает вывод на землю и даёт ноль
    return gpio_get(PLATFORM_BUTTON_PIN) == 0;
}

float platform_voltage_read(void)
{
    adc_select_input(ADC_CHANNEL);

    // код 0..4095 умножаем на опорное напряжение и делим на число уровней
    return adc_read() * ADC_VREF_V / ADC_LEVELS;
}

// температура кристалла по встроенному датчику, градусы Цельсия
float platform_temp_read(void)
{
    // каждая функция выбирает свой канал перед отсчётом,
    // поэтому get_voltage и get_temp можно вызывать в любом порядке
    adc_select_input(ADC_TEMP_CHANNEL);

    float voltage_v = adc_read() * ADC_VREF_V / ADC_LEVELS;

    // T = 27 − (U − 0,706) / 0,001721
    return 27.0f - (voltage_v - TEMP_SENSOR_27C_V) / TEMP_SENSOR_SLOPE_V;
}

// ---- мигание по будильнику ----

// обработчик будильника индикатора: его вызывает прерывание таймера
// посреди чужой итерации суперцикла, поэтому в нём три строки и ни
// одного вывода в порт
static bool on_blink(repeating_timer_t *timer)
{
    (void)timer;

    blink_on = !blink_on;
    gpio_put(PLATFORM_LED_PIN, blink_on);
    blink_toggles++;

    // true — вызвать снова через тот же период
    return true;
}

bool platform_blink_start(uint32_t period_ms)
{
    if (period_ms < 10 || period_ms > 60000)
    {
        return false;
    }

    platform_blink_stop();
    blink_toggles = 0;

    // минус перед периодом — отсчитывать от начала прошлого вызова,
    // вызовы идут по ровной сетке, опоздания не накапливаются
    blink_running = add_repeating_timer_ms(-(int32_t)period_ms, on_blink, NULL, &blink_timer);
    return blink_running;
}

uint32_t platform_blink_stop(void)
{
    if (blink_running)
    {
        cancel_repeating_timer(&blink_timer);
        blink_running = false;
    }

    blink_on = false;
    gpio_put(PLATFORM_LED_PIN, 0);
    return blink_toggles;
}

// ---- захват отсчётов по будильнику ----

bool platform_capture_start(uint32_t count, uint32_t period_us)
{
    if (adc_user != ADC_FREE || count == 0 || count > PLATFORM_CAPTURE_MAX || period_us == 0)
    {
        return false;
    }

    adc_select_input(ADC_CHANNEL);
    capture_count = count;
    capture_period_us = period_us;
    capture_index = 0;
    capture_handler_us = 0;
    capture_finished = false;
    adc_user = ADC_CAPTURE;

    if (!add_repeating_timer_us(-(int64_t)period_us, on_capture, NULL, &capture_timer))
    {
        adc_user = ADC_FREE;
        return false;
    }
    return true;
}

bool platform_adc_busy(void)
{
    return adc_user != ADC_FREE;
}

// захват запускали, и набраны все отсчёты
bool platform_capture_done(void)
{
    return capture_finished;
}

void platform_capture_get(platform_capture_t *capture)
{
    if (capture == NULL)
    {
        return;
    }

    capture->samples = capture_samples;
    capture->count = capture_index;
    capture->period_us = capture_period_us;
    capture->min_interval_us = 0;
    capture->max_interval_us = 0;
    capture->handler_percent = 0.0f;

    // у одного отсчёта интервалов нет
    if (capture->count < 2)
    {
        return;
    }

    // по разностям соседних времён — наименьший и наибольший интервал
    uint32_t min_interval = capture_times[1] - capture_times[0];
    uint32_t max_interval = min_interval;

    for (uint32_t i = 2; i < capture->count; i++)
    {
        uint32_t interval = capture_times[i] - capture_times[i - 1];

        if (interval < min_interval)
        {
            min_interval = interval;
        }

        if (interval > max_interval)
        {
            max_interval = interval;
        }
    }

    capture->min_interval_us = min_interval;
    capture->max_interval_us = max_interval;

    // доля обработчика — его общее время в процентах от времени
    // между первым и последним отсчётом; вход в прерывание и работа
    // пула SDK сюда не входят, настоящая цена для ядра выше
    uint64_t span_us = capture_times[capture->count - 1] - capture_times[0];

    if (span_us > 0)
    {
        capture->handler_percent = (float)capture_handler_us * 100.0f / (float)span_us;
    }
}

// ---- захват блока через DMA ----

bool platform_block_start(uint32_t count)
{
    if (adc_user != ADC_FREE || count == 0 || count > PLATFORM_BLOCK_MAX)
    {
        return false;
    }

    // блок всегда читает полные 12 бит: сдвиг включается только потоку
    adc_free_running(false);

    // 16-битные передачи из одного адреса в растущий, по запросу АЦП
    dma_channel_config cfg = dma_channel_get_default_config(block_channel);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_16);
    channel_config_set_read_increment(&cfg, false);
    channel_config_set_write_increment(&cfg, true);
    channel_config_set_dreq(&cfg, DREQ_ADC);

    block_ready = false;
    adc_user = ADC_BLOCK;

    // куда, откуда, сколько; true — запустить сразу
    dma_channel_configure(block_channel, &cfg, block_samples, &adc_hw->fifo, count, true);
    block_start_us = time_us_32();
    adc_run(true);
    return true;
}

bool platform_block_done(void)
{
    return block_ready;
}

const uint16_t *platform_block_samples(void)
{
    return block_samples;
}

// время захвата блока, от запуска АЦП до последнего отсчёта
uint32_t platform_block_time_us(void)
{
    return block_end_us - block_start_us;
}

float platform_adc_volts(float code)
{
    // код × опорное напряжение / число уровней
    return code * ADC_VREF_V / ADC_LEVELS;
}

// ---- поток отсчётов ----

bool platform_stream_start(uint8_t bits)
{
    if (adc_user != ADC_FREE || (bits != 8 && bits != 16))
    {
        return false;
    }

    // при 8 битах в буфер на PLATFORM_STREAM_BYTES байт помещается
    // 1024 отсчёта по байту, при 16 — вдвое меньше по два байта;
    // длина кадра в обоих случаях одна и та же, 1030 байт
    stream_samples = bits == 8 ? PLATFORM_STREAM_BYTES : PLATFORM_STREAM_BYTES / 2;

    // при 8 битах АЦП сам отбрасывает четыре младших разряда
    adc_free_running(bits == 8);

    // канал i пишет в буфер i и по окончании запускает другой канал
    for (int i = 0; i < 2; i++)
    {
        // номер следующего канала в цепочке
        int next_channel = stream_channels[(i + 1) % 2];

        dma_channel_config cfg = dma_channel_get_default_config(stream_channels[i]);
        // размер передачи по разрядности: байты или полуслова
        channel_config_set_transfer_data_size(&cfg, bits == 8 ? DMA_SIZE_8 : DMA_SIZE_16);
        channel_config_set_read_increment(&cfg, false);
        channel_config_set_write_increment(&cfg, true);
        channel_config_set_dreq(&cfg, DREQ_ADC);
        channel_config_set_chain_to(&cfg, next_channel);
        dma_channel_configure(stream_channels[i], &cfg, stream_buffers[i], &adc_hw->fifo,
                              stream_samples, false);
        dma_channel_set_irq0_enabled(stream_channels[i], true);
        stream_ready[i] = false;
    }

    stream_overruns = 0;
    stream_next = 0;
    adc_user = ADC_STREAM;
    dma_channel_start(stream_channels[0]);
    adc_run(true);
    return true;
}

void platform_stream_stop(void)
{
    if (adc_user != ADC_STREAM)
    {
        return;
    }

    // сначала остановить отсчёты, затем каналы и их прерывания
    adc_run(false);

    // RP2040-E13: передача, начатая до прерывания канала, завершается как обычная
    // и запускает канал из цепочки. Поэтому цепочка сначала разрывается: каждый
    // канал указывает сам на себя, иначе один из них останется взведённым
    for (int i = 0; i < 2; i++)
    {
        dma_channel_config cfg = dma_get_channel_config(stream_channels[i]);
        channel_config_set_chain_to(&cfg, stream_channels[i]);
        dma_channel_set_config(stream_channels[i], &cfg, false);
    }

    for (int i = 0; i < 2; i++)
    {
        dma_channel_set_irq0_enabled(stream_channels[i], false);
        dma_channel_abort(stream_channels[i]);
        dma_channel_acknowledge_irq0(stream_channels[i]);
    }
    adc_one_shot();
    adc_user = ADC_FREE;
}

const uint8_t *platform_stream_next(uint32_t *samples)
{
    // буфер stream_next не готов
    if (!stream_ready[stream_next])
    {
        return NULL;
    }

    if (samples != NULL)
    {
        *samples = stream_samples;
    }

    return stream_buffers[stream_next];
}

void platform_stream_release(void)
{
    // снять отметку готовности, stream_next — на другой буфер
    stream_ready[stream_next] = false;
    stream_next = (stream_next + 1) % 2;
}

uint32_t platform_stream_overruns(void)
{
    return stream_overruns;
}

void platform_write(const void *data, uint32_t bytes)
{
    // false, false — без перевода строки в конце и без замены \n на \r\n
    stdio_put_string((const char *)data, (int)bytes, false, false);
}

// ---- генератор тона на ШИМ ----

bool platform_tone_set(uint32_t freq_hz)
{
    uint slice = pwm_gpio_to_slice_num(TONE_PIN);

    // 0 — тон выключен, порог 0 держит на выводе ноль;
    // модуль не выключаем: при следующей ноте он уже работает
    if (freq_hz == 0)
    {
        pwm_set_chan_level(slice, pwm_gpio_to_channel(TONE_PIN), 0);
        return true;
    }

    if (freq_hz < 20 || freq_hz > 20000)
    {
        return false;
    }

    // период в микросекундах: счётчик считает по одной;
    // TOP — период минус один, порог — половина периода, это меандр.
    // TOP и порог применяются в конце текущего периода, между нотами
    // не останется обрезанного импульса
    uint32_t period_us = TONE_COUNT_HZ / freq_hz;

    pwm_set_wrap(slice, period_us - 1);
    pwm_set_chan_level(slice, pwm_gpio_to_channel(TONE_PIN), period_us / 2);

    return true;
}

// ---- сторожевой таймер ----

bool platform_watchdog_enable(uint32_t timeout_ms)
{
    if (timeout_ms == 0 || timeout_ms > WATCHDOG_MAX_MS)
    {
        return false;
    }

    // true — не считать, пока ядро остановлено отладчиком
    watchdog_enable(timeout_ms, true);
    return true;
}

void platform_watchdog_feed(void)
{
    watchdog_update();
}

bool platform_watchdog_caused_reset(uint32_t *restarts)
{
    *restarts = watchdog_restarts;
    return watchdog_reset;
}
