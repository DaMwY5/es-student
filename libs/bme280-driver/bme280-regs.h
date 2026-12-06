#pragma once

enum {
    REG_CAL_TP_H1 = 0x88,
    REG_ID = 0xD0,
    REG_RESET = 0xE0,
    REG_CAL_H2_H6 = 0xE1,
    REG_CTRL_HUM = 0xF2,
    REG_STATUS = 0xF3,
    REG_CTRL_MEAS = 0xF4,
    REG_CONFIG = 0xF5,
    REG_DATA = 0xF7,
    CHIP_ID = 0x60,
    SOFT_RESET = 0xB6,
    STATUS_IM_UPDATE = 1 << 0,
    STATUS_MEASURING = 1 << 3,
    MODE_MASK = 0x03,
    MODE_FORCED = 0x01,
    OSRS_X1 = 0x01,
    CTRL_MEAS_X1 = (OSRS_X1 << 5) | (OSRS_X1 << 2),
    RESET_STARTUP_US = 2000,
    READY_TIMEOUT_US = 20000,
};
