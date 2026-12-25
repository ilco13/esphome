'use strict';
/* Shared helpers, a small canvas chart, and the public dashboard. No dependencies. */

const $ = (id) => document.getElementById(id);
const nf = (d) => new Intl.NumberFormat('fr-FR', {minimumFractionDigits: d, maximumFractionDigits: d});
const fmt0 = nf(0), fmt1 = nf(1), fmt2 = nf(2), fmt3 = nf(3);
const kwh = (wh) => fmt1.format((wh || 0) / 1000);
function fmtBytes(b) {
  const u = ['o', 'Ko', 'Mo', 'Go', 'To'];
  let i = 0;
  while (b >= 1024 && i < u.length - 1) { b /= 1024; i++; }
  return (i < 2 ? fmt0 : b < 10 ? fmt1 : fmt0).format(b) + ' ' + u[i];
}

async function api(path, opts = {}) {
  const r = await fetch(path, Object.assign({credentials: 'same-origin'}, opts));
  let body = null;
  try { body = await r.json(); } catch (e) { /* not JSON */ }
  if (!r.ok) {
    const err = new Error((body && body.error) || r.statusText);
    err.status = r.status;
    err.body = body;
    throw err;
  }
  return body;
}

function postJSON(path, obj) {
  return api(path, {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify(obj || {})});
}

function cssVar(name) {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

/* ------------------------------------------------------------------ chart */
class Chart {
  constructor(el) {
    this.el = el;
    this.canvas = document.createElement('canvas');
    this.canvas.title = 'Glisser pour zoomer · double-clic pour revenir';
    this.tip = document.createElement('div');
    this.tip.className = 'tip';
    this.sel = document.createElement('div');
    this.sel.className = 'sel';
    this.unzoomBtn = document.createElement('button');
    this.unzoomBtn.className = 'btn small unzoom';
    this.unzoomBtn.textContent = '⤢ Tout afficher';
    this.unzoomBtn.onclick = () => this.unzoom();
    el.append(this.canvas, this.tip, this.sel, this.unzoomBtn);
    this.full = null;       /* data as given to draw() */
    this.opts = null;       /* visible part */
    this.zoom = null;       /* [x0, x1] values (timestamps) of the visible range */
    this.drag = null;
    const c = this.canvas;
    c.addEventListener('mousemove', (e) => { this.dragMove(e); this.hover(e); });
    c.addEventListener('mouseleave', () => { this.tip.style.display = 'none'; });
    c.addEventListener('mousedown', (e) => { if (e.button === 0) this.dragStart(e); });
    window.addEventListener('mouseup', (e) => this.dragEnd(e));
    c.addEventListener('dblclick', () => this.unzoom());
    /* touch: horizontal swipe selects, vertical scroll still scrolls the page */
    c.addEventListener('touchstart', (e) => { if (e.touches.length === 1) this.dragStart(e.touches[0], true); }, {passive: true});
    c.addEventListener('touchmove', (e) => {
      if (!this.drag || e.touches.length !== 1) return;
      const t = e.touches[0];
      if (!this.drag.axis) this.drag.axis = Math.abs(t.clientX - this.drag.cx) > Math.abs(t.clientY - this.drag.cy) ? 'x' : 'y';
      if (this.drag.axis === 'x') { e.preventDefault(); this.dragMove(t); this.hover(t); } else this.drag = null;
    }, {passive: false});
    c.addEventListener('touchend', (e) => this.dragEnd(e.changedTouches[0]));
    new ResizeObserver(() => this.full && this.render()).observe(el);
    Chart.all.push(this);
  }

  static niceMax(v) {
    if (v <= 0) return 1;
    const p = Math.pow(10, Math.floor(Math.log10(v)));
    for (const m of [1, 2, 2.5, 5, 10]) if (m * p >= v) return m * p;
    return 10 * p;
  }

  draw(opts) {
    if (this.full && this.full.x !== opts.x && this.zoom && opts.x.length &&
        (this.zoom[1] < opts.x[0] || this.zoom[0] > opts.x[opts.x.length - 1])) this.zoom = null;  /* other period */
    this.full = opts;
    this.render();
  }

  unzoom() { this.zoom = null; this.render(); if (this.onzoom) this.onzoom(null); }

  /* index under the pointer */
  idx(clientX) {
    const r = this.canvas.getBoundingClientRect();
    const {L, pw, n} = this.geom;
    return Math.min(n - 1, Math.max(0, Math.floor(((clientX - r.left - L) / pw) * n)));
  }

  dragStart(e, touch) {
    if (!this.geom || this.geom.n < 3) return;
    this.drag = {i0: this.idx(e.clientX), cx: e.clientX, cy: e.clientY, touch, axis: touch ? null : 'x'};
  }

  dragMove(e) {
    if (!this.drag || !this.geom) return;
    const {L, pw, n} = this.geom;
    const i1 = this.idx(e.clientX), a = Math.min(this.drag.i0, i1), b = Math.max(this.drag.i0, i1);
    this.drag.i1 = i1;
    if (b - a < 1) { this.sel.style.display = 'none'; return; }
    this.sel.style.display = 'block';
    this.sel.style.left = L + (a / n) * pw + 'px';
    this.sel.style.width = ((b - a + 1) / n) * pw + 'px';
  }

  dragEnd() {
    const d = this.drag;
    this.drag = null;
    this.sel.style.display = 'none';
    if (!d || d.i1 === undefined) return;
    const a = Math.min(d.i0, d.i1), b = Math.max(d.i0, d.i1);
    if (b - a < 2) return;               /* a click, not a selection */
    const x = this.opts.x;
    this.zoom = [x[a], x[b]];
    this.render();
    if (this.onzoom) this.onzoom(this.zoom);
  }

  render() {
    const f = this.full;
    if (!f) return;
    let opts = f;
    if (this.zoom) {
      let a = f.x.findIndex((v) => v >= this.zoom[0]), b = -1;
      for (let i = f.x.length - 1; i >= 0; i--) if (f.x[i] <= this.zoom[1]) { b = i; break; }
      if (a < 0 || b < a) this.zoom = null;
      else opts = Object.assign({}, f, {x: f.x.slice(a, b + 1), series: f.series.map((s) => Object.assign({}, s, {data: s.data.slice(a, b + 1)}))});
    }
    this.unzoomBtn.style.display = this.zoom ? 'block' : 'none';
    this.opts = opts;
    const dpr = window.devicePixelRatio || 1;
    const w = this.el.clientWidth, h = this.el.clientHeight;
    this.canvas.width = w * dpr;
    this.canvas.height = h * dpr;
    const g = this.canvas.getContext('2d');
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const muted = cssVar('--muted'), line = cssVar('--line');
    const L = 56, R = 12, T = 10, B = 26;
    const pw = w - L - R, ph = h - T - B;
    const n = opts.x.length;
    this.geom = {L, T, pw, ph, n};
    g.font = '12px system-ui, sans-serif';
    if (!n) {
      g.fillStyle = muted;
      g.fillText('Pas encore de données', L + 10, T + 20);
      return;
    }
    /* y range: stacked bars + lines */
    let ymax = 0;
    const stack = new Array(n).fill(0);
    for (const s of opts.series) {
      for (let i = 0; i < n; i++) {
        const v = s.data[i] || 0;
        if (s.type === 'bar') { stack[i] += v; ymax = Math.max(ymax, stack[i]); } else ymax = Math.max(ymax, v);
      }
    }
    ymax = opts.ymax || Chart.niceMax(ymax * 1.05);
    const ymin = opts.ymin || 0;
    const y = (v) => T + ph - ((v - ymin) / (ymax - ymin)) * ph;
    g.strokeStyle = line;
    g.fillStyle = muted;
    g.lineWidth = 1;
    g.textAlign = 'right';
    for (let k = 0; k <= 4; k++) {
      const v = ymin + ((ymax - ymin) * k) / 4, yy = Math.round(y(v)) + 0.5;
      g.beginPath(); g.moveTo(L, yy); g.lineTo(L + pw, yy); g.stroke();
      g.fillText(opts.fmtY(v), L - 6, yy + 4);
    }
    g.textAlign = 'center';
    const bw = pw / n;
    const step = Math.max(1, Math.ceil(n / Math.max(2, Math.floor(pw / 90))));
    for (let i = 0; i < n; i += step) g.fillText(opts.fmtX(opts.x[i]), L + (i + 0.5) * bw, h - 8);
    const base = new Array(n).fill(0);
    for (const s of opts.series.filter((s) => s.type === 'bar')) {
      g.fillStyle = s.color;
      const gap = bw > 4 ? Math.min(2, bw * 0.15) : 0;
      for (let i = 0; i < n; i++) {
        const v = s.data[i] || 0;
        if (!v) continue;
        const y0 = y(base[i]), y1 = y(base[i] + v);
        g.fillRect(L + i * bw + gap / 2, y1, Math.max(bw - gap, 0.6), y0 - y1);
        base[i] += v;
      }
    }
    for (const s of opts.series.filter((s) => s.type === 'line')) {
      g.strokeStyle = s.color;
      g.lineWidth = 1.5;
      g.beginPath();
      let pen = false;                   /* null = no data: leave a gap */
      for (let i = 0; i < n; i++) {
        if (s.data[i] === null) { pen = false; continue; }
        const xx = L + (i + 0.5) * bw, yy = y(s.data[i] || 0);
        pen ? g.lineTo(xx, yy) : g.moveTo(xx, yy);
        pen = true;
      }
      g.stroke();
    }
  }

  hover(e) {
    const o = this.opts;
    if (!o || !this.geom || !this.geom.n) return;
    const r = this.canvas.getBoundingClientRect();
    const mx = e.clientX - r.left;
    const {L, pw, n} = this.geom;
    const i = Math.floor(((mx - L) / pw) * n);
    if (i < 0 || i >= n) { this.tip.style.display = 'none'; return; }
    const lines = [o.tipX(o.x[i])].concat(o.series.map((s) => `${s.name} : ${s.data[i] === null ? '–' : o.fmtTip(s.data[i] || 0, s)}`));
    this.tip.innerHTML = lines.map((l) => `<div>${l}</div>`).join('');
    this.tip.style.display = 'block';
    const tw = this.tip.offsetWidth;
    this.tip.style.left = Math.min(Math.max(mx + 12, 0), r.width - tw - 4) + 'px';
    this.tip.style.top = '8px';
  }
}
Chart.all = [];

/* ------------------------------------------------------------------ theme, install, offline */
const Theme = {
  ICON: {auto: '◐', light: '☀︎', dark: '☾'},
  NAME: {auto: 'automatique', light: 'clair', dark: 'sombre'},
  init() {
    const b = document.getElementById('theme');
    if (!b) return;
    const show = () => {
      const t = document.documentElement.dataset.theme || 'auto';
      b.innerHTML = `${this.ICON[t]}<span class="lbl">${this.NAME[t].replace(/^./, (c) => c.toUpperCase())}</span>`;
      b.title = `Thème ${this.NAME[t]} (cliquer pour changer)`;
    };
    b.onclick = () => {
      const order = ['auto', 'light', 'dark'];
      const t = order[(order.indexOf(document.documentElement.dataset.theme || 'auto') + 1) % 3];
      document.documentElement.dataset.theme = t;
      localStorage.setItem('theme', t);
      show();
      this.redraw();
    };
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => this.redraw());
    show();
  },
  redraw() {
    document.querySelector('meta[name=theme-color]')?.setAttribute('content', cssVar('--card'));
    Chart.all.forEach((c) => c.render());
    window.dispatchEvent(new Event('themechange'));
  },
};

function setupApp() {
  Theme.init();
  /* "Installer" button where the browser allows it (Chrome / Edge, HTTPS or localhost) */
  let prompt = null;
  window.addEventListener('beforeinstallprompt', (e) => {
    e.preventDefault();
    prompt = e;
    document.getElementById('install')?.classList.remove('hidden');
  });
  const ib = document.getElementById('install');
  if (ib) ib.onclick = async () => { if (prompt) { prompt.prompt(); await prompt.userChoice; prompt = null; ib.classList.add('hidden'); } };
  if ('serviceWorker' in navigator && window.isSecureContext) navigator.serviceWorker.register('/sw.js').catch(() => {});
}
document.addEventListener('DOMContentLoaded', setupApp);

function legend(el, series) {
  el.innerHTML = series.map((s) => `<span><i style="background:${s.color}"></i>${s.name}</span>`).join('');
}

/* ------------------------------------------------------------------ dashboard */
/* ------------------------------------------------------------------ tariffs */
const CONTRATS = {
  base:  {name: 'Base', split: false},
  hchp:  {name: 'Heures creuses', split: true, off: 'HC', peak: 'HP'},
  ejp:   {name: 'EJP', split: true, off: 'Normales', peak: 'Pointe mobile'},
  tempo: {name: 'Tempo', split: true, off: 'HC', peak: 'HP', tempo: true},
};
const TARIFF_NUM = [null, 'base', 'hchp', 'ejp', 'tempo'];
const INDEX_LABEL = {BASE: 'Base', HCHC: 'HC', HCHP: 'HP', EJPHN: 'Heures normales', EJPHPM: 'Pointe mobile',
  BBRHCJB: 'HC Bleu', BBRHPJB: 'HP Bleu', BBRHCJW: 'HC Blanc', BBRHPJW: 'HP Blanc', BBRHCJR: 'HC Rouge', BBRHPJR: 'HP Rouge'};
const TEMPO = [{name: 'Bleu', color: '#2f6fde'}, {name: 'Blanc', color: '#aab2bf'}, {name: 'Rouge', color: '#dc2626'}];
const DEMAIN = {BLEU: 'bleu', BLAN: 'blanc', ROUG: 'rouge'};
const pct = (v) => fmt1.format(v || 0) + ' %';
const PAGE = 15;

function splitBar(parts) {
  const tot = parts.reduce((a, p) => a + (p.v || 0), 0);
  if (!tot) return '<div class="split"></div>';
  return '<div class="split">' + parts.map((p) => `<div style="width:${(100 * p.v) / tot}%;background:${p.color}" title="${p.name}"></div>`).join('') + '</div>';
}

/* Groups daily columns by month (used when the whole history is shown). */
function byMonth(d) {
  const cols = ['wh', 'hc', 'l', 'pa', 'pm', 'tb', 'tw', 'tr'];
  const out = {t: []};
  cols.forEach((c) => out[c] = []);
  out.te = [];
  let key = null;
  d.t.forEach((t, i) => {
    const dt = new Date(t * 1000);
    const k = dt.getFullYear() * 12 + dt.getMonth();
    if (k !== key) {
      key = k;
      out.t.push(new Date(dt.getFullYear(), dt.getMonth(), 1).getTime() / 1000);
      cols.forEach((c) => out[c].push(0));
      out.te.push(null);
    }
    const j = out.t.length - 1;
    ['wh', 'hc', 'l', 'tb', 'tw', 'tr'].forEach((c) => out[c][j] += (d[c] ? d[c][i] : 0));
    out.pm[j] = Math.max(out.pm[j], d.pm[i]);
    const te = d.te ? d.te[i] : null;
    if (te !== null && (out.te[j] === null || te < out.te[j])) out.te[j] = te;
  });
  out.n = out.t.length;
  return out;
}

const SPAN = {min: 48 * 3600, hour: 30 * 86400, day: 365 * 86400};

/* ------------------------------------------------------------------ habits (heat maps) */
const WDAYS = ['lundi', 'mardi', 'mercredi', 'jeudi', 'vendredi', 'samedi', 'dimanche'];
const median = (a) => { const s = [...a].sort((x, y) => x - y), m = s.length >> 1; return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2; };
const cap = (s) => s.charAt(0).toUpperCase() + s.slice(1);
const rgb = (hex) => { const h = hex.length === 4 ? hex.replace(/[0-9a-f]/gi, '$&$&') : hex; return [1, 3, 5].map((i) => parseInt(h.slice(i, i + 2), 16)); };
function luminance(c) {
  const [r, g, b] = c.map((v) => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

const Habits = {
  kind: 'l',            /* l = water, wh = electricity */
  hours: null,
  days: null,
  KIND: {
    l: {css: '--water', slot: (v) => fmt0.format(v) + ' L', day: (v) => fmt0.format(v) + ' L', cell: (v) => fmt0.format(v), small: 5},
    wh: {css: '--elec', slot: (v) => fmt2.format(v / 1000) + ' kWh', day: (v) => fmt1.format(v / 1000) + ' kWh', cell: (v) => fmt1.format(v / 1000), small: 50},
  },

  start() {
    $('hb_span').onchange = $('hb_years').onchange = () => this.render();
    window.addEventListener('themechange', () => this.render());
    /* one tooltip for all the cells: mouse, or tap on a phone */
    const tip = document.createElement('div');
    tip.className = 'hm-tip';
    document.body.append(tip);
    const show = (e) => {
      const td = e.target.closest && e.target.closest('table.hm td');
      if (!td || !td.dataset.tip) { tip.style.display = 'none'; return; }
      tip.textContent = td.dataset.tip;
      tip.style.display = 'block';
      const r = td.getBoundingClientRect();
      tip.style.left = Math.max(4, Math.min(innerWidth - tip.offsetWidth - 4, r.left + r.width / 2 - tip.offsetWidth / 2)) + 'px';
      tip.style.top = (r.top > tip.offsetHeight + 10 ? r.top - tip.offsetHeight - 6 : r.bottom + 6) + 'px';
    };
    document.addEventListener('pointerover', show);
    document.addEventListener('scroll', () => { tip.style.display = 'none'; }, {passive: true});
  },

  /* [{t, v}] where the value is known. The first Linky record is dropped: it only covers part of its interval. */
  points(d, kind = this.kind) {
    const out = [];
    if (!d) return out;
    for (let i = 0; i < d.n; i++) {
      if (kind === 'l' ? d.f[i] & 2 : d.f[i] & 1 || d.wh[i] > 0) out.push({t: d.t[i], v: d[kind][i]});
    }
    if (kind === 'wh') out.shift();
    return out;
  },

  /* sequential scale: the card colour towards the colour of the quantity */
  scale(lo, hi) {
    const a = rgb(cssVar('--card')), b = rgb(cssVar(this.KIND[this.kind].css));
    const at = (x) => a.map((v, i) => Math.round(v + (b[i] - v) * (0.08 + 0.92 * x)));
    const css = (c) => `rgb(${c.join(',')})`;
    return {
      style: (v) => {
        const c = at(hi > lo ? Math.min(1, Math.max(0, (v - lo) / (hi - lo))) : 0.5), l = luminance(c) + 0.05;
        return `background:${css(c)};color:${1.05 / l > l / (luminance([29, 35, 48]) + 0.05) ? '#fff' : '#1d2330'}`;
      },
      legend: (from, to) => `<div class="hm-scale"><span>${from}</span><i style="background:linear-gradient(90deg,${css(at(0))},${css(at(1))})"></i><span>${to}</span></div>`,
    };
  },

  delta(v, ref) {
    const p = (100 * (v - ref)) / ref;
    if (Math.abs(p) < 10) return {same: true, chip: '='};
    return {chip: `${p > 0 ? '▲ +' : '▼ −'}${fmt0.format(Math.abs(p))} %`, cls: p > 0 ? 'up' : 'down'};
  },

  /* "12 L, soit 5 L de moins (▼ −30 %) que d'habitude (17 L)" */
  versus(v, ref, fmt, kind = this.kind) {
    const K = this.KIND[kind];
    if (kind === 'l') ref = Math.round(ref);        /* the three figures must add up */
    if (ref < K.small) return `<b>${fmt(v)}</b> (d'habitude ${fmt(ref)})`;
    const d = this.delta(v, ref);
    if (d.same) return `<b>${fmt(v)}</b>, comme d'habitude (${fmt(ref)})`;
    return `<b>${fmt(v)}</b>, soit <b>${fmt(Math.abs(v - ref))} de ${v > ref ? 'plus' : 'moins'}</b> (<span class="delta ${d.cls}">${d.chip}</span>) que d'habitude (${fmt(ref)})`;
  },

  render() {
    if (this.hours) {
      this.renderWeek();
      $('o_lcmp').innerHTML = this.today('wh');
      $('o_wcmp').innerHTML = this.today('l');
    }
    if (this.days) this.renderYear();
  },

  /* today so far, against the same weekday at the same time over the last 90 days */
  today(kind) {
    const K = this.KIND[kind], now = new Date(), tw = now.getDay(), H = now.getHours(), sums = new Map();
    const today0 = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime() / 1000;
    this.points(this.hours, kind).forEach((p) => {
      const d = new Date(p.t * 1000);
      if (p.t < today0 - 91 * 86400 || d.getDay() !== tw || d.getHours() >= H) return;
      const k = new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime() / 1000, r = sums.get(k) || {v: 0, n: 0};
      r.v += p.v;
      r.n++;
      sums.set(k, r);
    });
    const cur = sums.get(today0);
    sums.delete(today0);
    const past = [...sums.values()].filter((r) => r.n >= H - 3);
    if (H < 1 || !cur || cur.n < H - 3 || past.length < 3) return '';
    return `Jusqu'à ${H} h : ` + this.versus(cur.v, median(past.map((r) => r.v)), K.day, kind) + ` un ${WDAYS[(tw + 6) % 7]} à la même heure.`;
  },

  renderWeek() {
    const K = this.KIND[this.kind], now = Date.now() / 1000;
    const from = now - Number($('hb_span').value) * 86400;
    const slots = new Map();             /* one entry per 2 h slice of each date */
    this.points(this.hours).forEach((p) => {
      if (p.t < from || p.t + 3600 > now) return;
      const d = new Date(p.t * 1000), s = d.getHours() >> 1;
      const key = new Date(d.getFullYear(), d.getMonth(), d.getDate(), s * 2).getTime();
      const r = slots.get(key) || {v: 0, n: 0, s, w: (d.getDay() + 6) % 7};
      r.v += p.v;
      r.n++;
      slots.set(key, r);
    });
    /* the last finished slice is shown apart: it is not part of its own usual value */
    const e = new Date();
    const lastKey = new Date(e.getFullYear(), e.getMonth(), e.getDate(), (e.getHours() >> 1) * 2 - 2).getTime();
    const last = slots.get(lastKey);
    const acc = WDAYS.map(() => Array.from({length: 12}, () => []));     /* [weekday][slice]: one value per date */
    let any = 0;
    slots.forEach((r, k) => { if (r.n >= 2 && k !== lastKey) { acc[r.w][r.s].push(r.v); any++; } });
    if (!any) { $('hb_week').innerHTML = '<p class="sub">Disponible après quelques heures de mesure.</p>'; return; }
    /* median: one exceptional day (pool, watering) is not a habit */
    const usual = acc.map((row) => row.map((c) => (c.length ? median(c) : null)));
    const hi = Math.max(...usual.flat()), sc = this.scale(0, hi);
    let text = '', chip = '';
    if (last && last.n >= 2) {
      const n = acc[last.w][last.s].length, u = usual[last.w][last.s];
      text = `<p class="hm-text">Dernière tranche, ${WDAYS[last.w]} de ${last.s * 2} h à ${last.s * 2 + 2} h : ` +
        (n >= 3 ? this.versus(last.v, u, K.slot) : `<b>${K.slot(last.v)}</b>`) + '.</p>';
      if (n >= 3 && u >= K.small) chip = `<span class="chip">${this.delta(last.v, this.kind === 'l' ? Math.round(u) : u).chip}</span>`;
    }
    const head = '<thead><tr><th></th>' + Array.from({length: 6}, (_, i) => `<th colspan="2" scope="col">${i * 4} h</th>`).join('') + '</tr></thead>';
    $('hb_week').innerHTML = text + '<table class="hm">' + head + '<tbody>' + usual.map((row, w) => `<tr><th scope="row">${cap(WDAYS[w].slice(0, 3))}</th>` + row.map((v, s) => {
      const mark = last && last.n >= 2 && last.w === w && last.s === s;
      const t = `${cap(WDAYS[w])}, ${s * 2} h – ${s * 2 + 2} h : ` + (v === null ? 'pas de mesure' : `${K.slot(v)} d'habitude (${acc[w][s].length} mesure${acc[w][s].length > 1 ? 's' : ''})`);
      return `<td class="${v === null ? 'none' : ''}${mark ? ' mark' : ''}" style="${v === null ? '' : sc.style(v)}" data-tip="${t}" aria-label="${t}">${mark ? chip : ''}</td>`;
    }).join('') + '</tr>').join('') + '</tbody></table>' + sc.legend('0', `${K.slot(hi)} par tranche de 2 h`);
  },

  renderYear() {
    const K = this.KIND[this.kind], now = new Date(), recent = $('hb_years').value === '1';
    const M = now.getMonth(), Y = now.getFullYear();
    const from = recent ? new Date(Y, M - 11, 1).getTime() / 1000 : 0;
    const today0 = new Date(Y, M, now.getDate()).getTime() / 1000;
    const months = Array.from({length: 12}, (_, i) => (recent ? (M + 1 + i) % 12 : i));
    const acc = Array.from({length: 12}, () => WDAYS.map(() => ({v: 0, n: 0})));     /* [month][weekday] */
    let total = 0;
    this.points(this.days).forEach((p) => {
      if (p.t < from || p.t >= today0) return;
      const d = new Date(p.t * 1000), c = acc[d.getMonth()][(d.getDay() + 6) % 7];
      c.v += p.v;
      c.n++;
      total++;
    });
    if (!total) { $('hb_year').innerHTML = '<p class="sub">Disponible après la première journée complète.</p>'; return; }
    const mean = (c) => c.v / c.n;
    let best = null, lo = Infinity;
    months.forEach((m) => acc[m].forEach((c, w) => {
      if (!c.n) return;
      lo = Math.min(lo, mean(c));
      if (!best || mean(c) > best.v) best = {v: mean(c), m, w, n: c.n};
    }));
    const sc = this.scale(lo, best.v);
    const mname = (m, o) => new Date(2024, m, 1).toLocaleDateString('fr-FR', {month: o});
    let text = `Sur ${fmt0.format(total)} jours mesurés, on consomme le plus le <b>${WDAYS[best.w]}</b> en <b>${mname(best.m, 'long')}</b> : ${K.day(best.v)} par jour en moyenne (${best.n} jour${best.n > 1 ? 's' : ''}).`;

    const tw = (now.getDay() + 6) % 7;
    $('hb_year').innerHTML = `<p class="hm-text">${text}</p>` + '<table class="hm vals"><thead><tr><th></th>' +
      WDAYS.map((w) => `<th scope="col">${cap(w.slice(0, 3))}</th>`).join('') + '</tr></thead><tbody>' +
      months.filter((m) => recent || acc[m].some((c) => c.n)).map((m) => `<tr><th scope="row">${cap(mname(m, 'short'))}</th>` + acc[m].map((c, w) => {
        const t = `${cap(WDAYS[w])} en ${mname(m, 'long')}${recent ? ' ' + (m > M ? Y - 1 : Y) : ''} : ` + (c.n ? `${K.day(mean(c))} par jour (${c.n} jour${c.n > 1 ? 's' : ''})` : 'pas de mesure');
        const cls = (c.n ? '' : 'none ') + (m === best.m && w === best.w ? 'mark' : m === M && w === tw ? 'now' : '');
        return `<td class="${cls}" style="${c.n ? sc.style(mean(c)) : ''}" data-tip="${t}" aria-label="${t}">${c.n ? K.cell(mean(c)) : ''}</td>`;
      }).join('') + '</tr>').join('') + '</tbody></table>' + sc.legend(K.day(lo), `${K.day(best.v)} par jour`);
  },
};

/* ------------------------------------------------------------------ dashboard */
const Dashboard = {
  res: 'min',
  offset: 0,          /* number of periods back in time */
  period: 'day',
  page: 0,
  contrat: null,      /* base | hchp | ejp | tempo */
  daily: null,        /* cached daily history for the totals */

  /* tabs: #electricite, #eau, #bilans, or none for the overview */
  show() {
    const h = location.hash.slice(1), v = ['electricite', 'eau', 'bilans'].includes(h) ? h : 'jour';
    document.querySelectorAll('#views a').forEach((a) => {
      a.classList.toggle('active', a.dataset.view === v);
      if (a.dataset.view === v) a.setAttribute('aria-current', 'page'); else a.removeAttribute('aria-current');
    });
    document.querySelectorAll('[data-v]').forEach((e) => e.classList.toggle('hidden', !e.dataset.v.split(' ').includes(v)));
    Habits.kind = v === 'electricite' ? 'wh' : 'l';
    Habits.render();
    window.scrollTo(0, 0);
  },

  start() {
    this.cElec = new Chart($('c_elec'));
    this.cWater = new Chart($('c_water'));
    this.cStandby = new Chart($('c_standby'));
    this.cNight = new Chart($('c_night'));
    this.oElec = new Chart($('c_oelec'));
    this.oWater = new Chart($('c_owater'));
    /* zooming one history chart zooms the others */
    this.cTemp = new Chart($('c_temp'));
    const linked = [this.cElec, this.cWater, this.cTemp];
    linked.forEach((c) => c.onzoom = (z) => linked.forEach((o) => { if (o !== c) { o.zoom = z; o.render(); } }));
    window.addEventListener('themechange', () => { this.loadHistory(); this.loadOverview(); this.loadStandby(); this.renderTotals(); });
    document.querySelectorAll('#tabs button[data-r]').forEach((b) => b.onclick = () => {
      document.querySelectorAll('#tabs button[data-r]').forEach((x) => x.classList.toggle('active', x === b));
      this.res = b.dataset.r;
      this.offset = 0;
      this.cElec.zoom = this.cWater.zoom = this.cTemp.zoom = null;
      this.loadHistory();
    });
    $('h_prev').onclick = () => { this.offset++; this.loadHistory(); };
    $('h_next').onclick = () => { if (this.offset > 0) { this.offset--; this.loadHistory(); } };
    document.querySelectorAll('#tabs2 button').forEach((b) => b.onclick = () => {
      document.querySelectorAll('#tabs2 button').forEach((x) => x.classList.toggle('active', x === b));
      this.period = b.dataset.p;
      this.page = 0;
      this.renderTotals();
    });
    Habits.start();
    window.addEventListener('hashchange', () => this.show());
    /* the bar sticks right under the page header, whatever its height */
    const hd = document.querySelector('header');
    new ResizeObserver(() => document.documentElement.style.setProperty('--hdr', hd.offsetHeight + 'px')).observe(hd);
    this.show();
    api('/api/live').then((d) => this.render(d)).catch(() => {});
    this.connect();
    this.loadHistory();
    this.loadTotals();
    this.loadStandby();
    setInterval(() => { this.loadOverview(); if (this.offset === 0) this.loadHistory(); }, 60000);
    setInterval(() => { this.loadTotals(); this.loadStandby(); }, 300000);
    const tick = () => {
      const n = new Date();
      const d = n.toLocaleDateString('fr-FR', {weekday: 'long', day: 'numeric', month: 'long', year: 'numeric'});
      $('clock').textContent = `${d.charAt(0).toUpperCase() + d.slice(1)} · ${n.toLocaleTimeString('fr-FR')}`;
    };
    tick();
    setInterval(tick, 1000);
  },

  connect() {
    const ws = new WebSocket(`ws://${location.host}/ws`);
    ws.onopen = () => $('conn').className = 'dot ok';
    ws.onmessage = (e) => { try { this.render(JSON.parse(e.data)); } catch (err) { /* ignore */ } };
    ws.onclose = () => {
      $('conn').className = 'dot bad';
      setTimeout(() => this.connect(), 3000);
    };
  },

  setContrat(c) {
    if (!c || !CONTRATS[c] || c === this.contrat) return;
    this.contrat = c;
    this.loadHistory();
    this.renderTotals();
  },

  /* text + bar for one period ({wh, hc_wh, hp_wh, hc_pct, hp_pct, tempo_wh, tempo_pct}) */
  splitHtml(p, withKwh) {
    const C = CONTRATS[this.contrat];
    if (!p || !C || !C.split) return '';
    const elec = cssVar('--elec'), elec2 = cssVar('--elec2');
    const k = (wh) => withKwh ? ` (${kwh(wh)} kWh)` : '';
    let h = splitBar([{name: C.off, v: p.hc_wh, color: elec2}, {name: C.peak, v: p.hp_wh, color: elec}]) +
      `<span>${C.off} ${pct(p.hc_pct)}${k(p.hc_wh)} · ${C.peak} ${pct(p.hp_pct)}${k(p.hp_wh)}</span>`;
    if (C.tempo && p.tempo_wh) {
      h += splitBar(TEMPO.map((t, i) => ({name: t.name, v: p.tempo_wh[i], color: t.color}))) +
        '<span>' + TEMPO.map((t, i) => `${t.name} ${pct(p.tempo_pct[i])}${k(p.tempo_wh[i])}`).join(' · ') + '</span>';
    }
    return h;
  },

  render(d) {
    const l = d.linky || {}, w = d.water || {}, a = d.alarms || {};
    /* alarms */
    const msgs = [];
    if (a.leak) {
      const why = {continuous: 'débit continu', night: 'consommation nocturne', absence: 'mode absence'};
      msgs.push('Fuite d\'eau suspectée (' + (a.leak_reasons || []).map((r) => why[r] || r).join(', ') + ')');
    }
    if (a.tamper) msgs.push("Alarme du compteur d'eau (fraude / câble)");
    if (a.frost === 2) msgs.push(`Risque de gel : tuyau d'eau à ${w.temp_c === null || w.temp_c === undefined ? '?' : fmt1.format(w.temp_c)} °C`);
    $('alarm').textContent = msgs.join(' · ');
    $('alarm').classList.toggle('show', msgs.length > 0);
    $('frostwarn').textContent = a.temp_lost ? 'Sonde de température du tuyau muette : le gel n\'est plus surveillé (vérifiez le câble)'
      : a.frost === 1 ? `Froid : tuyau d'eau à ${fmt1.format(w.temp_c)} °C, surveillez le gel` : '';
    $('frostwarn').classList.toggle('show', !!a.temp_lost || a.frost === 1);
    $('ticwarn').classList.toggle('show', !!a.tic_lost);
    $('anomwarn').textContent = a.anomalies ? `${a.anomalies} valeur(s) aberrante(s) dans l'historique : vérifier et corriger dans Réglages › Données →` : '';
    $('anomwarn').classList.toggle('show', !!a.anomalies);

    /* Linky */
    if (l.papp !== undefined) {
      this.setContrat(l.contrat);
      const C = CONTRATS[this.contrat] || CONTRATS.base;
      $('papp').textContent = fmt0.format(l.papp);
      const ii = Array.isArray(l.iinst) ? l.iinst.join(' / ') : l.iinst;
      $('iinst').textContent = ii;
      $('isousc').textContent = `Souscrit ${l.isousc} A` + (l.adps ? ` · DÉPASSEMENT ${l.adps} A` : '');
      $('isousc').classList.toggle('err', !!l.adps);

      const per = {Base: 'Base', HC: 'Heures creuses', HP: 'Heures pleines', HN: 'Heures normales', PM: 'Pointe mobile'};
      $('ptec').textContent = per[l.periode] || l.ptec || '–';
      $('o_per').innerHTML = `<span class="l">${$('ptec').textContent}${C.tempo && l.couleur ? ` · jour ${l.couleur}` : ''}</span><span class="s">${l.periode || '–'}${C.tempo && l.couleur ? ` ${l.couleur}` : ''}</span>`;
      let sub = '';
      if (C.tempo) {
        sub = `Aujourd'hui <span class="tempo ${l.couleur || 'inconnu'}">${l.couleur || '?'}</span>`;
        const dm = DEMAIN[l.demain];
        sub += ` · demain <span class="tempo ${dm || 'inconnu'}">${dm || 'inconnu'}</span>`;
      } else {
        sub = `Option ${C.name}`;
      }
      $('ptec_sub').innerHTML = sub;

      $('l_today').textContent = kwh(l.today && l.today.wh);
      $('l_month').textContent = kwh(l.month && l.month.wh);
      $('l_year').textContent = fmt0.format(((l.year && l.year.wh) || 0) / 1000);
      for (const k of ['month', 'year']) $('o_l' + k).textContent = $('l_' + k).textContent + ' kWh';
      if (this.daily && this.daily.n) {   /* last 365 days, for the standby share */
        const from = Date.now() / 1000 - 365 * 86400;
        this.lastYearWh = this.daily.t.reduce((a, t, i) => a + (t >= from ? this.daily.wh[i] : 0), 0);
      }

      $('split_card').classList.toggle('hidden', !C.split);
      if (C.split) {
        $('split_title').textContent = C.tempo ? 'Répartition HC / HP et par couleur' : `Répartition ${C.off} / ${C.peak}`;
        $('split_rows').innerHTML = [['Aujourd\'hui', l.today], ['Ce mois', l.month], ['Cette année', l.year]]
          .map(([n, p]) => `<div class="splitrow"><b>${n}</b><div class="txt">${this.splitHtml(p, true)}</div></div>`).join('');
      }
      $('prod_tile').classList.toggle('hidden', l.injection_wh === undefined);
      if (l.injection_wh !== undefined) {
        $('prod_va').textContent = fmt0.format(l.papp_injectee || 0);
        $('prod_sub').textContent = `Total injecté ${fmt3.format(l.injection_wh / 1000)} kWh`;
      }
      const extra = [];
      if (l.mode === 'standard') extra.push('TIC standard' + (l.offre ? ` · ${l.offre}` : ''));
      if (l.tension !== undefined) extra.push(`${Array.isArray(l.tension) ? l.tension.join(' / ') : l.tension} V`);
      $('indexes').innerHTML = (extra.length ? `<span class="sub">${extra.join(' · ')}</span><br>` : '') + Object.entries(l.index || {})
        .map(([k, v]) => `${INDEX_LABEL[k] || k} : <b>${fmt3.format(v / 1000)}</b> kWh` + (k === l.index_courant ? ' ◀' : ''))
        .join('<br>');
    }
    /* water */
    if (w.index_l !== undefined) {
      $('w_index').textContent = fmt3.format(w.index_l / 1000);
      $('w_flow').textContent = fmt1.format(w.flow_lpm || 0);
      $('w_today').textContent = fmt0.format(w.today_l || 0);
      $('w_month').textContent = fmt1.format((w.month_l || 0) / 1000);
      $('w_year').textContent = fmt1.format((w.year_l || 0) / 1000);
      for (const k of ['month', 'year']) $('o_w' + k).textContent = $('w_' + k).textContent + ' m³';
      $('o_flow').textContent = w.flow_lpm ? 'coule' : 'arrêtée';
      $('o_flow').className = 'pill ' + (w.flow_lpm ? 'ok' : 'off');
      $('temp_tile').classList.toggle('hidden', w.temp_c === undefined);
      if (w.temp_c !== undefined) {
        $('temp').textContent = w.temp_c === null ? '–' : fmt1.format(w.temp_c);
        $('temp_sub').textContent = a.temp_lost ? 'sonde muette' : w.temp_c === null ? 'en attente de la sonde' : ['pas de risque de gel', 'froid : à surveiller', 'risque de gel'][a.frost || 0];
      }
      const ago = w.last_pulse_s_ago;
      $('w_last').textContent = ago === undefined ? 'Aucune impulsion depuis le démarrage'
        : `Dernière impulsion il y a ${ago < 120 ? ago + ' s' : Math.round(ago / 60) + ' min'}`;
    }
  },

  /* electricity series for bar charts, according to the contract */
  elecSeries(d) {
    const C = CONTRATS[this.contrat] || (d.hc && d.hc.some((v) => v) ? CONTRATS.hchp : CONTRATS.base);
    const k = (a) => (a || []).map((v) => v / 1000);
    if (C.tempo && d.tb && (d.tb.some((v) => v) || d.tw.some((v) => v) || d.tr.some((v) => v))) {
      return [d.tb, d.tw, d.tr].map((a, i) => ({name: `Jour ${TEMPO[i].name.toLowerCase()} (kWh)`, color: TEMPO[i].color, type: 'bar', data: k(a)}));
    }
    if (!C.split) return [{name: 'Consommation (kWh)', color: cssVar('--elec'), type: 'bar', data: k(d.wh)}];
    return [{name: `${C.peak} (kWh)`, color: cssVar('--elec'), type: 'bar', data: k(d.wh.map((v, i) => v - (d.hc[i] || 0)))},
            {name: `${C.off} (kWh)`, color: cssVar('--elec2'), type: 'bar', data: k(d.hc)}];
  },

  /* last 48 h, on the overview */
  async loadOverview(d) {
    if (!d) {
      if (this.res === 'min' && this.offset === 0) return;       /* loadHistory brings the same data */
      const now = Math.floor(Date.now() / 1000);
      try { d = await api(`/api/history?res=min&from=${now + 1 - SPAN.min}&to=${now + 1}`); } catch (e) { return; }
    }
    const when = (o) => (ts) => new Date(ts * 1000).toLocaleString('fr-FR', o);
    const fmtX = when({weekday: 'short', hour: '2-digit', minute: '2-digit'});
    this.oElec.draw({x: d.t, series: [{name: 'Puissance', color: cssVar('--elec'), type: 'line', data: d.pa}], fmtX, tipX: fmtX,
      fmtY: (v) => fmt0.format(v), fmtTip: (v) => fmt0.format(v) + ' VA'});
    const t = [], l = [];                 /* litres per hour: minutes are too thin to read here */
    d.t.forEach((ts, i) => {
      const h = ts - (ts % 3600);
      while (t.length && t[t.length - 1] < h - 3600) { t.push(t[t.length - 1] + 3600); l.push(0); }
      if (t[t.length - 1] !== h) { t.push(h); l.push(0); }
      l[l.length - 1] += d.l[i];
    });
    this.oWater.draw({x: t, series: [{name: 'Eau', color: cssVar('--water'), type: 'bar', data: l}], fmtX, tipX: fmtX,
      fmtY: (v) => fmt0.format(v), fmtTip: (v) => fmt0.format(v) + ' L'});
  },

  async loadHistory() {
    const res = this.res, offset = this.offset;
    const all = res === 'all';
    const now = Math.floor(Date.now() / 1000);
    let url;
    if (all) {
      url = '/api/history?res=day&from=0';
    } else {
      const to = now + 1 - offset * SPAN[res];
      url = `/api/history?res=${res}&from=${to - SPAN[res]}&to=${to}`;
    }
    let d;
    try { d = await api(url); } catch (e) { return; }
    if (res === 'min' && offset === 0) this.loadOverview(d);
    if (res !== this.res || offset !== this.offset) return;
    if (!this.contrat && TARIFF_NUM[d.tariff]) this.setContrat(TARIFF_NUM[d.tariff]);

    const monthly = all && d.n > 400;
    if (monthly) d = byMonth(d);
    const step = all ? (monthly ? 'mois' : 'jour') : res === 'min' ? 'minute' : res === 'hour' ? 'heure' : 'jour';

    $('h_prev').disabled = all;
    $('h_next').disabled = all || offset === 0;
    const dOpt = {weekday: 'short', day: '2-digit', month: 'short', year: 'numeric'};
    $('h_range').textContent = d.n
      ? `${new Date(d.t[0] * 1000).toLocaleDateString('fr-FR', dOpt)} – ${new Date(d.t[d.n - 1] * 1000).toLocaleDateString('fr-FR', dOpt)}`
      : 'aucune donnée sur cette période';

    const water = cssVar('--water');
    const dfmt = (o) => (ts) => new Date(ts * 1000).toLocaleString('fr-FR', o);
    const fx = step === 'minute' ? dfmt({weekday: 'short', hour: '2-digit', minute: '2-digit'})
      : step === 'heure' ? dfmt({weekday: 'short', day: '2-digit', month: '2-digit'})
      : step === 'mois' || all ? dfmt({month: 'short', year: '2-digit'}) : dfmt({day: '2-digit', month: 'short'});
    const tip = step === 'mois' ? dfmt({month: 'long', year: 'numeric'})
      : step === 'jour' ? dfmt({weekday: 'long', day: '2-digit', month: 'long', year: 'numeric'})
      : dfmt({weekday: 'long', day: '2-digit', month: 'long', hour: '2-digit', minute: '2-digit'});

    let es;
    if (step === 'minute') {
      es = [{name: 'Puissance moyenne (VA)', color: cssVar('--elec'), type: 'line', data: d.pa},
            {name: 'Puissance max (VA)', color: cssVar('--elec2'), type: 'line', data: d.pm}];
      this.cElec.draw({x: d.t, series: es, fmtX: fx, tipX: tip, fmtY: (v) => fmt0.format(v),
                       fmtTip: (v) => fmt0.format(v) + ' VA'});
    } else {
      es = this.elecSeries(d);
      this.cElec.draw({x: d.t, series: es, fmtX: fx, tipX: tip, fmtY: (v) => fmt1.format(v),
                       fmtTip: (v) => fmt2.format(v) + ' kWh'});
    }
    legend($('t_elec'), es);
    const ws = [{name: `Eau (L/${step === 'minute' ? 'min' : step === 'heure' ? 'h' : step})`,
                 color: water, type: 'bar', data: d.l}];
    this.cWater.draw({x: d.t, series: ws, fmtX: fx, tipX: tip, fmtY: (v) => fmt0.format(v),
                      fmtTip: (v) => fmt0.format(v) + ' L'});
    legend($('t_water'), ws);

    /* lowest pipe temperature of each interval, only when a sensor recorded something */
    const te = (d.te || []).map((v) => (v === null ? null : v / 10));
    const seen = te.filter((v) => v !== null);
    $('temp_chart').classList.toggle('hidden', !seen.length);
    if (seen.length) {
      const lo = seen.reduce((a, v) => Math.min(a, v)), hi = seen.reduce((a, v) => Math.max(a, v));
      const ts = [{name: `Température ${step === 'minute' ? '' : 'minimale '}du tuyau (°C)`, color: cssVar('--warn'), type: 'line', data: te}];
      this.cTemp.draw({x: d.t, series: ts, fmtX: fx, tipX: tip, ymin: Math.floor((lo - 1) / 4) * 4, ymax: Math.ceil((hi + 1) / 4) * 4,
                       fmtY: (v) => fmt0.format(v), fmtTip: (v) => fmt1.format(v) + ' °C'});
      legend($('t_temp'), ts);
    }
  },

  async loadTotals() {
    try { this.daily = await api('/api/history?res=day&from=0'); } catch (e) { return; }
    if (!this.contrat && TARIFF_NUM[this.daily.tariff]) this.setContrat(TARIFF_NUM[this.daily.tariff]);
    this.renderTotals();
    this.renderCompare();
    Habits.days = this.daily;
    Habits.render();
  },

  /* this month / last month / this year against the same days one year earlier */
  renderCompare() {
    const d = this.daily;
    if (!d || !d.n) { $('compare').textContent = 'Pas encore de données'; return; }
    const day0 = (y, m, dd) => new Date(y, m, dd).getTime() / 1000;
    const now = new Date();
    const Y = now.getFullYear(), M = now.getMonth(), D = now.getDate();
    const sum = (from, to) => {           /* [from, to) in seconds */
      const r = {wh: 0, l: 0, n: 0};
      d.t.forEach((t, i) => { if (t >= from && t < to) { r.wh += d.wh[i]; r.l += d.l[i]; r.n++; } });
      return r;
    };
    const rows = [];
    const add = (label, a0, a1, b0, b1) => rows.push([label, sum(a0, a1), sum(b0, b1)]);
    const mname = (m, y) => new Date(y, m, 1).toLocaleDateString('fr-FR', {month: 'long'});
    if (D > 1) add(`${mname(M, Y)} (du 1er au ${D - 1})`, day0(Y, M, 1), day0(Y, M, D), day0(Y - 1, M, 1), day0(Y - 1, M, D));
    add(`${mname(M - 1, Y)} ${new Date(Y, M - 1, 1).getFullYear()}`, day0(Y, M - 1, 1), day0(Y, M, 1), day0(Y - 1, M - 1, 1), day0(Y - 1, M, 1));
    if (M > 0 || D > 1) add(`${Y} jusqu'à hier`, day0(Y, 0, 1), day0(Y, M, D), day0(Y - 1, 0, 1), day0(Y - 1, M, D));
    add(`${Y - 1} complète`, day0(Y - 1, 0, 1), day0(Y, 0, 1), day0(Y - 2, 0, 1), day0(Y - 1, 0, 1));
    const delta = (a, b) => {
      if (!b) return '<span class="sub">–</span>';
      const p = (100 * (a - b)) / b;
      const cls = p > 3 ? 'up' : p < -3 ? 'down' : 'same';
      return `<span class="delta ${cls}">${p > 0 ? '▲ +' : p < 0 ? '▼ ' : ''}${fmt1.format(p)} %</span>`;
    };
    const ok = (r) => r[1].n && r[2].n;
    const html = rows.filter(ok).map(([lbl, a, b]) => `<tr><td>${lbl.charAt(0).toUpperCase() + lbl.slice(1)}</td>` +
      (a.wh || b.wh ? `<td>${kwh(a.wh)} <span class="sub">/ ${b.wh ? kwh(b.wh) : '–'}</span><br>${delta(a.wh, b.wh)}</td>` : '<td class="sub">–</td>') +
      `<td>${fmt1.format(a.l / 1000)} <span class="sub">/ ${fmt1.format(b.l / 1000)}</span><br>${delta(a.l, b.l)}</td></tr>`).join('');
    $('compare').innerHTML = html
      ? '<table class="cmp"><tr><th>Période</th><th>Électricité (kWh)<br><small>cette année / l\'an dernier</small></th>' +
        '<th>Eau (m³)<br><small>cette année / l\'an dernier</small></th></tr>' + html + '</table>'
      : '<p class="sub">La comparaison sera disponible après une année d\'historique.</p>';
  },

  /* minimum nightly power (standby) and night water use, last 30 nights */
  async loadStandby() {
    const now = Math.floor(Date.now() / 1000);
    let d;
    /* all the hours one request can return (4000): the heat maps use them too */
    try { d = await api(`/api/history?res=hour&from=${now - 166 * 86400}&to=${now + 1}`); } catch (e) { return; }
    Habits.hours = d;
    Habits.render();
    const nights = new Map();             /* key: date of the night (morning) */
    d.t.forEach((t, i) => {
      if (t < now - 31 * 86400) return;
      const dt = new Date(t * 1000), h = dt.getHours();
      if (h < 1 || h >= 5) return;
      const k = new Date(dt.getFullYear(), dt.getMonth(), dt.getDate()).getTime() / 1000;
      const r = nights.get(k) || {min: Infinity, l: 0, n: 0};
      if (d.f[i] & 1 && d.pa[i] > 0) r.min = Math.min(r.min, d.pa[i]);
      r.l += d.l[i];
      r.n++;
      nights.set(k, r);
    });
    const keys = [...nights.keys()].sort((a, b) => a - b).filter((k) => nights.get(k).n >= 3);
    if (!keys.length) { $('standby').innerHTML = $('night').innerHTML = '<p class="sub">Disponible après la première nuit complète.</p>'; return; }
    const mins = keys.map((k) => nights.get(k).min).map((v) => (v === Infinity ? 0 : v));
    const last7 = mins.slice(-7).filter((v) => v > 0).sort((a, b) => a - b);
    const talon = last7.length ? last7[Math.floor(last7.length / 2)] : 0;
    const prev = mins.slice(0, -7).filter((v) => v > 0).sort((a, b) => a - b);
    const talonPrev = prev.length ? prev[Math.floor(prev.length / 2)] : 0;
    const kwhYear = (talon * 8760) / 1000;
    const yearWh = this.lastYearWh || 0;
    const waterNights = keys.map((k) => nights.get(k).l);
    const wet = waterNights.filter((v) => v > 0).length;
    const avgNight = waterNights.reduce((a, b) => a + b, 0) / waterNights.length;
    let trend = '';
    if (talonPrev) {
      const p = (100 * (talon - talonPrev)) / talonPrev;
      trend = Math.abs(p) < 5 ? ' · stable' : ` · <span class="delta ${p > 0 ? 'up' : 'down'}">${p > 0 ? '▲ +' : '▼ '}${fmt0.format(p)} %</span> par rapport aux semaines précédentes`;
    }
    $('standby').innerHTML = !talon ? '<p class="sub">Disponible après la première nuit complète avec le Linky.</p>' :
      `<p><span class="bigval">${fmt0.format(talon)} VA</span> en permanence${trend}<br>` +
      `<span class="sub">≈ ${fmt0.format(kwhYear)} kWh par an` + (yearWh ? ` (${fmt0.format((100 * kwhYear * 1000) / yearWh)} % de votre consommation annuelle)` : '') + '</span></p>';
    $('night').innerHTML =
      `<p>Entre 1 h et 5 h : <b>${fmt1.format(avgNight)} L</b> en moyenne · ${wet} nuit${wet > 1 ? 's' : ''} sur ${keys.length} avec consommation` +
      (wet === keys.length && keys.length >= 7 ? ' <span class="pill warn">à surveiller : chaque nuit</span>' : '') + '</p>';
    const draw = (chart, title, s, unit) => {
      legend(title, [s]);
      chart.draw({x: keys, series: [s], fmtX: (t) => new Date(t * 1000).toLocaleDateString('fr-FR', {day: '2-digit', month: '2-digit'}),
      tipX: (t) => 'Nuit du ' + new Date((t - 86400) * 1000).toLocaleDateString('fr-FR', {weekday: 'long', day: 'numeric', month: 'long'}),
        fmtY: (v) => fmt0.format(v), fmtTip: (v) => `${fmt0.format(v)} ${unit}`});
    };
    draw(this.cStandby, $('t_standby'), {name: 'Talon de la nuit (VA)', color: cssVar('--elec'), type: 'bar', data: mins}, 'VA');
    draw(this.cNight, $('t_night'), {name: 'Eau la nuit (L)', color: cssVar('--water'), type: 'bar', data: waterNights}, 'L');
  },

  renderTotals() {
    const d = this.daily;
    if (!d) return;
    const C = CONTRATS[this.contrat] || CONTRATS.base;
    /* rows: [label, days, wh, hc, l, tb, tw, tr] newest first */
    let rows = [];
    if (this.period === 'day') {
      for (let i = d.t.length - 1; i >= 0; i--) {
        const lbl = new Date(d.t[i] * 1000).toLocaleDateString('fr-FR', {weekday: 'short', day: '2-digit', month: 'short', year: 'numeric'});
        rows.push([lbl, 1, d.wh[i], d.hc[i], d.l[i], d.tb ? d.tb[i] : 0, d.tw ? d.tw[i] : 0, d.tr ? d.tr[i] : 0]);
      }
    } else {
      const yearly = this.period === 'year';
      const m = new Map();
      d.t.forEach((t, i) => {
        const dt = new Date(t * 1000);
        const key = yearly ? dt.getFullYear() : dt.getFullYear() * 100 + dt.getMonth();
        const lbl = yearly ? String(dt.getFullYear()) : dt.toLocaleDateString('fr-FR', {month: 'long', year: 'numeric'});
        const r = m.get(key) || [lbl, 0, 0, 0, 0, 0, 0, 0];
        r[1]++; r[2] += d.wh[i]; r[3] += d.hc[i]; r[4] += d.l[i];
        if (d.tb) { r[5] += d.tb[i]; r[6] += d.tw[i]; r[7] += d.tr[i]; }
        m.set(key, r);
      });
      rows = [...m.keys()].sort((a, b) => b - a).map((k) => m.get(k));
    }
    const pages = Math.max(1, Math.ceil(rows.length / PAGE));
    if (this.page >= pages) this.page = pages - 1;
    const view = rows.slice(this.page * PAGE, (this.page + 1) * PAGE);

    const showDays = this.period !== 'day';
    let head = '<tr><th>Période</th>' + (showDays ? '<th>Jours</th>' : '') + '<th>Total (kWh)</th>';
    if (C.tempo) head += TEMPO.map((t) => `<th>${t.name}</th>`).join('');
    if (C.split) head += `<th>${C.off}</th><th>${C.peak}</th><th class="wide">% ${C.off}</th><th class="wide">% ${C.peak}</th>`;
    head += `<th>Eau (${showDays ? 'm³' : 'L'})</th></tr>`;
    const body = view.map((r) => {
      const hp = r[2] - r[3];
      const has = (v) => (r[2] ? kwh(v) : '–');      /* no Linky reading in this period */
      const pc = r[2] ? (100 * r[3]) / r[2] : 0;
      let h = `<tr><td>${r[0]}</td>` + (showDays ? `<td>${r[1]}</td>` : '') + `<td>${has(r[2])}</td>`;
      if (C.tempo) h += [r[5], r[6], r[7]].map((v) => `<td>${has(v)}</td>`).join('');
      if (C.split) h += `<td>${has(r[3])}</td><td>${has(hp)}</td><td class="wide">${r[2] ? pct(pc) : '–'}</td><td class="wide">${r[2] ? pct(100 - pc) : '–'}</td>`;
      return h + `<td>${showDays ? fmt1.format(r[4] / 1000) : fmt0.format(r[4])}</td></tr>`;
    }).join('');
    const cols = 3 + (showDays ? 1 : 0) + (C.tempo ? 3 : 0) + (C.split ? 4 : 0);
    $('totals').innerHTML = head + (body ||
      `<tr><td colspan="${cols}">Pas encore de données (le premier jour complet apparaîtra demain)</td></tr>`);

    const pg = $('pager');
    if (pages <= 1) { pg.innerHTML = ''; return; }
    pg.innerHTML = `<button id="pg_first" title="Plus récent">«</button><button id="pg_prev">‹<span class="wide"> Plus récent</span></button>` +
      `<span class="sub">Page ${this.page + 1} / ${pages} · ${rows.length} lignes</span>` +
      `<button id="pg_next"><span class="wide">Plus ancien </span>›</button><button id="pg_last" title="Plus ancien">»</button>`;
    const go = (p) => { this.page = Math.min(pages - 1, Math.max(0, p)); this.renderTotals(); };
    $('pg_first').onclick = () => go(0);
    $('pg_prev').onclick = () => go(this.page - 1);
    $('pg_next').onclick = () => go(this.page + 1);
    $('pg_last').onclick = () => go(pages - 1);
    $('pg_first').disabled = $('pg_prev').disabled = this.page === 0;
    $('pg_next').disabled = $('pg_last').disabled = this.page === pages - 1;
  },
};
