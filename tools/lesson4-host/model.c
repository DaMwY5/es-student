#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/api.h"
#include "bme280-model.h"
#include "pico/stdlib.h"
#include "platform/platform.h"

static bme280_model_t sensor;
static const char *input;

int getchar_timeout_us(uint32_t timeout)
{
    (void)timeout;
    return *input ? (unsigned char)*input++ : PICO_ERROR_TIMEOUT;
}

#ifdef MODEL_DRIVER

bool platform_bme_read(void *interface, uint8_t reg, uint8_t *buffer, size_t length)
{
    const platform_bme_bus_t *bus = interface;
    return bus->address == 0x76 && bme280_model_read(&sensor, reg, buffer, length);
}

bool platform_bme_write(void *interface, uint8_t reg, const uint8_t *data, size_t size)
{
    const platform_bme_bus_t *bus = interface;
    return bus->address == 0x76 && bme280_model_write(&sensor, reg, data, size);
}

uint64_t platform_time_us(void *interface)
{
    (void)interface;
    return bme280_model_time_us(&sensor);
}

void platform_bme_log(void *interface, const char *message)
{
    (void)interface;
    puts(message);
}

#else

#include "slave/slave.h"

static bool spi_sensor_connected;
static uint8_t slave_address;
static platform_register_read_t slave_read;
static platform_register_write_t slave_write;
static bool selected, pending;
static uint8_t spi_rx, spi_tx;

void platform_slave_init(uint8_t address, platform_register_read_t read_register,
                         platform_register_write_t write_register)
{
    slave_address = address;
    slave_read = read_register;
    slave_write = write_register;
}

void platform_led_set(bool on)
{
    (void)on;
}

bool platform_i2c_read(uint8_t address, uint8_t reg, uint8_t *value)
{
    if (address != slave_address)
        return address == 0x76 && bme280_model_read(&sensor, reg, value, 1);
    *value = slave_read(reg);
    return true;
}

bool platform_i2c_write(uint8_t address, uint8_t reg, uint8_t value)
{
    if (address != slave_address)
        return address == 0x76 && bme280_model_write(&sensor, reg, &value, 1);
    slave_write(reg, value);
    return true;
}

bool platform_spi_slave_selected(void) { return selected; }

bool platform_spi_slave_receive(uint8_t *byte)
{
    if (!pending) return false;
    pending = false;
    *byte = spi_rx;
    return true;
}

void platform_spi_slave_reply(uint8_t byte) { spi_tx = byte; }
void platform_spi_slave_reset(void) { spi_tx = 0; }

static void spi_clock_byte(uint8_t byte)
{
    spi_rx = byte;
    pending = true;
    slave_device_handle();
}

static uint8_t spi_frame(uint8_t command, uint8_t data)
{
    selected = true;
    spi_clock_byte(command);
    uint8_t reply = spi_tx;
    spi_clock_byte(data);
    selected = false;
    slave_device_handle();
    return reply;
}

uint8_t platform_spi_read(uint8_t cs, uint8_t command, uint8_t pause_us)
{
    (void)pause_us;
    if (cs == 1) return spi_frame(command, 0);
    uint8_t reply = 0;
    if (spi_sensor_connected && (command & 0x80))
        bme280_model_read(&sensor, command, &reply, 1);
    return reply;
}

void platform_spi_write(uint8_t cs, uint8_t command, uint8_t value)
{
    if (cs == 1) spi_frame(command, value);
    else if (spi_sensor_connected && !(command & 0x80))
        bme280_model_write(&sensor, command | 0x80, &value, 1);
}

#endif

int main(int argc, char **argv)
{
    bme280_model_init(&sensor);
    stdio_text_protocol_init();
#ifndef MODEL_DRIVER
    spi_sensor_connected = argc == 2 && strcmp(argv[1], "spi-sensor") == 0;
    slave_device_init();
#else
    (void)argc;
    (void)argv;
#endif

    char line[256];
    while (fgets(line, sizeof line, stdin))
    {
        char *command;
        uint64_t now = strtoull(line, &command, 10);
        if (*command++ != ' ') return 1;
        if (now > sensor.now_us) sensor.now_us = now;
        if (*command != '\n')
        {
            // Advance virtual time even when the probe polls without a pause.
            sensor.now_us += 1000;
            input = command;
            while (*input)
            {
                const command_t *request = stdio_text_protocol_handle();
                if (request) api_handle(request);
            }
        }
#ifdef MODEL_DRIVER
        api_telemetry_handle();
#endif
        printf("@DONE %" PRIu64 "\n", sensor.now_us);
        fflush(stdout);
    }
    return 0;
}
