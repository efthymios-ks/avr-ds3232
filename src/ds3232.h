#ifndef DS3232_H
#define DS3232_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#include "ds3232_config.h"

// Return codes for every public call. DS3232_OK is zero so callers can write
//     if (ds3232_write_time(&t) != DS3232_OK) { ... }
typedef enum {
    DS3232_OK = 0,
    DS3232_ERROR_I2C,
    DS3232_ERROR_RANGE,
} ds3232_status;

// Day-of-week constants, Monday = 1 per ISO 8601.
#define DS3232_MONDAY     1u
#define DS3232_TUESDAY    2u
#define DS3232_WEDNESDAY  3u
#define DS3232_THURSDAY   4u
#define DS3232_FRIDAY     5u
#define DS3232_SATURDAY   6u
#define DS3232_SUNDAY     7u

// Month-of-year constants.
#define DS3232_JANUARY    1u
#define DS3232_FEBRUARY   2u
#define DS3232_MARCH      3u
#define DS3232_APRIL      4u
#define DS3232_MAY        5u
#define DS3232_JUNE       6u
#define DS3232_JULY       7u
#define DS3232_AUGUST     8u
#define DS3232_SEPTEMBER  9u
#define DS3232_OCTOBER   10u
#define DS3232_NOVEMBER  11u
#define DS3232_DECEMBER  12u

// Date and time passed to and from the RTC. All fields are decimal; the driver
// handles BCD conversion. Hours are always 24-hour mode (the DS3232 supports 12
// and 24 hour; v2 picks 24 to keep the API small).
typedef struct {
    uint8_t seconds;      // 0-59
    uint8_t minutes;      // 0-59
    uint8_t hours;        // 0-23
    uint8_t day_of_week;  // 1-7, DS3232_MONDAY..DS3232_SUNDAY
    uint8_t day_of_month; // 1-31
    uint8_t month;        // 1-12, DS3232_JANUARY..DS3232_DECEMBER
    uint16_t year;        // 2000-2099
} ds3232_time;

// Alarm match modes. Alarm 1 has seconds resolution; alarm 2 has minute
// resolution. Values in the 0..4 range target alarm 1; 10..13 target alarm 2.
typedef enum {
    DS3232_ALARM1_MATCH_SECONDS = 0,
    DS3232_ALARM1_MATCH_MINUTES_SECONDS,
    DS3232_ALARM1_MATCH_HOURS_MINUTES_SECONDS,
    DS3232_ALARM1_MATCH_DAY_OF_MONTH,
    DS3232_ALARM1_MATCH_DAY_OF_WEEK,
    DS3232_ALARM2_MATCH_MINUTES = 10,
    DS3232_ALARM2_MATCH_HOURS_MINUTES,
    DS3232_ALARM2_MATCH_DAY_OF_MONTH,
    DS3232_ALARM2_MATCH_DAY_OF_WEEK,
} ds3232_alarm_mode;

// Lifecycle. Initialises the underlying TWI peripheral; call this once before
// any other ds3232_* function. Does not touch the RTC itself.
ds3232_status ds3232_init(void);

// Time read / write. ds3232_write_time rejects years outside 2000..2099 with
// DS3232_ERROR_RANGE. ds3232_read_time masks the century bit from the month
// register and reconstructs the full 4-digit year.
ds3232_status ds3232_write_time(const ds3232_time *time);
ds3232_status ds3232_read_time(ds3232_time *time);

// Temperature in quarter-degree Celsius units. Divide by 4 for whole degrees.
// Pass force_conversion = true to request an immediate conversion before the
// read; false uses the last automatic 64-second sample.
ds3232_status ds3232_read_temperature(int16_t *celsius_x4, bool force_conversion);

// Alarms. alarm_number is 1 or 2; any other value returns DS3232_ERROR_RANGE.
// ds3232_check_alarm reports whether the match has fired and clears the flag.
ds3232_status ds3232_set_alarm(uint8_t alarm_number, const ds3232_time *time, ds3232_alarm_mode mode);
ds3232_status ds3232_enable_alarm_irq(uint8_t alarm_number, bool enable);
ds3232_status ds3232_check_alarm(uint8_t alarm_number, bool *fired);
ds3232_status ds3232_clear_alarm(uint8_t alarm_number);

// Battery-backed behaviour. The EOSC bit is active-low in the datasheet; this
// API wraps that so enable = true means the oscillator keeps running on VBAT.
ds3232_status ds3232_set_battery_oscillator(bool enable);
ds3232_status ds3232_set_battery_sqw(bool enable);
ds3232_status ds3232_set_battery_32khz(bool enable);

// 32 kHz output on the 32KHZ pin regardless of VCC source.
ds3232_status ds3232_set_32khz(bool enable);

// Square-wave output on INT/SQW. rate_code 0..3 selects 1 Hz, 1.024 kHz,
// 4.096 kHz, 8.192 kHz respectively (per the RS2/RS1 bits in the datasheet).
// Values above 3 return DS3232_ERROR_RANGE.
ds3232_status ds3232_set_square_wave(bool enable, uint8_t rate_code);

// Low-level register access. Useful for debugging, factory calibration, or
// unusual chips in the DS32xx family.
ds3232_status ds3232_read_registers(uint8_t start_address, uint8_t *data, uint8_t length);
ds3232_status ds3232_write_registers(uint8_t start_address, const uint8_t *data, uint8_t length);

// 236 bytes of battery-backed SRAM live at addresses 0x14..0xFF on the DS3232.
// Offset is relative to 0x14; offset + length must stay within 236 bytes.
ds3232_status ds3232_read_sram(uint8_t offset, uint8_t *data, uint8_t length);
ds3232_status ds3232_write_sram(uint8_t offset, const uint8_t *data, uint8_t length);

#ifdef __cplusplus
}
#endif

#endif
