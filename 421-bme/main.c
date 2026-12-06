#include "api/api.h"
#include "platform/platform.h"

int main(void)
{
    platform_init();
    stdio_text_protocol_init();
    while (1)
    {
        const command_t *command = stdio_text_protocol_handle();
        if (command) api_handle(command);
        api_telemetry_handle();
    }
}
