# MQTT (plain JSON)

Settings: admin page → **MQTT**. Base topic `<base>` defaults to `esphome`.

`mqtts://host:8883` encrypts the connection and always verifies the broker's certificate: against the public authorities, or
against your own one (PEM, `ca.crt`) saved under **MQTT › Avancé**. The certificate must be issued for the address used in the
broker field (name or IP). The saved authority is not part of the settings backup.

| Topic                | Retained | Content                                    |
|----------------------|----------|--------------------------------------------|
| `<base>/status`      | yes      | `online` / `offline` (Last Will)           |
| `<base>/info`        | yes      | `{"ip","mac","version","hostname"}`        |
| `<base>/linky`       | yes      | Linky values, every *interval* seconds     |
| `<base>/eau`         | yes      | Water values, every *interval* seconds     |
| `<base>/alarm`       | no       | Event when an alarm starts or ends         |

States are also published immediately when an alarm changes.

If the broker goes away, the module retries every 5 s. A dead broker is noticed within about 45 s
(30 s keep-alive); a restarted one at once. On every new connection it publishes `status`, `info`,
the discovery messages, the states and the active alarms again, so a broker without persistence
gets everything back. Messages queued during the outage (at most 32 KB) are dropped after 30 s.

## `<base>/linky` (e.g. `esphome/linky`)

```json
{"ok":true,"adco":"031762120162","optarif":"HC..","ptec":"HP..","isousc":45,
 "papp":1230,"triphase":false,"iinst":5,"imax":90,"adps":0,"hhphc":"A","motdetat":"000000",
 "index":{"HCHC":52890470,"HCHP":49126843},"index_courant":"HCHP",
 "contrat":"hchp","periode":"HP","total_wh":102017313,
 "today":{"wh":8450,"hc_wh":3120,"hp_wh":5330,"hc_pct":36.9,"hp_pct":63.1},
 "month":{"wh":214000,"hc_wh":90000,"hp_wh":124000,"hc_pct":42.1,"hp_pct":57.9},
 "year":{"wh":4100000,"hc_wh":1700000,"hp_wh":2400000,"hc_pct":41.5,"hp_pct":58.5},"ts":1766053200}
```

* `contrat`: `base`, `hchp`, `ejp`, `tempo` or `inconnu` (from `OPTARIF`).
* `periode`: `Base`, `HC`, `HP`, `HN` (EJP normal hours) or `PM` (EJP mobile peak).
* `today` / `month` / `year` hold the consumption of the current day, month and year.
  * Base contract: `wh` only.
  * HC/HP, EJP and Tempo contracts: also the off-peak / peak split (`hc_*` = HC, or HN for EJP).
  * Tempo contract: also `tempo_wh` and `tempo_pct`, each `[bleu, blanc, rouge]`.
  * Percentages are rounded to 1 decimal.
* Tempo: also `couleur` (`bleu`/`blanc`/`rouge`, today's colour), `demain` (`BLEU`/`BLAN`/`ROUG`/`----`) and the six `BBRxxxxx` indexes.
* Three-phase meters: `iinst` / `imax` are arrays `[L1,L2,L3]`, plus `pmax` and `ppot`.
* `mode`: `historique` (1200 bauds) or `standard` (9600 bauds), detected automatically unless forced in the settings.
* Mode standard only: `offre` (supplier offer, e.g. `TEMPO`), `libelle_tarif`, and `tension` (V, an array on three-phase meters).
* Meters that count injected energy (solar): `injection_wh` (total, Wh) and `papp_injectee` (VA).
* All energies are in **Wh**.
* Linky indexes that go backwards, or rise faster than the subscribed power allows (a transmission error that got past the checksum), are discarded. The previous values are kept.

## `<base>/eau` (e.g. `esphome/eau`)

```json
{"index_l":123456,"index_m3":123.456,"flow_lpm":6.0,"today_l":245,"month_l":4210,"year_l":61000,
 "pulses_boot":512,"rejected":0,"last_pulse_s_ago":12,"leak":false,"tamper":false,"temp_c":7.5,"frost":0,"temp_lost":false,"ts":1766053200}
```

`temp_c`, `frost` and `temp_lost` are only present when the DS18B20 sensor is enabled in the settings:

* `temp_c`: pipe temperature in °C, `null` when there is no valid reading.
* `frost`: 0 = normal, 1 = cold (warning threshold), 2 = frost alarm.
* `temp_lost`: `true` when the sensor stopped answering.

## `<base>/alarm`

```json
{"type":"leak","active":true,"detail":"continuous night ","ts":1766053200}
```

`type` is one of `leak`, `tamper`, `tic_lost`, `frost` (`detail`: `warning` or `alarm`) or `temp_lost`.

## Jeedom (MQTT Manager / jMQTT)

1. Create an equipment subscribed to `esphome/#`.
2. Add info commands with a JSON path, for example:
   * `esphome/linky` → `papp` (Puissance, VA), `index.HCHC`, `index.HCHP`, `today.wh`, `today.hc_pct`
   * `esphome/eau` → `index_m3`, `flow_lpm`, `today_l`, `leak`, `temp_c`, `frost`
   * `esphome/status` → online / offline
3. For leak notifications, trigger a scenario on `esphome/alarm` when `type == "leak"` and `active == true`.

## Home Assistant

With "Home Assistant – découverte automatique" enabled (the default), the module publishes retained
[MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery) messages under
`homeassistant/<sensor|binary_sensor>/esphome_<mac>/<key>/config`. The "ESPhome" device then shows
up without any YAML:

* electricity: apparent power, Linky total index, today / this month (kWh), current, tariff period,
  one index per tariff period (HC, HP, Tempo colours…), share of off-peak hours, Tempo colour of today
  and tomorrow, voltage (mode standard), injected energy and power (producers);
* water: index (m³), flow, today / this month (L), leak and IZAR tamper (binary sensors),
  pipe temperature and frost risk when the DS18B20 is enabled;
* connectivity of the Linky (binary sensor). Availability follows `<base>/status`.

Energy sensors use `state_class: total_increasing`, so they can be added directly to the Energy
dashboard (electricity: "Index Linky" or the per-period indexes; water: "Index eau").
Turning the option off removes the entities (empty retained messages).
The module also subscribes to `homeassistant/status` (the discovery prefix + `/status`): when Home
Assistant sends `online` after a restart, discovery and states are published again.
