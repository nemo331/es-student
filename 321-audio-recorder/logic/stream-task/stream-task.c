#include "stream-task/stream-task.h"

#include <stddef.h>

#include "platform/platform.h"

static stream_task_callback_t on_frame = NULL;
static stream_state_t state = STREAM_STATE_IDLE;
static uint8_t bits = 0;
static uint32_t frame_number;
static uint32_t total_frames;
static uint32_t total_samples;

void stream_task_init(stream_task_callback_t callback)
{
    on_frame = callback;
    state = STREAM_STATE_IDLE;
    bits = 0;
    frame_number = 0;
    total_frames = 0;
    total_samples = 0;
}

bool stream_task_start(uint8_t new_bits)
{
    // поток уже идёт или разрядность не та
    if (state == STREAM_STATE_RUN || (new_bits != 16 && new_bits != 8))
    {
        return false;
    }

    // platform его не начал
    if (!platform_stream_start(new_bits))
    {
        return false;
    }

    bits = new_bits;
    frame_number = 0;
    total_frames = 0;
    total_samples = 0;
    state = STREAM_STATE_RUN;

    return true;
}

void stream_task_stop(void)
{
    if (state != STREAM_STATE_RUN)
    {
        return;
    }

    platform_stream_stop();
    state = STREAM_STATE_IDLE;
}

void stream_task_handle(void)
{
    if (state != STREAM_STATE_RUN || on_frame == NULL)
    {
        return;
    }

    uint32_t samples;
    const uint8_t *data = platform_stream_next(&samples);

    // буфер ещё не готов
    if (data == NULL)
    {
        return;
    }

    stream_header_t header;
    header.sync_word = STREAM_SYNC_WORD;
    header.number = (uint16_t)frame_number;
    header.count = (uint16_t)samples;

    // при 16 битах отсчётов вдвое меньше байтов, при 8 — поровну
    uint32_t frame_bytes = (bits == 16) ? samples * 2 : samples;

    on_frame(&header, data, frame_bytes);
    platform_stream_release();

    frame_number++;
    total_frames++;
    total_samples += samples;
}

stream_state_t stream_task_get_state(void)
{
    return state;
}

uint8_t stream_task_get_bits(void)
{
    return bits;
}

uint32_t stream_task_get_frames(void)
{
    return total_frames;
}

uint32_t stream_task_get_samples(void)
{
    return total_samples;
}

uint32_t stream_task_get_overruns(void)
{
    return platform_stream_overruns();
}
