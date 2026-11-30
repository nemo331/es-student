#include "platform/platform.h"
#include "systime/systime.h"

#include "led-task.h"

static led_state_t led_state = LED_STATE_BLINK;
static uint32_t period_ms = 1000;
static uint64_t last_toggle_us = 0;

void led_task_init(void)
{
    // период 1000 мс, состояние «мигает», первое переключение сразу
    period_ms = 1000;
    last_toggle_us = systime_us();

    led_state = LED_STATE_BLINK;
    platform_led_set(true);
}

void led_task_set_state(led_state_t state)
{
    led_state = state;

    // действие при входе в состояние
    switch (led_state)
    {
    case LED_STATE_OFF:
        platform_led_set(false);
        break;

    case LED_STATE_ON:
        platform_led_set(true);
        break;

    case LED_STATE_BLINK:
        // первое переключение сразу: светодиод загорается, отсчёт заново
        platform_led_set(true);
        last_toggle_us = systime_us();
        break;
    }
}

led_state_t led_task_get_state(void)
{
    return led_state;
}

bool led_task_set_period_ms(uint32_t new_period_ms)
{
    // нулевой период не имеет смысла — отказываем
    if (new_period_ms == 0)
    {
        return false;
    }

    period_ms = new_period_ms;
    return true;
}

uint32_t led_task_get_period_ms(void)
{
    return period_ms;
}

void led_task_next_state(void)
{
    switch (led_state)
    {
    case LED_STATE_OFF:
        led_task_set_state(LED_STATE_ON);
        break;

    case LED_STATE_ON:
        led_task_set_state(LED_STATE_BLINK);
        break;

    case LED_STATE_BLINK:
        led_task_set_state(LED_STATE_OFF);
        break;
    }
}

void led_task_handle(void)
{
    switch (led_state)
    {
    case LED_STATE_OFF:
    case LED_STATE_ON:
        break;

    case LED_STATE_BLINK:
        // каждые полпериода переключаем светодиод
        if (systime_period_elapsed(&last_toggle_us, (uint64_t)period_ms * 1000 / 2))
        {
            platform_led_toggle();
        }
        break;
    }
}
