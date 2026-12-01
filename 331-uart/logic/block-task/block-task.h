// block-task.h — задача захвата: запускает DMA-захват отсчётов АЦП
// и отдаёт готовый блок функции, переданной при запуске
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "platform/platform.h"

// готовый блок: отсчёты АЦП
typedef void (*block_task_callback_t)(const uint16_t *samples, size_t count);

// false — захват уже идёт или на платформе нет свободного канала
bool block_task_start(block_task_callback_t on_done);

// вызывается на каждой итерации суперцикла, не ждёт
void block_task_handle(void);
