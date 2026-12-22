'use strict';
/* Admin page: login, forced password change, then tabs (overview, water, Linky, data, network, maintenance). */

const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'}[c]));
const dt = (ts, o) => new Date(ts * 1000).toLocaleString('fr-FR', o || {weekday: 'short', day: '2-digit', month: 'short', year: 'numeric', hour: '2-digit', minute: '2-digit'});
const m3 = (l) => fmt3.format(l / 1000);

/* Side headers of the supported boards, seen with the USB-C / VBUS end at the top:
 * [left column, right column], top to bottom. Same layout, other GPIO numbers. */
const gp = (l) => l.split(' ').map((n) => (/^\d+$/.test(n) ? 'GPIO' + n : n));
const BOARDS = {
  'ESP32-P4-ETH': {
    header: [gp('54 19 GND 18 17 16 15 GND 14 6 5 4 GND 3 2 8 7 GND 24 25'),
      gp('VBUS VSYS GND EN 3V3 20 21 GND 22 23 RUN 26 GND 27 32 33 46 GND 47 48')],
    pins: {tic_rx: 21, led: 20, pulse: 22, tamper: 23, temp: 23},
    top: 'USB-C', bottom: 'Ethernet', note: 'Carte vue côté composants, port USB-C en haut.',
  },
  'ESP32-S3-ETH': {
    header: [gp('20 19 GND 48 47 46 45 GND 42 41 40 39 GND 38 37 36 35 GND 34 33'),
      gp('VBUS VSYS GND EN 3V3 21 17 GND 16 18 RUN 15 GND 3 2 1 0 GND 44 43')],
    pins: {tic_rx: 17, led: 21, pulse: 16, tamper: 18, temp: 18},
    top: 'Ethernet, USB-C dessous', bottom: 'carte microSD dessous', note: 'Carte vue côté prise Ethernet, celle-ci en haut.',
  },
};
/* esp_reset_reason() */
const RESET = {1: 'mise sous tension', 3: 'redémarrage demandé', 4: 'après un plantage', 5: 'après un blocage', 6: 'après un blocage',
  7: 'après un blocage', 9: 'après une baisse de tension', 11: 'depuis l\'USB'};
/* form fields shown in units, stored in tenths */
const X10 = {pulse_max_rate: 'pulse_max_rate_x10', frost_warn: 'frost_warn_x10', frost_alarm: 'frost_alarm_x10'};

/* Draws both headers and highlights the pins used by one function
 * ('linky' or 'eau'); GND/3V3 are marked on the pin nearest to the signals. */
function renderWiring(pins, name) {
  const board = BOARDS[name] || BOARDS['ESP32-P4-ETH'];
  const HEADER = board.header;
  pins = Object.assign({}, board.pins, pins || {});
  document.querySelectorAll('[data-pin]').forEach((b) => b.textContent = 'GPIO' + pins[b.dataset.pin]);
  const uses = {
    linky: [[pins.tic_rx, 'TIC (UEXT 4)'], [pins.led, 'LED (UEXT 10)']],
    eau: [[pins.pulse, 'impulsion'], [pins.tamper, pins.temp === pins.tamper ? 'alarme, sonde' : 'alarme'], [pins.temp, pins.temp === pins.tamper ? 'alarme, sonde' : 'sonde']],
  };
  const nearest = (col, row, name) => {
    let best = -1;
    HEADER[col].forEach((n, r) => { if (n === name && (best < 0 || Math.abs(r - row) < Math.abs(best - row))) best = r; });
    return best;
  };
  document.querySelectorAll('.hdr-map').forEach((el) => {
    const mark = {};
    let anchor = null;
    for (const [g, role] of uses[el.dataset.use]) {
      HEADER.forEach((col, c) => col.forEach((n, r) => {
        if (n === 'GPIO' + g) { mark[c + ':' + r] = role; if (!anchor) anchor = [c, r]; }
      }));
    }
    if (anchor) {
      const [c, r] = anchor;
      const gnd = nearest(c, r, 'GND');
      if (gnd >= 0) mark[c + ':' + gnd] = 'masse';
      const v = nearest(1, r, '3V3');
      if (v >= 0) mark['1:' + v] = el.dataset.use === 'linky' ? 'alim. 3,3 V' : 'tirage 2,2 kΩ';
    }
    const pin = (c, r) => {
      const n = HEADER[c][r];
      const kind = n === 'GND' ? 'gnd' : /^(3V3|VBUS|VSYS)$/.test(n) ? 'pwr' : /^GPIO/.test(n) ? 'io' : 'sys';
      return `<span class="pin ${kind}${mark[c + ':' + r] ? ' on' : ''}">${n}</span>`;
    };
    const role = (c, r, side) => `<span class="role ${side}">${esc(mark[c + ':' + r] || '')}</span>`;
    let h = `<div class="usb">${board.top}</div><div class="hdr-grid">`;
    for (let r = 0; r < 20; r++) h += role(0, r, 'l') + pin(0, r) + '<span></span>' + pin(1, r) + role(1, r, 'r');
    h += `</div><div class="usb">${board.bottom}</div><p class="sub">${board.note}</p>`;
    el.innerHTML = h;
  });
}

const Admin = {
  cfg: null,
  live: null,
  tab: 'apercu',

  async init() {
    $('f_login').onsubmit = (e) => { e.preventDefault(); this.login(); };
    $('f_pass').onsubmit = (e) => { e.preventDefault(); this.changePassword(); };
    $('logout').onclick = async () => { await postJSON('/api/logout'); location.reload(); };
    let s;
    try { s = await api('/api/session'); } catch (e) { s = {logged_in: false}; }
    this.route(s);
  },

  route(s) {
    ['f_login', 'f_pass', 'admin'].forEach((id) => $(id).classList.add('hidden'));
    $('logout').classList.toggle('hidden', !s.logged_in);
    if (!s.logged_in) {
      $('f_login').classList.remove('hidden');
      $('pw').focus();
    } else if (s.must_change) {
      $('must_change').classList.remove('hidden');
      $('f_pass').classList.remove('hidden');
    } else {
      $('must_change').classList.add('hidden');
      $('pass_slot').append($('f_pass'));
      $('f_pass').classList.remove('hidden');
      this.enter();
    }
  },

  /* after login: first-boot wizard until it was completed or skipped */
  async enter() {
    try { this.cfg = await api('/api/admin/config'); } catch (e) { return; }
    if (!this.cfg.setup_done) return Wizard.start();
    $('wizard').classList.add('hidden');
    $('admin').classList.remove('hidden');
    if (!this.loaded) { this.loaded = true; this.load(); }
  },

  msg(el, text, ok) {
    if (typeof el === 'string') el = $(el);
    el.textContent = text;
    el.className = 'msg ' + (ok === undefined ? '' : ok ? 'ok' : 'err');
  },

  async login() {
    this.msg('m_login', 'Vérification…');
    try {
      const r = await postJSON('/api/login', {password: $('pw').value});
      $('pw').value = '';
      this.msg('m_login', '');
      this.route({logged_in: true, must_change: r.must_change});
    } catch (e) {
      this.msg('m_login', e.status === 429 ? 'Trop de tentatives, réessayez dans 30 s' : 'Mot de passe incorrect', false);
    }
  },

  async changePassword() {
    if ($('pw_new').value !== $('pw_new2').value) return this.msg('m_pass', 'Les mots de passe diffèrent', false);
    try {
      await postJSON('/api/admin/password', {old: $('pw_old').value, new: $('pw_new').value});
      ['pw_old', 'pw_new', 'pw_new2'].forEach((id) => $(id).value = '');
      this.msg('m_pass', 'Mot de passe changé', true);
      this.route({logged_in: true, must_change: false});
    } catch (e) {
      this.msg('m_pass', e.message === 'current password is wrong' ? 'Mot de passe actuel incorrect' : e.message, false);
    }
  },

  /* ---------------------------------------------------------- tabs */
  showTab(t) {
    if (!document.querySelector(`section.tab[data-tab="${t}"]`)) t = 'apercu';
    this.tab = t;
    document.querySelectorAll('#atabs button').forEach((b) => b.classList.toggle('active', b.dataset.tab === t));
    document.querySelectorAll('section.tab').forEach((s) => s.classList.toggle('hidden', s.dataset.tab !== t));
    if (location.hash !== '#' + t) history.replaceState(null, '', '#' + t);
    if (t === 'donnees') this.loadAnomalies();
    if (t === 'maint' || t === 'linky') this.diag();
    if (t === 'eau') this.loadLog();
  },

  badge(id, text, cls) {
    const b = $(id);
    b.textContent = text || '';
    b.className = 'badge ' + (cls || '') + (text ? '' : ' hidden');
  },

  async load() {
    document.querySelectorAll('#atabs button').forEach((b) => b.onclick = () => this.showTab(b.dataset.tab));
    window.onhashchange = () => this.showTab(location.hash.slice(1));
    this.showTab(location.hash.slice(1) || 'apercu');

    document.querySelectorAll('form.cfg').forEach((f) => {
      f.onsubmit = (e) => { e.preventDefault(); this.saveConfig(f); };
      f.oninput = () => this.dirty(f, true);
    });
    window.onbeforeunload = () => (document.querySelector('form.cfg.dirty') ? true : undefined);
    $('cfg_dhcp').onchange = () => $('static_ip').classList.toggle('hidden', $('cfg_dhcp').checked);
    $('f_index').onsubmit = (e) => { e.preventDefault(); this.setIndex(); };
    $('new_index').oninput = () => this.previewIndex();
    $('b_ack').onclick = () => this.ackLeak();
    $('b_ota').onclick = () => this.ota();
    $('b_reboot').onclick = () => this.reboot();
    $('b_diag').onclick = () => this.diag();
    $('b_sd_format').onclick = () => this.sdFormat();
    $('b_sd_remount').onclick = () => this.sdRemount();
    $('b_rescan').onclick = () => this.loadAnomalies(true);
    $('b_mqtt_test').onclick = () => this.mqttTest();
    $('b_mqtt_ca').onclick = () => this.mqttCa();
    api('/api/admin/mqtt/ca').then((r) => { $('mqtt_ca').value = r.pem; }).catch(() => {});
    $('b_export').onclick = () => this.exportCsv();
    $('exp_quick').querySelectorAll('[data-q]').forEach((a) => a.onclick = (e) => { e.preventDefault(); this.exportRange(a.dataset.q); });
    this.exportRange('month');
    $('b_restore').onclick = () => this.restore();
    $('b_wizard').onclick = () => { $('admin').classList.add('hidden'); Wizard.start(); };
    renderWiring();
    this.cCpu = new Chart($('c_cpu'));
    await this.loadConfig();
    this.refreshLive();
    this.diag();
    this.system();
    setInterval(() => { this.refreshLive(); this.system(); }, 2000);
    setInterval(() => this.diag(), 15000);
  },

  /* ---------------------------------------------------------- settings forms */
  dirty(f, on) {
    f.classList.toggle('dirty', on);
    const b = f.querySelector('.save button');
    b.disabled = !on;
    if (on) this.msg(f.querySelector('.save .msg'), 'Modifications non enregistrées');
  },

  fill(f) {
    for (const el of f.elements) {
      if (!el.name) continue;
      if (X10[el.name]) { if (this.cfg[X10[el.name]] !== undefined) el.value = this.cfg[X10[el.name]] / 10; continue; }
      if (el.name === 'mqtt_pass') { el.value = ''; continue; }
      const v = this.cfg[el.name];
      if (v === undefined) continue;
      if (el.type === 'checkbox') el.checked = v; else el.value = v;
    }
  },

  async loadConfig() {
    this.cfg = await api('/api/admin/config');
    document.querySelectorAll('form.cfg').forEach((f) => { this.fill(f); this.dirty(f, false); this.msg(f.querySelector('.save .msg'), ''); });
    $('mqtt_pass').placeholder = this.cfg.mqtt_pass_set ? '•••••• (inchangé si vide)' : 'aucun';
    $('static_ip').classList.toggle('hidden', !!this.cfg.dhcp);
  },

  async saveConfig(f) {
    const out = {};
    for (const el of f.elements) {
      if (!el.name) continue;
      if (X10[el.name]) { out[X10[el.name]] = Math.round(parseFloat(el.value || 0) * 10); continue; }
      if (el.type === 'checkbox') out[el.name] = el.checked;
      else if (el.type === 'number' || el.dataset.num) out[el.name] = Number(el.value);
      else out[el.name] = el.value;
    }
    const m = f.querySelector('.save .msg');
    if (out.frost_alarm_x10 > out.frost_warn_x10) return this.msg(m, 'Le seuil d\'alarme doit être inférieur ou égal au seuil d\'avertissement', false);
    try {
      const r = await postJSON('/api/admin/config', out);
      this.cfg = await api('/api/admin/config');
      this.fill(f);
      this.dirty(f, false);
      this.msg(m, r.reboot_required ? 'Enregistré – redémarrez le module pour appliquer les réglages réseau' : 'Enregistré ✓', true);
    } catch (e) {
      this.msg(m, 'Valeur invalide : ' + e.message, false);
    }
  },

  /* ---------------------------------------------------------- live state, badges, overview */
  async refreshLive() {
    let d;
    try { d = await api('/api/live'); } catch (e) { return; }
    this.live = d;
    const w = d.water, a = d.alarms, l = d.linky;
    $('w_index').textContent = m3(w.index_l);
    $('w_info').innerHTML = `${fmt0.format(w.pulses_boot)} impulsions depuis le démarrage · ${fmt0.format(w.rejected)} rejetées ` +
      '<span class="tip" tabindex="0" data-tip="Impulsions trop rapprochées, filtrées comme parasites. Un nombre qui augmente régulièrement indique un problème de câblage ou d\'antiparasitage.">i</span>';
    const why = {continuous: 'débit continu', night: 'consommation nocturne', absence: 'mode absence'};
    $('leak_state').innerHTML = a.leak
      ? `<span class="pill bad">ALARME</span> ${a.leak_reasons.map((r) => why[r] || r).join(', ')}`
      : '<span class="pill ok">Aucune fuite détectée</span>';
    $('b_ack').disabled = !a.leak;
    $('temp_state').innerHTML = w.temp_c === undefined ? '<span class="pill off">Sonde désactivée</span>'
      : a.temp_lost ? '<span class="pill bad">Sonde muette</span> vérifiez le câble et la résistance de 2,2 kΩ'
      : w.temp_c === null ? '<span class="pill warn">En attente de la sonde</span>'
      : `<span class="big">${fmt1.format(w.temp_c)}<span class="unit">°C</span></span> <span class="pill ${['ok', 'warn', 'bad'][a.frost || 0]}">${['Pas de risque', 'Froid', 'Risque de gel'][a.frost || 0]}</span>`;
    this.previewIndex();

    this.badge('bd_eau', a.leak || a.tamper || a.frost || a.temp_lost ? '!' : '', a.leak || a.tamper || a.frost === 2 ? 'bad' : 'warn');
    this.badge('bd_linky', a.tic_lost ? '!' : '', 'bad');
    this.badge('bd_donnees', a.anomalies ? String(a.anomalies) : '', 'warn');

    const st = (tab, title, pill, cls, sub) =>
      `<a class="card tile stat" href="#${tab}"><div class="label">${title}</div><div><span class="pill ${cls}">${pill}</span></div><div class="sub">${sub}</div></a>`;
    const mq = this.diagData ? this.diagData.mqtt_connected : undefined;
    const sd = this.sd;
    $('status').innerHTML = [
      st('linky', 'Linky', a.tic_lost ? 'Perdu' : l && l.papp !== undefined ? 'Reçu' : 'En attente', a.tic_lost ? 'bad' : l && l.papp !== undefined ? 'ok' : 'warn',
         l && l.papp !== undefined ? `${fmt0.format(l.papp)} VA · ${l.periode || l.ptec || ''}` : 'aucune trame valide'),
      st('eau', 'Eau', a.leak ? 'Fuite ?' : a.tamper ? 'Alarme IZAR' : a.frost === 2 ? 'Risque de gel' : a.temp_lost ? 'Sonde muette' : a.frost ? 'Froid' : 'OK',
         a.leak || a.tamper || a.frost === 2 ? 'bad' : a.temp_lost || a.frost ? 'warn' : 'ok',
         `${m3(w.index_l)} m³ · ${fmt1.format(w.flow_lpm || 0)} L/min` + (typeof w.temp_c === 'number' ? ` · ${fmt1.format(w.temp_c)} °C` : '')),
      st('donnees', 'Historique', a.anomalies ? `${a.anomalies} à vérifier` : 'Cohérent', a.anomalies ? 'warn' : 'ok',
         a.anomalies ? 'valeurs aberrantes détectées' : 'aucune valeur aberrante'),
      st('donnees', 'Carte microSD', sd ? {mounted: 'OK', absent: 'Absente', no_fs: 'À formater', error: 'Erreur'}[sd.state] : '…',
         sd ? {mounted: 'ok', absent: 'off', no_fs: 'warn', error: 'bad'}[sd.state] : 'off', sd && sd.state === 'mounted' ? `${fmtBytes(sd.total - sd.used)} libres` : 'archive longue durée'),
      st('reseau', 'MQTT', mq === undefined ? '…' : !this.cfg.mqtt_enabled ? 'Désactivé' : mq ? 'Connecté' : 'Déconnecté',
         !this.cfg.mqtt_enabled ? 'off' : mq ? 'ok' : 'bad', esc(this.cfg.mqtt_enabled ? this.cfg.mqtt_uri || 'broker non défini' : 'publication arrêtée')),
      st('maint', 'Module', this.diagData && this.diagData.time_valid ? 'À l\'heure' : 'Heure inconnue', this.diagData && this.diagData.time_valid ? 'ok' : 'warn',
         this.diagData ? `v${this.diagData.version} · ${this.diagData.ip}` : ''),
    ].join('');
  },

  /* ---------------------------------------------------------- MQTT test, export, backup */
  async mqttCa() {
    try {
      await postJSON('/api/admin/mqtt/ca', {pem: $('mqtt_ca').value.trim() ? $('mqtt_ca').value.trim() + '\n' : ''});
      this.msg('m_mqtt_ca', $('mqtt_ca').value.trim() ? 'Autorité enregistrée' : 'Autorité enlevée', true);
    } catch (e) { this.msg('m_mqtt_ca', e.message, false); }
  },

  async mqttTest() {
    const f = $('b_mqtt_test').form;
    const v = (n) => f.elements[n].value;
    this.msg('m_mqtt_test', 'Connexion au broker…');
    $('b_mqtt_test').disabled = true;
    try {
      const r = await postJSON('/api/admin/mqtt/test', {uri: v('mqtt_uri'), user: v('mqtt_user'), pass: v('mqtt_pass')});
      this.msg('m_mqtt_test', (r.ok ? '✓ ' : '✗ ') + r.message, r.ok);
    } catch (e) { this.msg('m_mqtt_test', e.message, false); }
    $('b_mqtt_test').disabled = false;
  },

  exportRange(q) {
    const now = new Date(), Y = now.getFullYear(), M = now.getMonth();
    const iso = (d) => `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
    const r = {month: [new Date(Y, M, 1), now], lastmonth: [new Date(Y, M - 1, 1), new Date(Y, M, 0)],
               year: [new Date(Y, 0, 1), now], lastyear: [new Date(Y - 1, 0, 1), new Date(Y - 1, 11, 31)],
               all: [null, now]}[q];
    $('exp_from').value = r[0] ? iso(r[0]) : '';
    $('exp_to').value = iso(r[1]);
  },

  exportCsv() {
    const p = (v, end) => {
      if (!v) return end ? 4294967295 : 0;
      const [y, m, d] = v.split('-').map(Number);
      return new Date(y, m - 1, d + (end ? 1 : 0)).getTime() / 1000;   /* local midnight; "to" is inclusive */
    };
    location.href = `/api/admin/export.csv?res=${$('exp_res').value}&from=${p($('exp_from').value)}&to=${p($('exp_to').value, true)}`;
  },

  async restore() {
    const f = $('restore_file').files[0];
    if (!f) return this.msg('m_restore', 'Choisissez un fichier de sauvegarde', false);
    let b;
    try { b = JSON.parse(await f.text()); } catch (e) { return this.msg('m_restore', 'Fichier illisible', false); }
    if (b.format !== 'esphome-backup') return this.msg('m_restore', 'Ce n\'est pas une sauvegarde ESPhome', false);
    const when = b.created ? new Date(b.created * 1000).toLocaleString('fr-FR') : 'date inconnue';
    if (!confirm(`Restaurer la sauvegarde du ${when} ?\nRéglages actuels remplacés, ${(b.corrections || []).length} correction(s) réappliquée(s).\nLes mots de passe et l'index d'eau ne sont pas modifiés.`)) return;
    try {
      const r = await postJSON('/api/admin/restore', b);
      this.msg('m_restore', `Restauré ✓ (${r.corrections} correction(s))` + (r.reboot_required ? ' – redémarrez pour les réglages réseau' : ''), true);
      await this.loadConfig();
    } catch (e) { this.msg('m_restore', e.message, false); }
  },

  /* ---------------------------------------------------------- water index */
  previewIndex() {
    const v = parseFloat($('new_index').value);
    if (!this.live || !(v >= 0)) { $('idx_preview').textContent = ''; return; }
    const d = Math.round(v * 1000) - this.live.water.index_l;
    const big = Math.abs(d) > 10000;
    $('idx_preview').innerHTML = `Écart avec l'index actuel : <b class="${big ? 'err' : ''}">${d >= 0 ? '+' : ''}${fmt3.format(d / 1000)} m³</b>` +
      (big ? ' – vérifiez la virgule' : '');
  },

  async setIndex(confirmed) {
    const v = parseFloat($('new_index').value);
    if (!(v >= 0)) return this.msg('m_index', 'Valeur invalide', false);
    if (!confirmed && !confirm(`Remplacer l'index par ${fmt3.format(v)} m³ ?`)) return;
    try {
      await postJSON('/api/admin/water/index', {liters: Math.round(v * 1000), confirm: !!confirmed});
      this.msg('m_index', 'Index corrigé ✓', true);
      $('new_index').value = '';
      this.refreshLive();
      this.loadLog();
    } catch (e) {
      if (e.status === 409 && e.body) {
        const d = e.body.delta_l / 1000;
        let txt = `Attention : l'index changerait de ${d >= 0 ? '+' : ''}${fmt3.format(d)} m³ (actuel ${m3(e.body.current_l)} m³).`;
        for (const k of [1000, 0.001]) {          /* a misplaced decimal point? */
          const alt = v * k;
          if (Math.abs(alt * 1000 - e.body.current_l) <= 10000) txt += `\nVouliez-vous saisir ${fmt3.format(alt)} m³ ?`;
        }
        if (confirm(txt + '\n\nConfirmer quand même cette valeur ?')) return this.setIndex(true);
        this.msg('m_index', 'Correction annulée', false);
      } else this.msg('m_index', e.message, false);
    }
  },

  async loadLog() {
    let log;
    try { log = await api('/api/admin/water/log'); } catch (e) { return; }
    $('w_log').innerHTML = '<tr><th>Date</th><th>Ancien (m³)</th><th>Nouveau (m³)</th><th>Écart</th><th></th></tr>' +
      (log.length ? log.map((e, i) => {
        const d = e.new_l - e.old_l, big = Math.abs(d) > 10000 && e.old_l >= 10000;  /* not the initial setup */
        return `<tr${big ? ' class="suspect"' : ''}><td>${e.ts ? dt(e.ts) : '(heure inconnue)'}</td><td>${m3(e.old_l)}</td><td>${m3(e.new_l)}</td>` +
          `<td>${d >= 0 ? '+' : ''}${m3(d)}</td><td>${big && i === 0 ? `<button class="btn small" data-undo="${d}">Annuler</button>` : ''}</td></tr>`;
      }).join('') : '<tr><td colspan="5">Aucune correction</td></tr>');
    $('w_log').querySelectorAll('[data-undo]').forEach((b) => b.onclick = async () => {
      const d = Number(b.dataset.undo), target = this.live.water.index_l - d;
      if (!confirm(`Annuler cette correction de ${m3(d)} m³ ?\nL'index reviendra à ${m3(target)} m³ (consommation depuis incluse).`)) return;
      try {
        await postJSON('/api/admin/water/index', {liters: target, confirm: true});
        this.refreshLive();
        this.loadLog();
      } catch (e) { alert(e.message); }
    });
    if (log.some((e, i) => i === 0 && e.old_l >= 10000 && Math.abs(e.new_l - e.old_l) > 10000)) $('w_log').closest('details').open = true;
  },

  async ackLeak() {
    try { await postJSON('/api/admin/leak/ack'); this.msg('m_ack', 'Acquittée', true); } catch (e) { this.msg('m_ack', e.message, false); }
    setTimeout(() => this.refreshLive(), 1500);
  },

  /* ---------------------------------------------------------- aberrant values */
  async loadAnomalies(rescan) {
    if (rescan) this.msg('m_anom', 'Analyse de l\'historique…');
    let d;
    try { d = await api('/api/admin/anomalies' + (rescan ? '?rescan=1' : '')); } catch (e) { return this.msg('m_anom', e.message, false); }
    if (rescan) this.msg('m_anom', 'Analyse terminée', true);
    const RES = {min: 'minute', hour: 'heure', day: 'jour'};
    const period = (a) => a.res === 'day' ? dt(a.t0, {weekday: 'short', day: '2-digit', month: 'short', year: 'numeric'})
      : a.res === 'hour' ? `${dt(a.t0, {weekday: 'short', day: '2-digit', month: 'short', year: 'numeric'})}, ${new Date(a.t0 * 1000).getHours()} h`
      : dt(a.t0);
    const val = (k, v) => k === 'water' ? (v >= 10000 ? `${fmt1.format(v / 1000)} m³` : `${fmt0.format(v)} L`) : `${fmt1.format(v / 1000)} kWh`;
    $('anomalies').innerHTML = d.anomalies.length
      ? '<table><tr><th>Période</th><th>Compteur</th><th>Enregistré</th><th>Maximum possible</th><th>Proposé</th><th></th></tr>' +
        d.anomalies.map((a, i) => `<tr><td>${period(a)} <small class="sub">(${RES[a.res]})</small></td>` +
          `<td>${a.kind === 'water' ? '💧 Eau' : '⚡ Électricité'}</td><td class="err"><b>${val(a.kind, a.value)}</b></td>` +
          `<td>${val(a.kind, a.limit)}</td><td>${val(a.kind, a.proposed)}</td>` +
          `<td class="actions"><button class="btn small primary" data-fix="${i}">Corriger</button>` +
          `<button class="btn small" data-keep="${i}" title="La valeur est juste : ne plus la signaler">Garder</button></td></tr>`).join('') + '</table>'
      : '<p><span class="pill ok">Aucune valeur aberrante</span> dans l\'historique.</p>';
    const send = async (a, ignore) => {
      try {
        await postJSON('/api/admin/anomalies/fix', {t0: a.t0, t1: a.t1, kind: a.kind, res: a.res, amount: a.value - a.proposed, ignore});
        this.loadAnomalies();
        this.refreshLive();
      } catch (e) { this.msg('m_anom', e.message, false); }
    };
    $('anomalies').querySelectorAll('[data-fix]').forEach((b) => b.onclick = () => {
      const a = d.anomalies[b.dataset.fix];
      if (confirm(`Remplacer ${val(a.kind, a.value)} par ${val(a.kind, a.proposed)} (${period(a)}) ?\nLes totaux de l'heure, du jour, du mois et de l'année seront corrigés. Annulable.`)) send(a, false);
    });
    $('anomalies').querySelectorAll('[data-keep]').forEach((b) => b.onclick = () => send(d.anomalies[b.dataset.keep], true));

    $('linky_events').innerHTML = d.linky_events.length
      ? '<div class="notice"><b>Saut d\'index Linky détecté</b> <span class="tip" tabindex="0" data-tip="Les index ont changé brutalement de façon durable (compteur remplacé, remise à zéro par Enedis…). Le saut n\'a pas été compté comme consommation.">i</span><ul>' +
        d.linky_events.map((e) => `<li>${dt(e.ts)} : ${fmt3.format(e.from_wh / 1000)} → ${fmt3.format(e.to_wh / 1000)} kWh</li>`).join('') +
        '</ul><button class="btn small" id="b_levt">J\'ai compris</button></div>' : '';
    if ($('b_levt')) $('b_levt').onclick = async () => { await postJSON('/api/admin/anomalies/linky_clear'); this.loadAnomalies(); };
    if (d.tic_index_rejected) {
      $('linky_events').innerHTML += `<p class="sub">${fmt0.format(d.tic_index_rejected)} trame(s) Linky avec un index incohérent ignorée(s) depuis le démarrage ` +
        '<span class="tip" tabindex="0" data-tip="Le contrôle de la TIC ne détecte pas toutes les erreurs de transmission. Ces trames ont été écartées avant d\'atteindre l\'historique.">i</span></p>';
    }

    $('fixes_box').classList.toggle('hidden', !d.fixes.length);
    $('fixes').innerHTML = '<table><tr><th>Période</th><th>Compteur</th><th>Action</th><th></th></tr>' +
      d.fixes.map((f, i) => `<tr><td>${period(f)}</td><td>${f.kind === 'water' ? 'Eau' : 'Électricité'}</td>` +
        `<td>${f.ignored ? 'Valeur conservée' : '− ' + val(f.kind, f.amount)}</td><td><button class="btn small" data-undo="${i}">Annuler</button></td></tr>`).join('') + '</table>';
    $('fixes').querySelectorAll('[data-undo]').forEach((b) => b.onclick = async () => {
      const f = d.fixes[b.dataset.undo];
      try { await postJSON('/api/admin/anomalies/undo', {t0: f.t0, kind: f.kind}); this.loadAnomalies(); this.refreshLive(); } catch (e) { this.msg('m_anom', e.message, false); }
    });
  },

  ota() {
    const f = $('ota_file').files[0];
    if (!f) return this.msg('m_ota', 'Choisissez un fichier .bin', false);
    const xhr = new XMLHttpRequest();
    const prog = $('ota_prog');
    prog.classList.remove('hidden');
    $('b_ota').disabled = true;
    xhr.upload.onprogress = (e) => { if (e.lengthComputable) prog.value = (100 * e.loaded) / e.total; };
    xhr.onload = () => {
      $('b_ota').disabled = false;
      if (xhr.status === 200) {
        this.msg('m_ota', 'Mise à jour installée, redémarrage…', true);
        setTimeout(() => location.reload(), 15000);
      } else {
        let m = xhr.statusText;
        try { m = JSON.parse(xhr.responseText).error; } catch (e) { /* keep */ }
        this.msg('m_ota', 'Échec : ' + m, false);
      }
    };
    xhr.onerror = () => { $('b_ota').disabled = false; this.msg('m_ota', 'Erreur réseau', false); };
    xhr.open('POST', '/api/admin/ota');
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');
    xhr.send(f);
    this.msg('m_ota', 'Envoi…');
  },

  /* ---------------------------------------------------------- system dashboard */
  gauge(label, used, total, sub, color) {
    const pct = total > 0 ? Math.min(100, (100 * used) / total) : 0;
    const c = color || (pct < 70 ? cssVar('--ok') : pct < 90 ? cssVar('--warn') : cssVar('--bad'));
    const r = 44, len = 2 * Math.PI * r, dash = (len * pct) / 100;
    return `<div class="card gauge"><svg viewBox="0 0 110 110">
      <circle cx="55" cy="55" r="${r}" fill="none" stroke="${cssVar('--line')}" stroke-width="11"/>
      <circle cx="55" cy="55" r="${r}" fill="none" stroke="${c}" stroke-width="11" stroke-linecap="round"
        stroke-dasharray="${dash} ${len}" transform="rotate(-90 55 55)"/>
      <text x="55" y="61" text-anchor="middle" font-size="20" font-weight="650" fill="${cssVar('--fg')}">${total > 0 ? fmt0.format(pct) + '%' : '–'}</text>
      </svg><div class="g-label">${label}</div><div class="g-sub">${sub}</div></div>`;
  },

  async system() {
    let d;
    try { d = await api('/api/admin/system'); } catch (e) { return; }
    const last = (a) => (a && a.length ? a[a.length - 1] : 0);
    const c0 = last(d.cpu.core0), c1 = last(d.cpu.core1);
    const g = [
      this.gauge('Cœur 0 · réseau/UI', c0, 100, `${fmt1.format(c0)} % de charge`, cssVar('--elec')),
      this.gauge('Cœur 1 · comptage', c1, 100, `${fmt1.format(c1)} % de charge`, cssVar('--water')),
      this.gauge('RAM interne', d.ram.used, d.ram.total, `${fmtBytes(d.ram.used)} / ${fmtBytes(d.ram.total)}`),
      this.gauge('PSRAM', d.psram.used, d.psram.total, `${fmtBytes(d.psram.used)} / ${fmtBytes(d.psram.total)}`),
      this.gauge('Flash historique', d.flash_history.used, d.flash_history.total,
                 `${fmtBytes(d.flash_history.used)} / ${fmtBytes(d.flash_history.total)}`),
    ];
    if (d.firmware) g.push(this.gauge('Firmware', d.firmware.used, d.firmware.total,
                                      `${fmtBytes(d.firmware.used)} / ${fmtBytes(d.firmware.total)}`));
    g.push(d.sd.state === 'mounted'
      ? this.gauge('Carte microSD', d.sd.used, d.sd.total, `${fmtBytes(d.sd.used)} / ${fmtBytes(d.sd.total)}`)
      : this.gauge('Carte microSD', 0, 0, {absent: 'absente', no_fs: 'à formater', error: 'en erreur'}[d.sd.state]));
    $('gauges').innerHTML = g.join('');

    /* core load over the last 2 minutes */
    const n = d.cpu.core0.length, per = d.cpu.period_s;
    const xs = d.cpu.core0.map((_, i) => (i - n + 1) * per);
    const series = [{name: 'Cœur 0 (réseau, interface, MQTT, stockage)', color: cssVar('--elec'), type: 'line', data: d.cpu.core0},
                    {name: 'Cœur 1 (Linky, eau)', color: cssVar('--water'), type: 'line', data: d.cpu.core1}];
    this.cCpu.draw({x: xs, series, ymax: 100, fmtX: (s) => (s === 0 ? 'maintenant' : `${s} s`),
                    tipX: (s) => (s === 0 ? 'maintenant' : `il y a ${-s} s`),
                    fmtY: (v) => fmt0.format(v) + ' %', fmtTip: (v) => fmt1.format(v) + ' %'});
    legend($('t_cpu'), series);

    /* history rings */
    const rn = {min: 'Minutes', hour: 'Heures', day: 'Jours'};
    const span = {min: 60, hour: 3600, day: 86400};
    $('rings').innerHTML = d.rings.map((r) => {
      const pct = (100 * r.count) / r.capacity;
      const yrs = (r.capacity * span[r.ring]) / (365 * 86400);
      const cap = yrs >= 1 ? `${fmt0.format(yrs)} ans` : `${fmt0.format(yrs * 365)} jours`;
      return `<div class="barrow"><span>${rn[r.ring]}</span><div class="bar"><div style="width:${Math.max(pct, 0.5)}%"></div></div>` +
             `<span>${fmt0.format(r.count)} / ${fmt0.format(r.capacity)} · ${cap}</span></div>`;
    }).join('');

    /* tasks */
    d.tasks.sort((a, b) => (a.core - b.core) || (b.cpu_pct - a.cpu_pct));
    $('tasks').innerHTML = '<tr><th>Tâche</th><th>Cœur</th><th>Priorité</th><th style="width:40%">Charge</th><th>Pile libre</th></tr>' +
      d.tasks.map((t) => `<tr><td>${t.name}</td><td>${t.core < 0 ? '–' : t.core}</td><td>${t.prio}</td>` +
        `<td><div class="barrow" style="grid-template-columns:1fr 60px;margin:0"><div class="bar"><div style="width:${Math.min(100, t.cpu_pct)}%;` +
        `background:${t.core === 1 ? cssVar('--water') : cssVar('--elec')}"></div></div><span>${fmt1.format(t.cpu_pct)} %</span></div></td>` +
        `<td>${fmt0.format(t.stack_free)}</td></tr>`).join('');

    this.sd = d.sd;
    this.renderSd(d.sd);
  },

  renderSd(sd) {
    const pill = {mounted: ['ok', 'Montée'], absent: ['off', 'Absente'], no_fs: ['warn', 'Non formatée (exFAT ?)'],
                  error: ['bad', 'Erreur d\'écriture']}[sd.state];
    let txt = `<span class="pill ${pill[0]}">${pill[1]}</span> `;
    if (sd.state === 'mounted') txt += `${fmtBytes(sd.total - sd.used)} libres sur ${fmtBytes(sd.total)} · test d'écriture ${sd.write_ok ? 'OK' : 'en échec'}`;
    else if (sd.state === 'no_fs') txt += 'La carte répond mais n\'est pas en FAT32 : formatez-la.';
    else if (sd.state === 'absent') txt += 'Insérez une carte : elle sera détectée sous 5 minutes, ou cliquez « Redétecter ».';
    $('sd_state').innerHTML = txt;
    const rn = ['Minutes', 'Heures', 'Jours'];
    $('sd_sync').innerHTML = sd.state !== 'mounted' ? '' : '<table><tr><th>Archive</th><th>Copié jusqu\'au</th><th>Restant</th></tr>' +
      rn.map((n, i) => `<tr><td>${n}</td><td>${sd.exported_ts[i] ? new Date(sd.exported_ts[i] * 1000).toLocaleString('fr-FR') : '—'}</td>` +
        `<td>${sd.pending[i] ? fmt0.format(sd.pending[i]) + ' enregistrements' : '<span class="pill ok">à jour</span>'}</td></tr>`).join('') + '</table>';
    $('b_sd_format').disabled = sd.state === 'absent' || sd.busy;
  },

  async sdFormat() {
    const w = prompt('Le formatage EFFACE tout le contenu de la carte.\nL\'archive sera ensuite recopiée depuis la mémoire flash.\n\nTapez FORMATER pour confirmer :');
    if (w !== 'FORMATER') return;
    this.msg('m_sd', 'Formatage en cours (peut prendre jusqu\'à une minute)…');
    try {
      await postJSON('/api/admin/sd/format', {confirm: 'FORMATER'});
      this.msg('m_sd', 'Carte formatée', true);
    } catch (e) { this.msg('m_sd', 'Échec : ' + e.message, false); }
    this.system();
  },

  async sdRemount() {
    this.msg('m_sd', 'Détection…');
    try { await postJSON('/api/admin/sd/remount'); this.msg('m_sd', ''); } catch (e) { this.msg('m_sd', e.message, false); }
    this.system();
  },

  async reboot() {
    if (!confirm('Redémarrer le module ?')) return;
    await postJSON('/api/admin/reboot');
    $('diag').textContent = 'Redémarrage…';
    setTimeout(() => location.reload(), 10000);
  },

  async diag() {
    let d;
    try { d = await api('/api/admin/diag'); } catch (e) { return; }
    this.diagData = d;
    if (d.pins) renderWiring(d.pins, d.board);
    const up = d.uptime_s;
    const upTxt = `${Math.floor(up / 86400)} j ${Math.floor((up % 86400) / 3600)} h ${Math.floor((up % 3600) / 60)} min`;
    $('fw_version').textContent = `Version installée : ${d.version} (${d.build}), partition ${d.partition}`;
    $('mqtt_state').textContent = !this.cfg || !this.cfg.mqtt_enabled ? 'désactivé' : d.mqtt_connected ? 'connecté' : 'déconnecté';
    $('mqtt_state').className = 'pill ' + (!this.cfg || !this.cfg.mqtt_enabled ? 'off' : d.mqtt_connected ? 'ok' : 'bad');
    const t = d.tic, tot = t.frames_ok + t.frames_bad;
    const lk = this.live && this.live.linky;
    $('tic_stats').innerHTML = (lk ? `<p>Mode <b>${lk.mode === 'standard' ? 'standard (9600 bauds)' : 'historique (1200 bauds)'}</b>` +
      (this.cfg.tic_mode === 0 ? ' <span class="sub">– détecté automatiquement</span>' : '') +
      (lk.offre ? ` · offre « ${esc(lk.offre)} »` : '') + '</p>' : '') + '<table>' + [
      ['Trames correctes', fmt0.format(t.frames_ok) + (tot ? ` (${fmt1.format((100 * t.frames_ok) / tot)} %)` : ''),
       'Trames dont tous les groupes ont un checksum valide.'],
      ['Trames avec erreurs', fmt0.format(t.frames_bad), 'Au moins un groupe invalide : les autres groupes de la trame sont quand même utilisés.'],
      ['Trames interrompues', fmt0.format(t.frames_aborted), 'Trame coupée (EOT) ou incomplète.'],
      ['Groupes valides / invalides', `${fmt0.format(t.groups_ok)} / ${fmt0.format(t.groups_bad)}`, 'Un taux d\'invalides élevé indique un problème de câblage ou de polarité.'],
      ['Index incohérents ignorés', fmt0.format(t.index_rejected || 0), 'Index qui reculent ou progressent plus vite que la puissance souscrite ne le permet : erreur de transmission non détectée par le checksum.'],
    ].map(([k, v, tip]) => `<tr><td>${k} <span class="tip" tabindex="0" data-tip="${esc(tip)}">i</span></td><td>${v}</td></tr>`).join('') + '</table>';
    const kv = [
      ['Carte', `${d.board || 'ESP32-P4-ETH'}, plaque v${d.plaque || 1}`],
      ['Version', `${d.version} (IDF ${d.idf}, ${d.build}) – partition ${d.partition}`],
      ['Réseau', `${d.ip} · ${d.mac}`], ['En service depuis', `${upTxt} (${RESET[d.reset_reason] || 'redémarrage inconnu'})`],
      ['Heure synchronisée', d.time_valid ? 'oui' : 'non'], ['MQTT', d.mqtt_connected ? 'connecté' : 'déconnecté'],
      ['RAM interne libre (minimum atteint)', `${fmtBytes(d.heap_internal_free)} (${fmtBytes(d.heap_internal_min)})`],
      ['Impulsions eau', `${d.water.pulses_boot} acceptées, ${d.water.rejected} rejetées`],
    ];
    if (d.rolled_back) kv.push(['Mise à jour annulée', `la version ${esc(d.rolled_back)} n'a pas fonctionné, la précédente a été remise`]);
    const c = d.crash;
    $('crash').classList.toggle('hidden', !c);
    if (c) {
      $('crash').innerHTML = `<h3 style="margin-top:16px">Dernier plantage</h3><p>Tâche en cours : <b>${esc(c.task)}</b>, adresse 0x${c.pc.toString(16)}` +
        `${c.reason ? '<br>' + esc(c.reason).replace(/\n/g, '<br>') : ''}<br><span class="sub">firmware ${esc(c.elf)}</span></p>` +
        '<p><a class="btn" href="/api/admin/crash" download>⤓ Télécharger le rapport</a> <button type="button" class="btn" id="b_crash">Effacer</button></p>' +
        '<p class="sub">Le rapport contient une copie de la mémoire, donc peut-être des mots de passe : ne le publiez pas.</p>';
      $('b_crash').onclick = async () => { await postJSON('/api/admin/crash/clear'); this.diag(); };
    }
    $('diag').innerHTML = '<table>' + kv.map(([k, v]) => `<tr><td>${k}</td><td>${v}</td></tr>`).join('') + '</table>';
  },
};

/* ------------------------------------------------------------ first-boot wizard */
const Wizard = {
  step: 0,
  N: 4,

  async start() {
    $('admin').classList.add('hidden');
    $('wizard').classList.remove('hidden');
    const c = Admin.cfg;
    $('wz_tic').value = c.tic_mode;
    $('wz_mqtt').checked = c.mqtt_enabled;
    $('wz_uri').value = c.mqtt_uri;
    $('wz_user').value = c.mqtt_user;
    $('wz_pass').placeholder = c.mqtt_pass_set ? '•••••• (inchangé si vide)' : '';
    $('wz_ha').checked = c.ha_discovery;
    $('wz_mqtt').onchange = () => $('wz_mqtt_box').classList.toggle('hidden', !$('wz_mqtt').checked);
    $('wz_mqtt').onchange();
    $('wz_next').onclick = () => this.next();
    $('wz_prev').onclick = () => this.show(this.step - 1);
    $('wz_skip').onclick = () => this.finish(true);
    $('wz_test').onclick = async () => {
      Admin.msg('wz_test_msg', 'Connexion au broker…');
      try {
        const r = await postJSON('/api/admin/mqtt/test', {uri: $('wz_uri').value, user: $('wz_user').value, pass: $('wz_pass').value});
        Admin.msg('wz_test_msg', (r.ok ? '✓ ' : '✗ ') + r.message, r.ok);
      } catch (e) { Admin.msg('wz_test_msg', e.message, false); }
    };
    try {
      const d = await api('/api/live');
      $('wz_index_cur').textContent = `Index actuel du module : ${fmt3.format(d.water.index_l / 1000)} m³`;
      $('wz_tic_state').textContent = d.linky && d.linky.papp !== undefined
        ? `✓ Linky reçu en mode ${d.linky.mode} (${fmt0.format(d.linky.papp)} VA)`
        : 'Aucune trame Linky reçue pour l\'instant : vérifiez le câblage du shield, le mode automatique trouvera la bonne vitesse.';
    } catch (e) { /* ignore */ }
    this.show(0);
  },

  show(i) {
    this.step = Math.max(0, Math.min(this.N - 1, i));
    document.querySelectorAll('#wizard section[data-step]').forEach((s) => s.classList.toggle('hidden', Number(s.dataset.step) !== this.step));
    document.querySelectorAll('#wizard .steps span').forEach((s, k) => s.classList.toggle('done', k <= this.step));
    $('wz_prev').classList.toggle('hidden', this.step === 0);
    $('wz_skip').classList.toggle('hidden', this.step === this.N - 1);
    $('wz_next').textContent = this.step === this.N - 1 ? 'Terminer ✓' : 'Suivant →';
    Admin.msg('wz_msg', '');
    if (this.step === this.N - 1) {
      const v = parseFloat($('wz_index').value);
      $('wz_summary').innerHTML = [
        v >= 0 ? `Index d'eau : <b>${fmt3.format(v)} m³</b>` : 'Index d\'eau : inchangé',
        `Linky : mode <b>${$('wz_tic').selectedOptions[0].text.toLowerCase()}</b>`,
        $('wz_mqtt').checked ? `MQTT : <b>${esc($('wz_uri').value)}</b>${$('wz_ha').checked ? ' + Home Assistant' : ''}` : 'MQTT : désactivé',
      ].join('<br>');
    }
  },

  async next() {
    if (this.step === 0) {
      const raw = $('wz_index').value;
      if (raw !== '') {
        const v = parseFloat(raw);
        if (!(v >= 0)) return Admin.msg('wz_msg', 'Index invalide', false);
      }
    }
    if (this.step === 2 && $('wz_mqtt').checked && !/^mqtts?:\/\/./.test($('wz_uri').value)) {
      return Admin.msg('wz_msg', 'Adresse du broker attendue sous la forme mqtt://adresse:1883', false);
    }
    if (this.step < this.N - 1) return this.show(this.step + 1);
    this.finish(false);
  },

  async finish(skipped) {
    try {
      if (!skipped) {
        const raw = $('wz_index').value;
        if (raw !== '') await postJSON('/api/admin/water/index', {liters: Math.round(parseFloat(raw) * 1000), confirm: true});
        const cfg = {tic_mode: Number($('wz_tic').value), mqtt_enabled: $('wz_mqtt').checked, ha_discovery: $('wz_ha').checked};
        if ($('wz_mqtt').checked) Object.assign(cfg, {mqtt_uri: $('wz_uri').value, mqtt_user: $('wz_user').value, mqtt_pass: $('wz_pass').value});
        await postJSON('/api/admin/config', cfg);
      }
      await postJSON('/api/admin/config', {setup_done: true});
    } catch (e) { return Admin.msg('wz_msg', 'Erreur : ' + e.message, false); }
    $('wz_pass').value = '';
    await Admin.enter();
    if (Admin.loaded) { await Admin.loadConfig(); Admin.refreshLive(); Admin.loadLog(); }
    Admin.showTab('apercu');
  },
};

Admin.init();
