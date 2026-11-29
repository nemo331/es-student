#include "block-task/block-task.h"

#include <stddef.h>

#include "platform/platform.h"

static block_task_callback_t on_block = NULL;
static uint32_t block_count;

bool block_task_start(uint32_t count, block_task_callback_t callback)
{
    // захват уже идёт или platform его не начал
    if (!platform_block_start(count))
    {
        return false;
    }

    block_count = count;
    on_block = callback;
    return true;
}

void block_task_handle(void)
{
    // функции нет или блок не готов
    if (on_block == NULL || !platform_block_done())
    {
        return;
    }

    // забыть функцию до вызова: она сама может запустить следующий захват
    block_task_callback_t callback = on_block;
    on_block = NULL;

    callback(platform_block_samples(), block_count, platform_block_time_us());
}
