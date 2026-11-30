#include "edge-task.h"
#include "systime/systime.h"
#include <stddef.h>


// пороги, вольт: узел разряжен, порог фронта вверх, узел заряжен, порог фронта вниз
#define EMPTY_V 0.05f
#define RISE_V  2.0f
#define FULL_V  3.2f
#define FALL_V  1.3f

// каждая фаза длится не дольше 2 с, иначе замер признаётся несостоявшимся
#define TIMEOUT_US 2000000

// машина из пяти состояний
typedef enum {
    EDGE_STATE_IDLE,        // замера нет
    EDGE_STATE_DISCHARGE,   // на линии ноль, ждём разряда узла
    EDGE_STATE_RISE,        // на линии единица, идёт фронт вверх
    EDGE_STATE_CHARGE,      // узел дозаряжается до верха
    EDGE_STATE_FALL,        // на линии ноль, идёт фронт вниз
} edge_state_t;

static edge_state_t state = EDGE_STATE_IDLE;
static platform_line_mode_t mode = PLATFORM_LINE_PUSH_PULL;
static edge_task_callback_t on_done = NULL;
static uint64_t phase_start_us = 0;
static uint32_t rise_us = 0;

// уровень на линии, начало фазы — сейчас, новое состояние
static void enter(edge_state_t next)
{
    switch (next)
    {
    case EDGE_STATE_DISCHARGE:
        platform_line_set(mode, false);
        break;

    case EDGE_STATE_RISE:
        platform_line_set(mode, true);
        break;

    case EDGE_STATE_CHARGE:
        // линия остаётся единицей, узел дозаряжается
        break;

    case EDGE_STATE_FALL:
        platform_line_set(mode, false);
        break;

    default:
        break;
    }

    phase_start_us = systime_us();
    state = next;
}

// замер кончен: сначала состояние IDLE, затем вызов функции результата.
// Так функция может сразу запустить следующий замер
static void finish(bool ok, uint32_t rise_time_us, uint32_t fall_time_us)
{
    state = EDGE_STATE_IDLE;

    if (on_done != NULL)
    {
        edge_task_callback_t callback = on_done;
        on_done = NULL;
        callback(mode, ok, rise_time_us, fall_time_us);
    }
}

bool edge_task_start(platform_line_mode_t new_mode, edge_task_callback_t callback)
{
    if (state != EDGE_STATE_IDLE)
    {
        return false;
    }

    mode = new_mode;
    on_done = callback;

    enter(EDGE_STATE_DISCHARGE);

    return true;
}

void edge_task_handle(void)
{
    if (state == EDGE_STATE_IDLE)
    {
        return;
    }

    // прошедшее время фазы и напряжение узла
    uint64_t phase_us = systime_us() - phase_start_us;
    float voltage = platform_voltage_read();

    switch (state)
    {
    case EDGE_STATE_DISCHARGE:
        // узел ниже 0,05 В — разряжен: единица на линии, начало отсчёта
        if (voltage < EMPTY_V)
        {
            enter(EDGE_STATE_RISE);
        }
        else if (phase_us > TIMEOUT_US)
        {
            finish(false, 0, 0);
        }
        break;

    case EDGE_STATE_RISE:
        // узел выше 2 В — фронт вверх завершён, время запомнено
        if (voltage > RISE_V)
        {
            rise_us = (uint32_t)phase_us;
            enter(EDGE_STATE_CHARGE);
        }
        else if (phase_us > TIMEOUT_US)
        {
            finish(false, 0, 0);
        }
        break;

    case EDGE_STATE_CHARGE:
        // узел выше 3,2 В — заряжен почти до питания: ноль на линии, начало отсчёта
        if (voltage > FULL_V)
        {
            enter(EDGE_STATE_FALL);
        }
        else if (phase_us > TIMEOUT_US)
        {
            finish(false, 0, 0);
        }
        break;

    case EDGE_STATE_FALL:
        // узел ниже 1,3 В — фронт вниз завершён, результат уходит функции
        if (voltage < FALL_V)
        {
            finish(true, rise_us, (uint32_t)phase_us);
        }
        else if (phase_us > TIMEOUT_US)
        {
            finish(false, 0, 0);
        }
        break;

    default:
        break;
    }
}
