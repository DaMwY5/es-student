#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { uint8_t address; } platform_bme_bus_t;

void platform_init(void);
bool platform_bme_read(void *interface, uint8_t reg, uint8_t *buffer, size_t length);
bool platform_bme_write(void *interface, uint8_t reg, const uint8_t *data, size_t size);
uint64_t platform_time_us(void *interface);
void platform_bme_log(void *interface, const char *message);
