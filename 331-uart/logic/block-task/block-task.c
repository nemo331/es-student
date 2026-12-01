#include "block-task/block-task.h"

// буфер, в который DMA пишет отсчёты; DMA пишет напрямую,
// поэтому буфер живёт в задаче, а не на стеке
static uint16_t block_buffer[PLATFORM_BLOCK_MAX];

static block_task_callback_t callback;
static bool busy;

bool block_task_start(block_task_callback_t on_done)
{
    if (busy || on_done == NULL)
    {
        return false;
    }

    if (!platform_block_start(block_buffer, PLATFORM_BLOCK_MAX, on_done))
    {
        return false;
    }

    callback = on_done;
    busy = true;
    return true;
}

void block_task_handle(void)
{
    if (!busy || !platform_block_ready())
    {
        return;
    }

    busy = false;
    callback(block_buffer, PLATFORM_BLOCK_MAX);
}
