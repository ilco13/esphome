'use strict';
/* Admin page: login, forced password change, settings, water index, OTA, diagnostics. */

const Admin = {
  cfg: null,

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
      $('admin').classList.remove('hidden');
      this.load();
    }
  },

  msg(id, text, ok) {
    const el = $(id);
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

  async load() {
    $('f_cfg').onsubmit = (e) => { e.preventDefault(); this.saveConfig(); };
    $('f_index').onsubmit = (e) => { e.preventDefault(); this.setIndex(); };
    $('b_ack').onclick = () => this.ackLeak();
    $('b_ota').onclick = () => this.ota();
    $('b_reboot').onclick = () => this.reboot();
    $('b_diag').onclick = () => this.diag();
    await this.loadConfig();
    this.refreshLive();
    this.loadLog();
    this.diag();
    setInterval(() => this.refreshLive(), 2000);
  },

  async loadConfig() {
    this.cfg = await api('/api/admin/config');
    for (const el of $('f_cfg').elements) {
      if (!el.name) continue;
      if (el.name === 'pulse_max_rate') { el.value = this.cfg.pulse_max_rate_x10 / 10; continue; }
      const v = this.cfg[el.name];
      if (v === undefined) continue;
      if (el.type === 'checkbox') el.checked = v; else el.value = v;
    }
    $('mqtt_pass_hint').textContent = this.cfg.mqtt_pass_set ? 'Défini – laisser vide pour ne pas changer' : 'Aucun';
  },

  async saveConfig() {
    const out = {};
    for (const el of $('f_cfg').elements) {
      if (!el.name) continue;
      if (el.name === 'pulse_max_rate') { out.pulse_max_rate_x10 = Math.round(parseFloat(el.value || 0) * 10); continue; }
      if (el.type === 'checkbox') out[el.name] = el.checked;
      else if (el.type === 'number') out[el.name] = Number(el.value);
      else out[el.name] = el.value;
    }
    try {
      const r = await postJSON('/api/admin/config', out);
      this.msg('m_cfg', r.reboot_required ? 'Enregistré – redémarrage nécessaire pour les réglages réseau' : 'Enregistré', true);
      await this.loadConfig();
    } catch (e) {
      this.msg('m_cfg', 'Valeur invalide : ' + e.message, false);
    }
  },

  async refreshLive() {
    try {
      const d = await api('/api/live');
      $('w_index').textContent = fmt3.format(d.water.index_l / 1000);
      $('w_info').textContent = `${d.water.pulses_boot} impulsions depuis le démarrage, ${d.water.rejected} rejetées (parasites)`;
      const why = {continuous: 'débit continu', night: 'consommation nocturne', absence: 'mode absence'};
      $('leak_state').textContent = d.alarms.leak
        ? 'ALARME : ' + d.alarms.leak_reasons.map((r) => why[r] || r).join(', ') : 'Aucune alarme de fuite';
      $('b_ack').disabled = !d.alarms.leak;
    } catch (e) { /* ignore */ }
  },

  async loadLog() {
    const log = await api('/api/admin/water/log');
    $('w_log').innerHTML = '<tr><th>Date</th><th>Ancien index (m³)</th><th>Nouvel index (m³)</th></tr>' +
      (log.length ? log.map((e) => `<tr><td>${e.ts ? new Date(e.ts * 1000).toLocaleString('fr-FR') : '(heure inconnue)'}</td>` +
        `<td>${fmt3.format(e.old_l / 1000)}</td><td>${fmt3.format(e.new_l / 1000)}</td></tr>`).join('')
        : '<tr><td colspan="3">Aucune correction</td></tr>');
  },

  async setIndex() {
    const m3 = parseFloat($('new_index').value);
    if (!(m3 >= 0)) return this.msg('m_index', 'Valeur invalide', false);
    if (!confirm(`Remplacer l'index par ${fmt3.format(m3)} m³ ?`)) return;
    try {
      await postJSON('/api/admin/water/index', {liters: Math.round(m3 * 1000)});
      this.msg('m_index', 'Index corrigé', true);
      $('new_index').value = '';
      this.refreshLive();
      this.loadLog();
    } catch (e) {
      this.msg('m_index', e.message, false);
    }
  },

  async ackLeak() {
    try { await postJSON('/api/admin/leak/ack'); this.msg('m_ack', 'Acquittée', true); } catch (e) { this.msg('m_ack', e.message, false); }
    setTimeout(() => this.refreshLive(), 1500);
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

  async reboot() {
    if (!confirm('Redémarrer le module ?')) return;
    await postJSON('/api/admin/reboot');
    $('diag').textContent = 'Redémarrage…';
    setTimeout(() => location.reload(), 10000);
  },

  async diag() {
    let d;
    try { d = await api('/api/admin/diag'); } catch (e) { return; }
    const up = d.uptime_s;
    const upTxt = `${Math.floor(up / 86400)} j ${Math.floor((up % 86400) / 3600)} h ${Math.floor((up % 3600) / 60)} min`;
    const kv = [
      ['Version', `${d.version} (IDF ${d.idf}, ${d.build}) – partition ${d.partition}`],
      ['Réseau', `${d.ip} · ${d.mac}`], ['En service depuis', upTxt],
      ['Heure synchronisée', d.time_valid ? 'oui' : 'non'], ['MQTT', d.mqtt_connected ? 'connecté' : 'déconnecté'],
      ['Carte microSD', d.sd ? 'présente' : 'absente'],
      ['RAM interne libre', `${fmt0.format(d.heap_internal_free / 1024)} Ko (min ${fmt0.format(d.heap_internal_min / 1024)} Ko)`],
      ['PSRAM libre', `${fmt0.format(d.psram_free / 1024)} Ko`],
      ['Trames TIC', `${d.tic.frames_ok} correctes, ${d.tic.frames_bad} avec erreurs, ${d.tic.frames_aborted} interrompues ` +
                     `(groupes : ${d.tic.groups_ok} ok / ${d.tic.groups_bad} invalides)`],
      ['Impulsions eau', `${d.water.pulses_boot} acceptées, ${d.water.rejected} rejetées`],
      ['Historique', d.history.map((h) => `${h.ring} ${h.count}/${h.capacity}`).join(' · ')],
    ];
    let html = '<table>' + kv.map(([k, v]) => `<tr><td>${k}</td><td style="text-align:left">${v}</td></tr>`).join('') + '</table>';
    if (d.tasks) {
      d.tasks.sort((a, b) => (a.core - b.core) || (b.prio - a.prio));
      html += '<h3>Tâches</h3><table><tr><th>Tâche</th><th>Cœur</th><th>Priorité</th><th>CPU %</th><th>Pile libre</th></tr>' +
        d.tasks.map((t) => `<tr><td>${t.name}</td><td>${t.core < 0 ? '–' : t.core}</td><td>${t.prio}</td>` +
          `<td>${t.cpu_pct ?? ''}</td><td>${t.stack_free}</td></tr>`).join('') + '</table>';
    }
    $('diag').innerHTML = html;
  },
};

Admin.init();
