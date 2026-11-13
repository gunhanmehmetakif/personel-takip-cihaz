import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { WebSocketServer } from 'ws';
import { systemClock, iso } from './clock.js';
import { Core, sha256hex } from './core.js';
import { clientIp, sameNetwork } from './net.js';
import { qrSignature, safeEqual } from './qr.js';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const MAX_FRAME = 4096;
const LOG_LIMIT = 500;
const PAIR_ATTEMPTS = 5;
const PAIR_WINDOW_MS = 10 * 60_000;

const json = (res, status, body) => {
  const text = JSON.stringify(body);
  res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' });
  res.end(text);
};

async function readJson(req, limit = 8192) {
  const chunks = [];
  let size = 0;
  for await (const c of req) {
    size += c.length;
    if (size > limit) throw Object.assign(new Error('too large'), { status: 413 });
    chunks.push(c);
  }
  if (size === 0) return {};
  try { return JSON.parse(Buffer.concat(chunks).toString('utf8')); }
  catch { throw Object.assign(new Error('bad json'), { status: 400 }); }
}

function rawHttpError(socket, status, text) {
  socket.end(`HTTP/1.1 ${status} ${text}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
  setTimeout(() => socket.destroy(), 1000).unref();
}

/**
 * Creates the mock server. Options: clock, dataFile, helloTimeoutMs, pingIntervalMs, pongTimeoutMs.
 */
export function createApp(opts = {}) {
  const clock = opts.clock ?? systemClock;
  const dataFile = opts.dataFile ?? process.env.DATA_FILE ?? path.join(ROOT, 'data.json');
  const helloTimeoutMs = opts.helloTimeoutMs ?? 10_000;
  const pingIntervalMs = opts.pingIntervalMs ?? 15_000;
  const pongTimeoutMs = opts.pongTimeoutMs ?? 15_000;

  const core = new Core({ clock, dataFile });
  const FAULT_DEFAULTS = { delayScanResult: false, delaySec: 5, reject401: false, close4426: false, close4409: false, serverDown: false };
  const faults = { ...FAULT_DEFAULTS };
  const pairAttempts = new Map(); // ip -> timestamps
  const messageLog = [];
  const commands = [];
  let logSeq = 0;
  let cmdSeq = 0;
  let conn = null; // the single device connection

  const adminWss = new WebSocketServer({ noServer: true });
  const deviceWss = new WebSocketServer({ noServer: true, maxPayload: 64 * 1024 });

  // ---------- logging & admin push ----------

  function log(dir, t, text) {
    const entry = { n: ++logSeq, ts: clock.now(), dir, t, text: String(text).slice(0, 600) };
    messageLog.push(entry);
    if (messageLog.length > LOG_LIMIT) messageLog.shift();
    for (const ws of adminWss.clients) if (ws.readyState === 1) ws.send(JSON.stringify({ t: 'log', d: entry }));
  }

  function snapshot() {
    const base = core.snapshotData();
    const dev = core.device;
    return {
      ...base,
      device: dev ? {
        deviceId: dev.deviceId,
        deviceName: dev.deviceName,
        mac: dev.mac,
        paired: !!dev.tokenHash,
        online: !!conn?.hello,
        ip: conn?.ip ?? dev.lastIp,
        connectedSince: conn ? iso(conn.since) : null,
        lastHello: dev.lastHello,
        lastReport: dev.lastReport,
        lastSeen: dev.lastSeen,
        localResult: !!conn?.localResult,
        rosterVersion: core.data.rosterVersion,
        warnings: core.deviceWarnings(),
        state: core.publicState(),
      } : null,
      faults,
      commands: commands.slice(-10).reverse(),
    };
  }

  let broadcastTimer = null;
  function scheduleBroadcast() {
    if (broadcastTimer) return;
    broadcastTimer = setTimeout(() => {
      broadcastTimer = null;
      if (adminWss.clients.size === 0) return;
      const msg = JSON.stringify({ t: 'snapshot', d: snapshot() });
      for (const ws of adminWss.clients) if (ws.readyState === 1) ws.send(msg);
    }, 40);
  }

  core.on('change', scheduleBroadcast);
  core.on('state', () => { if (conn?.hello) sendTo(conn, 'state', core.publicState()); });
  core.on('roster', (delta) => {
    if (!conn?.localResult) return;
    // a delta that does not fit one message is replaced by the full list (§2.11)
    if (Buffer.byteLength(JSON.stringify({ t: 'rosterDelta', d: delta }), 'utf8') <= MAX_FRAME) sendTo(conn, 'rosterDelta', delta);
    else sendRosterSnapshot(conn);
  });
  // dayState is coalesced and sent after the current handler finishes, so a scanResult goes out first
  let dayStatePending = false;
  core.on('dayState', () => {
    if (dayStatePending) return;
    dayStatePending = true;
    queueMicrotask(() => {
      dayStatePending = false;
      if (conn?.hello && conn.localResult) sendDayState(conn);
    });
  });
  core.on('mismatch', (e) => log('sys', 'mismatch', `yön uyuşmazlığı: scanId ${e.scanId}, cihaz ${e.shownDirection}, sunucu ${e.direction}`));
  core.on('reset', () => {
    pairAttempts.clear();
    commands.length = 0;
    if (conn) conn.ws.close(4401, 'reset');
  });

  // ---------- device socket ----------

  function sendTo(c, t, d, id) {
    if (!c || c.ws.readyState !== 1) return;
    const text = JSON.stringify(id ? { t, id, d } : { t, d });
    log('out', t, text);
    c.ws.send(text);
  }

  /** Full roster in parts (§2.11); an invalid / oversized stored roster is never truncated. */
  function sendRosterSnapshot(c) {
    if (!c?.localResult) return;
    const { version, staff } = core.rosterSnapshot();
    const error = core.validateRoster(staff, version);
    if (error) return sendTo(c, 'rosterError', { code: 'invalidRoster', message: error });
    for (const part of core.rosterParts()) sendTo(c, 'rosterSnapshot', part);
  }

  function sendDayState(c) {
    if (c?.localResult) sendTo(c, 'dayState', core.dayStateMessage());
  }

  function onDeviceConnection(ws, req) {
    const c = { ws, ip: clientIp(req), since: clock.now(), hello: false, timers: [] };
    if (conn) conn.ws.close(4409, 'replaced');
    conn = c;
    log('sys', 'connect', `Cihaz bağlandı (${c.ip})`);
    core.touchSeen();
    core.markChanged();

    ws.on('error', () => {});
    let pongTimer = null;
    const stop = () => {
      for (const t of c.timers) { clearTimeout(t); clearInterval(t); }
      clearTimeout(pongTimer);
      c.timers = [];
    };

    c.timers.push(setTimeout(() => {
      if (!c.hello) { log('sys', 'timeout', 'hello gelmedi, bağlantı kapatıldı'); ws.close(1008, 'hello timeout'); }
    }, helloTimeoutMs));

    // Server keepalive: ping every interval, terminate when no pong in time.
    ws.on('pong', () => { clearTimeout(pongTimer); pongTimer = null; });
    c.timers.push(setInterval(() => {
      if (ws.readyState !== 1) return;
      ws.ping();
      clearTimeout(pongTimer);
      pongTimer = setTimeout(() => { log('sys', 'keepalive', 'pong gelmedi, bağlantı koparıldı'); ws.terminate(); }, pongTimeoutMs);
    }, pingIntervalMs));

    ws.on('close', (code) => {
      stop();
      log('sys', 'close', `Cihaz bağlantısı kapandı (kod ${code})`);
      if (conn === c) { conn = null; core.markChanged(); }
    });

    ws.on('message', (data, isBinary) => {
      if (conn !== c) return;
      onDeviceMessage(c, data, isBinary);
    });

    if (faults.close4426) ws.close(4426, 'unsupported protocol');
    else if (faults.close4409) ws.close(4409, 'replaced');
  }

  function badMessage(c, message) {
    sendTo(c, 'error', { code: 'badMessage', message });
  }

  function onDeviceMessage(c, data, isBinary) {
    if (isBinary || data.length > MAX_FRAME) {
      log('in', '?', isBinary ? '(ikili çerçeve)' : `(${data.length} bayt, çok büyük) ${data.toString('utf8', 0, 200)}`);
      return badMessage(c, isBinary ? 'Yalnız metin çerçevesi kabul edilir' : `Çerçeve ${MAX_FRAME} bayttan büyük`);
    }
    const text = data.toString('utf8');
    let msg;
    try { msg = JSON.parse(text); } catch {
      log('in', '?', text);
      return badMessage(c, 'Geçersiz JSON');
    }
    if (!msg || typeof msg !== 'object' || Array.isArray(msg) || typeof msg.t !== 'string') {
      log('in', '?', text);
      return badMessage(c, 'Zarfta "t" alanı yok');
    }
    log('in', msg.t, text);
    const d = msg.d && typeof msg.d === 'object' ? msg.d : {};
    core.touchSeen();

    if (msg.t === 'hello') return onHello(c, d, msg.id);
    if (!c.hello) return sendTo(c, 'error', { code: 'helloRequired', message: 'Önce hello gönderilmeli' });

    switch (msg.t) {
      case 'scan': return onScan(c, d, msg.id);
      case 'rosterSync': if (c.localResult) sendRosterSnapshot(c); return;
      case 'enrollCancel': core.cancelEnroll(d.sessionId); return;
      case 'report':
        core.setReport(d);
        // 15-minute check (§2.9): a roster version different from the server's gets the full list
        if (c.localResult && d.roster && typeof d.roster === 'object' && d.roster.version !== core.data.rosterVersion) sendRosterSnapshot(c);
        return;
      case 'ack': return onAck(d);
      case 'events': // §2.13: only from a device that announced the capability, otherwise an unknown type (ignored)
        if (c.events) onEvents(c, d);
        return;
      default: // unknown types are ignored (forward compatibility)
    }
  }

  function onHello(c, d, id) {
    c.hello = true;
    c.localResult = Array.isArray(d.capabilities) && d.capabilities.includes('localResult');
    c.events = Array.isArray(d.capabilities) && d.capabilities.includes('events');
    core.setHello(d, c.ip);
    sendTo(c, 'welcome', {
      serverTime: iso(clock.now()),
      deviceName: core.device.deviceName,
      state: core.publicState(),
    }, id);
    if (!c.localResult) return; // a device without localResult stays on the v1 flow: no roster, no dayState
    // welcome -> roster parts (only when the device's version differs, §2.11) -> dayState (§2.12)
    if (d.rosterVersion !== core.data.rosterVersion) sendRosterSnapshot(c);
    sendDayState(c);
  }

  function onScan(c, d, id) {
    if (typeof d.scanId !== 'string' || !d.scanId || d.scanId.length > 64) {
      return badMessage(c, 'scan.scanId eksik veya geçersiz');
    }
    const result = core.processScan(d, { localResult: c.localResult });
    const send = () => sendTo(c, 'scanResult', result, id);
    if (faults.delayScanResult) {
      const t = setTimeout(() => { if (c.ws.readyState === 1) send(); }, faults.delaySec * 1000);
      c.timers.push(t);
    } else {
      send();
    }
  }

  function onEvents(c, d) {
    const r = core.addEvents(d.items);
    if (r.error) return badMessage(c, r.error);
    sendTo(c, 'eventsAck', { upTo: r.upTo });
  }

  function onAck(d) {
    const cmd = commands.find((x) => x.commandId === d.commandId);
    if (!cmd) return;
    cmd.ok = d.ok === true;
    cmd.ackedAt = iso(clock.now());
    if (cmd.ok && cmd.name === 'unpair') {
      core.invalidateToken();
      if (conn) conn.ws.close(4401, 'unpaired');
    }
    core.markChanged();
  }

  function sendCommand(name, args = {}) {
    if (!conn?.hello) return null;
    const cmd = { commandId: `c_${++cmdSeq}`, name, sentAt: iso(clock.now()), ok: null, ackedAt: null };
    commands.push(cmd);
    sendTo(conn, 'command', { commandId: cmd.commandId, name, args });
    core.markChanged();
    return cmd;
  }

  // ---------- HTTP: pairing ----------

  function allowPairAttempt(ip) {
    const now = clock.now();
    const list = (pairAttempts.get(ip) ?? []).filter((t) => now - t < PAIR_WINDOW_MS);
    if (list.length >= PAIR_ATTEMPTS) { pairAttempts.set(ip, list); return false; }
    list.push(now);
    pairAttempts.set(ip, list);
    return true;
  }

  async function handlePair(req, res) {
    if (faults.serverDown) return json(res, 503, { error: 'serverDown' });
    if (!allowPairAttempt(clientIp(req))) return json(res, 429, { error: 'tooManyAttempts' });
    let body;
    try { body = await readJson(req); } catch (e) { return json(res, e.status ?? 400, { error: 'badRequest' }); }
    const hw = body?.hardware;
    const str = (v) => typeof v === 'string' && v.length > 0 && v.length <= 64;
    if (typeof body?.code !== 'string' || !/^\d{8}$/.test(body.code) || !hw || !str(hw.mac) || !str(hw.model) || !str(hw.fw)) {
      return json(res, 400, { error: 'badRequest' });
    }
    const r = core.pair(body.code, { model: hw.model, mac: hw.mac, fw: hw.fw });
    if (!r) return json(res, 404, { error: 'codeNotFound' });
    if (conn) conn.ws.close(4401, 'repaired');
    const host = req.headers.host ?? `localhost:${server.address()?.port}`;
    log('sys', 'pair', `Eşleşme: ${r.device.deviceId} (${hw.mac})`);
    json(res, 200, {
      deviceId: r.device.deviceId,
      deviceName: r.device.deviceName,
      token: r.token,
      qrSecret: r.device.qrSecret,
      wsUrl: `ws://${host}/api/device/v1/ws`,
      qrBaseUrl: `http://${host}/k/`,
      serverTime: iso(clock.now()),
    });
  }

  // ---------- HTTP: QR phone check-in ----------

  const QR_RE = /^([A-Z0-9]{4,12})\.(\d{1,12})\.([A-Za-z0-9_-]{16})$/;
  const QR_ERRORS = {
    badQr: [400, 'Bu QR kodu geçersiz. Cihazdaki güncel kodu okutun.'],
    badSignature: [403, 'QR kodunun imzası geçersiz. Cihazdaki güncel kodu okutun.'],
    qrDisabled: [403, 'Bu cihazda QR ile giriş kapalı.'],
    expired: [410, 'QR kodunun süresi doldu. Cihazdaki güncel kodu yeniden okutun.'],
    deviceOffline: [503, 'Cihaz şu an çevrimdışı. Kartınızı okutarak giriş yapın.'],
    differentNetwork: [403, 'Telefonunuz cihazla aynı ağda değil. Mağaza Wi-Fi ağına bağlanıp tekrar deneyin.'],
    unknownStaff: [404, 'Personel bulunamadı. Listeden adınızı seçin.'],
    inactiveStaff: [403, 'Hesabınız pasif. Yöneticinize başvurun.'],
    replay: [409, 'Bu QR kodu sizin için zaten kullanıldı. Yeni kod bekleyip tekrar okutun.'],
  };
  const qrFail = (res, code) => json(res, QR_ERRORS[code][0], { ok: false, code, message: QR_ERRORS[code][1] });

  async function handleQrCheckin(req, res, token) {
    const m = QR_RE.exec(token);
    const dev = core.device;
    if (!m || !dev || m[1] !== dev.deviceId) return qrFail(res, 'badQr');
    const [, deviceId, windowStr, sig] = m;
    if (!safeEqual(qrSignature(dev.qrSecret, deviceId, windowStr), sig)) return qrFail(res, 'badSignature');
    const cfg = core.publicState().config.qr;
    // §2.4: a device that did not announce the "qr" capability has QR entry off
    const caps = dev.lastHello?.capabilities;
    if (!cfg.enabled || (Array.isArray(caps) && !caps.includes('qr'))) return qrFail(res, 'qrDisabled');
    const current = Math.floor(clock.now() / 1000 / cfg.periodSec);
    if (Math.abs(Number(windowStr) - current) > 1) return qrFail(res, 'expired');
    if (!conn?.hello) return qrFail(res, 'deviceOffline');
    if (!sameNetwork(clientIp(req), conn.ip)) return qrFail(res, 'differentNetwork');
    let body;
    try { body = await readJson(req); } catch (e) { return json(res, e.status ?? 400, { ok: false, message: 'Geçersiz istek' }); }
    const staff = core.staffById(body?.staffId);
    if (!staff) return qrFail(res, 'unknownStaff');
    if (!staff.active) return qrFail(res, 'inactiveStaff');
    if (core.qrAlreadyUsed(staff.id, windowStr)) return qrFail(res, 'replay');
    const r = core.recordQrCheckin(staff, windowStr);
    // the QR check-in carries its own `today`; no separate dayState (§2.12)
    sendTo(conn, 'checkin', {
      staffId: staff.id, staffName: staff.name, direction: r.direction, at: r.at, source: 'qr',
      ...(conn.localResult ? { today: core.todayOf(staff.id) } : {}),
    });
    json(res, 200, { ok: true, staffName: staff.name, direction: r.direction, at: r.at, duplicate: r.duplicate });
  }

  // ---------- HTTP: admin API (mock only, no auth) ----------

  async function handleAdmin(req, res, url) {
    const p = url.pathname.slice('/admin/api'.length);
    const method = req.method;
    let m;
    try {
      if (method === 'GET' && p === '/state') return json(res, 200, snapshot());
      if (method === 'GET' && p === '/movements') {
        return json(res, 200, core.movements({
          staffId: url.searchParams.get('staffId') || undefined, day: url.searchParams.get('day') || undefined,
        }));
      }
      if (method === 'GET' && p === '/cards') return json(res, 200, core.data.assignments.map((a) => ({
        uid: a.uid, staffId: a.staffId, from: iso(a.from), to: a.to ? iso(a.to) : null,
      })));
      if (method === 'GET' && p === '/messages') return json(res, 200, messageLog);
      if (method === 'GET' && p === '/scan-results') return json(res, 200, core.data.scanResults);
      if (method === 'GET' && p === '/time-unknown') return json(res, 200, core.data.timeUnknownScans);
      if (method === 'GET' && p === '/roster') return json(res, 200, core.rosterSnapshot());
      if (method === 'GET' && p === '/unknown-scans') return json(res, 200, core.data.unknownScans);
      if (method === 'GET' && p === '/mismatches') return json(res, 200, core.data.mismatches);
      if (method === 'GET' && p === '/events') return json(res, 200, core.eventsOf(url.searchParams.get('deviceId') || core.device?.deviceId));

      if (method !== 'POST' && method !== 'PUT') return json(res, 404, { error: 'Bulunamadı' });
      const body = await readJson(req, 65536); // a full 50-person roster change is bigger than 8 KB

      if (p === '/reset') { Object.assign(faults, FAULT_DEFAULTS); core.reset(); return json(res, 200, { ok: true }); }
      if (p === '/tick') { core.expireEnroll(); return json(res, 200, { ok: true }); }
      if (p === '/pair-code') {
        const c = core.createPairCode(body.deviceName);
        return json(res, 200, { code: c.code, expiresAt: iso(c.expiresMs), deviceName: c.deviceName });
      }
      if (p === '/config') {
        const r = core.updateConfig(body);
        return r.error ? json(res, 400, r) : json(res, 200, r);
      }
      if (p === '/firmware') {
        const r = core.updateFirmware(body);
        return r.error ? json(res, 400, r) : json(res, 200, r);
      }
      if (p === '/command') {
        if (!['reboot', 'identify', 'unpair', 'report'].includes(body.name)) return json(res, 400, { error: 'Bilinmeyen komut' });
        const cmd = sendCommand(body.name, body.args ?? {});
        return cmd ? json(res, 200, cmd) : json(res, 409, { error: 'Cihaz çevrimdışı' });
      }
      if (p === '/unpair') {
        if (!core.device) return json(res, 409, { error: 'Cihaz eşleşmemiş' });
        if (!body.force && conn?.hello) return json(res, 200, sendCommand('unpair'));
        core.invalidateToken();
        if (conn) conn.ws.close(4401, 'unpaired');
        return json(res, 200, { ok: true });
      }
      if (p === '/staff') {
        const r = core.addStaff(body.name, body.birthday);
        return r.error ? json(res, 400, r) : json(res, 201, r.staff);
      }
      if (p === '/roster/change') {
        const r = core.updateRoster(body);
        return r.error ? json(res, 400, r) : json(res, 200, r);
      }
      if ((m = /^\/staff\/([\w-]+)\/active$/.exec(p))) {
        const s = core.setStaffActive(m[1], body.active);
        return s?.error ? json(res, 400, s) : s ? json(res, 200, s) : json(res, 404, { error: 'Personel bulunamadı' });
      }
      if ((m = /^\/staff\/([\w-]+)\/movement$/.exec(p))) { // manual movement for today; body.time (ISO) optional
        const time = body.time == null ? undefined : Date.parse(body.time);
        const r = core.addManualMovement(m[1], time);
        return r.error ? json(res, r.status ?? 400, r) : json(res, 201, r);
      }
      if ((m = /^\/movements\/([\w-]+)\/delete$/.exec(p))) {
        const r = core.deleteMovement(m[1]);
        return r.error ? json(res, r.status ?? 400, r) : json(res, 200, r);
      }
      if ((m = /^\/unknown-scans\/([\w-]+)\/assign$/.exec(p))) {
        const r = core.assignUnknownScan(m[1], body.staffId);
        return r.error ? json(res, r.status ?? 400, r) : json(res, 200, r);
      }
      if ((m = /^\/staff\/([\w-]+)\/enroll$/.exec(p))) {
        const r = core.startEnroll(m[1]);
        return r.error ? json(res, 409, r) : json(res, 200, r);
      }
      if ((m = /^\/staff\/([\w-]+)\/assign-card$/.exec(p))) { // test helper: assign without the device
        if (!core.data.staff.some((s) => s.id === m[1])) return json(res, 404, { error: 'Personel bulunamadı' });
        const from = body.from ? Date.parse(body.from) : undefined; // optional backfill for tests
        const r = core.assignCard(String(body.uid ?? '').toUpperCase(), m[1], from);
        return r.ok ? json(res, 200, r) : json(res, r.conflict ? 409 : 400, { error: r.conflict ? `Kart ${r.conflict.name} üzerinde aktif` : r.error });
      }
      if (p === '/enroll/cancel') { core.cancelEnroll(); return json(res, 200, { ok: true }); }
      if (p === '/faults') {
        for (const k of Object.keys(faults)) {
          if (k in body && typeof body[k] === typeof faults[k]) faults[k] = body[k];
        }
        if (!(faults.delaySec >= 0)) faults.delaySec = 5;
        core.markChanged();
        return json(res, 200, faults);
      }
      if (p === '/faults/drop') {
        if (!conn) return json(res, 409, { error: 'Cihaz bağlı değil' });
        conn.ws.terminate();
        return json(res, 200, { ok: true });
      }
    } catch (e) {
      return json(res, e.status ?? 500, { error: e.message });
    }
    return json(res, 404, { error: 'Bulunamadı' });
  }

  // ---------- HTTP router ----------

  const page = (name) => fs.readFileSync(path.join(ROOT, 'web', name), 'utf8');

  async function onRequest(req, res) {
    const url = new URL(req.url, 'http://localhost');
    const p = url.pathname;
    try {
      if (p === '/api/device/v1/pair' && req.method === 'POST') return await handlePair(req, res);
      if (p === '/' ) { res.writeHead(302, { Location: '/yonetim' }); return res.end(); }
      if (p === '/yonetim' || p === '/yonetim/') {
        res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
        return res.end(page('admin.html'));
      }
      if (p.startsWith('/admin/api/')) return await handleAdmin(req, res, url);
      let m;
      if ((m = /^\/k\/([^/]+)$/.exec(p)) && req.method === 'GET') {
        res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
        return res.end(page('phone.html'));
      }
      if ((m = /^\/k\/([^/]+)\/staff$/.exec(p)) && req.method === 'GET') {
        return json(res, 200, { staff: core.data.staff.filter((s) => s.active).map((s) => ({ id: s.id, name: s.name })) });
      }
      if ((m = /^\/k\/([^/]+)\/checkin$/.exec(p)) && req.method === 'POST') return await handleQrCheckin(req, res, m[1]);
      json(res, 404, { error: 'notFound' });
    } catch (e) {
      if (!res.headersSent) json(res, 500, { error: e.message });
    }
  }

  const server = http.createServer(onRequest);

  server.on('upgrade', (req, socket, head) => {
    const p = new URL(req.url, 'http://localhost').pathname;
    socket.on('error', () => {});
    if (p === '/admin/ws') {
      return adminWss.handleUpgrade(req, socket, head, (ws) => {
        ws.on('error', () => {});
        ws.send(JSON.stringify({ t: 'logs', d: messageLog }));
        ws.send(JSON.stringify({ t: 'snapshot', d: snapshot() }));
      });
    }
    if (p !== '/api/device/v1/ws') return rawHttpError(socket, 404, 'Not Found');
    if (faults.serverDown) return rawHttpError(socket, 503, 'Service Unavailable');
    const auth = String(req.headers.authorization ?? '');
    const token = /^Bearer (.+)$/.exec(auth)?.[1];
    if (faults.reject401 || !core.verifyToken(token)) {
      log('sys', 'reject', 'WS el sıkışması 401 ile reddedildi');
      return rawHttpError(socket, 401, 'Unauthorized');
    }
    deviceWss.handleUpgrade(req, socket, head, (ws) => onDeviceConnection(ws, req));
  });

  const tick = setInterval(() => core.expireEnroll(), 1000);
  tick.unref();

  return {
    core, clock, server, faults,
    get port() { return server.address()?.port; },
    listen(port = 8080, host = '0.0.0.0') {
      return new Promise((resolve, reject) => {
        server.once('error', reject);
        server.listen(port, host, () => resolve(server.address().port));
      });
    },
    async stop() {
      clearInterval(tick);
      clearTimeout(broadcastTimer);
      for (const ws of [...deviceWss.clients, ...adminWss.clients]) ws.terminate();
      await new Promise((resolve) => { server.close(() => resolve()); server.closeAllConnections?.(); });
      core.flush();
    },
  };
}
