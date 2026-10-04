# avr-ds3232

DS3232 / DS3231 real-time clock driver for AVR microcontrollers.

[![ci](https://github.com/efthymios-ks/avr-ds3232/actions/workflows/ci.yml/badge.svg)](https://github.com/efthymios-ks/avr-ds3232/actions/workflows/ci.yml)

## Features
- Full access to time, calendar, two alarms, 236-byte battery-backed SRAM, temperature register, 32 kHz output and square-wave output.
- Status-return API: every call returns `ds3232_status`; no global error getter.
- Correct BCD conversion across the whole 0..99 range.
- Signed temperature decode with bounded busy-wait on force-convert.
- Century bit masked out of the month register.
- Alarm-IRQ enable touches only A1IE / A2IE — INTCN stays as the user set it.
- Active-low EOSC wrapped so `ds3232_set_battery_oscillator(true)` keeps the clock running on VBAT.
- Uses the shared `twi_*` driver — no hand-rolled I2C sequence.
- Host-side Unity tests cover BCD edges, time encode/decode, century masking, negative temperatures, and the EOSC and INTCN regressions.

## Supported MCUs and toolchain
Verified on ATmega328P (default, DIP-28, SDA/SCL on PC4/PC5) and ATmega32 (DIP-40, SDA/SCL on PC1/PC0).  
Should work on any AVR with the datasheet-standard TWI module.  
Toolchain: avr-gcc with `-std=gnu99`.

## Wiring (default demo, ATmega328P DIP-28)

The DS3232 breakout exposes only the signal pins; a full DIP DS3232 has SDA on pin 15, SCL on pin 16, INT/SQW on pin 3, VBAT on pin 13, VCC on pin 14, GND on pin 12.

| Signal   | DS3232 pin          | AVR pin    | DIP-28 | Config         | Description |
|----------|---------------------|------------|--------|----------------|-------------|
| SDA      | SDA (breakout) / 15 | PC4        | 27     | hardware-fixed | I2C data; 4.7 kOhm pull-up to +5 V |
| SCL      | SCL (breakout) / 16 | PC5        | 28     | hardware-fixed | I2C clock; 4.7 kOhm pull-up to +5 V |
| INT/SQW  | INT/SQW / 3         | PD2 (INT0) | 4      | optional       | Alarm or square-wave output; 10 kOhm pull-up to +5 V |
| VCC      | VCC / 14            | +5 V       | —      | —              | Supply |
| GND      | GND / 12            | GND        | 8      | —              | Ground |
| VBAT     | VBAT / 13           | CR2032+    | —      | —              | Battery; keeps the clock running on power loss |
| UART TX  | —                   | PD1 (TXD)  | 3      | fixed          | 9600 baud, 8N1, demo UART output |

For ATmega32, SDA is PC1 (pin 23) and SCL is PC0 (pin 22); UART TX is PD1 (pin 15). Everything else is unchanged.

## Quick start

```c
#include "ds3232.h"

int main(void)
{
    // Bring up TWI once before any other ds3232_* call.
    ds3232_init();

    // Set the clock to midday on 2026-01-01.
    ds3232_time time = {
        .seconds      = 0,
        .minutes      = 0,
        .hours        = 12,
        .day_of_week  = DS3232_MONDAY,
        .day_of_month = 1,
        .month        = DS3232_JANUARY,
        .year         = 2026,
    };
    ds3232_write_time(&time);

    while (1) {
        // Read the clock back.
        if (ds3232_read_time(&time) == DS3232_OK) {
            // Use time.hours, time.minutes, time.seconds, time.year, etc.
        }

        // Read the on-die temperature in quarter-degree Celsius units.
        int16_t celsius_x4;
        if (ds3232_read_temperature(&celsius_x4, false) == DS3232_OK) {
            // Whole degrees = celsius_x4 / 4; fraction = (celsius_x4 % 4) * 25 hundredths.
        }
    }
}
```

The low-level `twi_*` API is also exposed via `src/twi.h` for callers that want to share the TWI bus with other devices; see that header for details.

## API

### ds3232_init
- `ds3232_status ds3232_init(void)`
- Does: initialises the underlying TWI master.
- Returns: `DS3232_OK` on success, `DS3232_ERROR_I2C` if the bus cannot be brought up.
- Notes: call once before any other `ds3232_*` function; does not touch the RTC itself.

### ds3232_write_time
- `ds3232_status ds3232_write_time(const ds3232_time *time)`
- Does: writes all seven time and calendar registers in packed BCD.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for a null pointer or year outside 2000..2099, or `DS3232_ERROR_I2C`.
- Params: `time` — populated struct; hours are 24-hour.

### ds3232_read_time
- `ds3232_status ds3232_read_time(ds3232_time *time)`
- Does: reads and decodes the seven time and calendar registers.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for a null pointer, or `DS3232_ERROR_I2C`.
- Notes: masks the century bit from the month register and reconstructs the full year.

### ds3232_read_temperature
- `ds3232_status ds3232_read_temperature(int16_t *celsius_x4, bool force_conversion)`
- Does: reads the on-die temperature in quarter-degree Celsius units (range −128.00 .. +127.75).
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for a null pointer, or `DS3232_ERROR_I2C`.
- Params: `force_conversion` — when `true`, requests an immediate conversion first; when `false`, uses the last automatic 64-second sample.
- Notes: the force path is bounded by an internal poll limit so a stuck I2C bus cannot cause an infinite loop.

### ds3232_set_alarm
- `ds3232_status ds3232_set_alarm(uint8_t alarm_number, const ds3232_time *time, ds3232_alarm_mode mode)`
- Does: programs alarm 1 or 2 with the specified match mask.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for `alarm_number` not 1 or 2 or a null pointer, or `DS3232_ERROR_I2C`.
- Params: `mode` — one of the `DS3232_ALARM1_MATCH_*` or `DS3232_ALARM2_MATCH_*` constants.

### ds3232_enable_alarm_irq
- `ds3232_status ds3232_enable_alarm_irq(uint8_t alarm_number, bool enable)`
- Does: enables or disables the A1IE / A2IE bit for the given alarm.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE`, or `DS3232_ERROR_I2C`.
- Notes: touches only the matching enable bit; INTCN and the other alarm are untouched.

### ds3232_check_alarm
- `ds3232_status ds3232_check_alarm(uint8_t alarm_number, bool *fired)`
- Does: reads the A1F / A2F flag and clears it if set.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE`, or `DS3232_ERROR_I2C`.
- Params: `fired` — set to `true` if the alarm had matched since the last clear.

### ds3232_clear_alarm
- `ds3232_status ds3232_clear_alarm(uint8_t alarm_number)`
- Does: clears only the A1F / A2F flag for the given alarm.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE`, or `DS3232_ERROR_I2C`.

### ds3232_set_battery_oscillator
- `ds3232_status ds3232_set_battery_oscillator(bool enable)`
- Does: controls the active-low EOSC bit so `enable = true` keeps the oscillator running on VBAT.
- Returns: `DS3232_OK` or `DS3232_ERROR_I2C`.

### ds3232_set_battery_sqw
- `ds3232_status ds3232_set_battery_sqw(bool enable)`
- Does: enables or disables the square-wave output when running on VBAT (BBSQW bit).
- Returns: `DS3232_OK` or `DS3232_ERROR_I2C`.

### ds3232_set_battery_32khz
- `ds3232_status ds3232_set_battery_32khz(bool enable)`
- Does: enables or disables the 32 kHz output when running on VBAT (BB32KHZ bit).
- Returns: `DS3232_OK` or `DS3232_ERROR_I2C`.

### ds3232_set_32khz
- `ds3232_status ds3232_set_32khz(bool enable)`
- Does: enables or disables the 32 kHz output on the 32KHZ pin while VCC is present (EN32KHZ bit).
- Returns: `DS3232_OK` or `DS3232_ERROR_I2C`.

### ds3232_set_square_wave
- `ds3232_status ds3232_set_square_wave(bool enable, uint8_t rate_code)`
- Does: enables the square-wave output on INT/SQW; `enable = false` reinstates the alarm (INTCN) function.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for `rate_code` above 3, or `DS3232_ERROR_I2C`.
- Params: `rate_code` — 0..3 for 1 Hz, 1.024 kHz, 4.096 kHz, 8.192 kHz respectively.

### ds3232_read_registers
- `ds3232_status ds3232_read_registers(uint8_t start_address, uint8_t *data, uint8_t length)`
- Does: burst-reads any register range from the device.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for a null pointer, or `DS3232_ERROR_I2C`.

### ds3232_write_registers
- `ds3232_status ds3232_write_registers(uint8_t start_address, const uint8_t *data, uint8_t length)`
- Does: burst-writes any register range to the device.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` for a null pointer, or `DS3232_ERROR_I2C`.

### ds3232_read_sram
- `ds3232_status ds3232_read_sram(uint8_t offset, uint8_t *data, uint8_t length)`
- Does: reads from the 236-byte battery-backed SRAM region (addresses 0x14..0xFF).
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` if `offset + length` exceeds 236 or on a null pointer, or `DS3232_ERROR_I2C`.
- Params: `offset` — relative to 0x14.

### ds3232_write_sram
- `ds3232_status ds3232_write_sram(uint8_t offset, const uint8_t *data, uint8_t length)`
- Does: writes to the 236-byte battery-backed SRAM region.
- Returns: `DS3232_OK`, `DS3232_ERROR_RANGE` if `offset + length` exceeds 236 or on a null pointer, or `DS3232_ERROR_I2C`.

### ds3232_status
- `DS3232_OK` — zero on success; write `if (rc != DS3232_OK)`.
- `DS3232_ERROR_I2C` — any underlying TWI failure (NACK, bus error, timeout).
- `DS3232_ERROR_RANGE` — null pointer, out-of-range field, or invalid parameter.

### Date and time constants
- `DS3232_MONDAY` .. `DS3232_SUNDAY` — day-of-week values 1..7, Monday-based per ISO 8601.
- `DS3232_JANUARY` .. `DS3232_DECEMBER` — month-of-year values 1..12.
- `DS3232_ALARM1_MATCH_SECONDS`, `DS3232_ALARM1_MATCH_MINUTES_SECONDS`, `DS3232_ALARM1_MATCH_HOURS_MINUTES_SECONDS`, `DS3232_ALARM1_MATCH_DAY_OF_MONTH`, `DS3232_ALARM1_MATCH_DAY_OF_WEEK` — alarm 1 match masks (seconds resolution).
- `DS3232_ALARM2_MATCH_MINUTES`, `DS3232_ALARM2_MATCH_HOURS_MINUTES`, `DS3232_ALARM2_MATCH_DAY_OF_MONTH`, `DS3232_ALARM2_MATCH_DAY_OF_WEEK` — alarm 2 match masks (minute resolution).

## Configuration

### DS3232_I2C_ADDRESS
- `#define DS3232_I2C_ADDRESS 0x68u`
- Does: 7-bit I2C address of the DS3232 / DS3231.
- Notes: fixed by the silicon; override only for custom parts in the same family.

## Memory usage
Build.ps1 writes `build/size.txt`;  
Before/after comparison on ATmega32 (v1's historical target).

| Build | Flash / RAM |
|-------|------------:|
| v1 (ATmega32, -Os) | did not build |
| v2 (ATmega32, -Os) | 3704 B / 0 B |

## Build, test, simulate

```powershell
.\Build.ps1
.\Build.ps1 -AllMcus -DebugBuild
.\Build.ps1 -Test
.\Simulate.ps1
.\Simulate.ps1 -NoLaunch
```

Build.ps1 and Simulate.ps1 install the AVR toolchain (and host gcc for `-Test`, SimulIDE for `.\Simulate.ps1`) into a shared per-user cache folder on first run — no admin, no system-wide PATH changes.  
Pass `-RemoveTools` to uninstall what the scripts installed when the run ends.  
Pass `-NoInstall` to fail loudly instead if the tools are missing.

## Limitations
- 24-hour mode only. 12-hour mode is supported by the silicon but exposing it doubles the API surface for a legacy feature — compute AM/PM from `hours` instead.
- Years clamped to 2000..2099. The driver sets the century bit so values above 2099 could be supported, but the datasheet calendar wraps 2199 → 2000; the single-century window stays until there's a reason to expand it.
- Single-master only. The underlying TWI driver reports but does not retry on arbitration loss.
- Alarm 2 has minute precision only (silicon limitation).

## Changelog and license
See [CHANGELOG.md](CHANGELOG.md).  
MIT — see [LICENSE](LICENSE).
