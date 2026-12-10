#include <stdio.h>
#include "stdio-text-protocol/stdio-text-protocol.h"

#include "pico/stdlib.h"

// буфер на 64 байта: 63 символа строки и нулевой в конце
static char line[STDIO_TEXT_PROTOCOL_LINE_SIZE];

// сколько символов уже в буфере
static uint32_t length = 0;

// строка не влезла в буфер или в неё не влезли все аргументы
static bool overflow = false;

// команда, которую возвращают handle: живёт до следующего вызова
static command_t command;

void stdio_text_protocol_init(void)
{
    length = 0;
    overflow = false;
}

// строка делится на слова на месте: пробелы заменяются нулевыми
// символами, в поля структуры записываются указатели на начала слов
static const command_t *parse_line(void)
{
    command.name = NULL;
    command.argc = 0;
    command.tail = NULL;

    char *p = line;
    while (*p != '\0')
    {
        while (*p == ' ')
        {
            *p = '\0';
            p++;
        }

        if (*p == '\0')
            break;

        char *word = p;
        while (*p != '\0' && *p != ' ')
            p++;

        if (command.name == NULL)
        {
            command.name = word;
        }
        else if (command.argc < STDIO_TEXT_PROTOCOL_MAX_ARGS)
        {
            command.argv[command.argc] = word;
            command.argc++;
        }
        else if (command.tail == NULL)
        {
            // всё после четвёртого аргумента — один хвост,
            // внутренние пробелы в нём сохраняются
            command.tail = word;
        }
        else
        {
            overflow = true;
        }
    }

    command.truncated = overflow;
    overflow = false;
    length = 0;

    return &command;
}

const command_t *stdio_text_protocol_handle_with_tail(void)
{
    int symbol = getchar_timeout_us(0);

    // нет символа — команда ещё не готова
    if (symbol == PICO_ERROR_TIMEOUT)
    {
        return NULL;
    }

    // конец строки: пустую строку пропускаем, иначе печатаем перевод,
    // делим строку на слова и возвращаем команду
    if (symbol == '\r' || symbol == '\n')
    {
        if (length == 0 && !overflow)
        {
            return NULL;
        }

        putchar('\n');

        if (overflow)
        {
            // строка не влезла: команду нельзя выполнять,
            // но нужно ответить сообщением о переполнении
            command.name = NULL;
            command.argc = 0;
            command.tail = NULL;
            command.truncated = true;
            overflow = false;
            length = 0;
            return &command;
        }

        line[length] = '\0';
        return parse_line();
    }

    if (symbol == 0x08 || symbol == 0x7F)
    {
        // backspace: убрать символ и стереть его с экрана
        if (length != 0)
        {
            length--;
            fputs("\b \b", stdout);
        }
        return NULL;
    }

    if (symbol >= 0x20 && symbol <= 0x7E)
    {
        if (length < sizeof line - 1)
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
    return stdio_text_protocol_handle_with_tail();
}
