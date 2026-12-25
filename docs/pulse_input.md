# Water pulse input: 15 m cable next to 230 V

The pulse output of the water meter must be a passive switch (dry contact or open collector), as on the Diehl IZAR PULSE
and Itron Cyble modules. Set the litres per pulse of your module in the settings (default 1 L).
A 15 m cable running near mains wiring picks up 50 Hz hum and switching spikes.
Protection is layered: cable, circuit, then firmware.

## 1. Cable

* Use shielded twisted pair (e.g. LiYCY 2×0.25 mm² or an alarm cable), with the pair on signal + return.
* Ground the shield **at the ESP32 end only**.
* Keep at least 10–20 cm from 230 V cables where possible, and cross them at right angles.

## 2. Circuit at the ESP32 end (choose one)

### Option A: opto-isolated current loop (recommended)

```
  +5V ──[470 Ω]──┬──► PC817 anode
                 │    PC817 cathode ──────── cable wire A ──► meter output (+)
               [TVS]                           cable wire B ──► meter output (–)
                 │                                                │
  GND (5V side) ─┴──────────────────────────────────────────────┘
       100 nF across PC817 anode–cathode

  3V3 ──[10 kΩ]──┬── GPIO22
  PC817 collector┘
  PC817 emitter ── GND (ESP side)        10 nF from GPIO22 to GND
```

* With about 8 mA in the loop, the line impedance is low, so induced noise can't reach the LED threshold.
* The TVS is bidirectional, 5 V (SMAJ5.0CA or SMBJ5.0CA).
* The meter switch closes, the opto turns on and pulls GPIO22 low. Keep **"Impulsion active à l'état bas"** enabled.
* Check the datasheet of your module for the maximum current and voltage of the output, and for the polarity of its wires. Lower the loop current with a larger resistor if needed (1 kΩ → ~3.5 mA).

### Option B: no isolation (simpler)

```
  3V3 ──[2.2 kΩ]──┬─────────────── cable ─── meter output (+)
                  │                 cable ─── meter output (–) ── GND
                [TVS 3.3–5 V]
                  │
                  ├──[10 kΩ]──┬── 74LVC1G17 (Schmitt) ── GPIO22
                              │
                           [100 nF] → GND     (RC ≈ 1 ms)
```

## 3. Firmware filtering (always active)

* The input is sampled at **1 kHz** in an IRAM interrupt, using an **integrator debounce**. The level must be (mostly) stable for `Durée min. active` / `Durée min. repos` (default 20 ms each) before it is accepted. A 1–2 ms glitch inside a real pulse doesn't restart the timer, and 50 Hz spikes never reach the threshold.
* **Max rate:** pulses closer together than `1 / Fréquence max.` (default 3 /s, i.e. ~3× the Qmax of a DN15 meter) are rejected and counted as *rejetées*.
* The rejected counter (dashboard and diagnostics) shows the wiring quality. It should stay at 0.

Host unit tests (`make -C test/host`) cover:
* 2 ms spikes at 100 Hz for 10 s, which must give no count;
* 80 ms pulses with 5 % random bit flips, which must give an exact count.
