#include "uart-task/uart-task.h"

#include "systime/systime.h"

#include <string.h>

// пауза после передачи: 1 мс — это 115 битов на 115 200 бит/с, дольше
// 32 битов, после которых приёмник сообщает о последних байтах
#define QUIET_US 1000

typedef enum {
    UART_STATE_IDLE,
    UART_STATE_SEND,
    UART_STATE_QUIET,
} uart_state_t;

static uart_state_t state;
static platform_uart_t tx_uart;
static platform_uart_t rx_uart;
static uint8_t tx_data[UART_TASK_MAX];
static size_t tx_size;
static size_t tx_sent;
static uint64_t quiet_start_us;
static uart_task_callback_t callback;

// дописать в очередь передачи, сколько в неё помещается:
// общий шаг для старта обмена и цикла задачи
static void send_step(void)
{
    while (tx_sent < tx_size && platform_uart_put(tx_uart, tx_data[tx_sent]))
    {
        tx_sent++;
    }
}

bool uart_task_start(platform_uart_t tx, platform_uart_t rx, const uint8_t *data, size_t size,
                     uart_task_callback_t on_done)
{
    if (state != UART_STATE_IDLE || size > UART_TASK_MAX)
    {
        return false;
    }

    // в приёмнике не должно остаться ни байтов, ни ошибок прошлых обменов
    platform_uart_clear(rx);

    tx_uart = tx;
    rx_uart = rx;
    memcpy(tx_data, data, size);
    tx_size = size;
    tx_sent = 0;
    callback = on_done;
    state = UART_STATE_SEND;

    // первый байт выходит сразу, не дожидаясь следующей итерации
    // суперцикла: захват осциллографа уже идёт, и он не должен
    // промахнуться мимо короткой передачи
    send_step();

    return true;
}

void uart_task_handle(void)
{
    switch (state)
    {
    case UART_STATE_IDLE:
        break;

    case UART_STATE_SEND:
        send_step();

        // ушёл стоп-бит последнего символа
        if (tx_sent == tx_size && !platform_uart_busy(tx_uart))
        {
            quiet_start_us = systime_us();
            state = UART_STATE_QUIET;
        }
        break;

    case UART_STATE_QUIET:
        if (systime_us() - quiet_start_us >= QUIET_US)
        {
            uint8_t rx_data[UART_TASK_MAX];
            size_t size = platform_uart_read(rx_uart, rx_data, sizeof(rx_data));
            uint32_t errors = platform_uart_errors(rx_uart);

            // функцию вызываем последней: она сама может запустить следующий обмен
            state = UART_STATE_IDLE;
            callback(rx_data, size, errors);
        }
        break;
    }
}
