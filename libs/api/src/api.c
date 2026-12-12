#include "api/api.h"
#include "api/api-commands.h"

#include <stdio.h>
#include <string.h>

void api_handle(const command_t *command)
{
    // строка не влезла в буфер или в неё не влезли все аргументы:
    // команда не разбирается и не передаётся обработчикам
    if (command->truncated)
    {
        puts("error: command longer than 127 characters or 8 arguments");
        return;
    }

    // справка: список всех команд с описаниями
    if (strcmp(command->name, "help") == 0)
    {
        for (uint32_t i = 0; i < api_command_count; i++)
        {
            printf("%-16s %s\n", api_commands[i].name, api_commands[i].help);
        }

        return;
    }

    // поиск команды в таблице и вызов её обработчика
    for (uint32_t i = 0; i < api_command_count; i++)
    {
        if (strcmp(command->name, api_commands[i].name) == 0)
        {
             api_commands[i].callback(command);
            return;
        }
    }

    printf("error: unknown command '%s', try help\n", command->name);
}
