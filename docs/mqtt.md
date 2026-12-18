# MQTT (plain JSON)

Settings: admin page → **MQTT**. Base topic `<base>` defaults to `linky-eau`.

| Topic                | Retained | Content                                    |
|----------------------|----------|--------------------------------------------|
| `<base>/status`      | yes      | `online` / `offline` (Last Will)           |
| `<base>/info`        | yes      | `{"ip","mac","version","hostname"}`        |
| `<base>/linky/state` | yes      | Linky values, every *interval* seconds     |
| `<base>/water/state` | yes      | Water values, every *interval* seconds     |
| `<base>/alarm`       | no       | Event when an alarm starts or ends         |

States are also published immediately when an alarm changes.

## `<base>/linky/state`

```json
{"ok":true,"adco":"031762120162","optarif":"HC..","ptec":"HP..","isousc":45,
 "papp":1230,"triphase":false,"iinst":5,"imax":90,"adps":0,"hhphc":"A","motdetat":"000000",
 "index":{"HCHC":52890470,"HCHP":49126843},"index_courant":"HCHP",
 "total_wh":102017313,"today_wh":8450,"today_wh_hc":3120,
 "month_wh":214000,"month_wh_hc":90000,"year_wh":4100000,"year_wh_hc":1700000,"ts":1766053200}
```

* Three-phase meters: `iinst` / `imax` are arrays `[L1,L2,L3]`, plus `pmax` and `ppot`.
* Tempo meters also publish `demain` and the six `BBRxxxxx` indexes.
* All energies are in **Wh**.

## `<base>/water/state`

```json
{"index_l":123456,"index_m3":123.456,"flow_lpm":6.0,"today_l":245,"month_l":4210,"year_l":61000,
 "pulses_boot":512,"rejected":0,"last_pulse_s_ago":12,"leak":false,"tamper":false,"ts":1766053200}
```

## `<base>/alarm`

```json
{"type":"leak","active":true,"detail":"continuous night ","ts":1766053200}
```

`type` is one of `leak`, `tamper` or `tic_lost`.

## Jeedom (MQTT Manager / jMQTT)

1. Create an equipment subscribed to `linky-eau/#`.
2. Add info commands with a JSON path, for example:
   * `linky-eau/linky/state` → `papp` (Puissance, VA), `index.HCHC`, `index.HCHP`, `today_wh`
   * `linky-eau/water/state` → `index_m3`, `flow_lpm`, `today_l`, `leak`
   * `linky-eau/status` → online / offline
3. For leak notifications, trigger a scenario on `linky-eau/alarm` when `type == "leak"` and `active == true`.
