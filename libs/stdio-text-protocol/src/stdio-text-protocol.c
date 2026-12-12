#include <stdio.h>
#include <string.h>

#include "stdio-text-protocol/stdio-text-protocol.h"

#include "pico/stdlib.h"

// буфер на 128 байт: до 127 символов строки и нулевой в конце
static char line[STDIO_TEXT_PROTOCOL_LINE_SIZE];

// сколько символов уже в буфере
static uint32_t length = 0;

// строка не влезла в буфер или в неё не влезли все аргументы
static bool overflow = false;

// в последней разобранной строке кавычки записаны неверно
static bool quote_error = false;

// команда, которую возвращает handle: живёт до следующего вызова
static command_t command;

void stdio_text_protocol_init(void)
{
    length = 0;
    overflow = false;
    quote_error = false;
}

// делит строку на слова на месте: пробелы замещаем нулями.
// Первое слово — имя команды, в argv оно не попадает.
// В двойных кавычках пробелы сохраняются, \" даёт кавычку,
// \\ — обратную косую черту
static void split(void)
{
    line[length] = '\0';

    command.argc = 0;
    command.name = "";
    command.tail = NULL;
    command.truncated = overflow;

    uint32_t i = 0;

    // ведущие пробелы пропускаем
    while (i < length && line[i] == ' ')
        i++;

    if (i >= length)
        return;

    // первое слово — имя команды
    command.name = &line[i];

    while (i < length && line[i] != ' ')
        i++;

    // остальные слова — аргументы
    while (i < length)
    {
        // пробелы замещаем нулями: они завершают предыдущее слово
        while (i < length && line[i] == ' ')
        {
            line[i] = '\0';
            i++;
        }

        if (i >= length)
            break;

        char *token;

        if (line[i] == '"')
        {
            // содержимое до закрывающей кавычки — один аргумент
            i++;
            token = &line[i];

            bool closed = false;

            while (i < length)
            {
                // \" даёт кавычку, \\ — обратную косую черту
                if (line[i] == '\\' && i + 1 < length &&
                    (line[i + 1] == '"' || line[i + 1] == '\\'))
                {
                    memmove(&line[i], &line[i + 1], length - i);
                    length--;
                    i++;
                    continue;
                }

                if (line[i] == '"')
                {
                    line[i] = '\0';
                    i++;
                    closed = true;
                    break;
                }

                i++;
            }

            if (!closed)
            {
                quote_error = true;
                return;
            }

            // закрывающая кавычка стоит перед пробелом или концом строки
            if (i < length && line[i] != ' ')
            {
                quote_error = true;
                return;
            }
        }
        else
        {
            token = &line[i];

            while (i < length && line[i] != ' ')
                i++;
        }

        // в буфере не влезли все аргументы — строка усечена
        if (command.argc < STDIO_TEXT_PROTOCOL_MAX_ARGS)
            command.argv[command.argc] = token;
        else
            command.truncated = true;

        command.argc++;

        // строка кончилась — слово было последним
        if (i >= length)
            break;

        // пробел завершает слово; tail указывает на остаток после него
        line[i] = '\0';
        i++;
        command.tail = &line[i];
    }
}

static const command_t *receive(void)
{
    int symbol = getchar_timeout_us(0);

    // нет символа — команда не готова
    if (symbol == PICO_ERROR_TIMEOUT)
    {
        return NULL;
    }

    // конец строки: пустую строку пропускаем, иначе печатаем перевод
    // строки, делим строку на слова и возвращаем команду
    if (symbol == '\r' || symbol == '\n')
    {
        if (length == 0 && !overflow)
        {
            return NULL;
        }

        putchar('\n');

        quote_error = false;

        if (overflow)
        {
            command.argc = 0;
            command.name = "";
            command.truncated = true;
        }
        else
        {
            split();
        }

        length = 0;
        overflow = false;

        return &command;
    }

    // Backspace (0x08 или 0x7f): убираем последний символ и стираем его
    if (symbol == 0x08 || symbol == 0x7f)
    {
        if (length > 0)
        {
            length--;
            printf("\b \b");
        }
        return NULL;
    }

    // печатный символ: кладём в буфер и повторяем в терминал;
    // буфер полон — помечаем строку как переполненную
    if (symbol >= 0x20 && symbol <= 0x7e)
    {
        if (length + 1 < STDIO_TEXT_PROTOCOL_LINE_SIZE)
        {
            line[length] = (char)symbol;
            length++;
            putchar(symbol);
        }
        else
        {
            overflow = true;
        }
    }

    return NULL;
}

const command_t *stdio_text_protocol_handle(void)
{
    return receive();
}

const command_t *stdio_text_protocol_handle_with_tail(void)
{
    return receive();
}

bool stdio_text_protocol_error(void)
{
    return quote_error;
}
