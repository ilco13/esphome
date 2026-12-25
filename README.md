# Linky + compteur d'eau – ESP32-P4-ETH / ESP32-S3-ETH

ESP-IDF firmware for a **Waveshare ESP32-P4-ETH** or **ESP32-S3-ETH** (one source tree) that:

* reads the Linky TIC (historique mode, 1200 bd 7E1) through the **EthTInfo** shield;
* counts the pulses of any **water meter with a pulse output** (for example a Diehl IZAR PULSE or Itron Cyble module), with noise filtering, flow rate, leak and tamper alarms;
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
  net_eth/      Ethernet (P4: IP101, S3: W5500 on SPI), DHCP/static, SNTP (Europe/Paris), mDNS
  history/      minute / hour / day rings in a raw flash partition + microSD CSV
  state_json/   JSON views shared by the web UI and MQTT
  web/          HTTP server, auth (PBKDF2-SHA256), API, WebSocket, OTA
  mqtt_pub/     MQTT publisher
  health/       confirms or rolls back updates, image identity (board, perfboard), crash report
  status_led/   SK6805 LED on the shield (can be limited to alerts or turned off in the settings)
web/            UI sources (gzipped and embedded at build time)
test/host/      host unit tests
docs/           wiring.md, pulse_input.md, mqtt.md
```

## Build and flash

Needs ESP-IDF **v6.1** (tested with v6.1.1).

```sh
. ~/.espressif/tools/activate_idf_v6.1.1.sh
tools/build.sh p4-v1                                   # or p4-v2, s3-v1, s3-v2
tools/build.sh p4-v1 -p /dev/cu.usbmodemXXXX flash monitor
```

The first part is the board, the second the [perfboard](hardware/README.md) it is plugged into (`v1` is also the
wiring described in [docs/wiring.md](docs/wiring.md)). Each variant is built in its own `build_<variant>/`.

| | ESP32-P4-ETH | ESP32-S3-ETH |
|---|---|---|
| settings | `sdkconfig.defaults` + `.esp32p4` | `sdkconfig.defaults` + `.esp32s3` |
| partitions | `partitions.csv` (32 MB) | `partitions_16mb.csv` (16 MB) |
| Ethernet / microSD | internal MAC + IP101 / SDMMC | W5500 on SPI2 / SPI3 |

Everything else is common code; board differences are limited to `eth_install()` (net_eth), `do_mount()` (history_sd),
the ring sizes (history) and `main/Kconfig.projbuild`. Both boards have been run.

GitHub Actions (`.github/workflows/build.yml`) runs the host tests and builds the four variants on every push; the
update files (`.bin`) and the matching `.elf` can be downloaded from the run page.

> **Chip revision:** `sdkconfig.defaults` (`.esp32p4`) selects ESP32-P4 rev < 3, which is what
> most Waveshare boards ship with. If the boot log reports chip revision v3.x,
> remove `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` from `sdkconfig.defaults.esp32p4`, delete
> the `build_p4_*` directory and build again.

Later updates go through the admin page: **Mise à jour du firmware**, then upload
`build_<variant>/linky_eau.bin`. An image built for the other board or the other
perfboard is refused (as are images older than 0.2.0: install those over USB). 

A new image is confirmed after 30 s of working network and web server. If that does not happen within 5 min, or if it
crashes or loses power before, the previous one comes back and Réglages › Maintenance says so.

**Crash report.** A task blocked for 30 s or a crash reboots the module; the report is shown in Réglages › Maintenance ›
Diagnostic. To decode the downloaded file, use the `.elf` of the same version (it may hold passwords, do not publish it):

```sh
python -m esp_coredump --chip esp32p4 info_corefile -t raw -c esphome_plantage.bin linky_eau.elf
```

Reports need the `coredump` partition, added in 0.2.0: a module first flashed with an older version gets it only over USB.

Host unit tests (TIC parser, water logic, SHA-256/PBKDF2):

```sh
make -C test/host
```

## First start

1. Wire the board as in [docs/wiring.md](docs/wiring.md) and plug in Ethernet.
2. Open `http://esphome.local/` (or the DHCP address shown in the serial log).
3. Go to **Réglages**. The first password is `admin`. You can keep it at first (a banner reminds you), but change it soon: anyone on your network could change the settings or install another firmware.
4. Under *Compteur d'eau – index*, enter the reading of your water meter (m³ with 3 decimals).
5. Configure MQTT if you need it ([docs/mqtt.md](docs/mqtt.md)).

## History storage

The raw partition `history` (16 MB, 9 MB on the S3) holds three append-only rings of 64-byte
records with a CRC. A torn write after a power cut is simply skipped.

| Ring   | P4   | Capacity                | S3     | Capacity  |
|--------|------|-------------------------|--------|-----------|
| minute | 8 MB | ~91 days                | 5 MB   | ~56 days  |
| hour   | 7 MB | ~13 years               | 3.5 MB | ~6.5 years|
| day    | 1 MB | ~45 years               | 0.5 MB | ~22 years |

Consumption during a reboot or power cut is attributed to the first bucket after
it, because each bucket starts from the absolute indexes stored in the previous
record. With a microSD card inserted, hourly and daily CSV files are appended
under `/AAAA/Hmm.CSV` and `/AAAA/JOURS.CSV`.

## Water index persistence

The index is written to its own NVS partition every 10 L, or 5 min after a
change, before OTA and on reboot. After a sudden power loss up to 9 L can be
missing; correct it from the admin page if needed.
