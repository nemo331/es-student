#pragma once

#include <stdbool.h>
#include <stdint.h>

// буфер на 128 байт: до 127 символов строки и нулевой в конце
#define STDIO_TEXT_PROTOCOL_LINE_SIZE 128

// до восьми аргументов в команде
#define STDIO_TEXT_PROTOCOL_MAX_ARGS 8

// команда: имя, число аргументов, массив аргументов и пометка,
// что строка принята не целиком
typedef struct {
    const char *name;     // первое слово — имя команды
    const char *argv[STDIO_TEXT_PROTOCOL_MAX_ARGS];
    uint32_t argc;   // число аргументов
    char *tail;      // остаток строки после следующего пробела (п4.3.3)
    bool truncated;  // строка не влезла в буфер или в неё не влезли все аргументы
} command_t;

void stdio_text_protocol_init(void);

const command_t *stdio_text_protocol_handle(void);

const command_t *stdio_text_protocol_handle_with_tail(void);

// true, если в последней разобранной строке кавычки записаны неверно
bool stdio_text_protocol_error(void);
