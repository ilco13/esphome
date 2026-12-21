# Wiring

## EthTInfo shield → Waveshare ESP32-P4-ETH

The shield was designed for the Olimex ESP32-POE **UEXT** connector. On the
Waveshare board, wire 4 jumper wires to the 2×20 header:

| EthTInfo UEXT pin | Signal            | ESP32-P4 pin (default) | Kconfig                 |
|-------------------|-------------------|------------------------|-------------------------|
| 1                 | 3V3               | 3V3                    |                         |
| 2                 | GND               | GND                    |                         |
| 4                 | TIC RXD           | **GPIO21**             | `APP_TIC_RX_GPIO`       |
| 10                | SK6805 RGB LED    | **GPIO20**             | `APP_LED_GPIO`          |

Connect the Linky **I1 / I2** terminals to the shield's TIC terminal block
(no polarity). Adjust the shield trimmer if the blue TIC LED doesn't blink.

To avoid loose wires, see [hardware/](../hardware/README.md): carrier board and DIN rail enclosure.

## Water meter

| Signal                         | ESP32-P4 pin (default) | Kconfig            |
|--------------------------------|------------------------|--------------------|
| IZAR PULSE pulse output        | **GPIO22**             | `APP_PULSE_GPIO`   |
| IZAR alarm output (if present) | **GPIO23**             | `APP_TAMPER_GPIO`  |

See [pulse_input.md](pulse_input.md) for the protection circuit.

## Where the pins are on the header

The board is seen from the component side, with the USB-C port at the top. The right-hand header row reads, from top to bottom:
`VBUS, VSYS, GND, EN, 3V3, GPIO20, GPIO21, GND, GPIO22, GPIO23, RUN, GPIO26, …`

Every pin this project needs is in this one block of 8 consecutive pins:
- 3V3 and GPIO20 for the LED.
- GPIO21 for the TIC, plus the GND below it.
- GPIO22 for the water pulse and GPIO23 for the alarm.

The admin page shows the same diagram, in the Linky and Eau tabs.

## Pins already used on the board (do not reuse)

| Function         | GPIO                           |
|------------------|--------------------------------|
| Ethernet (IP101) | MDC 31, MDIO 52, RST 51, RMII 28, 29, 30, 34, 35, 49, 50 |
| microSD          | 39–44                          |
| Audio (I2S/PA)   | 9–13, 53                       |
| I2C              | 7, 8                           |
| UART0 console    | 37, 38                         |
| BOOT button      | 35 (shared with RMII TXD1: only read at power-on) |

**Check the header silkscreen and the Waveshare pinout before wiring.** All
application pins can be changed with `idf.py menuconfig` → *Linky / Eau - App pins*.

## Factory reset

Hold **BOOT** while powering up and keep it pressed for 10 s. This resets the
settings and the admin password to `admin`. The water index is kept.
