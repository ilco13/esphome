'use strict';
/* Shared helpers, a small canvas chart, and the public dashboard. No dependencies. */

const $ = (id) => document.getElementById(id);
const nf = (d) => new Intl.NumberFormat('fr-FR', {minimumFractionDigits: d, maximumFractionDigits: d});
const fmt0 = nf(0), fmt1 = nf(1), fmt2 = nf(2), fmt3 = nf(3);
const kwh = (wh) => fmt1.format((wh || 0) / 1000);

async function api(path, opts = {}) {
  const r = await fetch(path, Object.assign({credentials: 'same-origin'}, opts));
  let body = null;
  try { body = await r.json(); } catch (e) { /* not JSON */ }
  if (!r.ok) {
    const err = new Error((body && body.error) || r.statusText);
    err.status = r.status;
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
    this.tip = document.createElement('div');
    this.tip.className = 'tip';
    el.append(this.canvas, this.tip);
    this.opts = null;
    this.canvas.addEventListener('mousemove', (e) => this.hover(e));
    this.canvas.addEventListener('mouseleave', () => { this.tip.style.display = 'none'; });
    new ResizeObserver(() => this.opts && this.draw(this.opts)).observe(el);
  }

  static niceMax(v) {
    if (v <= 0) return 1;
    const p = Math.pow(10, Math.floor(Math.log10(v)));
    for (const m of [1, 2, 2.5, 5, 10]) if (m * p >= v) return m * p;
    return 10 * p;
  }

  draw(opts) {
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
    ymax = Chart.niceMax(ymax * 1.05);
    const y = (v) => T + ph - (v / ymax) * ph;
    /* grid */
    g.strokeStyle = line;
    g.fillStyle = muted;
    g.lineWidth = 1;
    g.textAlign = 'right';
    for (let k = 0; k <= 4; k++) {
      const v = (ymax * k) / 4, yy = Math.round(y(v)) + 0.5;
      g.beginPath(); g.moveTo(L, yy); g.lineTo(L + pw, yy); g.stroke();
      g.fillText(opts.fmtY(v), L - 6, yy + 4);
    }
    /* x labels */
    g.textAlign = 'center';
    const bw = pw / n;
    const step = Math.max(1, Math.ceil(n / Math.max(2, Math.floor(pw / 90))));
    for (let i = 0; i < n; i += step) g.fillText(opts.fmtX(opts.x[i]), L + (i + 0.5) * bw, h - 8);
    /* bars (stacked) */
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
    /* lines */
    for (const s of opts.series.filter((s) => s.type === 'line')) {
      g.strokeStyle = s.color;
      g.lineWidth = 1.5;
      g.beginPath();
      for (let i = 0; i < n; i++) {
        const xx = L + (i + 0.5) * bw, yy = y(s.data[i] || 0);
        i ? g.lineTo(xx, yy) : g.moveTo(xx, yy);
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
    const lines = [o.tipX(o.x[i])].concat(o.series.map((s) => `${s.name} : ${o.fmtTip(s.data[i] || 0, s)}`));
    this.tip.innerHTML = lines.map((l) => `<div>${l}</div>`).join('');
    this.tip.style.display = 'block';
    const tw = this.tip.offsetWidth;
    this.tip.style.left = Math.min(Math.max(mx + 12, 0), r.width - tw - 4) + 'px';
    this.tip.style.top = '8px';
  }
}

function legend(el, series) {
  el.innerHTML = series.map((s) => `<span><i style="background:${s.color}"></i>${s.name}</span>`).join('');
}

/* ------------------------------------------------------------------ dashboard */
const Dashboard = {
  res: 'min',
  period: 'day',

  start() {
    this.cElec = new Chart($('c_elec'));
    this.cWater = new Chart($('c_water'));
    document.querySelectorAll('#tabs button').forEach((b) => b.onclick = () => {
      document.querySelectorAll('#tabs button').forEach((x) => x.classList.toggle('active', x === b));
      this.res = b.dataset.r;
      this.loadHistory();
    });
    document.querySelectorAll('#tabs2 button').forEach((b) => b.onclick = () => {
      document.querySelectorAll('#tabs2 button').forEach((x) => x.classList.toggle('active', x === b));
      this.period = b.dataset.p;
      this.loadTotals();
    });
    api('/api/live').then((d) => this.render(d)).catch(() => {});
    this.connect();
    this.loadHistory();
    this.loadTotals();
    setInterval(() => this.loadHistory(), 60000);
    setInterval(() => { $('clock').textContent = new Date().toLocaleTimeString('fr-FR'); }, 1000);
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

  render(d) {
    const l = d.linky || {}, w = d.water || {}, a = d.alarms || {};
    /* alarms */
    const msgs = [];
    if (a.leak) {
      const why = {continuous: 'débit continu', night: 'consommation nocturne', absence: 'mode absence'};
      msgs.push('Fuite d\'eau suspectée (' + (a.leak_reasons || []).map((r) => why[r] || r).join(', ') + ')');
    }
    if (a.tamper) msgs.push('Alarme du module IZAR (fraude / câble)');
    $('alarm').textContent = msgs.join(' · ');
    $('alarm').classList.toggle('show', msgs.length > 0);
    $('ticwarn').classList.toggle('show', !!a.tic_lost);

    /* Linky */
    if (l.papp !== undefined) {
      $('papp').textContent = fmt0.format(l.papp);
      const ii = Array.isArray(l.iinst) ? l.iinst.join(' / ') : l.iinst;
      $('iinst').textContent = `${ii} A · souscrit ${l.isousc} A` + (l.adps ? ` · DÉPASSEMENT ${l.adps} A` : '');
      const ptec = {'TH..': 'Toutes heures', 'HC..': 'Heures creuses', 'HP..': 'Heures pleines',
                    'HN..': 'Heures normales', 'PM..': 'Pointe mobile',
                    'HCJB': 'HC jour bleu', 'HPJB': 'HP jour bleu', 'HCJW': 'HC jour blanc',
                    'HPJW': 'HP jour blanc', 'HCJR': 'HC jour rouge', 'HPJR': 'HP jour rouge'};
      $('ptec').textContent = ptec[l.ptec] || l.ptec || '–';
      $('optarif').textContent = `Option ${l.optarif || '?'}` + (l.demain && l.demain !== '----' ? ` · demain ${l.demain}` : '');
      $('l_today').textContent = kwh(l.today_wh);
      $('l_today_hc').textContent = `dont HC ${kwh(l.today_wh_hc)} kWh`;
      $('l_month').textContent = kwh(l.month_wh);
      $('l_year').textContent = `Cette année ${fmt0.format((l.year_wh || 0) / 1000)} kWh`;
      $('indexes').innerHTML = Object.entries(l.index || {})
        .map(([k, v]) => `${k} : <b>${fmt3.format(v / 1000)}</b> kWh` + (k === l.index_courant ? ' ◀' : ''))
        .join('<br>');
    }
    /* water */
    if (w.index_l !== undefined) {
      $('w_index').textContent = fmt3.format(w.index_l / 1000);
      $('w_flow').textContent = fmt1.format(w.flow_lpm || 0);
      $('w_today').textContent = fmt0.format(w.today_l || 0);
      $('w_month').textContent = fmt3.format((w.month_l || 0) / 1000);
      $('w_year').textContent = `Cette année ${fmt1.format((w.year_l || 0) / 1000)} m³`;
      const ago = w.last_pulse_s_ago;
      $('w_last').textContent = ago === undefined ? 'Aucune impulsion depuis le démarrage'
        : `Dernière impulsion il y a ${ago < 120 ? ago + ' s' : Math.round(ago / 60) + ' min'}`;
    }
  },

  async loadHistory() {
    const res = this.res;
    let d;
    try { d = await api(`/api/history?res=${res}`); } catch (e) { return; }
    if (res !== this.res) return;
    const elec = cssVar('--elec'), elec2 = cssVar('--elec2'), water = cssVar('--water');
    const dfmt = (o) => (ts) => new Date(ts * 1000).toLocaleString('fr-FR', o);
    const fx = res === 'min' ? dfmt({hour: '2-digit', minute: '2-digit'})
      : res === 'hour' ? dfmt({day: '2-digit', month: '2-digit'}) : dfmt({month: 'short', year: '2-digit'});
    const tip = res === 'day' ? dfmt({weekday: 'short', day: '2-digit', month: 'short', year: 'numeric'})
      : dfmt({weekday: 'short', day: '2-digit', month: 'short', hour: '2-digit', minute: '2-digit'});

    let es;
    if (res === 'min') {
      es = [{name: 'Puissance moyenne (VA)', color: elec, type: 'line', data: d.pa},
            {name: 'Puissance max (VA)', color: elec2, type: 'line', data: d.pm}];
      this.cElec.draw({x: d.t, series: es, fmtX: fx, tipX: tip, fmtY: (v) => fmt0.format(v),
                       fmtTip: (v) => fmt0.format(v) + ' VA'});
    } else {
      const hp = d.wh.map((v, i) => v - (d.hc[i] || 0));
      es = [{name: 'Heures pleines / base (kWh)', color: elec, type: 'bar', data: hp.map((v) => v / 1000)},
            {name: 'Heures creuses (kWh)', color: elec2, type: 'bar', data: d.hc.map((v) => v / 1000)}];
      this.cElec.draw({x: d.t, series: es, fmtX: fx, tipX: tip, fmtY: (v) => fmt1.format(v),
                       fmtTip: (v) => fmt2.format(v) + ' kWh'});
    }
    legend($('t_elec'), es);
    const ws = [{name: res === 'min' ? 'Eau (L/min)' : res === 'hour' ? 'Eau (L/h)' : 'Eau (L/jour)',
                 color: water, type: 'bar', data: d.l}];
    this.cWater.draw({x: d.t, series: ws, fmtX: fx, tipX: tip, fmtY: (v) => fmt0.format(v),
                      fmtTip: (v) => fmt0.format(v) + ' L'});
    legend($('t_water'), ws);
  },

  async loadTotals() {
    const now = Math.floor(Date.now() / 1000);
    let d;
    try { d = await api(`/api/history?res=day&from=${now - 2 * 366 * 86400}`); } catch (e) { return; }
    const rows = [];
    if (this.period === 'day') {
      for (let i = d.t.length - 1; i >= 0 && rows.length < 31; i--) {
        rows.push([new Date(d.t[i] * 1000).toLocaleDateString('fr-FR', {weekday: 'short', day: '2-digit', month: 'short'}),
                   d.wh[i], d.hc[i], d.l[i]]);
      }
    } else {
      const m = new Map();
      d.t.forEach((t, i) => {
        const dt = new Date(t * 1000);
        const k = dt.getFullYear() * 100 + dt.getMonth();
        const r = m.get(k) || [dt.toLocaleDateString('fr-FR', {month: 'long', year: 'numeric'}), 0, 0, 0];
        r[1] += d.wh[i]; r[2] += d.hc[i]; r[3] += d.l[i];
        m.set(k, r);
      });
      [...m.keys()].sort((a, b) => b - a).forEach((k) => rows.push(m.get(k)));
    }
    $('totals').innerHTML = '<tr><th>Période</th><th>Électricité (kWh)</th><th>dont HC</th><th>Eau (m³)</th></tr>' +
      (rows.length ? rows.map((r) => `<tr><td>${r[0]}</td><td>${kwh(r[1])}</td><td>${kwh(r[2])}</td>` +
                                     `<td>${fmt3.format(r[3] / 1000)}</td></tr>`).join('')
                   : '<tr><td colspan="4">Pas encore de données (le premier jour complet apparaîtra demain)</td></tr>');
  },
};
