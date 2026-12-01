#include "platform/platform.h"
#include "systime/systime.h"

#include "button-task/button-task.h"

#include <stddef.h>


#define BOUNCE_MS 20
#define BOUNCE_US (BOUNCE_MS * 1000)

typedef enum {
    BUTTON_STATE_RELEASED,
    BUTTON_STATE_PRESS_WAIT,
    BUTTON_STATE_PRESSED,
    BUTTON_STATE_RELEASE_WAIT,
} button_state_t;

static button_state_t button_state = BUTTON_STATE_RELEASED;
static button_task_callback_t on_press = NULL;
static uint64_t edge_us = 0;
static uint32_t press_count = 0;
static bool pressed = false;

void button_task_init(button_task_callback_t callback)
{
    on_press = callback;
    button_state = BUTTON_STATE_RELEASED;
    pressed = false;
    press_count = 0;
    edge_us = systime_us();
}

void button_task_handle(void)
{
    // читаем уровень у platform
    bool level = platform_button_read();
    uint64_t now_us = systime_us();

    switch (button_state)
    {
    case BUTTON_STATE_RELEASED:
        if (level)
        {
            edge_us = now_us;
            button_state = BUTTON_STATE_PRESS_WAIT;
        }
        break;

    case BUTTON_STATE_PRESS_WAIT:
        // уровень вернулся — дребезг или помеха
        if (!level)
        {
            button_state = BUTTON_STATE_RELEASED;
        }
        // уровень продержался 20 мс — нажатие подтверждено
        else if (now_us - edge_us >= BOUNCE_US)
        {
            button_state = BUTTON_STATE_PRESSED;
            pressed = true;
            press_count++;

            // действие на нажатие задаёт main.c колбэком
            if (on_press != NULL)
            {
                on_press();
            }
        }
        break;

    case BUTTON_STATE_PRESSED:
        if (!level)
        {
            edge_us = now_us;
            button_state = BUTTON_STATE_RELEASE_WAIT;
        }
        break;

    case BUTTON_STATE_RELEASE_WAIT:
        // снова нажата — отпускание не подтвердилось
        if (level)
        {
            button_state = BUTTON_STATE_PRESSED;
        }
        else if (now_us - edge_us >= BOUNCE_US)
        {
            button_state = BUTTON_STATE_RELEASED;
            pressed = false;
        }
        break;
    }
}

// нажатой кнопку считают и в «нажата», и в «отпускание?»
bool button_task_is_pressed(void)
{
    return pressed;
}

uint32_t button_task_get_press_count(void)
{
    return press_count;
}
