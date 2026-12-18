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
    ymax = opts.ymax || Chart.niceMax(ymax * 1.05);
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
const pct = (v) => fmt1.format(v || 0) + ' %';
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
  let key = null;
  d.t.forEach((t, i) => {
    const dt = new Date(t * 1000);
    const k = dt.getFullYear() * 12 + dt.getMonth();
    if (k !== key) {
      key = k;
      out.t.push(new Date(dt.getFullYear(), dt.getMonth(), 1).getTime() / 1000);
      cols.forEach((c) => out[c].push(0));
    }
    const j = out.t.length - 1;
    ['wh', 'hc', 'l', 'tb', 'tw', 'tr'].forEach((c) => out[c][j] += (d[c] ? d[c][i] : 0));
    out.pm[j] = Math.max(out.pm[j], d.pm[i]);
  });
  out.n = out.t.length;
  return out;
}

const SPAN = {min: 48 * 3600, hour: 30 * 86400, day: 365 * 86400};

/* ------------------------------------------------------------------ dashboard */
const Dashboard = {
  res: 'min',
  offset: 0,          /* number of periods back in time */
  period: 'day',
  page: 0,
  contrat: null,      /* base | hchp | ejp | tempo */
  daily: null,        /* cached daily history for the totals */

  start() {
    this.cElec = new Chart($('c_elec'));
    this.cWater = new Chart($('c_water'));
    document.querySelectorAll('#tabs button[data-r]').forEach((b) => b.onclick = () => {
      document.querySelectorAll('#tabs button[data-r]').forEach((x) => x.classList.toggle('active', x === b));
      this.res = b.dataset.r;
      this.offset = 0;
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
    api('/api/live').then((d) => this.render(d)).catch(() => {});
    this.connect();
    this.loadHistory();
    this.loadTotals();
    setInterval(() => { if (this.offset === 0) this.loadHistory(); }, 60000);
    setInterval(() => this.loadTotals(), 300000);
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
    const pill = $('contrat');
    pill.textContent = 'Option ' + CONTRATS[c].name;
    pill.className = 'pill ok';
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
    if (a.tamper) msgs.push('Alarme du module IZAR (fraude / câble)');
    $('alarm').textContent = msgs.join(' · ');
    $('alarm').classList.toggle('show', msgs.length > 0);
    $('ticwarn').classList.toggle('show', !!a.tic_lost);
    $('anomwarn').textContent = a.anomalies ? `${a.anomalies} valeur(s) aberrante(s) dans l'historique : vérifier et corriger dans Réglages › Données →` : '';
    $('anomwarn').classList.toggle('show', !!a.anomalies);

    /* Linky */
    if (l.papp !== undefined) {
      this.setContrat(l.contrat);
      const C = CONTRATS[this.contrat] || CONTRATS.base;
      $('papp').textContent = fmt0.format(l.papp);
      const ii = Array.isArray(l.iinst) ? l.iinst.join(' / ') : l.iinst;
      $('iinst').textContent = `${ii} A · souscrit ${l.isousc} A` + (l.adps ? ` · DÉPASSEMENT ${l.adps} A` : '');

      const per = {Base: 'Base', HC: 'Heures creuses', HP: 'Heures pleines', HN: 'Heures normales', PM: 'Pointe mobile'};
      $('ptec').textContent = per[l.periode] || l.ptec || '–';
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
      $('l_today_split').innerHTML = this.splitHtml(l.today);
      $('l_month_split').innerHTML = this.splitHtml(l.month);
      $('l_year_split').innerHTML = this.splitHtml(l.year);

      $('split_card').classList.toggle('hidden', !C.split);
      if (C.split) {
        $('split_title').textContent = C.tempo ? 'Répartition HC / HP et par couleur' : `Répartition ${C.off} / ${C.peak}`;
        $('split_rows').innerHTML = [['Aujourd\'hui', l.today], ['Ce mois', l.month], ['Cette année', l.year]]
          .map(([n, p]) => `<div class="splitrow"><b>${n}</b><div class="txt">${this.splitHtml(p, true)}</div></div>`).join('');
      }
      $('indexes').innerHTML = Object.entries(l.index || {})
        .map(([k, v]) => `${INDEX_LABEL[k] || k} : <b>${fmt3.format(v / 1000)}</b> kWh` + (k === l.index_courant ? ' ◀' : ''))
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
  },

  async loadTotals() {
    try { this.daily = await api('/api/history?res=day&from=0'); } catch (e) { return; }
    if (!this.contrat && TARIFF_NUM[this.daily.tariff]) this.setContrat(TARIFF_NUM[this.daily.tariff]);
    this.renderTotals();
  },

  renderTotals() {
    const d = this.daily;
    if (!d) return;
    const C = CONTRATS[this.contrat] || CONTRATS.base;
    /* rows: [label, days, wh, hc, l, tb, tw, tr] newest first */
    let rows = [];
    if (this.period === 'day') {
      for (let i = d.t.length - 1; i >= 0; i--) {
        const lbl = new Date(d.t[i] * 1000).toLocaleDateString('fr-FR', {weekday: 'long', day: '2-digit', month: 'long', year: 'numeric'});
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
    if (C.split) head += `<th>${C.off}</th><th>${C.peak}</th><th>% ${C.off}</th><th>% ${C.peak}</th>`;
    head += '<th>Eau (m³)</th></tr>';
    const body = view.map((r) => {
      const hp = r[2] - r[3];
      const pc = r[2] ? (100 * r[3]) / r[2] : 0;
      let h = `<tr><td>${r[0]}</td>` + (showDays ? `<td>${r[1]}</td>` : '') + `<td>${kwh(r[2])}</td>`;
      if (C.tempo) h += [r[5], r[6], r[7]].map((v) => `<td>${kwh(v)}</td>`).join('');
      if (C.split) h += `<td>${kwh(r[3])}</td><td>${kwh(hp)}</td><td>${r[2] ? pct(pc) : '–'}</td><td>${r[2] ? pct(100 - pc) : '–'}</td>`;
      return h + `<td>${fmt3.format(r[4] / 1000)}</td></tr>`;
    }).join('');
    const cols = 3 + (showDays ? 1 : 0) + (C.tempo ? 3 : 0) + (C.split ? 4 : 0);
    $('totals').innerHTML = head + (body ||
      `<tr><td colspan="${cols}">Pas encore de données (le premier jour complet apparaîtra demain)</td></tr>`);

    const pg = $('pager');
    if (pages <= 1) { pg.innerHTML = ''; return; }
    pg.innerHTML = `<button id="pg_first" title="Plus récent">«</button><button id="pg_prev">‹ Plus récent</button>` +
      `<span class="sub">Page ${this.page + 1} / ${pages} · ${rows.length} lignes</span>` +
      `<button id="pg_next">Plus ancien ›</button><button id="pg_last" title="Plus ancien">»</button>`;
    const go = (p) => { this.page = Math.min(pages - 1, Math.max(0, p)); this.renderTotals(); };
    $('pg_first').onclick = () => go(0);
    $('pg_prev').onclick = () => go(this.page - 1);
    $('pg_next').onclick = () => go(this.page + 1);
    $('pg_last').onclick = () => go(pages - 1);
    $('pg_first').disabled = $('pg_prev').disabled = this.page === 0;
    $('pg_next').disabled = $('pg_last').disabled = this.page === pages - 1;
  },
};
