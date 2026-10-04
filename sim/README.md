# sim/

SimulIDE circuit for the DS3232 UART demo.

## Setup (one-time, Windows)

1. Run `.\Build.ps1 -Mcu atmega328p -OutDir build/sim` from the repo root.
2. Open SimulIDE and build the circuit:
   - MCU: ATmega328P
   - DS1307 or DS3231 RTC component (SimulIDE's DS3232 model is register-compatible for the time/alarm/temperature set used by the demo)
     - SDA to AVR PC4
     - SCL to AVR PC5
     - VCC to +5 V, GND to GND, VBAT to a battery or GND
   - 4.7 kOhm pull-up resistors from SDA and SCL to +5 V
   - Serial terminal attached to the AVR's TX pin (PD1) at 9600 baud, 8N1
3. Load the firmware: right-click the MCU, *Load firmware*, pick `build/sim/demo.hex`.
4. Save the circuit as `demo.sim1` in this folder.

After that, `.\Simulate.ps1` builds and opens the circuit automatically.

## Expected behavior

On reset the demo seeds the RTC to 12:00:00 on 2026-01-01 Monday, then once a
second prints `hh:mm:ss YYYY-MM-DD TT.ccC\n` to the UART. If a bus read fails
the demo prints `RTC error` instead.
