#include "api/api.h"
#include "platform/platform.h"
#include "slave/slave.h"

static void core1_main(void)
{
    slave_device_init();
    while (1)
    {
        slave_device_handle();
    }
}

int main(void)
{
    platform_master_init();
    platform_start_core1(core1_main);
    stdio_text_protocol_init();
    while (1)
    {
        const command_t *command = stdio_text_protocol_handle();
        if (command) api_handle(command);
    }
}
