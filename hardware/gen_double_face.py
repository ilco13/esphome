#!/usr/bin/env python3
"""Double-sided 10 x 24 perfboard (plated holes).

Face 1: ESP32-P4-ETH on two 1x20 sockets, small parts underneath it.
Face 2: EthTInfo shield, water meter terminal and the optional DS18B20 (terminal J5, R3, R4).
Coordinates are (column, row), always numbered as seen from face 1.
Rows are drawn with the letters printed on the board, which differ per face:
row 1 (USB end) is A on face 1 and X on face 2.
"""
import os

COL = {'3V3': '#d32f2f', 'GND': '#222', 'TIC': '#1565c0', 'LED': '#8e24aa', 'PULSE': '#00897b', 'TAMPER': '#ef6c00',
       'IMP': '#00897b', 'ALM': '#ef6c00', 'DATA': '#ef6c00', '3VS': '#ad1457'}
def box(x0, y0, x1, y1): return [(x0, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0)]
def poly(pts, c, w, extra=''):
    return f'<polyline points="{" ".join(f"{x:.2f},{y:.2f}" for x, y in pts)}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round" {extra}/>'

OUT = os.path.dirname(os.path.abspath(__file__))
G, NC, NR = 2.54, 10, 24
W, H = 30.2, 70.2                        # measured outline
MX, MY = (W - 9 * 2.54) / 2, (H - 23 * 2.54) / 2
HX, HY = 22.2, 66                        # measured corner hole spacing (holes not used by the enclosure)
letter = lambda face, r: chr(64 + r) if face == 1 else chr(89 - r)
X = lambda c: MX + (c - 1) * G
Y = lambda r: MY + (r - 1) * G

RIGHT = ['VBUS', 'VSYS', 'GND', 'EN', '3V3', 'LED', 'TIC', 'GND', 'PULSE', 'IO23', 'RUN', 'IO26',
         'GND', 'IO27', 'IO32', 'IO33', 'IO46', 'GND', 'IO47', 'IO48']
LEFT = ['IO54', 'IO19', 'GND', 'IO18', 'IO17', 'IO16', 'IO15', 'GND', 'IO14', 'IO6', 'IO5', 'IO4',
        'GND', 'IO3', 'IO2', 'IO8', 'IO7', 'GND', 'IO24', 'IO25']
pins = {}
for k in range(20): pins[(2, k + 1)], pins[(9, k + 1)] = 'P4 ' + LEFT[k], 'P4 ' + RIGHT[k]
for q, n in {(9, 5): '3V3', (9, 6): 'LED', (9, 7): 'TIC', (9, 8): 'GND', (9, 9): 'PULSE', (9, 13): 'GND'}.items():
    assert pins[q] == 'P4 ' + n; pins[q] = n
assert pins[(9, 10)] == 'P4 IO23'; pins[(9, 10)] = 'DATA'
J3 = {(7 - (n - 1) // 2, 9 if n % 2 else 8): n for n in range(1, 11)}      # shield, on face 2
for q, n in J3.items(): pins[q] = {1: '3V3', 2: 'GND', 4: 'TIC', 10: 'LED'}.get(n, f'UEXT{n}')
J4 = {(7, 24): 'IMP', (5, 24): 'GND'}                                      # screw terminal, on face 2, wires towards the RJ45 end
PARTS = [('R2', '1k', (8, 12), 'PULSE', (8, 16), 'IMP'), ('R1', '2k2', (4, 12), '3V3', (4, 16), 'IMP'),
         ('C1', '100nF', (6, 11), 'PULSE', (6, 13), 'GND'), ('D1', '', (8, 19), 'IMP', (3, 19), 'GND'),
         ('D2', '', (5, 12), '3V3', (5, 16), 'IMP')]      # D1 + D2: plain silicon diodes, first pad = cathode (ring)
J5 = {(3, 24): 'DATA', (1, 24): '3VS'}                                    # DS18B20 terminal, on face 2 (GND: J4)
PARTS2 = [('R3', '2k2', (1, 12), 'DATA', (1, 16), '3V3'), ('R4', '100', (1, 18), '3V3', (1, 22), '3VS')]   # on face 2
def add(q, n):
    assert q not in pins, q
    pins[q] = n
for q, n in (J4 | J5).items(): add(q, n)
for _, _, a, na, b, nb in PARTS + PARTS2: add(a, na); add(b, nb)

# (face, net, insulated, points)
WIRES = [
    (2, '3V3', 0, [(9, 5), (8, 5)]), (1, '3V3', 1, [(8, 5), (7.5, 5.4), (7.5, 8.5), (7, 9)]), (1, '3V3', 0, [(7, 9), (7, 10)]),
    (2, '3V3', 0, [(7, 10), (4, 10), (4, 12)]),
    (2, '3V3', 0, [(4, 12), (5, 12)]),
    (2, 'TIC', 0, [(9, 7), (8, 7)]), (1, 'TIC', 0, [(8, 7), (6, 7), (6, 8)]),
    (2, 'LED', 0, [(9, 6), (8, 6)]), (1, 'LED', 0, [(8, 6), (3, 6), (3, 8)]),
    (2, 'GND', 0, [(9, 8), (8, 8)]), (1, 'GND', 0, [(8, 8), (7, 8)]),
    (2, 'PULSE', 0, [(9, 9), (8, 9), (8, 12)]), (2, 'PULSE', 0, [(8, 11), (6, 11)]),
    (2, 'GND', 0, [(9, 13), (3, 13), (3, 21)]), (1, 'GND', 0, [(3, 21), (5, 21), (5, 24)]),
    (2, 'IMP', 0, [(4, 16), (8, 16), (8, 21)]), (1, 'IMP', 0, [(8, 21), (7, 21), (7, 24)]),
]
TEMP_WIRES = [                                                            # temperature sensor add-on
    (2, 'DATA', 1, [(9, 10), (8.4, 10.5), (3, 10.5), (1, 10)]), (2, 'DATA', 0, [(1, 10), (1, 12)]),
    (2, 'DATA', 1, [(1, 11), (2, 11.8), (2, 21), (3, 22)]), (1, 'DATA', 0, [(3, 22), (3, 24)]),
    (2, '3V3', 1, [(4, 12), (2.6, 12.6), (2.6, 16.4), (1, 17)]), (2, '3V3', 0, [(1, 16), (1, 18)]),
    (1, '3VS', 0, [(1, 22), (1, 24)]),
]
WIRES += TEMP_WIRES
VIAS = [(8, 5), (8, 6), (8, 7), (8, 8), (7, 10), (3, 21), (8, 21), (3, 22)]

def cells_of(ins, pts):
    if ins: return [pts[0], pts[-1]]
    out = [pts[0]]
    for (a, b), (c, d) in zip(pts, pts[1:]):
        assert a == c or b == d
        while (a, b) != (c, d):
            a += (c > a) - (c < a); b += (d > b) - (d < b); out.append((a, b))
    return out

def check():
    err, own, link = [], {1: dict(pins), 2: dict(pins)}, {}
    def find(a):
        while link.setdefault(a, a) != a: a = link[a]
        return a
    for f, net, ins, pts in WIRES:
        cs = cells_of(ins, pts)
        for q in cs:
            if own[f].setdefault(q, net) != net: err.append(f'face {f}: {net} touches {own[f][q]} at {q}')
            link[find((f, q))] = find((f, cs[0]))
            # a wire cannot reach a pad that is hidden by a connector body on that face
            if f == 1 and q[0] in (2, 9): err.append(f'face 1: {net} under a P4 socket at {q}')
            if f == 2 and (q in J3 or (q[1] >= 22 and 4 <= q[0] <= 8) or (q[1] >= 23 and q[0] <= 3)): err.append(f'face 2: {net} under a connector at {q}')
    for q in list(pins) + VIAS: link[find((1, q))] = find((2, q))       # plated hole or wire through
    for q in VIAS:
        if own[1].get(q) != own[2].get(q): err.append(f'via {q}')
    for q in set(own[1]) & set(own[2]):                                 # plated holes join both faces
        if own[1][q] != own[2][q]: err.append(f'plated hole {q}: {own[1][q]} / {own[2][q]}')
    for net in ('3V3', 'TIC', 'LED', 'PULSE', 'IMP', 'DATA', '3VS', 'GND'):
        g = {find((1, q)) for q, n in pins.items() if n == net}
        if len(g) != (2 if net == 'GND' else 1): err.append(f'{net}: {len(g)} groups')   # GND closes through the P4
    return err

T = lambda x, y, s, size=1.4, c='#222', a='middle', e='': f'<text x="{x:.2f}" y="{y:.2f}" font-size="{size}" fill="{c}" text-anchor="{a}" font-family="Helvetica,Arial" font-weight="600"{e}>{s}</text>'
BLUE = '#1565c0'
def view(face):
    mx = (lambda x: W - x) if face == 2 else (lambda x: x)
    def rect(x0, y0, x1, y1): return [(mx(x), y) for x, y in box(x0, y0, x1, y1)]
    o = [f'<rect width="{W}" height="{H}" fill="#f3e3c3" stroke="#a98" stroke-width=".4"/>']
    for c in range(1, NC + 1):
        o.append(T(mx(X(c)), H + 2, c, 1.4, '#555'))
        for r in range(1, NR + 1): o.append(f'<circle cx="{mx(X(c)):.2f}" cy="{Y(r):.2f}" r=".5" fill="#fff" stroke="#b89" stroke-width=".12"/>')
    for r in range(1, NR + 1): o.append(T(-1.5 if face == 1 else W + 1.5, Y(r) + .5, letter(face, r), 1.5, '#222'))
    for x in (-HX/2, HX/2):
        for y in (-HY/2, HY/2): o.append(f'<circle cx="{W/2+x}" cy="{H/2+y}" r="1.6" fill="#fff" stroke="#333" stroke-width=".25"/>' + T(W/2+x, H/2+y+.4, 'M3', 1.1))
    if face == 1:
        px, py = X(5.5) - 10.5, Y(1) - 4.76
        o.append(poly(box(px, py, px + 21, py + 78), BLUE, .25, 'stroke-dasharray="1 .6"'))
        o += [T(W/2, -1.2, 'USB-C', 1.4, BLUE), T(W/2, H + 5, 'RJ45', 1.5, BLUE), T(W/2 - 2, Y(3) + .5, 'ESP32-P4-ETH', 1.5, BLUE), T(W/2 - 2, Y(4) + .3, 'enfichée par-dessus', 1.1, BLUE)]
        for c in (2, 9): o.append(f'<rect x="{X(c)-1.25}" y="{Y(1)-1.27}" width="2.5" height="{20*G}" fill="#555" opacity=".3"/>')
        for ref, val, a, _, b, _ in PARTS:
            xa, ya, xb, yb = X(a[0]), Y(a[1]), X(b[0]), Y(b[1]); cx, cy = (xa+xb)/2, (ya+yb)/2
            o.append(poly([(xa, ya), (xb, yb)], '#777', .5))
            w, h, f = {'R': (2.4, 6.4, '#e8d5b0'), 'C': (2.3, 3.8, '#ffcc80'), 'D': (6, 2.6, '#bbb')}[ref[0]]
            if ref == 'D2': w, h = 2.2, 5
            o.append(f'<rect x="{cx-w/2}" y="{cy-h/2}" width="{w}" height="{h}" rx=".6" fill="{f}" stroke="#333" stroke-width=".2"/>' + T(cx, cy + (.4 if not val or ref == 'C1' else -.2), ref, 1.2) + (T(cx, cy + 1.3, val, 1) if ref[0] == 'R' else ''))
            if ref == 'D1': o.append(f'<rect x="{cx+1.7}" y="{cy-h/2}" width=".7" height="{h}" fill="#222"/>')
            if ref == 'D2': o.append(f'<rect x="{cx-w/2}" y="{cy-2}" width="{w}" height=".7" fill="#222"/>')
    else:
        for ref, val, a, _, b, _ in PARTS2:
            cx, ya, yb = mx(X(a[0])), Y(a[1]), Y(b[1]); cy = (ya + yb) / 2
            o.append(poly([(cx, ya), (cx, yb)], '#777', .5))
            o.append(f'<rect x="{cx-1.2}" y="{cy-3.2}" width="2.4" height="6.4" rx=".6" fill="#e8d5b0" stroke="#e65100" stroke-width=".35"/>' + T(cx, cy - .2, ref, 1.2) + T(cx, cy + 1.3, val, 1))
        for ref, _, a, _, b, _ in PARTS:                # parts of face 1, seen through the board
            xa, ya, xb, yb = mx(X(a[0])), Y(a[1]), mx(X(b[0])), Y(b[1]); cx, cy = (xa+xb)/2, (ya+yb)/2
            w, h = {'R': (2.4, 6.4), 'C': (2.3, 3.8), 'D': (6, 2.6)}[ref[0]]
            if ref == 'D2': w, h = 2.2, 5
            o.append(poly([(xa, ya), (xb, yb)], '#999', .25, 'stroke-dasharray=".5 .5"'))
            o.append(f'<rect x="{cx-w/2}" y="{cy-h/2}" width="{w}" height="{h}" rx=".6" fill="#fff" fill-opacity=".55" stroke="#777" stroke-width=".2" stroke-dasharray=".5 .4"/>' + T(cx, cy + .4, ref, 1.2, '#666'))
        sx, sy = X(5), (Y(8) + Y(9)) / 2                # shield connector centre
        o.append(poly(rect(sx - 9.46, sy - 13.97, sx + 9.525, sy + 2.92), BLUE, .25, 'stroke-dasharray="1 .6"'))
        o.append(f'<rect x="{mx(sx)-4.3}" y="{sy-25.3}" width="8.6" height="14" fill="#9ccc9c" opacity=".75" stroke="#363" stroke-width=".2"/>')
        o += [T(mx(sx), Y(2), 'LINKY', 1.4), T(mx(sx), Y(5), 'Shield EthTInfo', 1.5, BLUE), T(mx(sx), Y(6), '(enfiché par-dessus)', 1.1, BLUE)]
        o.append(f'<rect x="{mx(X(7))-1.27}" y="{Y(8)-1.27}" width="{5*G}" height="{2*G}" fill="#555" opacity=".3"/>')
        o.append(f'<rect x="{mx(X(7))-2.6}" y="{Y(24)-4.6}" width="{2*G+5.2}" height="9.6" fill="#9ccc9c" opacity=".9" stroke="#363" stroke-width=".2"/>')
        for q, n in J4.items(): o.append(T(mx(X(q[0])), Y(24) - 2.3, n, 1.4))
        o.append(f'<rect x="{mx(X(3))-1.55}" y="{Y(24)-3.8}" width="8.2" height="7.8" fill="#ffd9a8" opacity=".9" stroke="#e65100" stroke-width=".3"/>')
        for q, n in J5.items(): o.append(T(mx(X(q[0])), Y(24) - 2.3, n, 1.3))
        o.append(T(mx(X(6)), Y(24) + 3.6, 'EAU', 1.1) + T(mx(X(2)), Y(24) + 3.6, 'SONDE', 1.1))
    for w in TEMP_WIRES:                                # highlight: added after the first build
        if w[0] == face: o.append(poly([(mx(X(c)), Y(r)) for c, r in w[3]], '#ffee58', 2.1, 'opacity=".9"'))
    for f, n, ins, p in WIRES:
        if f == face: o.append(poly([(mx(X(c)), Y(r)) for c, r in p], COL['PULSE' if n == 'IMP' else n], .55 if ins else .9, 'stroke-dasharray="1.1 .9"' if ins else 'opacity=".85"'))
    for q, n in pins.items():
        o.append(f'<circle cx="{mx(X(q[0])):.2f}" cy="{Y(q[1]):.2f}" r=".75" fill="{COL.get(n, "#9a8c6a")}" stroke="#fff" stroke-width=".15"/>')
    for q in VIAS:
        n = next(w[1] for w in WIRES if q in (w[3][0], w[3][-1]))
        o.append(f'<circle cx="{mx(X(q[0])):.2f}" cy="{Y(q[1]):.2f}" r=".8" fill="#fff" stroke="{COL[n]}" stroke-width=".5"/>')
    o.append(T(W/2, -5.2, 'FACE 1 : P4 et composants' if face == 1 else 'FACE 2 : Linky et eau', 1.9))
    if face == 2: o.append(T(W/2, -3, '(plaque retournée : colonnes ET lettres inversées)', 1.2))
    return ''.join(o)

if __name__ == '__main__':
    e = check()
    if e: raise SystemExit('\n'.join(e))
    leg = T(0, 81.5, 'Surligné jaune : ajout de la sonde. Plein : fil nu. Pointillé : isolé. Rond blanc : traverse la plaque. Gris : au dos.', 1.3, '#222', 'start')
    for i, (n, t) in enumerate((('3V3', '3V3'), ('GND', 'GND'), ('TIC', 'TIC'), ('PULSE', 'impulsion'), ('LED', 'LED RGB'), ('DATA', 'DATA'), ('3VS', '3V3 sonde'))): leg += T(i * 10.5 + (2 if i > 3 else 0), 84.2, t, 1.7, COL[n], 'start')
    open(os.path.join(OUT, 'plaque_10x24_double_face.svg'), 'w').write(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-5 -9 83 95" width="1162" height="1330"><rect x="-5" y="-9" width="83" height="95" fill="#fff"/>'
        f'{view(1)}<g transform="translate(40 0)">{view(2)}</g>{leg}</svg>')
    print('checks OK, written: plaque_10x24_double_face.svg')
