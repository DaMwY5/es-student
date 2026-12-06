#include "platform/platform.h"

#include "hardware/i2c.h"
#include "hardware/spi.h"
#include "pico/i2c_slave.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

enum { BUS_BAUD = 100000, I2C_TIMEOUT_US = 10000, SPI_CS_HOLD_US = 2, SPI_SLAVE_CS = 13 };
static const uint spi_cs_pins[PLATFORM_SPI_CS_COUNT] = {16, 5};
static platform_register_read_t i2c_read_register;
static platform_register_write_t i2c_write_register;
static uint8_t i2c_register;
static enum { I2C_REGISTER, I2C_VALUE, I2C_DONE } i2c_phase;

void platform_master_init(void)
{
    stdio_init_all();
    i2c_init(i2c0, BUS_BAUD);
    for (uint pin = 8; pin <= 9; ++pin)
    {
        gpio_disable_pulls(pin);
        gpio_set_function(pin, GPIO_FUNC_I2C);
    }

    for (uint cs = 0; cs < PLATFORM_SPI_CS_COUNT; ++cs)
    {
        gpio_init(spi_cs_pins[cs]);
        gpio_put(spi_cs_pins[cs], true);
        gpio_set_dir(spi_cs_pins[cs], GPIO_OUT);
    }
    spi_init(spi0, BUS_BAUD);
    spi_set_format(spi0, 8, SPI_CPOL_1, SPI_CPHA_1, SPI_MSB_FIRST);
    gpio_pull_down(4);
    for (uint pin = 2; pin <= 4; ++pin)
        gpio_set_function(pin, GPIO_FUNC_SPI);
}

void platform_start_core1(void (*entry)(void))
{
    multicore_launch_core1(entry);
}

bool platform_i2c_read(uint8_t address, uint8_t reg, uint8_t *value)
{
    if (i2c_write_timeout_us(i2c0, address, &reg, 1, true, I2C_TIMEOUT_US) != 1)
        return false;
    return i2c_read_timeout_us(i2c0, address, value, 1, false, I2C_TIMEOUT_US) == 1;
}

bool platform_i2c_write(uint8_t address, uint8_t reg, uint8_t value)
{
    const uint8_t data[] = {reg, value};
    return i2c_write_timeout_us(i2c0, address, data, sizeof data, false, I2C_TIMEOUT_US)
           == sizeof data;
}

uint8_t platform_spi_read(uint8_t cs, uint8_t command, uint8_t pause_us)
{
    uint8_t result;
    gpio_put(spi_cs_pins[cs], false);
    spi_write_blocking(spi0, &command, 1);
    if (pause_us) busy_wait_us_32(pause_us);
    spi_read_blocking(spi0, 0, &result, 1);
    busy_wait_us_32(SPI_CS_HOLD_US);
    gpio_put(spi_cs_pins[cs], true);
    return result;
}

void platform_spi_write(uint8_t cs, uint8_t command, uint8_t value)
{
    const uint8_t data[] = {command, value};
    gpio_put(spi_cs_pins[cs], false);
    spi_write_blocking(spi0, data, sizeof data);
    busy_wait_us_32(SPI_CS_HOLD_US);
    gpio_put(spi_cs_pins[cs], true);
}

static void i2c_slave_event(i2c_inst_t *i2c, i2c_slave_event_t event)
{
    switch (event)
    {
    case I2C_SLAVE_RECEIVE:
        while (i2c_get_read_available(i2c))
        {
            uint8_t byte = i2c_read_byte_raw(i2c);
            if (i2c_phase == I2C_REGISTER)
            {
                i2c_register = byte;
                i2c_phase = I2C_VALUE;
            }
            else if (i2c_phase == I2C_VALUE)
            {
                i2c_write_register(i2c_register, byte);
                i2c_phase = I2C_DONE;
            }
        }
        break;
    case I2C_SLAVE_REQUEST:
        i2c_write_byte_raw(i2c, i2c_read_register(i2c_register));
        break;
    case I2C_SLAVE_FINISH:
        i2c_phase = I2C_REGISTER;
        break;
    }
}

void platform_spi_slave_reset(void)
{
    spi_init(spi1, BUS_BAUD);
    spi_set_format(spi1, 8, SPI_CPOL_1, SPI_CPHA_1, SPI_MSB_FIRST);
    spi_set_slave(spi1, true);
    spi_get_hw(spi1)->dr = 0;
}

void platform_slave_init(uint8_t address, platform_register_read_t read_register,
                         platform_register_write_t write_register)
{
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_put(PICO_DEFAULT_LED_PIN, false);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);

    i2c_read_register = read_register;
    i2c_write_register = write_register;
    i2c_init(i2c1, BUS_BAUD);
    for (uint pin = 6; pin <= 7; ++pin)
    {
        gpio_disable_pulls(pin);
        gpio_set_function(pin, GPIO_FUNC_I2C);
    }
    i2c_slave_init(i2c1, address, i2c_slave_event);

    gpio_pull_up(SPI_SLAVE_CS);
    platform_spi_slave_reset();
    for (uint pin = 10; pin <= SPI_SLAVE_CS; ++pin)
        gpio_set_function(pin, GPIO_FUNC_SPI);
}

void platform_led_set(bool on)
{
    gpio_put(PICO_DEFAULT_LED_PIN, on);
}

bool platform_spi_slave_selected(void)
{
    return !gpio_get(SPI_SLAVE_CS);
}

bool platform_spi_slave_receive(uint8_t *byte)
{
    if (!spi_is_readable(spi1)) return false;
    *byte = (uint8_t)spi_get_hw(spi1)->dr;
    return true;
}

void platform_spi_slave_reply(uint8_t byte)
{
    spi_get_hw(spi1)->dr = byte;
}
