// Host-side unit tests for ds3232.c. The real DS3232 is not available on CI,
// so we drive the public API through the scripted TWI stub exposed by
// twi_set_wait_function (see tests/fake_avr/avr/io.h for the extended TWI
// register storage). Combined with the fake TWBR/TWCR/TWSR/TWDR registers that
// covers every public branch without a real AVR peripheral.

#ifndef F_CPU
#define F_CPU 8000000UL
#endif

#include "unity.h"
#include "avr/io.h"
#include "ds3232.h"
#include "ds3232_internal.h"
#include "twi.h"
#include "twi_internal.h"

void setUp(void) {}
void tearDown(void) {}


#include <stdint.h>
#include <string.h>

#define SCRIPT_MAX 64

static uint8_t script_status[SCRIPT_MAX];
static uint8_t script_data[SCRIPT_MAX];
static bool    script_has_data[SCRIPT_MAX];
static uint8_t script_length;
static uint8_t script_index;

static uint8_t stub_wait_for_twint(void)
{
    if (script_index >= script_length) {
        return TWI_STATUS_TIMEOUT_SENTINEL;
    }
    uint8_t idx = script_index++;
    uint8_t status = script_status[idx];
    TWSR = status;
    if (script_has_data[idx]) {
        TWDR = script_data[idx];
    }
    return status;
}

static void script_reset(void)
{
    memset(script_status, 0, sizeof(script_status));
    memset(script_data, 0, sizeof(script_data));
    memset(script_has_data, 0, sizeof(script_has_data));
    script_length = 0;
    script_index = 0;
}

static void script_push(uint8_t status)
{
    if (script_length < SCRIPT_MAX) {
        script_status[script_length++] = status;
    }
}

static void script_push_with_data(uint8_t status, uint8_t data)
{
    if (script_length < SCRIPT_MAX) {
        script_data[script_length] = data;
        script_has_data[script_length] = true;
        script_status[script_length++] = status;
    }
}

// Status codes from the AVR TWI datasheet. Repeated here so the tests are
// readable without flipping to twi.c.
#define MT_START        0x08u
#define MT_REP_START    0x10u
#define MT_SLA_W_ACK    0x18u
#define MT_DATA_ACK     0x28u
#define MR_SLA_R_ACK    0x40u
#define MR_DATA_ACK     0x50u
#define MR_DATA_NACK    0x58u

// Captured writes let a test verify the data byte stream the driver pushed on
// the bus. We hook into twi.c by wrapping twi_write via the status script, but
// the easiest observation is to read TWDR after the stub records each byte.
// For write-direction scripts we assert bytes went out in the right order by
// capturing TWDR at each wait call.
static uint8_t captured_writes[SCRIPT_MAX];
static uint8_t captured_count;

static uint8_t stub_wait_capturing(void)
{
    if (script_index >= script_length) {
        return TWI_STATUS_TIMEOUT_SENTINEL;
    }
    uint8_t idx = script_index++;
    uint8_t status = script_status[idx];
    // The TWDR value seen at TWINT fire time is what the driver just wrote
    // (for MT states) or what the slave just put on the bus (for MR states).
    // Record it for later assertions.
    if (captured_count < SCRIPT_MAX) {
        captured_writes[captured_count++] = TWDR;
    }
    TWSR = status;
    if (script_has_data[idx]) {
        TWDR = script_data[idx];
    }
    return status;
}

static void setup(void)
{
    fake_io_reset();
    script_reset();
    captured_count = 0;
    memset(captured_writes, 0, sizeof(captured_writes));
    twi_set_wait_function(stub_wait_for_twint);
}

// Build the status script for an N-byte write transaction: START, SLA+W,
// register byte, N data bytes. Caller pushes everything.
static void push_write_script(uint8_t n_data_bytes)
{
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK); // register address
    for (uint8_t i = 0; i < n_data_bytes; i++) {
        script_push(MT_DATA_ACK);
    }
}

// BCD encode / decode spot checks and regression against the v1 Dec2bcd bug
// where 99 came out as 0x9F.
static void bcd_encode_should_handle_zero(void)
{
    TEST_ASSERT_EQUAL_UINT8(0x00, ds3232_bcd_encode(0u));
}

static void bcd_encode_should_handle_69(void)
{
    // 69 was correct in the old code; keep it as a sanity check.
    TEST_ASSERT_EQUAL_UINT8(0x69, ds3232_bcd_encode(69u));
}

static void bcd_encode_should_handle_99_regression(void)
{
    // v1 Dec2bcd returned 0x9F for 99 — the shifted-multiply trick overflowed.
    TEST_ASSERT_EQUAL_UINT8(0x99, ds3232_bcd_encode(99u));
}

static void bcd_decode_should_handle_99(void)
{
    TEST_ASSERT_EQUAL_UINT8(99u, ds3232_bcd_decode(0x99u));
}

static void bcd_round_trip_should_cover_0_to_99(void)
{
    for (uint8_t i = 0; i <= 99u; i++) {
        uint8_t encoded = ds3232_bcd_encode(i);
        uint8_t decoded = ds3232_bcd_decode(encoded);
        TEST_ASSERT_EQUAL_UINT8(i, decoded);
    }
}

// set_time writes the seven time registers in BCD; capture the byte stream
// and verify the content matches the datasheet-expected packing.
static void set_time_should_write_seven_bcd_registers(void)
{
    setup();
    twi_set_wait_function(stub_wait_capturing);

    ds3232_time t = {
        .seconds = 30u,
        .minutes = 15u,
        .hours = 12u,
        .day_of_week = 3u,
        .day_of_month = 15u,
        .month = 10u,
        .year = 2024u,
    };
    push_write_script(7u);
    ds3232_status rc = ds3232_write_time(&t);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);

    // captured_writes[0] is TWDR at the START condition (unused, pre-write 0).
    // [1] = SLA+W, [2] = register address 0x00, [3..9] = seven payload bytes.
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(0x68u << 1), captured_writes[1]);
    TEST_ASSERT_EQUAL_UINT8(0x00u, captured_writes[2]);
    TEST_ASSERT_EQUAL_UINT8(0x30u, captured_writes[3]); // seconds BCD
    TEST_ASSERT_EQUAL_UINT8(0x15u, captured_writes[4]); // minutes BCD
    TEST_ASSERT_EQUAL_UINT8(0x12u, captured_writes[5]); // hours BCD
    TEST_ASSERT_EQUAL_UINT8(0x03u, captured_writes[6]); // dow BCD
    TEST_ASSERT_EQUAL_UINT8(0x15u, captured_writes[7]); // dom BCD
    TEST_ASSERT_EQUAL_UINT8(0x10u, captured_writes[8]); // month BCD, century=0
    TEST_ASSERT_EQUAL_UINT8(0x24u, captured_writes[9]); // year BCD (24)
}

// get_time on a scripted register image reproduces the Base24 decode and masks
// the century bit from the month register.
static void get_time_should_decode_registers_and_mask_century(void)
{
    setup();
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK); // register address
    script_push(MT_REP_START);
    script_push(MR_SLA_R_ACK);
    script_push_with_data(MR_DATA_ACK, 0x30u); // seconds
    script_push_with_data(MR_DATA_ACK, 0x15u); // minutes
    script_push_with_data(MR_DATA_ACK, 0x12u); // hours
    script_push_with_data(MR_DATA_ACK, 0x03u); // dow
    script_push_with_data(MR_DATA_ACK, 0x15u); // dom
    script_push_with_data(MR_DATA_ACK, 0x8Au); // month = 0x0A, century bit set
    script_push_with_data(MR_DATA_NACK, 0x24u); // year = 24

    ds3232_time t;
    ds3232_status rc = ds3232_read_time(&t);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);
    TEST_ASSERT_EQUAL_UINT8(30u, t.seconds);
    TEST_ASSERT_EQUAL_UINT8(15u, t.minutes);
    TEST_ASSERT_EQUAL_UINT8(12u, t.hours);
    TEST_ASSERT_EQUAL_UINT8(3u, t.day_of_week);
    TEST_ASSERT_EQUAL_UINT8(15u, t.day_of_month);
    TEST_ASSERT_EQUAL_UINT8(10u, t.month);
    TEST_ASSERT_EQUAL_UINT16(2124u, t.year);
}

// Regression: v1 unsigned 16-bit shift broke negative temperatures. Register
// 0x11 = 0xE8 (-24 whole), 0x12 = 0x40 (0b01 → +0.25). Expected x4 = -24*4+1 = -95.
static void read_temperature_should_handle_negative_regression(void)
{
    setup();
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK);
    script_push(MT_REP_START);
    script_push(MR_SLA_R_ACK);
    script_push_with_data(MR_DATA_ACK, 0xE8u);
    script_push_with_data(MR_DATA_NACK, 0x40u);

    int16_t celsius_x4 = 0;
    ds3232_status rc = ds3232_read_temperature(&celsius_x4, false);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);
    TEST_ASSERT_EQUAL_INT16(-95, celsius_x4);
}

// Positive-temperature smoke test. 0x19 = 25, 0xC0 = 0b11 → +0.75. 25*4+3 = 103.
static void read_temperature_should_handle_positive(void)
{
    setup();
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK);
    script_push(MT_REP_START);
    script_push(MR_SLA_R_ACK);
    script_push_with_data(MR_DATA_ACK, 0x19u);
    script_push_with_data(MR_DATA_NACK, 0xC0u);

    int16_t celsius_x4 = 0;
    ds3232_status rc = ds3232_read_temperature(&celsius_x4, false);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);
    TEST_ASSERT_EQUAL_INT16(103, celsius_x4);
}

// Regression: ds3232_set_battery_oscillator(true) must clear EOSC (bit 7) in
// control register 0x0E because EOSC is active-low. v1 wrote the bool straight
// into the bit, so RTC_OnBatteryOperate(1) actually stopped the oscillator.
static void set_battery_oscillator_true_should_clear_eosc(void)
{
    setup();
    twi_set_wait_function(stub_wait_capturing);

    // The driver does a read-modify-write of 0x0E. The read sees 0xFF (every
    // bit set), the write therefore sends 0x7F (EOSC cleared).
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK);
    script_push(MT_REP_START);
    script_push(MR_SLA_R_ACK);
    script_push_with_data(MR_DATA_NACK, 0xFFu);
    push_write_script(1u);

    ds3232_status rc = ds3232_set_battery_oscillator(true);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);

    // Find the single payload byte of the trailing write. captured_writes
    // contains: SLA+W(w), reg(w)=0x0E, (read phase: SLA+W, reg, SLA+R, data byte)
    // then SLA+W(w), reg(w)=0x0E, payload. The last entry is the modified byte.
    uint8_t written = captured_writes[captured_count - 1];
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, written);
}

// Regression: ds3232_enable_alarm_irq(1, false) must clear only A1IE, not
// INTCN. The v1 driver cleared INTCN too, which flipped INT/SQW to square-wave
// output even when alarm 2 was still active.
static void enable_alarm_irq_false_should_leave_intcn_untouched(void)
{
    setup();
    twi_set_wait_function(stub_wait_capturing);

    // Scripted initial control-register byte has INTCN (bit 2) and A1IE
    // (bit 0) set, plus A2IE (bit 1) for good measure.
    const uint8_t ctrl_initial = (uint8_t)((1u << 2) | (1u << 1) | (1u << 0));
    script_push(MT_START);
    script_push(MT_SLA_W_ACK);
    script_push(MT_DATA_ACK);
    script_push(MT_REP_START);
    script_push(MR_SLA_R_ACK);
    script_push_with_data(MR_DATA_NACK, ctrl_initial);
    push_write_script(1u);

    ds3232_status rc = ds3232_enable_alarm_irq(1u, false);
    TEST_ASSERT_EQUAL_INT(DS3232_OK, rc);

    uint8_t written = captured_writes[captured_count - 1];
    // Expected: A1IE cleared, A2IE kept, INTCN kept.
    const uint8_t expected = (uint8_t)((1u << 2) | (1u << 1));
    TEST_ASSERT_EQUAL_UINT8(expected, written);
}

// Set_time rejects out-of-range years.
static void set_time_should_reject_year_below_2000(void)
{
    setup();
    ds3232_time t = {
        .seconds = 0u, .minutes = 0u, .hours = 0u,
        .day_of_week = 1u, .day_of_month = 1u, .month = 1u,
        .year = 1999u,
    };
    ds3232_status rc = ds3232_write_time(&t);
    TEST_ASSERT_EQUAL_INT(DS3232_ERROR_RANGE, rc);
}

static void set_time_should_reject_year_above_2099(void)
{
    setup();
    ds3232_time t = {
        .seconds = 0u, .minutes = 0u, .hours = 0u,
        .day_of_week = 1u, .day_of_month = 1u, .month = 1u,
        .year = 2100u,
    };
    ds3232_status rc = ds3232_write_time(&t);
    TEST_ASSERT_EQUAL_INT(DS3232_ERROR_RANGE, rc);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(bcd_encode_should_handle_zero);
    RUN_TEST(bcd_encode_should_handle_69);
    RUN_TEST(bcd_encode_should_handle_99_regression);
    RUN_TEST(bcd_decode_should_handle_99);
    RUN_TEST(bcd_round_trip_should_cover_0_to_99);
    RUN_TEST(set_time_should_write_seven_bcd_registers);
    RUN_TEST(get_time_should_decode_registers_and_mask_century);
    RUN_TEST(read_temperature_should_handle_negative_regression);
    RUN_TEST(read_temperature_should_handle_positive);
    RUN_TEST(set_battery_oscillator_true_should_clear_eosc);
    RUN_TEST(enable_alarm_irq_false_should_leave_intcn_untouched);
    RUN_TEST(set_time_should_reject_year_below_2000);
    RUN_TEST(set_time_should_reject_year_above_2099);
    return UNITY_END();
}
