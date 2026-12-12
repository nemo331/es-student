#include "api/api.h"
#include "api-callbacks.h"
#include "platform/platform.h"
#include "middleware/middleware.h"
#include "stdio-text-protocol/stdio-text-protocol.h"
#include "ui/ui.h"
#include <stdio.h>


int main(void)
{
    pif_t *pif = platform_init();
    middleware_t *middleware = middleware_init(pif);

    ui_bands(&middleware->display);
    ui_es(&middleware->display);

    api_init(middleware);
    stdio_text_protocol_init();

    while (1)
    {
        const command_t *command = stdio_text_protocol_handle_with_tail();

        if (command == NULL)
            continue;

        // кавычки записаны неверно — команда не доходит до API
        if (stdio_text_protocol_error())
        {
            puts("ERR_ARGS");
            continue;
        }

        api_handle(command);
    }
}
