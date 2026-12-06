#include "api/api.h"
#include "api/api-commands.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "bme280-driver.h"
#include "platform/platform.h"

static platform_bme_bus_t bus = {.address = 0x76};
static bme280_t sensor = {
    .interface = &bus,
    .read = platform_bme_read,
    .write = platform_bme_write,
    .time_us = platform_time_us,
    .log = platform_bme_log,
};
static uint32_t period_ms;
static uint64_t next_poll_us;

static const char *status_name(bme280_status_t status)
{
    static const char *const names[] = {
        [BME280_OK] = "BME280_OK",
        [BME280_BAD_ARGUMENT] = "BME280_BAD_ARGUMENT",
        [BME280_IO_ERROR] = "BME280_IO_ERROR",
        [BME280_WRONG_DEVICE] = "BME280_WRONG_DEVICE",
        [BME280_TIMEOUT] = "BME280_TIMEOUT",
        [BME280_UNIMPLEMENTED] = "BME280_UNIMPLEMENTED",
        [BME280_NOT_INITIALIZED] = "BME280_NOT_INITIALIZED",
    };
    return names[status];
}

static int digit(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static bool read_byte(const char *text, uint8_t *out)
{
    if (strlen(text) != 4 || text[0] != '0' || text[1] != 'x')
        return false;
    int high = digit(text[2]);
    int low = digit(text[3]);
    if (high < 0 || low < 0) return false;
    *out = (uint8_t)(16 * high + low);
    return true;
}

static bool read_u32(const char *text, uint32_t *out)
{
    if (!*text) return false;
    uint32_t value = 0;
    for (; *text; ++text)
    {
        if (*text < '0' || *text > '9') return false;
        uint32_t next = (uint32_t)(*text - '0');
        if (value > (UINT32_MAX - next) / 10u) return false;
        value = value * 10u + next;
    }
    *out = value;
    return true;
}

static void cmd_init(const command_t *command)
{
    uint8_t address = bus.address;
    if (command->argc > 1 || (command->argc == 1 &&
        (!read_byte(command->argv[0], &address) || (address != 0x76 && address != 0x77))))
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }
    bus.address = address;
    puts(status_name(bme280_init(&sensor)));
}

static void cmd_id(const command_t *command)
{
    puts(status_name(command->argc ? BME280_BAD_ARGUMENT : bme280_check_id(&sensor)));
}

static void cmd_read_regs(const command_t *command)
{
    uint8_t reg;
    uint32_t count;
    if (command->argc != 2 || !read_byte(command->argv[0], &reg) ||
        !read_u32(command->argv[1], &count) || !count || count > 256u - reg)
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }
    uint8_t data[256];
    bme280_status_t status = bme280_read_reg(&sensor, reg, data, count);
    printf("%s", status_name(status));
    if (status == BME280_OK)
        for (uint32_t i = 0; i < count; ++i) printf(" 0x%02X", data[i]);
    putchar('\n');
}

static void cmd_write_reg(const command_t *command)
{
    uint8_t reg, value;
    bme280_status_t status = BME280_BAD_ARGUMENT;
    if (command->argc == 2 && read_byte(command->argv[0], &reg) &&
        read_byte(command->argv[1], &value))
        status = bme280_write_reg(&sensor, reg, value);
    puts(status_name(status));
}

static void cmd_raw(const command_t *command)
{
    bme280_raw_t raw;
    bme280_status_t status = command->argc ? BME280_BAD_ARGUMENT
                                         : bme280_measure_raw(&sensor, &raw);
    printf("%s", status_name(status));
    if (status == BME280_OK)
        printf(" %" PRIu32 " %" PRIu32 " %u", raw.temperature, raw.pressure,
               (unsigned)raw.humidity);
    putchar('\n');
}

static void print_measurement(const char *prefix, bme280_status_t status, const bme280_sample_t *sample)
{
    printf("%s%s", prefix, status_name(status));
    if (status == BME280_OK)
    {
        int32_t temperature = sample->temperature_centi_c;
        uint32_t magnitude = temperature < 0 ? 0u - (uint32_t)temperature : (uint32_t)temperature;
        printf(" %s%" PRIu32 ".%02" PRIu32 " °C, %" PRIu32 " Pa, %" PRIu32 ".%03" PRIu32 " %%RH",
               temperature < 0 ? "-" : "", magnitude / 100u, magnitude % 100u,
               sample->pressure_pa, sample->humidity_milli_pct / 1000u,
               sample->humidity_milli_pct % 1000u);
    }
    putchar('\n');
}

static void cmd_measure(const command_t *command)
{
    bme280_sample_t sample;
    bme280_status_t status = command->argc ? BME280_BAD_ARGUMENT
                                         : bme280_measure(&sensor, &sample);
    print_measurement("", status, &sample);
}

static void cmd_telemetry(const command_t *command)
{
    uint32_t requested;
    if (command->argc != 1 || !read_u32(command->argv[0], &requested))
    {
        puts(status_name(BME280_BAD_ARGUMENT));
        return;
    }
    period_ms = requested;
    next_poll_us = platform_time_us(NULL) + (uint64_t)period_ms * 1000u;
    puts(status_name(BME280_OK));
}

void api_telemetry_handle(void)
{
    if (!period_ms) return;
    uint64_t now = platform_time_us(NULL);
    if (now < next_poll_us) return;
    next_poll_us = now + (uint64_t)period_ms * 1000u;

    bme280_sample_t sample;
    bme280_status_t status = sensor.ready ? BME280_OK : bme280_init(&sensor);
    if (status == BME280_OK) status = bme280_measure(&sensor, &sample);
    print_measurement("TM ", status, &sample);
}

const api_command_t api_commands[] = {
    {"bme_init", "[address]", cmd_init},
    {"bme_id", "check chip ID", cmd_id},
    {"read_regs", "<register> <count>", cmd_read_regs},
    {"write_reg", "<register> <value>", cmd_write_reg},
    {"bme_raw", "one raw measurement", cmd_raw},
    {"measure", "one compensated measurement", cmd_measure},
    {"bme_tm", "<period_ms>", cmd_telemetry},
};
const uint32_t api_command_count = sizeof api_commands / sizeof *api_commands;
