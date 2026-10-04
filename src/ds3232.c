#include "ds3232.h"
#include "ds3232_internal.h"
#include "twi.h"

#include <stddef.h>

// Register addresses straight from the DS3232 datasheet, table 1.
#define DS3232_REG_SECONDS           0x00u
#define DS3232_REG_MINUTES           0x01u
#define DS3232_REG_HOURS             0x02u
#define DS3232_REG_DAY               0x03u
#define DS3232_REG_DATE              0x04u
#define DS3232_REG_MONTH_CENTURY     0x05u
#define DS3232_REG_YEAR              0x06u
#define DS3232_REG_ALARM1_SECONDS    0x07u
#define DS3232_REG_ALARM1_MINUTES    0x08u
#define DS3232_REG_ALARM1_HOURS      0x09u
#define DS3232_REG_ALARM1_DAY_DATE   0x0Au
#define DS3232_REG_ALARM2_MINUTES    0x0Bu
#define DS3232_REG_ALARM2_HOURS      0x0Cu
#define DS3232_REG_ALARM2_DAY_DATE   0x0Du
#define DS3232_REG_CONTROL           0x0Eu
#define DS3232_REG_STATUS            0x0Fu
#define DS3232_REG_TEMPERATURE_MSB   0x11u
#define DS3232_REG_TEMPERATURE_LSB   0x12u
#define DS3232_SRAM_START            0x14u
#define DS3232_SRAM_SIZE             236u

// Control register bit positions (register 0x0E).
#define DS3232_CTRL_EOSC             7u
#define DS3232_CTRL_BBSQW            6u
#define DS3232_CTRL_CONV             5u
#define DS3232_CTRL_RS2              4u
#define DS3232_CTRL_RS1              3u
#define DS3232_CTRL_INTCN            2u
#define DS3232_CTRL_A2IE             1u
#define DS3232_CTRL_A1IE             0u

// Status register bit positions (register 0x0F).
#define DS3232_STAT_OSF              7u
#define DS3232_STAT_BB32KHZ          6u
#define DS3232_STAT_EN32KHZ          3u
#define DS3232_STAT_BSY              2u
#define DS3232_STAT_A2F              1u
#define DS3232_STAT_A1F              0u

// Alarm mask bit (A1M1..A1M4, A2M2..A2M4) and day-vs-date flag (DY/DT) sit at
// the top of each alarm register.
#define DS3232_ALARM_MASK_BIT        7u
#define DS3232_ALARM_DYDT_BIT        6u

// Century bit in the month register.
#define DS3232_MONTH_CENTURY_BIT     7u

// Upper bound on the temperature-conversion wait. At 400 kHz TWI each polled
// read is roughly 300 us; the datasheet caps the conversion at ~2 ms, but we
// give a generous margin so firmware never hangs on a wedged bus.
#define DS3232_TEMPERATURE_POLL_LIMIT  200u

uint8_t ds3232_bcd_encode(uint8_t value)
{
    return (uint8_t)(((value / 10u) << 4) | (value % 10u));
}

uint8_t ds3232_bcd_decode(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) * 10u) + (bcd & 0x0Fu));
}

static ds3232_status map_twi(twi_status rc)
{
    return (rc == TWI_OK) ? DS3232_OK : DS3232_ERROR_I2C;
}

// Read one register, modify a single bit, write it back. Used by every "set
// one flag" helper so the control and status registers stay in sync.
static ds3232_status update_bit(uint8_t reg_address, uint8_t bit_position, bool value)
{
    uint8_t reg;
    ds3232_status rc = ds3232_read_registers(reg_address, &reg, 1u);
    if (rc != DS3232_OK) {
        return rc;
    }
    if (value) {
        reg = (uint8_t)(reg | (1u << bit_position));
    }
    else {
        reg = (uint8_t)(reg & ~(1u << bit_position));
    }
    return ds3232_write_registers(reg_address, &reg, 1u);
}

ds3232_status ds3232_init(void)
{
    twi_init();
    return DS3232_OK;
}

ds3232_status ds3232_read_registers(uint8_t start_address, uint8_t *data, uint8_t length)
{
    if (data == NULL && length != 0u) {
        return DS3232_ERROR_RANGE;
    }
    return map_twi(twi_read(DS3232_I2C_ADDRESS, start_address, data, length));
}

ds3232_status ds3232_write_registers(uint8_t start_address, const uint8_t *data, uint8_t length)
{
    if (data == NULL && length != 0u) {
        return DS3232_ERROR_RANGE;
    }
    return map_twi(twi_write(DS3232_I2C_ADDRESS, start_address, data, length));
}

ds3232_status ds3232_write_time(const ds3232_time *time)
{
    if (time == NULL) {
        return DS3232_ERROR_RANGE;
    }
    if (time->year < 2000u || time->year > 2099u) {
        return DS3232_ERROR_RANGE;
    }
    if (time->seconds > 59u || time->minutes > 59u || time->hours > 23u) {
        return DS3232_ERROR_RANGE;
    }
    if (time->day_of_week < 1u || time->day_of_week > 7u) {
        return DS3232_ERROR_RANGE;
    }
    if (time->day_of_month < 1u || time->day_of_month > 31u) {
        return DS3232_ERROR_RANGE;
    }
    if (time->month < 1u || time->month > 12u) {
        return DS3232_ERROR_RANGE;
    }

    uint16_t years_since_2000 = (uint16_t)(time->year - 2000u);
    uint8_t month_byte = ds3232_bcd_encode(time->month);
    if (years_since_2000 >= 100u) {
        // Unreachable given the range check above; defensive for future expansion.
        month_byte = (uint8_t)(month_byte | (1u << DS3232_MONTH_CENTURY_BIT));
    }

    uint8_t buf[7];
    buf[0] = ds3232_bcd_encode(time->seconds);
    buf[1] = ds3232_bcd_encode(time->minutes);
    buf[2] = ds3232_bcd_encode(time->hours);
    buf[3] = ds3232_bcd_encode(time->day_of_week);
    buf[4] = ds3232_bcd_encode(time->day_of_month);
    buf[5] = month_byte;
    buf[6] = ds3232_bcd_encode((uint8_t)years_since_2000);

    return ds3232_write_registers(DS3232_REG_SECONDS, buf, (uint8_t)sizeof(buf));
}

ds3232_status ds3232_read_time(ds3232_time *time)
{
    if (time == NULL) {
        return DS3232_ERROR_RANGE;
    }

    uint8_t buf[7];
    ds3232_status rc = ds3232_read_registers(DS3232_REG_SECONDS, buf, (uint8_t)sizeof(buf));
    if (rc != DS3232_OK) {
        return rc;
    }

    time->seconds = ds3232_bcd_decode((uint8_t)(buf[0] & 0x7Fu));
    time->minutes = ds3232_bcd_decode((uint8_t)(buf[1] & 0x7Fu));
    // Mask bit 6 (12/24 flag) and bit 7, assume 24-hour mode.
    time->hours = ds3232_bcd_decode((uint8_t)(buf[2] & 0x3Fu));
    time->day_of_week = ds3232_bcd_decode((uint8_t)(buf[3] & 0x07u));
    time->day_of_month = ds3232_bcd_decode((uint8_t)(buf[4] & 0x3Fu));
    uint8_t month_byte = buf[5];
    uint16_t century_offset = ((month_byte & (1u << DS3232_MONTH_CENTURY_BIT)) != 0u) ? 100u : 0u;
    time->month = ds3232_bcd_decode((uint8_t)(month_byte & 0x1Fu));
    time->year = (uint16_t)(2000u + century_offset + ds3232_bcd_decode(buf[6]));
    return DS3232_OK;
}

ds3232_status ds3232_read_temperature(int16_t *celsius_x4, bool force_conversion)
{
    if (celsius_x4 == NULL) {
        return DS3232_ERROR_RANGE;
    }

    if (force_conversion) {
        // Spin until the automatic conversion machinery is idle, then set CONV
        // and spin until it clears. Both loops are bounded so a dead I2C bus
        // cannot wedge the caller.
        uint8_t status_byte = 0u;
        for (uint8_t i = 0; i < DS3232_TEMPERATURE_POLL_LIMIT; i++) {
            ds3232_status rc = ds3232_read_registers(DS3232_REG_STATUS, &status_byte, 1u);
            if (rc != DS3232_OK) {
                return rc;
            }
            if ((status_byte & (1u << DS3232_STAT_BSY)) == 0u) {
                break;
            }
        }

        uint8_t ctrl;
        ds3232_status rc = ds3232_read_registers(DS3232_REG_CONTROL, &ctrl, 1u);
        if (rc != DS3232_OK) {
            return rc;
        }
        ctrl = (uint8_t)(ctrl | (1u << DS3232_CTRL_CONV));
        rc = ds3232_write_registers(DS3232_REG_CONTROL, &ctrl, 1u);
        if (rc != DS3232_OK) {
            return rc;
        }

        for (uint8_t i = 0; i < DS3232_TEMPERATURE_POLL_LIMIT; i++) {
            rc = ds3232_read_registers(DS3232_REG_CONTROL, &ctrl, 1u);
            if (rc != DS3232_OK) {
                return rc;
            }
            if ((ctrl & (1u << DS3232_CTRL_CONV)) == 0u) {
                break;
            }
        }
    }

    uint8_t raw[2];
    ds3232_status rc = ds3232_read_registers(DS3232_REG_TEMPERATURE_MSB, raw, 2u);
    if (rc != DS3232_OK) {
        return rc;
    }

    // Register 0x11 is a signed 8-bit whole-degree reading. The fractional
    // part lives in the upper two bits of register 0x12 and is unsigned
    // 0.25-degree units. Combining them as 10-bit signed quarters requires
    // sign-extending the whole-degree byte before the shift — the v1 unsigned
    // path broke for negatives.
    int16_t whole = (int16_t)(int8_t)raw[0];
    uint8_t fraction = (uint8_t)(raw[1] >> 6);
    *celsius_x4 = (int16_t)((whole * 4) + (int16_t)fraction);
    return DS3232_OK;
}

static ds3232_status write_alarm1(const ds3232_time *time, ds3232_alarm_mode mode)
{
    // A1M1..A1M4 mask bits per DS3232 datasheet table 2.
    uint8_t a1m1 = 1u, a1m2 = 1u, a1m3 = 1u, a1m4 = 1u;
    bool day_mode = false;
    switch (mode) {
        case DS3232_ALARM1_MATCH_SECONDS:
            // Match on seconds only.
            a1m1 = 0u;
            break;
        case DS3232_ALARM1_MATCH_MINUTES_SECONDS:
            a1m1 = 0u; a1m2 = 0u;
            break;
        case DS3232_ALARM1_MATCH_HOURS_MINUTES_SECONDS:
            a1m1 = 0u; a1m2 = 0u; a1m3 = 0u;
            break;
        case DS3232_ALARM1_MATCH_DAY_OF_MONTH:
            a1m1 = 0u; a1m2 = 0u; a1m3 = 0u; a1m4 = 0u;
            break;
        case DS3232_ALARM1_MATCH_DAY_OF_WEEK:
            a1m1 = 0u; a1m2 = 0u; a1m3 = 0u; a1m4 = 0u;
            day_mode = true;
            break;
        default:
            return DS3232_ERROR_RANGE;
    }

    uint8_t day_date_value = day_mode ? time->day_of_week : time->day_of_month;
    uint8_t buf[4];
    buf[0] = (uint8_t)(ds3232_bcd_encode(time->seconds) | (a1m1 << DS3232_ALARM_MASK_BIT));
    buf[1] = (uint8_t)(ds3232_bcd_encode(time->minutes) | (a1m2 << DS3232_ALARM_MASK_BIT));
    buf[2] = (uint8_t)(ds3232_bcd_encode(time->hours)   | (a1m3 << DS3232_ALARM_MASK_BIT));
    buf[3] = (uint8_t)(ds3232_bcd_encode(day_date_value) | (a1m4 << DS3232_ALARM_MASK_BIT));
    if (day_mode) {
        buf[3] = (uint8_t)(buf[3] | (1u << DS3232_ALARM_DYDT_BIT));
    }
    return ds3232_write_registers(DS3232_REG_ALARM1_SECONDS, buf, (uint8_t)sizeof(buf));
}

static ds3232_status write_alarm2(const ds3232_time *time, ds3232_alarm_mode mode)
{
    uint8_t a2m2 = 1u, a2m3 = 1u, a2m4 = 1u;
    bool day_mode = false;
    switch (mode) {
        case DS3232_ALARM2_MATCH_MINUTES:
            a2m2 = 0u;
            break;
        case DS3232_ALARM2_MATCH_HOURS_MINUTES:
            a2m2 = 0u; a2m3 = 0u;
            break;
        case DS3232_ALARM2_MATCH_DAY_OF_MONTH:
            a2m2 = 0u; a2m3 = 0u; a2m4 = 0u;
            break;
        case DS3232_ALARM2_MATCH_DAY_OF_WEEK:
            a2m2 = 0u; a2m3 = 0u; a2m4 = 0u;
            day_mode = true;
            break;
        default:
            return DS3232_ERROR_RANGE;
    }

    uint8_t day_date_value = day_mode ? time->day_of_week : time->day_of_month;
    uint8_t buf[3];
    buf[0] = (uint8_t)(ds3232_bcd_encode(time->minutes) | (a2m2 << DS3232_ALARM_MASK_BIT));
    buf[1] = (uint8_t)(ds3232_bcd_encode(time->hours)   | (a2m3 << DS3232_ALARM_MASK_BIT));
    buf[2] = (uint8_t)(ds3232_bcd_encode(day_date_value) | (a2m4 << DS3232_ALARM_MASK_BIT));
    if (day_mode) {
        buf[2] = (uint8_t)(buf[2] | (1u << DS3232_ALARM_DYDT_BIT));
    }
    return ds3232_write_registers(DS3232_REG_ALARM2_MINUTES, buf, (uint8_t)sizeof(buf));
}

ds3232_status ds3232_set_alarm(uint8_t alarm_number, const ds3232_time *time, ds3232_alarm_mode mode)
{
    if (time == NULL) {
        return DS3232_ERROR_RANGE;
    }
    if (alarm_number == 1u) {
        if ((int)mode > (int)DS3232_ALARM1_MATCH_DAY_OF_WEEK) {
            return DS3232_ERROR_RANGE;
        }
        return write_alarm1(time, mode);
    }
    if (alarm_number == 2u) {
        if ((int)mode < (int)DS3232_ALARM2_MATCH_MINUTES) {
            return DS3232_ERROR_RANGE;
        }
        return write_alarm2(time, mode);
    }
    return DS3232_ERROR_RANGE;
}

ds3232_status ds3232_enable_alarm_irq(uint8_t alarm_number, bool enable)
{
    if (alarm_number != 1u && alarm_number != 2u) {
        return DS3232_ERROR_RANGE;
    }
    // Touch only the A1IE / A2IE bit. The v1 library also toggled INTCN here,
    // which disabled the other alarm's interrupt and silently reconfigured
    // INT/SQW to square-wave output.
    uint8_t bit_position = (alarm_number == 1u) ? DS3232_CTRL_A1IE : DS3232_CTRL_A2IE;
    return update_bit(DS3232_REG_CONTROL, bit_position, enable);
}

ds3232_status ds3232_check_alarm(uint8_t alarm_number, bool *fired)
{
    if (fired == NULL) {
        return DS3232_ERROR_RANGE;
    }
    if (alarm_number != 1u && alarm_number != 2u) {
        return DS3232_ERROR_RANGE;
    }
    uint8_t status_byte;
    ds3232_status rc = ds3232_read_registers(DS3232_REG_STATUS, &status_byte, 1u);
    if (rc != DS3232_OK) {
        return rc;
    }
    uint8_t bit_position = (alarm_number == 1u) ? DS3232_STAT_A1F : DS3232_STAT_A2F;
    *fired = ((status_byte & (uint8_t)(1u << bit_position)) != 0u);
    if (*fired) {
        // Clear only the fired-flag bit; preserve OSF, EN32KHZ, BB32KHZ, etc.
        uint8_t cleared = (uint8_t)(status_byte & ~(uint8_t)(1u << bit_position));
        rc = ds3232_write_registers(DS3232_REG_STATUS, &cleared, 1u);
    }
    return rc;
}

ds3232_status ds3232_clear_alarm(uint8_t alarm_number)
{
    if (alarm_number != 1u && alarm_number != 2u) {
        return DS3232_ERROR_RANGE;
    }
    uint8_t bit_position = (alarm_number == 1u) ? DS3232_STAT_A1F : DS3232_STAT_A2F;
    return update_bit(DS3232_REG_STATUS, bit_position, false);
}

ds3232_status ds3232_set_battery_oscillator(bool enable)
{
    // EOSC is active-low: EOSC = 0 means the oscillator keeps running on
    // battery, EOSC = 1 stops it. Flip the bool so the API reads the obvious
    // way (true = keep running).
    return update_bit(DS3232_REG_CONTROL, DS3232_CTRL_EOSC, !enable);
}

ds3232_status ds3232_set_battery_sqw(bool enable)
{
    return update_bit(DS3232_REG_CONTROL, DS3232_CTRL_BBSQW, enable);
}

ds3232_status ds3232_set_battery_32khz(bool enable)
{
    return update_bit(DS3232_REG_STATUS, DS3232_STAT_BB32KHZ, enable);
}

ds3232_status ds3232_set_32khz(bool enable)
{
    return update_bit(DS3232_REG_STATUS, DS3232_STAT_EN32KHZ, enable);
}

ds3232_status ds3232_set_square_wave(bool enable, uint8_t rate_code)
{
    if (rate_code > 3u) {
        return DS3232_ERROR_RANGE;
    }
    uint8_t ctrl;
    ds3232_status rc = ds3232_read_registers(DS3232_REG_CONTROL, &ctrl, 1u);
    if (rc != DS3232_OK) {
        return rc;
    }
    // Clear the RS2:RS1 field and INTCN; set them below based on enable.
    ctrl = (uint8_t)(ctrl & ~(uint8_t)((1u << DS3232_CTRL_RS2) | (1u << DS3232_CTRL_RS1) | (1u << DS3232_CTRL_INTCN)));
    if (enable) {
        ctrl = (uint8_t)(ctrl | (uint8_t)(rate_code << DS3232_CTRL_RS1));
    }
    else {
        // INTCN = 1 routes INT/SQW to the interrupt (alarm) function and
        // disables the square wave output.
        ctrl = (uint8_t)(ctrl | (uint8_t)(1u << DS3232_CTRL_INTCN));
    }
    return ds3232_write_registers(DS3232_REG_CONTROL, &ctrl, 1u);
}

ds3232_status ds3232_read_sram(uint8_t offset, uint8_t *data, uint8_t length)
{
    if (data == NULL && length != 0u) {
        return DS3232_ERROR_RANGE;
    }
    if ((uint16_t)offset + (uint16_t)length > DS3232_SRAM_SIZE) {
        return DS3232_ERROR_RANGE;
    }
    return ds3232_read_registers((uint8_t)(DS3232_SRAM_START + offset), data, length);
}

ds3232_status ds3232_write_sram(uint8_t offset, const uint8_t *data, uint8_t length)
{
    if (data == NULL && length != 0u) {
        return DS3232_ERROR_RANGE;
    }
    if ((uint16_t)offset + (uint16_t)length > DS3232_SRAM_SIZE) {
        return DS3232_ERROR_RANGE;
    }
    return ds3232_write_registers((uint8_t)(DS3232_SRAM_START + offset), data, length);
}
