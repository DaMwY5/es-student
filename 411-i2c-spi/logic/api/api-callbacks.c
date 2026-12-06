#include "api/api-commands.h"

#include <stdio.h>
#include <string.h>
#include "platform/platform.h"

static int digit(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static bool parse_bytes(const command_t *command, uint8_t *bytes)
{
    for (unsigned i = 0; i < command->argc; ++i)
    {
        const char *text = command->argv[i];
        if (strlen(text) != 4 || text[0] != '0' || text[1] != 'x')
            return false;
        int high = digit(text[2]);
        int low = digit(text[3]);
        if (high < 0 || low < 0) return false;
        bytes[i] = (uint8_t)(16 * high + low);
    }
    return true;
}

static bool valid_i2c_address(uint8_t address)
{
    return address >= 0x08 && address <= 0x77;
}

static void cmd_i2c_read(const command_t *command)
{
    uint8_t args[2], value;
    if (command->argc != 2 || !parse_bytes(command, args) || !valid_i2c_address(args[0]))
        puts("error: usage i2c_read_reg <address> <register>");
    else if (!platform_i2c_read(args[0], args[1], &value))
        puts("error: i2c transfer");
    else
        printf("i2c: addr 0x%02X reg 0x%02X value 0x%02X\n", args[0], args[1], value);
}

static void cmd_i2c_write(const command_t *command)
{
    uint8_t args[3];
    if (command->argc != 3 || !parse_bytes(command, args) || !valid_i2c_address(args[0]))
        puts("error: usage i2c_write_reg <address> <register> <value>");
    else if (!platform_i2c_write(args[0], args[1], args[2]))
        puts("error: i2c transfer");
    else
        printf("i2c: addr 0x%02X reg 0x%02X sent 0x%02X\n", args[0], args[1], args[2]);
}

static void cmd_spi_read(const command_t *command)
{
    uint8_t args[3] = {0};
    if ((command->argc != 2 && command->argc != 3) ||
        !parse_bytes(command, args) || args[0] >= PLATFORM_SPI_CS_COUNT)
    {
        puts("error: usage spi_read <cs> <command> [pause_us]");
        return;
    }
    uint8_t value = platform_spi_read(args[0], args[1], args[2]);
    printf("spi: cs 0x%02X command 0x%02X value 0x%02X\n", args[0], args[1], value);
}

static void cmd_spi_write(const command_t *command)
{
    uint8_t args[3];
    if (command->argc != 3 || !parse_bytes(command, args) || args[0] >= PLATFORM_SPI_CS_COUNT)
    {
        puts("error: usage spi_write <cs> <command> <value>");
        return;
    }
    platform_spi_write(args[0], args[1], args[2]);
    printf("spi: cs 0x%02X command 0x%02X sent 0x%02X\n", args[0], args[1], args[2]);
}

const api_command_t api_commands[] = {
    {"i2c_read_reg", "<address> <register>", cmd_i2c_read},
    {"i2c_write_reg", "<address> <register> <value>", cmd_i2c_write},
    {"spi_read", "<cs> <command> [pause_us]", cmd_spi_read},
    {"spi_write", "<cs> <command> <value>", cmd_spi_write},
};
const uint32_t api_command_count = sizeof api_commands / sizeof *api_commands;
