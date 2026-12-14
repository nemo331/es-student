#include "platform.h"

#include "hardware/i2c.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

#include <stddef.h>

#define PLATFORM_MISO_PIN 16
#define PLATFORM_CS_PIN 17
#define PLATFORM_SCK_PIN 18
#define PLATFORM_MOSI_PIN 19
#define PLATFORM_DC_PIN 20
#define PLATFORM_RESET_PIN 21
#define PLATFORM_BACKLIGHT_PIN 22
#define PLATFORM_SPI_HZ 10000000

// BME280 на I²C0: GP8 — SDA, GP9 — SCL, адрес 0x76 (п4.1.1)  // ДОБАВЛЕНО
#define PLATFORM_I2C_HZ 100000                                   // ДОБАВЛЕНО
#define PLATFORM_I2C_SDA_PIN 8                                   // ДОБАВЛЕНО
#define PLATFORM_I2C_SCL_PIN 9                                   // ДОБАВЛЕНО
#define PLATFORM_SENSOR_ADDRESS 0x76                             // ДОБАВЛЕНО

typedef enum
{
    PLATFORM_GPIO_PULL_DISABLE = 0,
    PLATFORM_GPIO_PULL_UP = 1,
    PLATFORM_GPIO_PULL_DOWN = 2,
} platform_gpio_pull_t;

typedef struct
{
    uint pin;
    int dir;
    bool init_level;
    platform_gpio_pull_t pull;
} platform_gpio_t;

typedef struct
{
    platform_gpio_t cs;
    platform_gpio_t dc;
    platform_gpio_t reset;
    platform_gpio_t backlight;
} platform_t;

static pif_t pif = {0};
static platform_t platform = {0};

static void platform_gpio_set(void *context, bool high);
static bool platform_gpio_get(void *context);

static bool platform_init_gpio(gpio_pif_t *gpio_pif, platform_gpio_t *gpio,
                               uint pin, int dir, bool init_level,
                               platform_gpio_pull_t pull)
{
    if (pin >= NUM_BANK0_GPIOS)
        return false;

    *gpio = (platform_gpio_t){
        .pin = pin,
        .dir = dir,
        .init_level = init_level,
        .pull = pull,
    };

    gpio_init(pin);
    gpio_set_pulls(pin, pull == PLATFORM_GPIO_PULL_UP, pull == PLATFORM_GPIO_PULL_DOWN);
    if (dir == GPIO_OUT)
        gpio_put(pin, init_level);
    gpio_set_dir(pin, dir);

    gpio_pif->context = gpio;
    gpio_pif->get = platform_gpio_get;
    gpio_pif->set = platform_gpio_set;

    return true;
}

static void platform_gpio_set(void *context, bool high)
{
    if (context == NULL)
        return;

    const platform_gpio_t *gpio = context;
    gpio_put(gpio->pin, high);
}

static bool platform_gpio_get(void *context)
{
    if (context == NULL)
        return false;

    const platform_gpio_t *gpio = context;
    return gpio_get(gpio->pin);
}

static void platform_delay_ms(void *context, uint32_t ms)
{
    (void)context;
    sleep_ms(ms);
}

static uint64_t platform_now_ms(void *context)
{
    (void)context;
    return time_us_64() / 1000u;
}

static size_t platform_spi_read(void *context, uint8_t *buffer, size_t length)
{
    return (size_t)spi_read_blocking(context, 0, buffer, length);
}

static size_t platform_spi_write(void *context, const uint8_t *data, size_t size)
{
    return (size_t)spi_write_blocking(context, data, size);
}

// обмен с датчиком по I²C: контракт i2c-pif.h; в context лежит адрес  // ДОБАВЛЕНО

static bool platform_i2c_read(void *context, uint8_t reg, uint8_t *buffer, size_t length)  // ДОБАВЛЕНО
{
    uint8_t address = (uint8_t)(uintptr_t)context;

    if (i2c_write_blocking(i2c0, address, &reg, 1, true) != 1)
        return false;

    return i2c_read_blocking(i2c0, address, buffer, (unsigned int)length, false) == (int)length;
}

static bool platform_i2c_write(void *context, uint8_t reg, const uint8_t *data, size_t size)  // ДОБАВЛЕНО
{
    // буфер с запасом: записи конфигурации BME280 короткие
    uint8_t buffer[32];

    if (size > sizeof buffer - 1)
        return false;

    buffer[0] = reg;
    for (size_t i = 0; i < size; ++i)
        buffer[i + 1] = data[i];

    return i2c_write_blocking(i2c0, (uint8_t)(uintptr_t)context, buffer,
                              (unsigned int)size + 1, false) == (int)(size + 1);
}

static uint64_t platform_time_us(void *context)
{
    (void)context;
    return time_us_64();
}



pif_t *platform_init(void)
{
    spi_init(spi0, PLATFORM_SPI_HZ);
    gpio_set_function(PLATFORM_MISO_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PLATFORM_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PLATFORM_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_pull_down(PLATFORM_MISO_PIN);

    pif.spi.context = spi0;
    pif.spi.read = platform_spi_read;
    pif.spi.write = platform_spi_write;

    platform_init_gpio(&pif.cs, &platform.cs, PLATFORM_CS_PIN, GPIO_OUT, true, PLATFORM_GPIO_PULL_DISABLE);
    platform_init_gpio(&pif.dc, &platform.dc, PLATFORM_DC_PIN, GPIO_OUT, false, PLATFORM_GPIO_PULL_DISABLE);
    platform_init_gpio(&pif.reset, &platform.reset, PLATFORM_RESET_PIN, GPIO_OUT, true, PLATFORM_GPIO_PULL_DISABLE);
    platform_init_gpio(&pif.backlight, &platform.backlight, PLATFORM_BACKLIGHT_PIN, GPIO_OUT, false, PLATFORM_GPIO_PULL_DISABLE);

    // шина датчика: I²C0 на GP8/GP9 с подтяжками                       // ДОБАВЛЕНО
    i2c_init(i2c0, PLATFORM_I2C_HZ);                                   // ДОБАВЛЕНО
    gpio_set_function(PLATFORM_I2C_SDA_PIN, GPIO_FUNC_I2C);            // ДОБАВЛЕНО
    gpio_set_function(PLATFORM_I2C_SCL_PIN, GPIO_FUNC_I2C);            // ДОБАВЛЕНО
    gpio_pull_up(PLATFORM_I2C_SDA_PIN);                                // ДОБАВЛЕНО
    gpio_pull_up(PLATFORM_I2C_SCL_PIN);                                // ДОБАВЛЕНО

    pif.i2c.context = (void *)(uintptr_t)PLATFORM_SENSOR_ADDRESS;      // ДОБАВЛЕНО
    pif.i2c.read = platform_i2c_read;                                  // ДОБАВЛЕНО
    pif.i2c.write = platform_i2c_write;                                // ДОБАВЛЕНО

    pif.time.delay_ms = platform_delay_ms;
    pif.time.now_ms = platform_now_ms;
    pif.time.time_us = platform_time_us;


    stdio_init_all();

    return &pif;
}
