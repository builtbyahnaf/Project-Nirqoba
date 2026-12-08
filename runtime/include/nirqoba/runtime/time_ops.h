#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// UTC wall-clock timestamps relative to the Unix epoch (1970-01-01T00:00:00Z).
int64_t nrq_wall_unix_sec(void);
int64_t nrq_wall_unix_ms(void);
int64_t nrq_wall_unix_us(void);

// High-resolution monotonic timestamps backed by Win32 QPC/QPF.
int64_t nrq_monotonic_ms(void);
int64_t nrq_monotonic_us(void);

// Synchronous blocking thread sleep for `ms` milliseconds.
void nrq_time_sleep_ms(uint32_t ms);

#ifdef __cplusplus
}
#endif
