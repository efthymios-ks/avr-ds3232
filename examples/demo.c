// DS3232 demo: set the clock once, then loop printing hh:mm:ss YYYY-MM-DD and
// the current temperature over UART at 9600 baud. Default wiring: ATmega328P
// DIP-28, DS3232 on SDA/SCL (PC4/PC5), UART TX on PD1. See README for the full
// wiring table.
//
// Builds for atmega32 too — the UART pin and register names change but the
// register layout is close enough that the macros below pick the right ones.

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>
#include <stdio.h>

#include "ds3232.h"

#ifndef UART_BAUD
#define UART_BAUD 9600UL
#endif

#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__) || defined(__AVR_ATmega168__) || defined(__AVR_ATmega88__)
#define UART_UBRRH UBRR0H
#define UART_UBRRL UBRR0L
#define UART_UCSRA UCSR0A
#define UART_UCSRB UCSR0B
#define UART_UCSRC UCSR0C
#define UART_UDRE  UDRE0
#define UART_UDR   UDR0
#define UART_TXEN  TXEN0
#define UART_UCSZ0 UCSZ00
#define UART_UCSZ1 UCSZ01
#elif defined(__AVR_ATmega16__) || defined(__AVR_ATmega32__)
#define UART_UBRRH UBRRH
#define UART_UBRRL UBRRL
#define UART_UCSRA UCSRA
#define UART_UCSRB UCSRB
#define UART_UCSRC UCSRC
#define UART_UDRE  UDRE
#define UART_UDR   UDR
#define UART_TXEN  TXEN
#define UART_UCSZ0 UCSZ0
#define UART_UCSZ1 UCSZ1
#else
#error "Unsupported MCU — add a UART register mapping for this part."
#endif

static void uart_init(uint32_t baud)
{
    uint16_t ubrr = (uint16_t)((F_CPU / (16UL * baud)) - 1UL);
    UART_UBRRH = (uint8_t)(ubrr >> 8);
    UART_UBRRL = (uint8_t)ubrr;
    UART_UCSRB = (uint8_t)(1u << UART_TXEN);
#if defined(__AVR_ATmega16__) || defined(__AVR_ATmega32__)
    // The ATmega16/32 share the UCSRC/UBRRH register; URSEL=1 picks UCSRC.
    UART_UCSRC = (uint8_t)((1u << URSEL) | (1u << UART_UCSZ1) | (1u << UART_UCSZ0));
#else
    UART_UCSRC = (uint8_t)((1u << UART_UCSZ1) | (1u << UART_UCSZ0));
#endif
}

static void uart_putc(char c)
{
    while ((UART_UCSRA & (1u << UART_UDRE)) == 0u) {
    }
    UART_UDR = (uint8_t)c;
}

static void uart_puts(const char *s)
{
    while (*s != '\0') {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

static void format_two_digits(char *dst, uint8_t value)
{
    dst[0] = (char)('0' + (value / 10u));
    dst[1] = (char)('0' + (value % 10u));
}

int main(void)
{
    uart_init(UART_BAUD);
    (void)ds3232_init();

    ds3232_time initial = {
        .seconds      = 0u,
        .minutes      = 0u,
        .hours        = 12u,
        .day_of_week  = DS3232_MONDAY,
        .day_of_month = 1u,
        .month        = DS3232_JANUARY,
        .year         = 2026u,
    };
    (void)ds3232_write_time(&initial);

    char line[48];
    while (1) {
        ds3232_time now;
        int16_t temp_x4 = 0;
        ds3232_status rc_time = ds3232_read_time(&now);
        ds3232_status rc_temp = ds3232_read_temperature(&temp_x4, false);

        if (rc_time == DS3232_OK && rc_temp == DS3232_OK) {
            // hh:mm:ss YYYY-MM-DD TEMP\n
            format_two_digits(&line[0], now.hours);
            line[2] = ':';
            format_two_digits(&line[3], now.minutes);
            line[5] = ':';
            format_two_digits(&line[6], now.seconds);
            line[8] = ' ';
            line[9]  = (char)('0' + (now.year / 1000u));
            line[10] = (char)('0' + ((now.year / 100u) % 10u));
            line[11] = (char)('0' + ((now.year / 10u) % 10u));
            line[12] = (char)('0' + (now.year % 10u));
            line[13] = '-';
            format_two_digits(&line[14], now.month);
            line[16] = '-';
            format_two_digits(&line[17], now.day_of_month);
            line[19] = ' ';

            // Temperature in whole and quarter degrees, no float library.
            int16_t whole = (int16_t)(temp_x4 / 4);
            int16_t quarters = (int16_t)(temp_x4 - (whole * 4));
            if (quarters < 0) { quarters = (int16_t)-quarters; }
            // Hundredths of a degree (0, 25, 50, 75).
            uint8_t hundredths = (uint8_t)(quarters * 25);
            (void)snprintf(&line[20], sizeof(line) - 20u, "%d.%02uC\n", (int)whole, (unsigned)hundredths);
            uart_puts(line);
        }
        else {
            uart_puts("RTC error\n");
        }
        _delay_ms(1000);
    }

    return 0;
}
