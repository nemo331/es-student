#pragma once

#include <stdbool.h>
#include <stdint.h>

// буфер на 128 байт: до 127 символов строки и нулевой в конце
#define STDIO_TEXT_PROTOCOL_LINE_SIZE 128

// до восьми аргументов в команде
#define STDIO_TEXT_PROTOCOL_MAX_ARGS 8

// команда: имя, число аргументов, массив аргументов и пометка,
// что строка принята не целиком
typedef struct
{
    const char *name;
    uint32_t argc;
    const char *argv[STDIO_TEXT_PROTOCOL_MAX_ARGS];

    // текст после четвёртого аргумента, NULL если его нет;
    // живёт до следующего вызова, как и вся команда
    const char *tail;

    // строка длиннее буфера или аргументов больше, чем помещается:
    // команда принята не целиком, выполнять её нельзя
    bool truncated;
} command_t;

void stdio_text_protocol_init(void);

const command_t *stdio_text_protocol_handle(void);

const command_t *stdio_text_protocol_handle_with_tail(void);

// true, если в последней разобранной строке кавычки записаны неверно
bool stdio_text_protocol_error(void);
