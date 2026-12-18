# Linky + compteur d'eau – ESP32-P4-ETH

ESP-IDF firmware for a **Waveshare ESP32-P4-ETH** that:

* reads the Linky TIC (historique mode, 1200 bd 7E1) through the **EthTInfo** shield;
* counts water pulses from a **Diehl IZAR PULSE** (1 L/pulse), with noise filtering, flow rate, leak and tamper alarms;
* serves a **French web UI**:
  * a public dashboard with live values, charts and history;
  * a password-protected settings page (network, MQTT, water index correction, OTA, diagnostics);
* publishes **plain JSON over MQTT**.

## Architecture

| Core 1 – metering (never blocked)                         | Core 0 – network / UI                               |
|-----------------------------------------------------------|-----------------------------------------------------|
| `tic_task` (prio 20): UART1 + TIC parser                  | Ethernet + lwIP                                      |
| `water_task` (prio 21): index, flow, leak, tamper         | HTTP server, WebSocket push (1 s)                    |
| 1 kHz gptimer ISR **in IRAM**: debounce + pulse counter   | MQTT client and publisher                            |
| UART ISR **in IRAM**, 2 KB RX buffer                      | history (flash rings, SD), NVS persistence, LED      |

Flash writes (history, NVS, OTA) disable the flash cache on both cores. The
pulse ISR and the UART ISR live in IRAM and are allocated from core 1, so no
pulse and no TIC byte is lost while they happen. Tasks exchange data through a
small mutex-protected snapshot (`meter_state`). Core 1 never waits on the
network or on storage.

```
components/
  tic/          TIC historique parser (pure C, unit-tested)
  water/        debounce / rate limit / flow / leak logic (pure C, unit-tested)
  app_core/     settings (NVS), shared meter state, water index storage
  metering/     UART reader, pulse ISR, water task, persistence task
  net_eth/      IP101 Ethernet, DHCP/static, SNTP (Europe/Paris), mDNS
  history/      minute / hour / day rings in a raw flash partition + microSD CSV
  state_json/   JSON views shared by the web UI and MQTT
  web/          HTTP server, auth (PBKDF2-SHA256), API, WebSocket, OTA
  mqtt_pub/     MQTT publisher
  status_led/   SK6805 LED on the shield
web/            UI sources (gzipped and embedded at build time)
test/host/      host unit tests
docs/           wiring.md, pulse_input.md, mqtt.md
```

## Build and flash

Needs ESP-IDF **v6.1** (tested with v6.1.1).

```sh
. ~/.espressif/tools/activate_idf_v6.1.1.sh
idf.py set-target esp32p4      # first time only
idf.py build
idf.py -p /dev/cu.usbserial-XXXX flash monitor
```

> **Chip revision:** `sdkconfig.defaults` selects ESP32-P4 rev < 3, which is what
> most Waveshare boards ship with. If the boot log reports chip revision v3.x,
> remove `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` from `sdkconfig.defaults`, then run
> `rm sdkconfig && idf.py fullclean build`.

Later updates go through the admin page: **Mise à jour du firmware**, then upload
`build/linky_eau.bin`. If the new image crashes in its first 30 s, the bootloader
rolls back to the previous one.

Host unit tests (TIC parser, water logic, SHA-256/PBKDF2):

```sh
make -C test/host
```

## First start

1. Wire the board as in [docs/wiring.md](docs/wiring.md) and plug in Ethernet.
2. Open `http://linky-eau.local/` (or the DHCP address shown in the serial log).
3. Go to **Réglages**. The first password is `admin`; you must change it before anything else.
4. Under *Compteur d'eau – index*, enter the reading of your water meter (m³ with 3 decimals).
5. Configure MQTT if you need it ([docs/mqtt.md](docs/mqtt.md)).

## History storage

The raw partition `history` (16 MB) holds three append-only rings of 64-byte
records with a CRC. A torn write after a power cut is simply skipped.

| Ring   | Size | Capacity                |
|--------|------|-------------------------|
| minute | 8 MB | ~91 days                |
| hour   | 4 MB | ~7.5 years              |
| day    | 1 MB | ~45 years               |

Consumption during a reboot or power cut is attributed to the first bucket after
it, because each bucket starts from the absolute indexes stored in the previous
record. With a microSD card inserted, hourly and daily CSV files are appended
under `/AAAA/Hmm.CSV` and `/AAAA/JOURS.CSV`.

## Water index persistence

The index is written to its own NVS partition every 10 L, or 5 min after a
change, before OTA and on reboot. After a sudden power loss up to 9 L can be
missing; correct it from the admin page if needed.
