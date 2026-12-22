#!/usr/bin/env python3
"""
Local mock of the device: serves the real web/ files and fakes the whole API
(including the WebSocket) with realistic, generated data.

    python3 tools/mock_server.py            # http://localhost:8080
    python3 tools/mock_server.py --port 9000

Admin password: "admin" (a change is required first, as on the device).
Scenario switches (open in the browser):
    /mock?leak=1      /mock?leak=0       leak alarm
    /mock?tamper=1    /mock?tic_lost=1   other alarms
    /mock?temp=-2.5   /mock?temp=lost   /mock?temp=off   pipe temperature sensor
    /mock?tri=1                          three-phase Linky
    /mock?contrat=base|hchp|ejp|tempo    tariff option
    /mock?standard=1                     TIC mode standard (voltage...)
    /mock?prod=1                         solar production (injection)
    /mock?autologin=1[&setup=1][&to=/admin.html%23donnees]   log in without the form
Edit web/*.html|js|css and reload: files are read from disk on every request.
"""
import argparse
import base64
import hashlib
import json
import math
import os
import random
import struct
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

WEB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "web")
STATIC = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/index.html": ("index.html", "text/html; charset=utf-8"),
    "/admin": ("admin.html", "text/html; charset=utf-8"),
    "/admin.html": ("admin.html", "text/html; charset=utf-8"),
    "/app.css": ("app.css", "text/css"),
    "/app.js": ("app.js", "application/javascript"),
    "/admin.js": ("admin.js", "application/javascript"),
    "/manifest.webmanifest": ("manifest.webmanifest", "application/manifest+json"),
    "/sw.js": ("sw.js", "application/javascript"),
    "/icon.svg": ("icon.svg", "image/svg+xml"),
    "/favicon.ico": ("icon.svg", "image/svg+xml"),
    "/icon-192.png": ("icon-192.png", "image/png"),
    "/icon-512.png": ("icon-512.png", "image/png"),
    "/icon-maskable.png": ("icon-maskable.png", "image/png"),
    "/apple-touch-icon.png": ("apple-touch-icon.png", "image/png"),
}

LOCK = threading.Lock()
START = time.time()

# --------------------------------------------------------------------------- fake history

# /mock?board=...: same values as main/Kconfig.projbuild
BOARDS = {f"{b}-v{v}": {"board": f"ESP32-{b.upper()}-ETH", "plaque": v,
                        "pins": dict(zip(("tic_rx", "led", "pulse", "tamper", "temp"), pins))}
          for b, v, pins in (("p4", 1, (21, 20, 22, 23, 23)), ("p4", 2, (18, 17, 33, 23, 6)),
                             ("s3", 1, (17, 21, 16, 18, 18)), ("s3", 2, (48, 47, 1, 18, 41)))}


def is_offpeak(ts):
    """HC 22:30-06:30 local time."""
    lt = time.localtime(ts)
    m = lt.tm_hour * 60 + lt.tm_min
    return m >= 22 * 60 + 30 or m < 6 * 60 + 30


_COLOUR = {}


def tempo_colour(ts):
    """0 bleu, 1 blanc, 2 rouge; Tempo days run 06:00 -> 06:00, red/white mostly in winter."""
    lt = time.localtime(ts - 6 * 3600)
    key = (lt.tm_year, lt.tm_yday)
    if key not in _COLOUR:
        r = random.Random(hash(key))
        winter = lt.tm_mon in (11, 12, 1, 2, 3) and lt.tm_wday < 5
        x = r.random()
        _COLOUR[key] = 2 if winter and x < 0.15 else 1 if x < (0.3 if winter else 0.08) else 0
    return _COLOUR[key]


def papp_model(ts, rnd):
    lt = time.localtime(ts)
    h = lt.tm_hour + lt.tm_min / 60
    winter = 1 + 0.6 * math.cos((lt.tm_yday - 15) / 365 * 2 * math.pi)  # more in January
    base = 280 * winter
    morning = 1400 * math.exp(-((h - 7.5) ** 2) / 0.8)
    evening = 1900 * math.exp(-((h - 19.5) ** 2) / 2.5)
    water_heater = 2200 if is_offpeak(ts) and 0.5 < (h + 1.5) % 24 < 3.5 else 0
    spikes = 2000 if rnd.random() < 0.02 else 0  # oven, kettle...
    return max(120, (base + morning + evening) * winter * 0.7 + water_heater + spikes + rnd.gauss(0, 60))


def temp_model(ts, res):
    """Tenths of a degree; the sensor was installed 5 months ago and was unplugged for a few hours."""
    now = time.time()
    if ts < now - 150 * 86400 or now - 30 * 3600 < ts < now - 26 * 3600:
        return None
    lt = time.localtime(ts)
    daily = -2 if res == "day" else 2 * math.sin((lt.tm_hour - 9) / 24 * 2 * math.pi)
    t = 10 - 8 * math.cos((lt.tm_yday - 20) / 365 * 2 * math.pi) + daily + 1.5 * math.sin(ts / 86400 * 1.3)
    return round(t * 2) * 5


def water_model(ts, rnd):
    lt = time.localtime(ts)
    h = lt.tm_hour + lt.tm_min / 60
    litres = 0
    if 7.0 <= h < 7.25 or 20.5 <= h < 20.7:          # showers
        litres += rnd.choice([0, 7, 8, 9])
    if rnd.random() < 0.004 and 6 < h < 23:          # toilet flush
        litres += 6
    if rnd.random() < 0.01 and 6 < h < 23:           # tap
        litres += rnd.randint(1, 4)
    if 21.0 <= h < 22.0 and rnd.random() < 0.12:     # dishwasher
        litres += 2
    return litres


def build_history():
    rnd = random.Random(42)
    now = int(time.time())
    start = (now - 3 * 365 * 86400) // 60 * 60   # 3 years
    mins, hours, days = [], {}, {}
    hc = 31_000_000
    hp = 28_000_000
    water = 412_000
    for t in range(start, now // 60 * 60, 60):
        pa = papp_model(t, rnd)
        pm = pa * (1 + abs(rnd.gauss(0, 0.25)))
        wh = int(pa / 60 * 0.92)
        off = wh if is_offpeak(t) else 0
        litres = water_model(t, rnd)
        if off:
            hc += wh
        else:
            hp += wh
        water += litres
        col = tempo_colour(t)
        rec = {"t": t, "wh": wh, "hc": off, "l": litres, "pa": int(pa), "pm": int(pm), "f": 3,
               "tb": wh if col == 0 else 0, "tw": wh if col == 1 else 0, "tr": wh if col == 2 else 0}
        if t >= now - 49 * 3600:
            mins.append(rec)
        hk = t - t % 3600
        lt = time.localtime(t)
        dk = int(time.mktime((lt.tm_year, lt.tm_mon, lt.tm_mday, 0, 0, 0, 0, 0, -1)))
        for store, k in ((hours, hk), (days, dk)):
            a = store.setdefault(k, {"t": k, "wh": 0, "hc": 0, "l": 0, "pa": 0, "pm": 0, "f": 3, "_n": 0,
                                     "tb": 0, "tw": 0, "tr": 0})
            a["wh"] += wh
            a["hc"] += off
            for c in ("tb", "tw", "tr"):
                a[c] += rec[c]
            a["l"] += litres
            a["pa"] += int(pa)
            a["_n"] += 1
            a["pm"] = max(a["pm"], int(pm))
    for store in (hours, days):
        for a in store.values():
            a["pa"] //= max(1, a.pop("_n"))
    return mins, sorted(hours.values(), key=lambda r: r["t"]), sorted(days.values(), key=lambda r: r["t"]), hc, hp, water


print("Génération de 3 ans d'historique…", flush=True)
HIST_MIN, HIST_HOUR, HIST_DAY, IDX_HC, IDX_HP, WATER_L = build_history()
print(f"  {len(HIST_MIN)} minutes, {len(HIST_HOUR)} heures, {len(HIST_DAY)} jours", flush=True)


def _containing(t0, t1, kind, amount):
    """Adds amount to every record whose interval contains [t0, t1) (like a real jump would)."""
    key = "wh" if kind == "elec" else "l"
    for store, dur in ((HIST_MIN, 60), (HIST_HOUR, 3600), (HIST_DAY, None)):
        for r in store:
            end = r["t"] + (dur or 86400)
            if r["t"] <= t0 and t1 <= end:
                r[key] = max(0, r[key] + amount)
                if kind == "elec" and r["hc"] > r["wh"]:
                    r["hc"] = r["wh"]


# Simulated aberrant values (what a corrupted index produces): a water hour of
# 3 500 m3 eight months ago, and an electricity minute of 250 kWh yesterday.
_h = HIST_HOUR[-240 * 24]
_m = HIST_MIN[-20 * 60]
ANOMALIES = [
    {"t0": _h["t"], "t1": _h["t"] + 3600, "kind": "water", "res": "hour", "value": _h["l"] + 3_500_000,
     "proposed": _h["l"], "limit": 16200},
    {"t0": _m["t"], "t1": _m["t"] + 60, "kind": "elec", "res": "min", "value": _m["wh"] + 250_000,
     "proposed": _m["wh"], "limit": 15575},
]
for _a in ANOMALIES:
    _containing(_a["t0"], _a["t1"], _a["kind"], _a["value"] - _a["proposed"])
FIXES = []
LINKY_EVENTS = [{"ts": int(time.time()) - 12 * 86400, "from_wh": 59_812_345, "to_wh": 1_204}]

# --------------------------------------------------------------------------- live state

S = {
    "papp": 800.0, "hc": IDX_HC, "hp": IDX_HP, "water": WATER_L, "flow": 0.0,
    "pulses": 0, "rejected": 0, "last_pulse": None, "tap_until": 0,
    "leak": [], "tamper": False, "tic_lost": False, "tri": False, "contrat": "hchp", "standard": False, "prod": False, "temp": 7.4,
}
CONFIG = {
    "hostname": "linky-eau", "dhcp": True, "ip": "", "netmask": "", "gateway": "", "dns": "",
    "ntp_server": "pool.ntp.org", "tz": "CET-1CEST,M3.5.0,M10.5.0/3",
    "mqtt_enabled": True, "mqtt_uri": "mqtt://192.168.1.10:1883", "mqtt_user": "jeedom",
    "mqtt_pass_set": True, "mqtt_base": "esphome", "mqtt_client_id": "esphome", "mqtt_interval_s": 10,
    "tic_inverted": False, "tic_timeout_s": 10,
    "pulse_active_low": True, "pulse_min_low_ms": 20, "pulse_min_high_ms": 20, "pulse_max_rate_x10": 30,
    "liters_per_pulse": 1, "leak_continuous_min": 60, "leak_night_start_h": 1, "leak_night_end_h": 5,
    "leak_night_max_l": 20, "absence_mode": False, "tamper_enabled": False, "tamper_active_low": True,
    "sd_export": True, "tic_mode": 0, "ha_discovery": True, "ha_prefix": "homeassistant", "setup_done": False,
    "temp_enabled": True, "frost_warn_x10": 30, "frost_alarm_x10": 10,
}
SD = {"state": "no_fs", "total": 31_914_983_424, "used": 0, "exported": [0, 0, 0], "busy": False}
CPU = {"core0": [], "core1": []}
AUTH = {"password": "admin", "must_change": True, "sessions": set()}
WATER_LOG = [{"ts": int(time.time()) - 40 * 86400, "old_l": 0, "new_l": 405_120}]


def tick():
    """Advance the fake meters once per second."""
    rnd = random.Random()
    while True:
        time.sleep(1)
        with LOCK:
            target = papp_model(time.time(), rnd)
            S["papp"] += (target - S["papp"]) * 0.2 + rnd.gauss(0, 25)
            S["papp"] = max(100, S["papp"])
            wh = S["papp"] / 3600 * 0.92
            if is_offpeak(time.time()):
                S["hc"] += wh
            else:
                S["hp"] += wh
            now = time.time()
            if now > S["tap_until"] and rnd.random() < 0.03:
                S["tap_until"] = now + rnd.randint(10, 60)
                S["flow"] = rnd.choice([4.0, 6.0, 8.0, 10.0])
            if now < S["tap_until"]:
                if rnd.random() < S["flow"] / 60:
                    S["water"] += 1
                    S["pulses"] += 1
                    S["last_pulse"] = now
            elif S["last_pulse"] and now - S["last_pulse"] > 60:
                S["flow"] = 0.0
            if rnd.random() < 0.002:
                S["rejected"] += 1
            if int(now) % 2 == 0:
                busy = 12 if rnd.random() < 0.1 else 0
                CPU["core0"] = (CPU["core0"] + [max(0.5, rnd.gauss(4 + busy, 1.5))])[-60:]
                CPU["core1"] = (CPU["core1"] + [max(0.2, rnd.gauss(0.8, 0.3))])[-60:]
            if SD["state"] == "mounted":
                for i, recs in enumerate((HIST_MIN, HIST_HOUR, HIST_DAY)):
                    left = [r for r in recs[-3000:] if r["t"] > SD["exported"][i]]
                    if left:
                        k = min(len(left), 128)
                        SD["exported"][i] = left[k - 1]["t"]
                        SD["used"] += k * 110


threading.Thread(target=tick, daemon=True).start()


def totals():
    lt = time.localtime()
    day0 = time.mktime((lt.tm_year, lt.tm_mon, lt.tm_mday, 0, 0, 0, 0, 0, -1))
    month0 = time.mktime((lt.tm_year, lt.tm_mon, 1, 0, 0, 0, 0, 0, -1))
    year0 = time.mktime((lt.tm_year, 1, 1, 0, 0, 0, 0, 0, -1))
    out = {}
    for name, t0 in (("today", day0), ("month", month0), ("year", year0)):
        recs = [r for r in (HIST_HOUR if name == "today" else HIST_DAY) if r["t"] >= t0]
        out[name] = {k: sum(r[k] for r in recs) for k in ("wh", "hc", "l", "tb", "tw", "tr")}
    return out


def pct1(part, total):
    return round(1000 * part / total) / 10 if total else 0


def period_json(t, contrat):
    """Same as add_period() in components/state_json/state_json.c."""
    p = {"wh": t["wh"]}
    if contrat == "base":
        return p
    p.update(hc_wh=t["hc"], hp_wh=t["wh"] - t["hc"], hc_pct=pct1(t["hc"], t["wh"]),
             hp_pct=round(100 - pct1(t["hc"], t["wh"]), 1) if t["wh"] else 0)
    if contrat == "tempo":
        tw = [t["tb"], t["tw"], t["tr"]]
        p["tempo_wh"] = tw
        p["tempo_pct"] = [pct1(v, sum(tw)) for v in tw]
    return p


def live():
    with LOCK:
        s = dict(S)
    tot = totals()
    hc, hp = int(s["hc"]), int(s["hp"])
    off = is_offpeak(time.time())
    contrat = s["contrat"]
    linky = {"ok": not s["tic_lost"], "adco": "031762120162", "isousc": 45 if not s["tri"] else 30,
             "triphase": s["tri"], "adps": 0, "motdetat": "000000", "contrat": contrat}
    if contrat == "base":
        idx = {"BASE": hc + hp}
        linky.update(optarif="BASE", ptec="TH..", periode="Base", index_courant="BASE")
    elif contrat == "ejp":
        pm = 1_050_412
        idx = {"EJPHN": hc + hp - pm, "EJPHPM": pm}
        linky.update(optarif="EJP.", ptec="HN..", periode="HN", index_courant="EJPHN")
    elif contrat == "tempo":
        col = tempo_colour(time.time())
        letter = "BWR"[col]
        idx = {"BBRHCJB": int(hc * 0.7), "BBRHPJB": int(hp * 0.7), "BBRHCJW": int(hc * 0.2),
               "BBRHPJW": int(hp * 0.2), "BBRHCJR": int(hc * 0.1), "BBRHPJR": int(hp * 0.1)}
        ptec = ("HCJ" if off else "HPJ") + letter
        tomorrow = tempo_colour(time.time() + 86400)
        linky.update(optarif="BBR(", ptec=ptec, periode="HC" if off else "HP",
                     couleur=["bleu", "blanc", "rouge"][col], demain=["BLEU", "BLAN", "ROUG"][tomorrow],
                     index_courant="BBR" + ptec)
    else:
        idx = {"HCHC": hc, "HCHP": hp}
        linky.update(optarif="HC..", ptec="HC.." if off else "HP..", periode="HC" if off else "HP",
                     index_courant="HCHC" if off else "HCHP", hhphc="A")
    linky["mode"] = "standard" if s["standard"] else "historique"
    if s["standard"]:
        linky.update(offre={"base": "BASE", "hchp": "H PLEINE/CREUSE", "ejp": "EJP", "tempo": "TEMPO"}[contrat],
                     tension=[231, 229, 233] if s["tri"] else 231)
    if s["prod"]:
        h = time.localtime().tm_hour
        sun = max(0.0, math.sin((h - 7) / 12 * math.pi)) if 7 <= h <= 19 else 0
        linky.update(injection_wh=2_345_678 + int(time.time() - START), papp_injectee=int(sun * 2400))
    papp = int(s["papp"])
    linky.update(papp=papp, index=idx, total_wh=sum(idx.values()),
                 today=period_json(tot["today"], contrat), month=period_json(tot["month"], contrat),
                 year=period_json(tot["year"], contrat))
    if s["tri"]:
        i = round(papp / 230 / 3)
        linky.update(iinst=[i, i + 1, max(0, i - 1)], imax=[60, 60, 60], pmax=9800, ppot="00")
    else:
        linky.update(iinst=round(papp / 230), imax=90)
    water = {"index_l": s["water"], "index_m3": s["water"] / 1000, "flow_lpm": round(s["flow"], 2),
             "today_l": tot["today"]["l"], "month_l": tot["month"]["l"], "year_l": tot["year"]["l"],
             "pulses_boot": s["pulses"], "rejected": s["rejected"]}
    if s["last_pulse"]:
        water["last_pulse_s_ago"] = int(time.time() - s["last_pulse"])
    alarms = {"leak": bool(s["leak"]), "leak_reasons": s["leak"], "tamper": s["tamper"], "tic_lost": s["tic_lost"],
              "anomalies": len(ANOMALIES), "frost": 0, "temp_lost": False}
    if CONFIG["temp_enabled"]:
        t = s["temp"]
        water["temp_c"] = t
        alarms["temp_lost"] = t is None
        if t is not None:
            alarms["frost"] = 2 if t * 10 <= CONFIG["frost_alarm_x10"] else 1 if t * 10 <= CONFIG["frost_warn_x10"] else 0
    return {"ts": int(time.time()), "linky": linky, "water": water, "alarms": alarms}


def system():
    tasks = [("tic_task", 1, 20), ("water_task", 1, 21), ("IDLE1", 1, 0), ("tiT", 0, 18), ("httpd", 0, 5),
             ("ws_push", 0, 4), ("mqtt_task", 0, 5), ("mqtt_pub", 0, 4), ("history", 0, 3), ("persist", 0, 4),
             ("led", 0, 2), ("cpu_stats", 0, 2), ("sys_evt", 0, 20), ("emac_rx", 0, 15), ("IDLE0", 0, 0)]
    with LOCK:
        c0 = CPU["core0"][-1] if CPU["core0"] else 3
        c1 = CPU["core1"][-1] if CPU["core1"] else 1
        cpu = {"period_s": 2, "core0": list(CPU["core0"]), "core1": list(CPU["core1"])}
        sd = dict(SD)
    def load(name, core):
        if name.startswith("IDLE"):
            return round(100 - (c0 if core == 0 else c1), 1)
        return round(random.uniform(0, (c0 if core == 0 else c1) / 3), 1)
    pending = []
    for i, recs in enumerate((HIST_MIN, HIST_HOUR, HIST_DAY)):
        pending.append(0 if sd["state"] != "mounted" else sum(1 for r in recs[-3000:] if r["t"] > sd["exported"][i]))
    return {
        "cpu": cpu,
        "tasks": [{"name": n, "core": c, "prio": p, "cpu_pct": load(n, c), "stack_free": random.randint(900, 4000)}
                  for n, c, p in tasks],
        "ram": {"used": 168_000 + random.randint(0, 4000), "total": 584_000, "min_free": 371_840},
        "psram": {"used": 2_300_000, "total": 33_554_432},
        "firmware": {"used": 1_062_144, "total": 6_291_456},
        "rings": [{"ring": "min", "count": min(len(HIST_MIN), 131072), "capacity": 131072},
                  {"ring": "hour", "count": len(HIST_HOUR), "capacity": 114688},
                  {"ring": "day", "count": len(HIST_DAY), "capacity": 16384}],
        "flash_history": {"used": (len(HIST_MIN) + len(HIST_HOUR) + len(HIST_DAY)) * 64, "total": 16 * 1024 * 1024},
        "nvs": {"used": 41, "total": 1512},
        "sd": {"state": sd["state"], "used": sd["used"] if sd["state"] == "mounted" else 0,
               "total": sd["total"] if sd["state"] == "mounted" else 0, "write_ok": sd["state"] == "mounted",
               "busy": sd["busy"], "exported_ts": sd["exported"], "pending": pending},
    }


def diag():
    tasks = [("tic_task", 1, 20, 0.4), ("water_task", 1, 21, 0.1), ("IDLE1", 1, 0, 99.5),
             ("tiT", 0, 18, 1.2), ("httpd", 0, 5, 0.8), ("ws_push", 0, 4, 0.3), ("mqtt_task", 0, 5, 0.2),
             ("mqtt_pub", 0, 4, 0.1), ("history", 0, 3, 0.2), ("persist", 0, 4, 0.0), ("led", 0, 2, 0.1),
             ("sys_evt", 0, 20, 0.0), ("emac_rx", 0, 15, 0.5), ("mdns", 0, 1, 0.0), ("IDLE0", 0, 0, 96.6),
             ("esp_timer", 0, 22, 0.1), ("ipc0", 0, 24, 0.0), ("ipc1", 1, 24, 0.0)]
    with LOCK:
        p, r = S["pulses"], S["rejected"]
    up = int(time.time() - START) + 3 * 86400 + 5 * 3600
    return {"version": "0.1.0-mock", "idf": "v6.1.1", "build": "Dec 18 2026", "partition": "ota_0",
            "uptime_s": up, "reset_reason": 1, **BOARDS[S.get("board", "p4-v1")],
            **({"rolled_back": "0.2.1-abcdef0", "crash": {"task": "httpd", "reason": "Task watchdog got triggered", "elf": "0123456789abcdef", "pc": 0x4001beef, "size": 24000}} if S.get("crash") else {}), "heap_internal_free": 402_112, "heap_internal_min": 371_840,
            "psram_free": 32_901_120, "ip": "127.0.0.1", "mac": "e8:f6:0a:e4:28:c2", "time_valid": True,
            "mqtt_connected": True, "sd": True, "sd_total_mb": 30436, "sd_free_mb": 30410, "sd_write_ok": True,
            "tic": {"frames_ok": up // 2, "frames_bad": 3, "frames_aborted": 1, "groups_ok": up * 6, "groups_bad": 4,
                    "index_rejected": 2},
            "water": {"pulses_boot": p, "rejected": r},
            "history": [{"ring": "min", "count": len(HIST_MIN), "capacity": 131072},
                        {"ring": "hour", "count": len(HIST_HOUR), "capacity": 114688},
                        {"ring": "day", "count": len(HIST_DAY), "capacity": 16384}],
            "tasks": [{"name": n, "core": c, "prio": pr, "cpu_pct": cpu, "stack_free": random.randint(900, 4000)}
                      for n, c, pr, cpu in tasks]}


# --------------------------------------------------------------------------- HTTP

class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        if "/api/live" not in self.path:
            print(f"  {self.command} {self.path} -> {args[1] if len(args) > 1 else ''}", flush=True)

    # helpers
    def send(self, code, body, ctype="application/json", headers=None):
        data = body if isinstance(body, bytes) else (json.dumps(body) if ctype == "application/json" else body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def body_json(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        try:
            return json.loads(raw or b"{}")
        except ValueError:
            return None

    def session_ok(self):
        c = self.headers.get("Cookie") or ""
        for part in c.split(";"):
            k, _, v = part.strip().partition("=")
            if k == "sid" and v in AUTH["sessions"]:
                return True
        return False

    def guard(self, allow_must_change=False):
        if not self.session_ok():
            self.send(401, {"error": "login required"})
            return False
        if AUTH["must_change"] and not allow_must_change:
            self.send(403, {"error": "password change required"})
            return False
        return True

    # routes
    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        p = u.path
        if p in STATIC:
            name, ctype = STATIC[p]
            with open(os.path.join(WEB, name), "rb") as f:
                return self.send(200, f.read(), ctype)
        if p == "/ws":
            return self.websocket()
        if p == "/api/live":
            return self.send(200, live())
        if p == "/api/history":
            return self.history(q)
        if p == "/api/session":
            return self.send(200, {"logged_in": self.session_ok(), "must_change": AUTH["must_change"]})
        if p == "/mock" and "autologin" in q:      # dev only: skip the login form
            tok = os.urandom(32).hex()
            AUTH["sessions"].add(tok)
            AUTH["must_change"] = False
            if q.get("setup") == "1":
                CONFIG["setup_done"] = True
            return self.send(302, b"", "text/plain", {"Location": q.get("to", "/admin.html"),
                                                    "Set-Cookie": f"sid={tok}; Path=/; HttpOnly; SameSite=Strict"})
        if p == "/mock":
            with LOCK:
                if "leak" in q:
                    S["leak"] = ["continuous", "night"] if q["leak"] == "1" else []
                if "crash" in q:
                    S["crash"] = q["crash"] == "1"
                if q.get("board") in BOARDS:
                    S["board"] = q["board"]
                if "tamper" in q:
                    S["tamper"] = q["tamper"] == "1"
                if "temp" in q:
                    CONFIG["temp_enabled"] = q["temp"] != "off"
                    if q["temp"] != "off":
                        S["temp"] = None if q["temp"] == "lost" else float(q["temp"])
                if "tic_lost" in q:
                    S["tic_lost"] = q["tic_lost"] == "1"
                if "tri" in q:
                    S["tri"] = q["tri"] == "1"
                if q.get("contrat") in ("base", "hchp", "ejp", "tempo"):
                    S["contrat"] = q["contrat"]
                for k in ("standard", "prod"):
                    if k in q:
                        S[k] = q[k] == "1"
                state = {k: S[k] for k in ("leak", "tamper", "tic_lost", "tri", "contrat", "standard", "prod")}
            return self.send(200, state)
        if p == "/api/admin/config":
            if self.guard():
                self.send(200, CONFIG)
            return
        if p == "/api/admin/water/log":
            if self.guard():
                self.send(200, WATER_LOG)
            return
        if p == "/api/admin/system":
            if self.guard():
                self.send(200, system())
            return
        if p == "/api/admin/anomalies":
            if self.guard():
                if "rescan" in q:
                    time.sleep(0.6)
                self.send(200, {"anomalies": ANOMALIES, "fixes": FIXES, "linky_events": LINKY_EVENTS,
                                "tic_index_rejected": 2})
            return
        if p == "/api/admin/backup":
            if not self.guard():
                return
            cfg = {k: v for k, v in CONFIG.items() if k not in ("mqtt_pass_set", "setup_done")}
            b = {"format": "esphome-backup", "version": 1, "created": int(time.time()), "firmware": "0.1.0-mock",
                 "config": cfg, "corrections": [{k: v for k, v in f.items() if k != "_a"} for f in FIXES],
                 "eau": {"index_l": S["water"], "corrections_index": WATER_LOG}}
            return self.send(200, json.dumps(b, indent=2, ensure_ascii=False).encode(), "application/json",
                             {"Content-Disposition": f'attachment; filename="esphome_sauvegarde_{time.strftime("%Y-%m-%d")}.json"'})
        if p == "/api/admin/mqtt/ca":
            return self.guard() and self.send(200, {"pem": S.get("ca", "")})
        if p == "/api/admin/diag":
            if self.guard():
                self.send(200, diag())
            return
        if p == "/api/admin/export.csv":
            if not self.guard():
                return
            recs = {"min": HIST_MIN, "day": HIST_DAY}.get(q.get("res"), HIST_HOUR)
            frm, to = int(q.get("from", 0)), int(q.get("to", 2**32))
            recs = [r for r in recs if frm <= r["t"] < to]
            fmt = "%Y-%m-%d" if q.get("res") == "day" else "%Y-%m-%d %H:%M"
            lines = ["date;wh;wh_hc;eau_l;papp_moy_va;papp_max_va;iinst_max_a;index_linky_wh;index_eau_l"]
            lines += [f"{time.strftime(fmt, time.localtime(r['t']))};{r['wh']};{r['hc']};{r['l']};{r['pa']};{r['pm']};0;0;0"
                      for r in recs]
            return self.send(200, "\n".join(lines) + "\n", "text/csv",
                             {"Content-Disposition": f'attachment; filename="historique_{q.get("res", "hour")}.csv"'})
        self.send(404, {"error": "not found"})

    def do_POST(self):
        p = urlparse(self.path).path
        if p == "/api/login":
            b = self.body_json() or {}
            if b.get("password") != AUTH["password"]:
                return self.send(401, {"error": "wrong password"})
            tok = os.urandom(32).hex()
            AUTH["sessions"].add(tok)
            return self.send(200, {"ok": True, "must_change": AUTH["must_change"]},
                             headers={"Set-Cookie": f"sid={tok}; Path=/; HttpOnly; SameSite=Strict; Max-Age=1800"})
        if p == "/api/logout":
            return self.send(200, {"ok": True}, headers={"Set-Cookie": "sid=; Path=/; Max-Age=0"})
        if p == "/api/admin/password":
            if not self.guard(True):
                return
            b = self.body_json() or {}
            if b.get("old") != AUTH["password"]:
                return self.send(403, {"error": "current password is wrong"})
            if len(b.get("new", "")) < 8:
                return self.send(400, {"error": "8 to 64 characters"})
            AUTH["password"], AUTH["must_change"] = b["new"], False
            return self.send(200, {"ok": True})
        if not self.guard():
            return
        if p == "/api/admin/config":
            b = self.body_json()
            if b is None:
                return self.send(400, {"error": "invalid JSON"})
            net = ("dhcp", "ip", "netmask", "gateway", "dns", "hostname", "ntp_server", "tz")
            reboot = any(k in b and b[k] != CONFIG.get(k) for k in net)
            if b.pop("mqtt_pass", ""):
                CONFIG["mqtt_pass_set"] = True
            CONFIG.update({k: v for k, v in b.items() if k in CONFIG})
            return self.send(200, {"ok": True, "reboot_required": reboot})
        if p == "/api/admin/water/index":
            b = self.body_json() or {}
            new = int(b.get("liters", round(b.get("m3", -1) * 1000)))
            if new < 0:
                return self.send(400, {"error": "invalid index"})
            if abs(new - S["water"]) > 10000 and not b.get("confirm"):
                return self.send(409, {"error": "large change, confirmation required", "delta_l": new - S["water"],
                                       "current_l": S["water"]})
            with LOCK:
                WATER_LOG.insert(0, {"ts": int(time.time()), "old_l": S["water"], "new_l": new})
                S["water"] = new
            return self.send(200, {"ok": True})
        if p == "/api/admin/anomalies/fix":
            b = self.body_json() or {}
            with LOCK:
                a = next((x for x in ANOMALIES if x["t0"] == b.get("t0") and x["kind"] == b.get("kind")), None)
                if not a:
                    return self.send(400, {"error": "invalid correction"})
                ANOMALIES.remove(a)
                ign = bool(b.get("ignore"))
                amount = 0 if ign else int(b.get("amount", 0))
                if amount:
                    _containing(a["t0"], a["t1"], a["kind"], -amount)
                FIXES.append({"t0": a["t0"], "t1": a["t1"], "kind": a["kind"], "res": a["res"], "ignored": ign,
                              "amount": amount, "_a": a})
            return self.send(200, {"ok": True})
        if p == "/api/admin/anomalies/undo":
            b = self.body_json() or {}
            with LOCK:
                f = next((x for x in FIXES if x["t0"] == b.get("t0") and x["kind"] == b.get("kind")), None)
                if not f:
                    return self.send(404, {"error": "no such correction"})
                FIXES.remove(f)
                if f["amount"]:
                    _containing(f["t0"], f["t1"], f["kind"], f["amount"])
                ANOMALIES.append(f["_a"])
            return self.send(200, {"ok": True})
        if p == "/api/admin/anomalies/linky_clear":
            LINKY_EVENTS.clear()
            return self.send(200, {"ok": True})
        if p == "/api/admin/mqtt/ca":
            pem = (self.body_json() or {}).get("pem", "")
            if pem and "BEGIN CERTIFICATE" not in pem:
                return self.send(400, {"error": "certificat illisible (format PEM attendu)"})
            S["ca"] = pem
            return self.send(200, {"ok": True})
        if p == "/api/admin/crash/clear":
            S["crash"] = False
            return self.send(200, {"ok": True})
        if p == "/api/admin/mqtt/test":
            b = self.body_json() or {}
            time.sleep(1.2)
            uri = b.get("uri", "")
            if not uri.startswith(("mqtt://", "mqtts://")):
                return self.send(200, {"ok": False, "message": "adresse invalide (attendu mqtt://hôte:port ou mqtts://…)"})
            if "192.168.1.10" not in uri:
                return self.send(200, {"ok": False, "message": "pas de réponse en 7 s (adresse ou port ?)"})
            if b.get("user") and b.get("user") != "jeedom":
                return self.send(200, {"ok": False, "message": "refusé par le broker : utilisateur ou mot de passe incorrect"})
            return self.send(200, {"ok": True, "message": "connexion réussie"})
        if p == "/api/admin/restore":
            b = self.body_json()
            if not isinstance(b, dict) or b.get("format") != "esphome-backup":
                return self.send(400, {"error": "not an ESPhome backup"})
            cfg = {k: v for k, v in (b.get("config") or {}).items() if k in CONFIG and k not in ("mqtt_pass", "setup_done")}
            CONFIG.update(cfg)
            return self.send(200, {"ok": True, "reboot_required": False, "corrections": len(b.get("corrections") or [])})
        if p == "/api/admin/leak/ack":
            with LOCK:
                S["leak"] = []
            return self.send(200, {"ok": True})
        if p == "/api/admin/ota":
            n = int(self.headers.get("Content-Length") or 0)
            while n > 0:
                chunk = self.rfile.read(min(n, 65536))
                if not chunk:
                    break
                n -= len(chunk)
                time.sleep(0.01)  # look like a slow device
            return self.send(200, {"ok": True})
        if p == "/api/admin/sd/format":
            b = self.body_json() or {}
            if b.get("confirm") != "FORMATER":
                return self.send(400, {"error": "confirmation missing"})
            time.sleep(3)
            with LOCK:
                SD.update(state="mounted", used=65536, exported=[0, 0, 0])
            return self.send(200, {"ok": True})
        if p == "/api/admin/sd/remount":
            return self.send(200, {"ok": True})
        if p == "/api/admin/reboot":
            return self.send(200, {"ok": True})
        self.send(404, {"error": "not found"})

    def history(self, q):
        res = q.get("res", "hour")
        recs = {"min": HIST_MIN, "day": HIST_DAY}.get(res, HIST_HOUR)
        now = int(time.time())
        span = {"min": 48 * 3600, "hour": 30 * 86400}.get(res, 366 * 86400)
        frm = int(q.get("from", now - span))
        to = int(q.get("to", now + 1))
        sel = [r for r in recs if frm <= r["t"] < to]
        if res != "day":
            sel = sel[-4000:]          # same limit as the device
        contrat = S["contrat"]
        out = {"res": res, "n": len(sel), "tariff": ["base", "hchp", "ejp", "tempo"].index(contrat) + 1}
        for k in ("t", "wh", "hc", "l", "pa", "pm", "f", "tb", "tw", "tr"):
            out[k] = [r[k] for r in sel]
        out["te"] = [temp_model(r["t"], res) for r in sel]
        if contrat == "base":
            out["hc"] = [0] * len(sel)
        if contrat != "tempo":
            out["tb"] = out["tw"] = out["tr"] = [0] * len(sel)
        self.send(200, out)

    def websocket(self):
        key = self.headers.get("Sec-WebSocket-Key")
        if not key:
            return self.send(400, {"error": "websocket expected"})
        acc = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", acc)
        self.end_headers()
        self.close_connection = True
        try:
            while True:
                data = json.dumps(live()).encode()
                n = len(data)
                hdr = bytes([0x81, n]) if n < 126 else bytes([0x81, 126]) + struct.pack(">H", n) if n < 65536 \
                    else bytes([0x81, 127]) + struct.pack(">Q", n)
                self.wfile.write(hdr + data)
                self.wfile.flush()
                time.sleep(1)
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8080)
    a = ap.parse_args()
    srv = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    srv.daemon_threads = True
    print(f"Maquette : http://localhost:{a.port}/   (réglages : /admin, mot de passe « admin »)", flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
