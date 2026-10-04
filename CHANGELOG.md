# Changelog

## v2.0.0 - 2026-10-04

Complete rewrite. **Every public symbol is renamed** — this release is a hard break with v1.  
Portfolio project, no backward-compatibility shims.

### Renames

| v1                                                                      | v2                                                                                        |
|-------------------------------------------------------------------------|-------------------------------------------------------------------------------------------|
| `RTC_Setup()`                                                           | `ds3232_init()` -> `ds3232_status`                                                        |
| `RTC_Status()`                                                          | REMOVED (every call returns `ds3232_status` directly)                                     |
| `RTC_WriteByte()` / `RTC_ReadByte()`                                    | `ds3232_write_registers(addr, &byte, 1)` / `ds3232_read_registers(addr, &byte, 1)`        |
| `RTC_WriteBlock()` / `RTC_ReadBlock()`                                  | `ds3232_write_registers()` / `ds3232_read_registers()` -> `ds3232_status`                 |
| `RTC_Set(DateTime_t)` / `RTC_Get() -> DateTime_t`                       | `ds3232_write_time(const ds3232_time *)` / `ds3232_read_time(ds3232_time *)` -> status       |
| `DateTime_t { Second, Minute, Hour, Day, Date, Month, Year }`           | `ds3232_time { seconds, minutes, hours, day_of_week, day_of_month, month, year }`         |
| `enum WeekDay_t { Monday..Sunday }`                                     | `DS3232_MONDAY..DS3232_SUNDAY` macros (ISO 8601 1..7)                                     |
| `enum Month_t { January..December }`                                    | `DS3232_JANUARY..DS3232_DECEMBER` macros                                                  |
| `enum RTC_Status_t { RTC_OK, RTC_ERROR }`                               | `ds3232_status { DS3232_OK, DS3232_ERROR_I2C, DS3232_ERROR_RANGE }`                       |
| `enum Alarm_Number_t { Alarm_1, Alarm_2 }`                              | plain `uint8_t alarm_number` with values `1` or `2`                                       |
| `enum Alarm_Type_t { Alarm1_Match_Seconds, ... }`                       | `ds3232_alarm_mode { DS3232_ALARM1_MATCH_SECONDS, ..., DS3232_ALARM2_MATCH_DAY_OF_WEEK }` |
| `RTC_AlarmSet(type, dd, hh, mm, ss)`                                    | `ds3232_set_alarm(uint8_t n, const ds3232_time *, ds3232_alarm_mode)`                     |
| `RTC_AlarmInterrupt(n, enable)`                                         | `ds3232_enable_alarm_irq(uint8_t n, bool enable)` -> `ds3232_status`                      |
| `RTC_AlarmCheck(n)` -> `uint8_t`                                        | `ds3232_check_alarm(uint8_t n, bool *fired)` -> `ds3232_status` (also clears flag)        |
| —                                                                       | `ds3232_clear_alarm(uint8_t n)`                                                           |
| `RTC_OnBatteryOperate(enable)`                                          | `ds3232_set_battery_oscillator(bool enable)` — now writes `!enable` into active-low EOSC  |
| `RTC_OnBatteryAlarm(enable)`                                            | `ds3232_set_battery_sqw(bool enable)`                                                     |
| `RTC_OnBattery32kHZ(enable)`                                            | `ds3232_set_battery_32khz(bool enable)`                                                   |
| `RTC_32KHZ(enable)`                                                     | `ds3232_set_32khz(bool enable)`                                                           |
| `RTC_SetSquareWave(enum SQWAVE_FREQ_t)`                                 | `ds3232_set_square_wave(bool enable, uint8_t rate_code)` (rate_code 0..3)                 |
| `enum SQWAVE_FREQ_t`                                                    | REMOVED (bool + rate_code is smaller)                                                     |
| `enum TCXO_Sample_Rate_t` / `RTC_TemperatureSetRate`                    | REMOVED (hardware default of 64 s is fine for every use case the library targets)         |
| `RTC_TemperatureForceConvert()`                                         | folded into `ds3232_read_temperature(..., bool force_conversion)`                         |
| `RTC_TemperatureRead(force)` -> `double`                                | `ds3232_read_temperature(int16_t *celsius_x4, bool force)` -> `ds3232_status`             |
| `RTC_OscillatorStopped(ClearOSF)`                                       | REMOVED (query status register with `ds3232_read_registers`; OSF is bit 7 of 0x0F)        |
| —                                                                       | `ds3232_read_sram(uint8_t offset, uint8_t *data, uint8_t len)` for the 236-byte BBSRAM    |
| —                                                                       | `ds3232_write_sram(uint8_t offset, const uint8_t *data, uint8_t len)`                     |
| All `__RTC_*` macros (register addresses, bit positions)                | internal to `src/ds3232.c`, not part of the public API                                    |
| Settings macros `__I2C_Setup`, `__I2C_Transmit`, ...                    | REMOVED (library uses `twi_*` directly)                                                   |

### Fixes

- **Build** - the v1 demo did not compile: it compared `RTC_Status()` to
  `RTC_Ok` (lowercase k), but the enum value was `RTC_OK`. The rewrite's demo
  is written against the new API from scratch.
- **BCD encode wrong for 69, 79, 89, 99** (plan bug #2) - v1 `Dec2bcd` used
  the shifted-multiply trick `(n + ((n * 26) >> 8) * 6)` which overflows at
  n = 99 (returned `0x9F`). v2 uses the obvious `((n / 10) << 4) | (n % 10)`
  which is correct across 0..99 and the AVR divides in a handful of cycles.
- **Inverted EOSC logic** (plan bug #3) - `RTC_OnBatteryOperate(1)` STOPPED
  the oscillator on battery because EOSC is active-low. v2
  `ds3232_set_battery_oscillator(true)` clears EOSC → oscillator runs on VBAT.
- **Unsigned shift on negative temperature** (plan bug #4) - v1 built a
  `uint16_t` from the two temperature bytes and right-shifted, discarding the
  sign bit. v2 sign-extends the whole-degree byte to `int16_t` first, then
  combines with the fractional quarters.
- **Century bit leaked into month** (plan bug #5) - `RTC_Get` returned the
  month register unmasked, so for years 2100+ the month field had bit 7 set.
  v2 masks the month and reconstructs the century into the full year.
- **Alarm IRQ cleared INTCN** (plan bug #6) - `RTC_AlarmInterrupt(x, 0)`
  cleared INTCN, which flipped INT/SQW to square-wave output even if the other
  alarm was still enabled. v2 `ds3232_enable_alarm_irq` touches only A1IE /
  A2IE.
- **Temperature force-convert hung on I2C failure** (plan bug #7) -
  `RTC_TemperatureForceConvert` looped forever if the status read failed. v2
  checks the status return and bounds each busy-wait loop with
  `DS3232_TEMPERATURE_POLL_LIMIT` iterations.
- **Hand-rolled I2C sequence with the X3 (NACK-swallowed-by-break) and X4
  (NACK-accepted-as-success) bugs** (plan bug #8) - v1 reimplemented the TWI
  state machine inline with the same defects as the v1 TWI library. v2 routes
  every transfer through `twi_write()` / `twi_read()` which fix both bugs.
- **Global 7-byte buffer** - the `__RTC_Buffer` global cost 7 bytes of RAM.
  v2 keeps the buffer on the stack of the few functions that need it.
- **`RTC_Status()` global getter removed** (plan X9) - every function returns
  `ds3232_status` directly.
- **No more `double`** - the public temperature API returns `int16_t` quarter
  degrees. The demo converts to text without the floating-point library,
  trimming several hundred bytes of flash.

### Project changes

- Repo renamed `AVR-DS3232` -> `avr-ds3232`.
- Restructured to `src/ examples/ tests/ sim/ docs/ scripts/`.
- Shared `scripts/Common.psm1`, `Build.ps1`, `Simulate.ps1`, CI workflow, and
  `tests/fake_avr` / `tests/unity` scaffolding copied byte-identical from
  `avr-io-macros` (base of the suite).
- `src/twi.*` copied byte-identical from `avr-twi` so the DS3232 driver uses
  the shared TWI implementation rather than its own.
- Added host-side Unity tests covering BCD edge cases, time encode/decode,
  century masking, negative temperatures, and the EOSC and INTCN regressions.
- Added `examples/demo.c` that initialises the clock, prints
  `hh:mm:ss YYYY-MM-DD` and the current temperature over UART at 9600 baud
  once per second.
- Migrated the two "Demonstration" PNG screenshots to `docs/images/demo-1.png`
  and `docs/images/demo-2.png`, and the DS3232 datasheet to
  `docs/datasheets/ds3232.pdf`.

## v1 - initial release

Original `RTC_*` API, hand-rolled I2C, global status getter, `double` temperature, inverted EOSC logic.
