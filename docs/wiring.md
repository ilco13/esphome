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

The numbers on this page are for the ESP32-P4-ETH with perfboard v1. The ESP32-S3-ETH has the same header layout with
other GPIO numbers, so the same wiring works on both:

| Signal           | P4, v1 | S3, v1 | P4, v2 | S3, v2 |
|------------------|--------|--------|--------|--------|
| TIC              | 21     | 17     | 18     | 48     |
| RGB LED          | 20     | 21 (also the LED on the board) | 17 | 47 |
| Water pulse      | 22     | 16     | 33     | 1      |
| Meter alarm      | 23     | 18     | 23     | 18     |
| Frost sensor     | 23     | 18     | 6      | 41     |

Build the matching variant: `tools/build.sh p4-v1`, `p4-v2`, `s3-v1` or `s3-v2`.

To avoid loose wires, see [hardware/](../hardware/README.md): carrier board and DIN rail enclosure.

## Water meter

| Signal                         | ESP32-P4 pin (default) | Kconfig            |
|--------------------------------|------------------------|--------------------|
| Pulse output                   | **GPIO22**             | `APP_PULSE_GPIO`   |
| Alarm output (if present)      | **GPIO23**             | `APP_TAMPER_GPIO`  |

Any module with a passive pulse output works, for example a Diehl IZAR PULSE or Itron Cyble.
See [pulse_input.md](pulse_input.md) for the protection circuit.

## Frost sensor (optional DS18B20)

| DS18B20        | ESP32-P4                                            | Kconfig         |
|----------------|-----------------------------------------------------|-----------------|
| DATA           | **GPIO23**, with a 2.2 kΩ pull-up to 3V3            | `APP_TEMP_GPIO` |
| VDD            | 3V3 through 100 Ω                                   |                 |
| GND            | GND, shared with the meter                          |                 |

It uses the same pin as the meter alarm output: enabling the sensor in the settings turns the alarm input off.
Use a genuine waterproof DS18B20 in 3-wire mode, and check its wire colours: a reversed sensor heats up and may
be destroyed. Then enable it in the settings, tab Eau, "Surveillance du gel".

## Where the pins are on the header

The board is seen from the component side, with the USB-C port at the top. The right-hand header row reads, from top to bottom:
`VBUS, VSYS, GND, EN, 3V3, GPIO20, GPIO21, GND, GPIO22, GPIO23, RUN, GPIO26, …`

Every pin this project needs is in this one block of 8 consecutive pins:
- 3V3 and GPIO20 for the LED.
- GPIO21 for the TIC, plus the GND below it.
- GPIO22 for the water pulse and GPIO23 for the alarm or the frost sensor.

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

ESP32-S3-ETH: W5500 9–14, microSD 4–7, on-board RGB LED 21, USB 19 and 20, UART0 43 and 44, BOOT button 0, PSRAM 33–37
(on the header but unusable), boot straps 0, 3, 45, 46. The camera connector shares 1–3, 15, 16, 18, 38–42 and 45–48:
leave it empty.

**Check the header silkscreen and the Waveshare pinout before wiring.** All
application pins can be changed with `idf.py menuconfig` → *Linky / Eau - App pins*.

## Factory reset

Hold **BOOT** while powering up and keep it pressed for 10 s. This resets the
settings and the admin password to `admin`. The water index is kept.

On the ESP32-S3-ETH, holding BOOT at power-on starts the USB loader instead: power up first, then hold **BOOT** for 10 s
within the first minute.
