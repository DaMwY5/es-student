#include "bme280-driver.h"
#include "bme280-regs.h"

static bme280_status_t check_id(bme280_t *sensor)
{
    uint8_t id;
    if (!sensor->read(sensor->interface, REG_ID, &id, 1)) return BME280_IO_ERROR;
    return id == CHIP_ID ? BME280_OK : BME280_WRONG_DEVICE;
}

static bool write_byte(bme280_t *sensor, uint8_t reg, uint8_t value)
{
    return sensor->write(sensor->interface, reg, &value, 1);
}

static bme280_status_t wait_ready(bme280_t *sensor, bool resetting)
{
    uint64_t start = sensor->time_us(sensor->interface);
    if (resetting)
    {
        while (sensor->time_us(sensor->interface) - start < RESET_STARTUP_US) {}
    }

    while (sensor->time_us(sensor->interface) - start < READY_TIMEOUT_US)
    {
        uint8_t regs[2] = {0};
        if (!sensor->read(sensor->interface, REG_STATUS, regs, resetting ? 1 : 2))
            return BME280_IO_ERROR;
        if (sensor->time_us(sensor->interface) - start >= READY_TIMEOUT_US)
            break;
        if (resetting ? !(regs[0] & STATUS_IM_UPDATE)
                      : !(regs[0] & STATUS_MEASURING) && !(regs[1] & MODE_MASK))
            return BME280_OK;
    }

    if (sensor->log)
        sensor->log(sensor->interface, resetting ? "Истекло время ожидания после сброса"
                                                 : "Истекло время ожидания измерения");
    return BME280_TIMEOUT;
}

static uint16_t le16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | (uint16_t)bytes[1] << 8;
}

static int16_t signed_field(uint16_t value, uint16_t sign)
{
    return (int16_t)((int32_t)(value ^ sign) - sign);
}

static int16_t signed_le16(const uint8_t *bytes)
{
    return signed_field(le16(bytes), 0x8000);
}

static bool read_calibration(bme280_t *sensor, bme280_calibration_t *out)
{
    uint8_t tp[26], h[7];
    if (!sensor->read(sensor->interface, REG_CAL_TP_H1, tp, sizeof tp) ||
        !sensor->read(sensor->interface, REG_CAL_H2_H6, h, sizeof h))
        return false;

    *out = (bme280_calibration_t){
        .dig_T1 = le16(tp),
        .dig_T2 = signed_le16(tp + 2),
        .dig_T3 = signed_le16(tp + 4),
        .dig_P1 = le16(tp + 6),
        .dig_P2 = signed_le16(tp + 8),
        .dig_P3 = signed_le16(tp + 10),
        .dig_P4 = signed_le16(tp + 12),
        .dig_P5 = signed_le16(tp + 14),
        .dig_P6 = signed_le16(tp + 16),
        .dig_P7 = signed_le16(tp + 18),
        .dig_P8 = signed_le16(tp + 20),
        .dig_P9 = signed_le16(tp + 22),
        .dig_H1 = tp[25],
        .dig_H2 = signed_le16(h),
        .dig_H3 = h[2],
        .dig_H4 = signed_field((uint16_t)h[3] << 4 | (h[4] & 0x0F), 0x800),
        .dig_H5 = signed_field((uint16_t)h[5] << 4 | (h[4] >> 4), 0x800),
        .dig_H6 = (int8_t)signed_field(h[6], 0x80),
    };
    return true;
}

bme280_status_t bme280_init(bme280_t *sensor)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    sensor->_init = false;
    sensor->ready = false;
    if (!sensor->read || !sensor->write || !sensor->time_us)
        return BME280_BAD_ARGUMENT;

    bme280_status_t status = check_id(sensor);
    if (status != BME280_OK)
    {
        if (sensor->log)
            sensor->log(sensor->interface, status == BME280_IO_ERROR
                ? "Не удалось прочитать регистр ID" : "Идентификатор не соответствует BME280");
        return status;
    }
    if (!write_byte(sensor, REG_RESET, SOFT_RESET)) return BME280_IO_ERROR;
    status = wait_ready(sensor, true);
    if (status != BME280_OK) return status;

    bme280_calibration_t calibration;
    if (!read_calibration(sensor, &calibration) ||
        !write_byte(sensor, REG_CONFIG, 0) ||
        !write_byte(sensor, REG_CTRL_HUM, OSRS_X1) ||
        !write_byte(sensor, REG_CTRL_MEAS, CTRL_MEAS_X1))
        return BME280_IO_ERROR;

    sensor->calibration = calibration;
    sensor->_init = true;
    sensor->ready = true;
    return BME280_OK;
}

bme280_status_t bme280_check_id(bme280_t *sensor)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    if (!sensor->_init) return BME280_NOT_INITIALIZED;
    if (!sensor->read) return BME280_BAD_ARGUMENT;
    return check_id(sensor);
}

bme280_status_t bme280_read_reg(bme280_t *sensor, uint8_t reg, uint8_t *buffer, size_t length)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    if (!sensor->_init) return BME280_NOT_INITIALIZED;
    if (!sensor->read || !buffer || !length || length > 256u - reg)
        return BME280_BAD_ARGUMENT;
    return sensor->read(sensor->interface, reg, buffer, length) ? BME280_OK : BME280_IO_ERROR;
}

bme280_status_t bme280_write_reg(bme280_t *sensor, uint8_t reg, uint8_t value)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    if (!sensor->_init) return BME280_NOT_INITIALIZED;
    if (!sensor->write) return BME280_BAD_ARGUMENT;
    sensor->ready = false;
    return write_byte(sensor, reg, value) ? BME280_OK : BME280_IO_ERROR;
}

static uint32_t read_adc20(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 12 | (uint32_t)bytes[1] << 4 | bytes[2] >> 4;
}

bme280_status_t bme280_measure_raw(bme280_t *sensor, bme280_raw_t *out)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    if (!sensor->_init) return BME280_NOT_INITIALIZED;
    if (!out || !sensor->ready || !sensor->read || !sensor->write || !sensor->time_us)
        return BME280_BAD_ARGUMENT;

    sensor->ready = false;
    if (!write_byte(sensor, REG_CTRL_MEAS, CTRL_MEAS_X1 | MODE_FORCED))
        return BME280_IO_ERROR;
    bme280_status_t status = wait_ready(sensor, false);
    if (status != BME280_OK) return status;

    uint8_t data[8];
    if (!sensor->read(sensor->interface, REG_DATA, data, sizeof data))
        return BME280_IO_ERROR;
    *out = (bme280_raw_t){
        .pressure = read_adc20(data),
        .temperature = read_adc20(data + 3),
        .humidity = (uint16_t)((uint16_t)data[6] << 8 | data[7]),
    };
    sensor->ready = true;
    return BME280_OK;
}

// Bosch BME280 Datasheet, section 4.2.3. Shared t_fine is local to one sample.
static int32_t compensate_temperature(uint32_t adc, const bme280_calibration_t *cal,
                                      int32_t *t_fine)
{
    int64_t linear_delta = (int64_t)(adc >> 3) - 2 * cal->dig_T1;
    int64_t quadratic_delta = (int64_t)(adc >> 4) - cal->dig_T1;
    int64_t linear = (linear_delta * cal->dig_T2) >> 11;
    int64_t quadratic = (quadratic_delta * quadratic_delta) >> 12;
    quadratic = (quadratic * cal->dig_T3) >> 14;
    *t_fine = (int32_t)(linear + quadratic);
    return (*t_fine * 5 + 128) >> 8;
}

static uint32_t compensate_pressure(uint32_t adc, int32_t t_fine,
                                    const bme280_calibration_t *cal)
{
    int64_t temperature_offset = (int64_t)t_fine - 128000;
    int64_t temperature_squared = temperature_offset * temperature_offset;
    int64_t offset = temperature_squared * cal->dig_P6;
    offset += temperature_offset * cal->dig_P5 * (1LL << 17);
    offset += cal->dig_P4 * (1LL << 35);

    int64_t divisor = (temperature_squared * cal->dig_P3) >> 8;
    divisor += temperature_offset * cal->dig_P2 * (1LL << 12);
    divisor = (((1LL << 47) + divisor) * cal->dig_P1) >> 33;
    if (divisor == 0) return 0;

    int64_t pressure = (1LL << 20) - adc;
    pressure = ((pressure * (1LL << 31) - offset) * 3125) / divisor;
    int64_t scaled_pressure = pressure >> 13;
    int64_t quadratic = (cal->dig_P9 * scaled_pressure * scaled_pressure) >> 25;
    int64_t linear = (cal->dig_P8 * pressure) >> 19;
    uint32_t pressure_q24_8 = (uint32_t)(((pressure + quadratic + linear) >> 8) +
                                        cal->dig_P7 * 16);
    return (uint32_t)(((uint64_t)pressure_q24_8 + 128) / 256);
}

static uint32_t compensate_humidity(uint16_t adc, int32_t t_fine,
                                    const bme280_calibration_t *cal)
{
    int64_t temperature_offset = (int64_t)t_fine - 76800;
    int64_t adjusted_adc = (int64_t)adc * (1LL << 14);
    adjusted_adc -= cal->dig_H4 * (1LL << 20);
    adjusted_adc -= cal->dig_H5 * temperature_offset;
    adjusted_adc = (adjusted_adc + 16384) >> 15;

    int64_t factor_h6 = (temperature_offset * cal->dig_H6) >> 10;
    int64_t factor_h3 = ((temperature_offset * cal->dig_H3) >> 11) + 32768;
    int64_t gain = (factor_h6 * factor_h3) >> 10;
    gain = ((gain + 2097152) * cal->dig_H2 + 8192) >> 14;
    int64_t humidity = adjusted_adc * gain;
    int64_t scaled_humidity = humidity >> 15;
    humidity -= (((scaled_humidity * scaled_humidity) >> 7) * cal->dig_H1) >> 4;

    const int64_t limit = 100LL << 22;
    if (humidity < 0) humidity = 0;
    if (humidity > limit) humidity = limit;
    uint32_t humidity_q22_10 = (uint32_t)(humidity >> 12);
    return (humidity_q22_10 * 1000 + 512) / 1024;
}

bme280_status_t bme280_measure(bme280_t *sensor, bme280_sample_t *out)
{
    if (!sensor) return BME280_BAD_ARGUMENT;
    if (!sensor->_init) return BME280_NOT_INITIALIZED;
    if (!out) return BME280_BAD_ARGUMENT;

    bme280_raw_t raw;
    bme280_status_t status = bme280_measure_raw(sensor, &raw);
    if (status != BME280_OK) return status;

    const bme280_calibration_t *cal = &sensor->calibration;
    int32_t t_fine;
    int32_t temperature = compensate_temperature(raw.temperature, cal, &t_fine);
    *out = (bme280_sample_t){
        .temperature_centi_c = temperature,
        .pressure_pa = compensate_pressure(raw.pressure, t_fine, cal),
        .humidity_milli_pct = compensate_humidity(raw.humidity, t_fine, cal),
    };
    return BME280_OK;
}
