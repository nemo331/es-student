#pragma once

#include <stdint.h>

typedef void (*time_pif_delay_ms_t)(void *context, uint32_t ms);
typedef uint64_t (*time_pif_now_ms_t)(void *context);

typedef struct
{
    void *context;
    void (*delay_ms)(void *context, uint32_t ms);
    uint64_t (*now_ms)(void *context);
    uint64_t (*time_us)(void *context);  // ДОБАВЛЕНО: монотонные микросекунды для BME280
} time_pif_t;
