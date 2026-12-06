#include "platform/platform.h"

#include <stdio.h>
#include <string.h>
#include "hardware/i2c.h"
#include "pico/stdlib.h"

enum { I2C_BAUD = 100000, I2C_TIMEOUT_US = 30000 };

void platform_init(void)
{
    stdio_init_all();
    i2c_init(i2c0, I2C_BAUD);
    for (uint pin = 8; pin <= 9; ++pin)
    {
        gpio_disable_pulls(pin);
        gpio_set_function(pin, GPIO_FUNC_I2C);
    }
}

bool platform_bme_read(void *interface, uint8_t reg, uint8_t *buffer, size_t length)
{
    const platform_bme_bus_t *bus = interface;
    absolute_time_t deadline = make_timeout_time_us(I2C_TIMEOUT_US);
    if (i2c_write_blocking_until(i2c0, bus->address, &reg, 1, true, deadline) != 1)
        return false;
    return i2c_read_blocking_until(i2c0, bus->address, buffer, length, false, deadline)
           == (int)length;
}

bool platform_bme_write(void *interface, uint8_t reg, const uint8_t *data, size_t size)
{
    const platform_bme_bus_t *bus = interface;
    uint8_t bytes[257];
    if (!size || size > 256u - reg) return false;
    bytes[0] = reg;
    memcpy(bytes + 1, data, size);
    return i2c_write_timeout_us(i2c0, bus->address, bytes, size + 1, false, I2C_TIMEOUT_US)
           == (int)(size + 1);
}

uint64_t platform_time_us(void *interface)
{
    (void)interface;
    return time_us_64();
}

void platform_bme_log(void *interface, const char *message)
{
    (void)interface;
    puts(message);
}
