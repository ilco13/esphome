#!/usr/bin/env python3
"""Perfboard layout v2, designed from scratch (10 x 24 plated holes, two faces). v1: gen_double_face.py.

The water meter and the sensor share one 5-way terminal block, 5.08 mm pitch (3 + 2 clipped together), in every other hole:
the printed enclosure is the same for both boards. All small parts are on face 1, under the P4
except C1, beside it, next to its two header pins.
Holes are (column, row) as seen from face 1. A plated hole belongs to one net on both faces, and a bare wire
touches every hole it runs over; only component bodies may cross another net. No insulated wire is needed.
Most links are the component legs themselves, folded on face 2 (FOLDS); WIRES are the few links left.
Pins differ from v1: build the firmware with tools/build.sh p4-v2 or s3-v2.
The board fits the Waveshare ESP32-P4-ETH and ESP32-S3-ETH: same header, same supply pins, other GPIO numbers. The signals
use header positions that are free on both and are no strapping pin of the S3 (0, 3, 45, 46; 33-37 are its PSRAM).
Two drawings of the same board are written, plaque_v2.svg (P4) and plaque_v2_s3.svg (S3): only the pin names differ.
"""
import os

G, NC, NR, W, H = 2.54, 10, 24, 30.2, 70.2
X = lambda c: (W - 9 * G) / 2 + (c - 1) * G
Y = lambda r: (H - 23 * G) / 2 + (r - 1) * G
name = lambda f, q: chr(64 + q[0]) + str(q[1])      # columns A-J, rows 1-24; same name on both faces
COL = {'3V3': '#d32f2f', 'GND': '#222222', 'TIC': '#1565c0', 'LED': '#8e24aa', 'PULSE': '#00897b', 'IMP': '#6d9b1f',
       'DATA': '#ef6c00', '3VS': '#d81b78', 'LINE': '#ef6c00'}
LABEL = {'3V3': '3V3', 'GND': 'GND', 'TIC': 'TIC', 'LED': 'LED RGB', 'PULSE': 'impulsion filtrée', 'IMP': 'impulsion eau',
         'DATA': 'sonde DATA', '3VS': 'sonde 3V3'}

RIGHT = 'VBUS VSYS GND EN 3V3 IO20 IO21 GND IO22 IO23 RUN IO26 GND IO27 IO32 IO33 IO46 GND IO47 IO48'.split()
LEFT = 'IO54 IO19 GND IO18 IO17 IO16 IO15 GND IO14 IO6 IO5 IO4 GND IO3 IO2 IO8 IO7 GND IO24 IO25'.split()
S3_RIGHT = 'VBUS VSYS GND EN 3V3 IO21 IO17 GND IO16 IO18 RUN IO15 GND IO3 IO2 IO1 IO0 GND IO44 IO43'.split()
S3_LEFT = 'IO20 IO19 GND IO48 IO47 IO46 IO45 GND IO42 IO41 IO40 IO39 GND IO38 IO37 IO36 IO35 GND IO34 IO33'.split()
BOARD = 'P4'
P4 = {(c, k + 1): n for c, l in ((2, LEFT), (9, RIGHT)) for k, n in enumerate(l)}
S3 = {(c, k + 1): n for c, l in ((2, S3_LEFT), (9, S3_RIGHT)) for k, n in enumerate(l)}
S3_RESERVED = {'IO0', 'IO3', 'IO45', 'IO46', 'IO19', 'IO20', 'IO43', 'IO44'} | {f'IO{n}' for n in range(33, 38)}
USED = {(9, 5): '3V3', (9, 3): 'GND', (2, 4): 'TIC', (2, 5): 'LED', (9, 16): 'PULSE', (9, 18): 'GND', (2, 10): 'DATA', (9, 13): 'GND'}
J3 = {(7 - (n - 1) // 2, 9 if n % 2 else 8): n for n in range(1, 11)}
SHIELD = {1: '3V3', 2: 'GND', 4: 'TIC', 10: 'LED'}
TERM = {(10, 24): 'GND', (8, 24): 'GND', (6, 24): 'IMP', (4, 24): '3VS', (2, 24): 'LINE'}
# ref, value, first hole, net, second hole, net (diodes: first hole = ring)
PARTS = [('R1', '2,2 kΩ', (4, 10), 'IMP', (8, 10), '3V3'), ('D2', '1N4148', (8, 11), '3V3', (4, 11), 'IMP'),
         ('R2', '1 kΩ', (7, 20), 'IMP', (7, 16), 'PULSE'), ('C1', '100 nF', (10, 16), 'PULSE', (10, 18), 'GND'),
         ('D1', '1N4148', (5, 21), 'IMP', (8, 21), 'GND'),
         ('R3', '2,2 kΩ', (3, 12), 'DATA', (8, 12), '3V3'), ('R4', '100 Ω', (4, 15), '3VS', (8, 15), '3V3'),
         ('R5', '100 Ω', (3, 16), 'DATA', (3, 20), 'LINE'), ('D3', '1N4148', (5, 13), 'DATA', (8, 13), 'GND'),
         ('D4', '1N4148', (8, 14), '3V3', (3, 14), 'DATA')]
PROT = {'R4', 'R5', 'D3', 'D4'}           # optional protection: leave the diodes out, replace the resistors by a wire
SENSOR = {'R3'} | PROT
# folded legs: part, net, runs (face, points) from the hole of the leg; a second run comes back through the last hole
FOLDS = [('R1', '3V3', [(2, [(8, 10), (8, 5), (9, 5)])]), ('R1', 'IMP', [(2, [(4, 10), (4, 11)])]),
         ('D2', '3V3', [(2, [(8, 11), (8, 10)])]), ('D2', 'IMP', [(2, [(4, 11), (6, 11), (6, 16)])]),
         ('R2', 'PULSE', [(2, [(7, 16), (9, 16)])]), ('R2', 'IMP', [(2, [(7, 20), (7, 21), (6, 21), (6, 16)])]),
         ('C1', 'PULSE', [(2, [(10, 16), (9, 16)])]), ('C1', 'GND', [(2, [(10, 18), (10, 22)]), (1, [(10, 22), (10, 24)])]),
         ('D1', 'GND', [(2, [(8, 21), (8, 18), (10, 18)])]), ('D1', 'IMP', [(2, [(5, 21), (6, 21), (6, 22)]), (1, [(6, 22), (6, 24)])]),
         ('R3', '3V3', [(2, [(8, 12), (8, 11)])]), ('R3', 'DATA', [(2, [(3, 12), (3, 10), (2, 10)])]),
         ('R4', '3V3', [(2, [(8, 15), (7, 15), (7, 12), (8, 12)])]),
         ('R5', 'DATA', [(2, [(3, 16), (3, 12)])]), ('R5', 'LINE', [(2, [(3, 20), (3, 22)]), (1, [(3, 22), (3, 24), (2, 24)])]),
         ('D3', 'DATA', [(2, [(5, 13), (3, 13)])]), ('D3', 'GND', [(2, [(8, 13), (9, 13)])]),
         ('D4', '3V3', [(2, [(8, 14), (7, 14)])]), ('D4', 'DATA', [(2, [(3, 14), (3, 13)])])]
WIRES = [(1, '3V3', [(1, [(8, 9), (7, 9)])]), (2, 'GND', [(2, [(9, 3), (7, 3)]), (1, [(7, 3), (7, 8)])]),
         (3, 'TIC', [(2, [(2, 4), (6, 4)]), (1, [(6, 4), (6, 8)])]), (4, 'LED', [(2, [(2, 5), (3, 5)]), (1, [(3, 5), (3, 8)])]),
         (5, 'GND', [(1, [(8, 24), (10, 24)])]), (6, '3VS', [(1, [(4, 15), (4, 24)])])]
SENSOR_W = {6}
LEG = 25                                  # usable leg length, mm
RUNS = [(n, f, net, pts) for n, net, runs in FOLDS + WIRES for f, pts in runs]
THROUGH = [(runs[0][1][-1], net) for _, net, runs in FOLDS + WIRES if len(runs) > 1]
SIZE = {'R': (6.4, 2.4), 'C': (3.8, 2.3), 'D': (4.2, 2.0)}

def cells(pts):
    out = [pts[0]]
    for (a, b), (c, d) in zip(pts, pts[1:]):
        assert a == c or b == d
        while (a, b) != (c, d):
            a += (c > a) - (c < a); b += (d > b) - (d < b); out.append((a, b))
    return out

def body(p):
    (a, b), (c, d) = p[2], p[4]; l, w = SIZE[p[0][0]]; cx, cy = (X(a) + X(c)) / 2, (Y(b) + Y(d)) / 2
    return (cx - w/2, cy - l/2, cx + w/2, cy + l/2) if a == c else (cx - l/2, cy - w/2, cx + l/2, cy + w/2)

def leg_length(ref, runs):
    p = next(p for p in PARTS if p[0] == ref); span = abs(p[2][0] - p[4][0]) + abs(p[2][1] - p[4][1])
    out = 2.5 if ref == 'C1' else (span * G - SIZE[ref[0]][0]) / 2 + 1     # from the body to the hole
    return out + sum((len(cells(pts)) - 1) * G + 1.6 for _, pts in runs) + 1

def no_tin():
    """Holes a link runs over right behind the body of a part of another net: tin could wick through to its legs."""
    out = []
    for _, f, net, pts in RUNS:
        for q in cells(pts):
            for p in PARTS:
                b = body(p)
                if net not in (p[3], p[5]) and b[0] - .9 < X(q[0]) < b[2] + .9 and b[1] < Y(q[1]) < b[3] and q not in out: out.append(q)
    return sorted(out, key=lambda q: q[1])

def check(sensor=True, fitted=PROT):
    err, own, link, leads = [], {}, {}, {}
    def claim(q, n, who):
        if own.setdefault(q, n) != n: err.append(f'{who}: {n} touches {own[q]} at {name(1, q)} (face 1)')
    def find(a):
        while link.setdefault(a, a) != a: a = link[a]
        return a
    for q, n in USED.items():                                            # the same hole must suit both boards
        for b in (P4, S3):
            if n in ('3V3', 'GND') and b[q] != n or n not in ('3V3', 'GND') and not b[q].startswith('IO'): err.append(f'{n}: header pin {b[q]}')
        if S3[q] in S3_RESERVED: err.append(f'{n}: {S3[q]} is reserved on the S3')
    if any((a == 'GND') != (S3[q] == 'GND') for q, a in P4.items()): err.append('GND pins differ between boards')
    for q, n in P4.items(): claim(q, USED.get(q, 'GND' if n == 'GND' else 'P4 ' + n), 'P4')
    for q, n in J3.items(): claim(q, SHIELD.get(n, f'UEXT{n}'), 'J3')
    parts = [p for p in PARTS if (sensor or p[0] not in SENSOR) and (p[0] not in PROT or p[0] in fitted)]
    straps = [p for p in PARTS if sensor and p[0] in PROT - set(fitted) and p[0][0] == 'R']
    for q, n in TERM.items(): claim(q, n, 'terminal')
    for p in parts:
        for q, n in ((p[2], p[3]), (p[4], p[5])):
            claim(q, n, p[0])
            if q in leads or q in P4 or q in J3 or q in TERM: err.append(f'{p[0]}: hole {name(1, q)} already filled')
            leads[q] = p[0]
        span = abs(p[2][0] - p[4][0]) + abs(p[2][1] - p[4][1])
        if span * G < SIZE[p[0][0]][0] + (0 if p[0] == 'C1' else 3): err.append(f'{p[0]}: legs too close')
    for i, p in enumerate(parts):
        a = body(p)
        if any(a[0] < X(c) + 1.25 and a[2] > X(c) - 1.25 for c in (2, 9)): err.append(f'{p[0]} under a P4 socket')
        for o in parts[i + 1:]:
            b = body(o)
            if min(a[2], b[2]) - max(a[0], b[0]) > 0 and min(a[3], b[3]) - max(a[1], b[1]) > 0: err.append(f'{p[0]} overlaps {o[0]}')
        for n, f, _, pts in RUNS:                                  # a wire under a body must be on the other face
            for q in cells(pts):
                if f == 1 and a[0] - .5 < X(q[0]) < a[2] + .5 and a[1] - .5 < Y(q[1]) < a[3] + .5: err.append(f'{n} under {p[0]}')
    for n, f, net, pts in RUNS:
        if not sensor and (n in SENSOR_W or n in SENSOR): continue
        if n in PROT - set(fitted) and n[0] == 'D': continue               # a missing resistor is a wire with the same path
        cs = cells(pts)
        for q in cs:
            claim(q, net, f'wire {n}'); link[find(q)] = find(cs[0])
            if f == 1 and q[0] in (2, 9) and q[1] <= 20: err.append(f'wire {n} under a P4 socket')
            if f == 2 and (q in J3 or q[1] >= 23): err.append(f'wire {n} under a connector')
    for p in straps: link[find(p[2])] = find(p[4])                       # a wire instead of the resistor
    for p in parts:                                                      # bare legs lie on the holes outside the body
        a = body(p)
        for q in cells([p[2], p[4]])[1:-1]:
            if not (a[0] - .3 < X(q[0]) < a[2] + .3 and a[1] - .3 < Y(q[1]) < a[3] + .3) and q in own:
                near = min((p[2], p[3]), (p[4], p[5]), key=lambda t: abs(t[0][0] - q[0]) + abs(t[0][1] - q[1]))[1]
                if own[q] != near: err.append(f'{p[0]}: {near} leg over {own[q]}')
    for ref, _, runs in FOLDS:
        if leg_length(ref, runs) > LEG: err.append(f'{ref}: leg too short, {leg_length(ref, runs):.0f} mm needed')
    want = {}
    for q, n in list(USED.items()) + [(q, SHIELD[n]) for q, n in J3.items() if n in SHIELD] + list(TERM.items()) + \
            [x for p in parts for x in ((p[2], p[3]), (p[4], p[5]))]:
        if sensor or n not in ('DATA', '3VS', 'LINE'): want.setdefault(n, set()).add(find(q))
    for p in straps: want[p[3]] = want[p[5]] = {find(x) for x in want[p[3]] | want[p[5]]}
    for n, g in want.items():
        if n != 'GND' and len(g) != 1 or n == 'GND' and len(g) != len({find(q) for q, m in USED.items() if m == 'GND'}): err.append(f'{n}: {len(g)} separate groups')     # the P4 joins its own GND pins
    return err

def T(x, y, s, size=1.3, c='#222', a='middle', w=600, e=''):
    return f'<text x="{x:.2f}" y="{y:.2f}" font-size="{size}" fill="{c}" text-anchor="{a}" font-weight="{w}" {e}>{s}</text>'
def L(pts, c, w, e=''):
    return f'<polyline points="{" ".join(f"{x:.2f},{y:.2f}" for x, y in pts)}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round" {e}/>'
def R(x0, y0, x1, y1, fill, stroke='none', w=.15, e=''):
    return f'<rect x="{min(x0, x1):.2f}" y="{y0:.2f}" width="{abs(x1 - x0):.2f}" height="{y1 - y0:.2f}" fill="{fill}" stroke="{stroke}" stroke-width="{w}" {e}/>'

def view(f):
    m = (lambda x: W - x) if f == 2 else (lambda x: x)
    P = lambda q: (m(X(q[0])), Y(q[1]))
    pins = S3 if BOARD == 'S3' else P4
    o = [R(0, 0, W, H, '#fbf5e6', '#b9a98a', .3, 'rx="1"')]
    for x in (4, 26.2):
        for y in (2.1, 68.1): o.append(f'<circle cx="{x}" cy="{y}" r="1.6" fill="#fff" stroke="#b9a98a" stroke-width=".25"/>')
    for c in range(1, NC + 1):
        for y in (-1, H + 1.9): o.append(T(m(X(c)), y, chr(64 + c), 1.4, '#666'))
        for r in range(1, NR + 1): o.append(f'<circle cx="{m(X(c)):.2f}" cy="{Y(r):.2f}" r=".5" fill="#fff" stroke="#cbbd9f" stroke-width=".15"/>')
    for r in range(1, NR + 1):
        for x in (-1.6, W + 1.6): o.append(T(x, Y(r) + .5, r, 1.4, '#666'))
    if f == 1:
        for c, t in ((2, 'J1'), (9, 'J2')): o.append(R(X(c) - 1.25, Y(1) - 1.27, X(c) + 1.25, Y(20) + 1.27, '#777', e='opacity=".28"') + T(X(c), Y(1) - 1.7, t, 1.2, '#555'))
    else:
        o.append(R(m(X(7)) - 1.27, Y(8) - 1.27, m(X(3)) + 1.27, Y(9) + 1.27, '#777', e='opacity=".28"') + T(m(X(5)), Y(8.5) + .4, 'J3 (shield)', 1.0, '#333'))
        o.append(R(m(X(9.05)), Y(2) - 1.04, m(X(1.7)), Y(9) + 1.4, 'none', '#1565c0', .2, 'stroke-dasharray=".8 .6"') + T(m(X(5)), Y(6) + .2, 'shield EthTInfo par-dessus', 1.0, '#1565c0') + T(m(X(5)), Y(6) + 1.9, 'bornier Linky vers le haut', 1.1, '#1565c0'))
        for a, b, t in ((10, 6, 'J4 EAU'), (4, 2, 'J5 SONDE')):
            o.append(R(m(X(a)) - 2.54, Y(24) - 4, m(X(b)) + 2.54, Y(24) + 4.4, '#d7ead0' if a == 10 else '#ffe3c2', '#777', .2))
            o.append(T((m(X(a)) + m(X(b))) / 2, Y(24) + 3.6, t, 1.15))
    show = [w for w in RUNS if w[1] == f]
    for n, _, net, pts in show:
        q = [P(p) for p in pts]
        o.append(L(q, '#fff', 1.5) + L(q, COL[net], .75) + (L(q, '#fff', .28) if isinstance(n, str) else ''))
    for p in PARTS:
        x0, y0, x1, y1 = body(p); x0, x1 = sorted((m(x0), m(x1))); cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        if f == 1:
            o.append(L([P(p[2]), P(p[4])], '#8a8a8a', .4))
            o.append(R(x0, y0, x1, y1, {'R': '#ecd9b0', 'C': '#ffcf7d', 'D': '#d9d9d9'}[p[0][0]], '#ef6c00' if p[0] in PROT else '#444', .3 if p[0] in PROT else .18, 'rx=".5"' + (' stroke-dasharray=".7 .5"' if p[0] in PROT else '')))
            if p[0][0] == 'D': o.append(R(x1 - 1, y0, x1 - .4, y1, '#111') if p[2][0] > p[4][0] else R(x0 + .4, y0, x0 + 1, y1, '#111'))
            rot = f'transform="rotate(-90 {cx:.2f} {cy:.2f})"' if y1 - y0 > x1 - x0 else ''
            o.append(T(cx, cy + .4, p[0] + ('' if p[0][0] in 'CD' else ' ' + p[1].replace(' kΩ', 'k').replace(' Ω', 'Ω')), 1.15, e=rot))
    dot = lambda q, n: f'<circle cx="{P(q)[0]:.2f}" cy="{P(q)[1]:.2f}" r=".72" fill="{COL[n]}" stroke="#fff" stroke-width=".15"/>'
    for q in P4:
        o.append(dot(q, USED[q]) if q in USED else f'<circle cx="{P(q)[0]:.2f}" cy="{P(q)[1]:.2f}" r=".6" fill="#a9a08d"/>')
    for q, n in J3.items():
        o.append(dot(q, SHIELD[n]) if n in SHIELD else f'<circle cx="{P(q)[0]:.2f}" cy="{P(q)[1]:.2f}" r=".6" fill="#a9a08d"/>')
    for q, n in TERM.items():
        o.append(dot(q, n))
        if f == 2: o.append(T(P(q)[0], Y(24) - 1.4, 'blind.' if q[0] == 8 else 'DATA' if n == 'LINE' else n, 1.15, COL[n]))
    for p in PARTS: o.append(dot(p[2], p[3]) + dot(p[4], p[5]))
    for w in show:
        for q in (w[3][0], w[3][-1]): o.append(dot(q, w[2]))
    for q, n in THROUGH: o.append(f'<circle cx="{P(q)[0]:.2f}" cy="{P(q)[1]:.2f}" r=".72" fill="#fff" stroke="{COL[n]}" stroke-width=".42"/>')
    for q, n in USED.items():                                            # header pin names, outside the socket
        left = (q[0] == 2) == (f == 1); dy = .4
        if q == (2, 10) and f == 1: o.append(T(-2.9, Y(10) + .4, pins[q], 1.05, COL[n], 'end')); continue
        if q in ((9, 16), (9, 18)):                                       # C1 is beside them
            if f == 1: o.append(T(W + 2.9, Y(q[1]) + .4, pins[q], 1.05, COL[n], 'start'))
            continue
        o.append(T(m(X(q[0])) + (-1.5 if left else 1.5), Y(q[1]) + dy, pins[q], 1.05, COL[n], 'end' if left else 'start'))
    for n, _, net, pts in show:                                          # labels: near the leg, or on the longest segment
        q = [P(p) for p in pts]
        if isinstance(n, str) and f == 1: continue
        if isinstance(n, str) and len(cells(pts)) < 5:
            a, b = P(cells(pts)[0]), P(cells(pts)[1])
        else: a, b = max(zip(q, q[1:]), key=lambda s: abs(s[0][0] - s[1][0]) + abs(s[0][1] - s[1][1]))
        x, y = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
        if n in (2, 3) and f == (2 if n == 2 else 1) or n in (1, 5): continue
        o.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r=".88" fill="#fff" stroke="{COL[net]}" stroke-width=".22"/>' + T(x, y + .38, n, .98 if isinstance(n, str) else 1.12, COL[net]))
    for q in no_tin() if f == 2 else ():
        x, y = P(q); o += [f'<circle cx="{x:.2f}" cy="{y:.2f}" r=".8" fill="#fff"/>'] + [L([(x - .5, y - .5 * k), (x + .5, y + .5 * k)], '#c00', .3) for k in (1, -1)]
    o.append(T(W/2, -6.6, f'FACE {f}', 2.6, w=700) + T(W/2, -4.2, f'composants, côté {BOARD}' if f == 1 else 'plaque retournée : shield et borniers', 1.4, '#555', w=400))
    o.append(T(W/2, -2.6, '▲ USB-C en haut' if BOARD == 'P4' else '▲ RJ45 et USB-C en haut', 1.1, '#777') + T(W/2, H + 4, '▼ RJ45 et câble eau en bas' if BOARD == 'P4' else '▼ carte SD et câble eau en bas', 1.1, '#777'))
    return ''.join(o)

def table(col):
    o, y = [], [0]
    def head(s, c='#222'): y[0] += 1.5; o.append(T(0, y[0], s, 1.75, c, 'start', 700)); y[0] += 2.6
    def text(s, c='#222', x=0): o.append(T(x, y[0], s, 1.3, c, 'start', 400)); y[0] += 2.2
    def path(runs): return ', puis '.join(f'face {f} : ' + ' – '.join(name(f, q) for q in pts) for f, pts in runs)
    def part(p, note=''):
        q = f'{name(1, p[2])} – {name(1, p[4])}' + (f'  (anneau en {name(1, p[2])})' if p[0][0] == 'D' else '') + note
        o.append(T(0, y[0], p[0], 1.45, '#222', 'start', 700) + T(3.4, y[0], p[1], 1.4, '#222', 'start', 400) + T(10.5, y[0], q, 1.4, '#222', 'start', 700)); y[0] += 2.15
        for ref, net, runs in FOLDS:
            if ref == p[0]: o.append(T(3.4, y[0], '↳ ' + path(runs), 1.3, COL[net], 'start', 600)); y[0] += 2.05
        y[0] += .5
    def wire(w):
        c = COL[w[1]]
        o.append(f'<circle cx=".9" cy="{y[0]-.45:.2f}" r=".95" fill="#fff" stroke="{c}" stroke-width=".22"/>' + T(.9, y[0], w[0], 1.1, c) + T(2.8, y[0], path(w[2]), 1.3, c, 'start', 600)); y[0] += 2.4
    if col == 1:
        head('1. Composants (face 1), pattes pliées (↳)'); [part(p) for p in PARTS if p[0] not in SENSOR]
        text('Étamez les trous sous les pattes, sauf ceux marqués ✕ :', '#c00'); text(', '.join(name(2, q) for q in no_tin()) + ' (face 2).', '#c00')
        head('2. Petits fils nus ou chutes de pattes'); [wire(w) for w in WIRES if w[0] not in SENSOR_W]
        head('Couleurs')
        for i, (n, t) in enumerate(LABEL.items()): o.append(f'<circle cx="{.9 + i % 2 * 19}" cy="{y[0] + i // 2 * 2.3 - .45:.2f}" r=".8" fill="{COL[n]}"/>' + T(2.6 + i % 2 * 19, y[0] + i // 2 * 2.3, t, 1.35, COL[n], 'start'))
        y[0] += 9
    else:
        c = COL['DATA']
        head('3. Sonde de gel (facultatif)', c); [part(p) for p in PARTS if p[0] in SENSOR - PROT]; [wire(w) for w in WIRES if w[0] in SENSOR_W]
        head('4. Protection de la sonde (facultatif)', c); [part(p) for p in PARTS if p[0] in PROT]
        text('Sans R4 ou R5 : un fil à la place, sur le même chemin.'); text('Sans D3 ou D4 : rien à mettre.')
        head('5. Connecteurs, en dernier')
        text('Pas d’étain dans leurs trous avant de les avoir posés.', '#c00')
        text('J4 (3 plots) et J5 (2 plots) : pas de 5,08 mm, clipsés ensemble.'); text('J3, J4, J5 sur la face 2, puis J1, J2 sur la face 1.')
    return ''.join(o), y[0]

if __name__ == '__main__':
    e = check(False)                                                      # no sensor, then every choice of protection parts
    for k in range(16): e += check(True, {r for i, r in enumerate(sorted(PROT)) if k >> i & 1})
    if e: raise SystemExit('\n'.join(dict.fromkeys(e)))
    for BOARD, title, out in (('P4', 'Plaque V2 avec la Waveshare ESP32-P4-ETH', 'plaque_v2.svg'), ('S3', 'Plaque V2 avec la Waveshare ESP32-S3-ETH (même plaque, autres GPIO)', 'plaque_v2_s3.svg')):
        (t, h), (t2, h2) = table(1), table(2); h = max(H, h - 7, h2 - 7) + 21
        s = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-5 -14 174 {h:.0f}" width="1914" font-family="Helvetica,Arial,sans-serif">'
             f'<rect x="-5" y="-14" width="174" height="{h:.0f}" fill="#fff"/>' + T(0, -10.6, title, 2.2, '#222', 'start', 700) + f'{view(1)}<g transform="translate(39 0)">{view(2)}</g>'
             f'<g transform="translate(77 -7)">{t}</g><g transform="translate(125 -7)">{t2}</g>' + T(0, H + 6.3, 'Trait creux : patte repliée du composant indiqué. Trait plein : fil nu. Rond blanc : traverse la plaque.', 1.2, '#444', 'start', 400) + '</svg>')
        open(os.path.join(os.path.dirname(os.path.abspath(__file__)), out), 'w').write(s)
    print('checks OK, longest leg %.0f mm, written: plaque_v2.svg, plaque_v2_s3.svg' % max(leg_length(r, x) for r, _, x in FOLDS))
