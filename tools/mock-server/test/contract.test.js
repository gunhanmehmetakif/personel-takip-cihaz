// Contract tests: act as a device over real HTTP/WS.
// In-process by default (random port, temp data file, manual clock).
// BASE_URL=http://host:port runs the same tests against an external server;
// tests that need clock control (or admin hooks the server lacks) are skipped with a reason.
import { describe, it, beforeEach, afterEach, after } from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import WebSocket from 'ws';
import { createApp } from '../src/app.js';
import { createManualClock } from '../src/clock.js';
import { qrSignature, qrWindow } from '../src/qr.js';
import { compareSemver, isSemver } from '../src/semver.js';

const EXTERNAL = process.env.BASE_URL ? process.env.BASE_URL.replace(/\/$/, '') : null;
const T0 = Date.parse('2026-11-05T09:00:00+03:00');
const MIN = 60_000;
const HOUR = 3_600_000;

let app = null;
let clock = null;
let tmpDir = null;
let BASE;

if (EXTERNAL) {
  BASE = EXTERNAL;
} else {
  clock = createManualClock(T0);
  tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'mock-server-test-'));
  app = createApp({
    clock, dataFile: path.join(tmpDir, 'data.json'),
    helloTimeoutMs: 400, pingIntervalMs: 150, pongTimeoutMs: 150,
  });
  await app.listen(0, '127.0.0.1');
  BASE = `http://127.0.0.1:${app.port}`;
}

let hasAdmin = true;
try { hasAdmin = (await fetch(`${BASE}/admin/api/state`)).ok; } catch { hasAdmin = false; }

if (EXTERNAL) {
  console.log(`# Dış sunucu modu (${BASE}): saat kontrolü gerektiren testler atlanır` +
    (hasAdmin ? '.' : '; admin kancaları yok, kancaya bağlı testler de atlanır.'));
}

const NO_CLOCK = EXTERNAL ? 'saat kontrolü gerekli (dış sunucu modu)' : false;
const NO_ADMIN = hasAdmin ? false : 'admin kancaları yok';
const NO_BOTH = NO_CLOCK || NO_ADMIN;
const INPROC = EXTERNAL ? 'yalnız süreç içi modda' : false;

const nowMs = () => (clock ? clock.now() : Date.now());
const advance = (ms) => clock.advance(ms);

after(async () => {
  if (app) await app.stop();
  if (tmpDir) fs.rmSync(tmpDir, { recursive: true, force: true });
});

// ---------- helpers ----------

async function admin(p, body, method) {
  const m = method ?? (body === undefined ? 'GET' : 'POST');
  const r = await fetch(`${BASE}/admin/api${p}`, {
    method: m, headers: { 'Content-Type': 'application/json' },
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  return { status: r.status, body: await r.json().catch(() => null) };
}

async function postPair(body, ip) {
  const r = await fetch(`${BASE}/api/device/v1/pair`, {
    method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': ip },
    body: JSON.stringify(body),
  });
  return { status: r.status, body: await r.json().catch(() => null) };
}

let seqN = 0;
const uniq = () => ++seqN;
const hw = (mac) => ({ model: 'JC4827W543', mac, fw: '0.1.0' });
const newMac = () => `AA:BB:CC:00:${String(uniq() % 100).padStart(2, '0')}:${crypto.randomBytes(1).toString('hex').toUpperCase()}`;
const uniqueIp = () => `198.51.100.${(uniq() % 250) + 1}`;

async function pairDevice({ mac = newMac(), ip = uniqueIp(), name } = {}) {
  const c = await admin('/pair-code', { deviceName: name });
  const r = await postPair({ code: c.body.code, hardware: hw(mac) }, ip);
  assert.equal(r.status, 200, 'pair should succeed');
  return { ...r.body, mac };
}

class Dev {
  constructor(ws) {
    this.ws = ws;
    this.inbox = [];
    this.waiters = [];
    this.close = null;
    this.closeWaiters = [];
    this.seen = []; // message types in arrival order
    ws.on('message', (data) => { const m = JSON.parse(data.toString()); this.seen.push(m.t); this.inbox.push(m); this.pump(); });
    ws.on('close', (code) => {
      this.close = { code };
      this.closeWaiters.splice(0).forEach((f) => f(this.close));
      this.pump();
    });
    ws.on('error', () => {});
  }

  pump() {
    for (const w of [...this.waiters]) {
      const i = this.inbox.findIndex((m) => w.match(m));
      if (i >= 0) {
        const [m] = this.inbox.splice(i, 1);
        this.waiters.splice(this.waiters.indexOf(w), 1);
        clearTimeout(w.timer);
        w.resolve(m.d);
      }
    }
  }

  send(t, d) { this.ws.send(JSON.stringify({ t, d })); }

  /** Removes and returns the d of every already buffered message of type t (arrival order). */
  take(t) {
    const out = this.inbox.filter((m) => m.t === t);
    this.inbox = this.inbox.filter((m) => m.t !== t);
    return out.map((m) => m.d);
  }

  /** Wait for the next message of type t (optionally matching pred); returns its d. */
  next(t, pred = () => true, ms = 3000) {
    return new Promise((resolve, reject) => {
      const w = { match: (m) => m.t === t && pred(m.d), resolve };
      w.timer = setTimeout(() => {
        this.waiters.splice(this.waiters.indexOf(w), 1);
        reject(new Error(`timeout waiting for ${t}`));
      }, ms);
      this.waiters.push(w);
      this.pump();
    });
  }

  /** Resolves true when no message of type t shows up within ms. */
  async none(t, ms = 300) {
    try { await this.next(t, () => true, ms); return false; } catch { return true; }
  }

  closed(ms = 3000) {
    if (this.close) return Promise.resolve(this.close);
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error('timeout waiting for close')), ms);
      this.closeWaiters.push((c) => { clearTimeout(timer); resolve(c); });
    });
  }
}

const opened = [];

function openWs(url, headers = {}, wsOpts = {}) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(url, { headers, ...wsOpts });
    const dev = new Dev(ws);
    opened.push(ws);
    ws.once('open', () => resolve(dev));
    ws.once('unexpected-response', (req, res) => {
      res.resume();
      reject(Object.assign(new Error(`http ${res.statusCode}`), { status: res.statusCode }));
    });
  });
}

const helloD = (extra = {}) => ({
  model: 'JC4827W543', fw: '0.1.0', capabilities: ['nfc', 'qr', 'audio'],
  deviceTime: '2026-11-05T09:00:03+03:00', bootId: 412, queueLength: 0,
  stateVersion: 0, rosterVersion: null, rssi: -61, localIp: '192.168.1.40', ...extra,
});

/** Connects (without hello). */
function connectRaw(creds, { ip = '10.1.1.1', token = creds.token, wsOpts } = {}) {
  const headers = { 'X-Forwarded-For': ip };
  if (token) headers.Authorization = `Bearer ${token}`;
  return openWs(creds.wsUrl, headers, wsOpts);
}

/** Pairs, connects, says hello, waits for welcome. */
async function bringUp({ ip = '10.1.1.1', name } = {}) {
  const creds = await pairDevice({ name });
  const dev = await connectRaw(creds, { ip });
  dev.send('hello', helloD());
  const welcome = await dev.next('welcome');
  return { creds, dev, welcome, ip };
}

/**
 * v3 device (localResult): pairs, says hello, waits for welcome and dayState; the roster parts that
 * arrived before dayState are returned as `parts` (empty when the roster version was equal).
 */
async function bringUpV3({ ip = '10.1.1.1', name, rosterVersion = null, creds } = {}) {
  creds ??= await pairDevice({ name });
  const dev = await connectRaw(creds, { ip });
  dev.send('hello', helloD({ capabilities: ['nfc', 'qr', 'audio', 'localResult'], rosterVersion }));
  const welcome = await dev.next('welcome');
  const day = await dev.next('dayState');
  return { creds, dev, welcome, day, parts: dev.take('rosterSnapshot') };
}

async function addStaff(name, uid) {
  const s = (await admin('/staff', { name })).body;
  if (uid) {
    // assigned well in the past so queued scans from the last days resolve to this card
    const r = await admin(`/staff/${s.id}/assign-card`, { uid, from: new Date(nowMs() - 30 * 24 * HOUR).toISOString() });
    assert.equal(r.status, 200);
  }
  return s;
}

let scanN = 0;
const ist = (ms) => new Date(ms + 3 * HOUR).toISOString().replace(/\.\d{3}Z$/, '+03:00');

async function scan(dev, { uid, queued = false, scannedAt, scanId = `412-${String(++scanN).padStart(6, '0')}`, extra = {} }) {
  dev.send('scan', {
    scanId, uid, scannedAt: scannedAt ?? ist(nowMs()), bootId: 412, uptimeMs: 183220, queued, ...extra,
  });
  return dev.next('scanResult', (d) => d.scanId === scanId);
}

/** v3 scan: always queued with scannedAt, optional shownDirection. */
const scan3 = (dev, { uid, scannedAt, shownDirection, ...rest }) =>
  scan(dev, { uid, queued: true, scannedAt, extra: shownDirection === undefined ? {} : { shownDirection }, ...rest });

const movementsOf = async (staffId) => (await admin(`/movements?staffId=${staffId}`)).body;
const deviceState = async () => (await admin('/state')).body.device;

async function waitFor(fn, ms = 3000) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    if (await fn()) return true;
    await new Promise((r) => setTimeout(r, 25));
  }
  throw new Error('waitFor timeout');
}

beforeEach(async () => {
  if (clock) clock.set(T0);
  if (hasAdmin) await admin('/reset', {});
});

afterEach(async () => {
  for (const ws of opened.splice(0)) ws.terminate();
  await new Promise((r) => setTimeout(r, 20));
});

// ---------- pairing ----------

describe('Eşleştirme (§1)', { skip: NO_ADMIN }, () => {
  it('geçerli kodla 200 ve tüm alanları döner', async () => {
    const c = await admin('/pair-code', { deviceName: 'Mağaza Girişi' });
    assert.match(c.body.code, /^\d{8}$/);
    const r = await postPair({ code: c.body.code, hardware: hw(newMac()) }, uniqueIp());
    assert.equal(r.status, 200);
    assert.match(r.body.deviceId, /^[A-Z0-9]{4,12}$/);
    assert.equal(r.body.deviceName, 'Mağaza Girişi');
    assert.ok(Buffer.from(r.body.token, 'base64url').length >= 32);
    assert.equal(Buffer.from(r.body.qrSecret, 'base64url').length, 32);
    assert.match(r.body.wsUrl, /^wss?:\/\/.+\/api\/device\/v1\/ws$/);
    assert.match(r.body.qrBaseUrl, /^https?:\/\/.+\/k\/$/);
    assert.match(r.body.serverTime, /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$/);
  });

  it('kod tek kullanımlık: ikinci kullanım 404', async () => {
    const c = await admin('/pair-code', {});
    const ip = uniqueIp();
    assert.equal((await postPair({ code: c.body.code, hardware: hw(newMac()) }, ip)).status, 200);
    assert.equal((await postPair({ code: c.body.code, hardware: hw(newMac()) }, ip)).status, 404);
  });

  it('bilinmeyen kod 404, biçim hatası 400', async () => {
    const ip = uniqueIp();
    assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, ip)).status, 404);
    assert.equal((await postPair({ code: 'abc', hardware: hw(newMac()) }, ip)).status, 400);
    assert.equal((await postPair({ code: '12345678' }, ip)).status, 400);
  });

  it('10 dk sonra kod geçersiz (404)', { skip: NO_CLOCK }, async () => {
    const c = await admin('/pair-code', {});
    advance(10 * MIN + 1000);
    assert.equal((await postPair({ code: c.body.code, hardware: hw(newMac()) }, uniqueIp())).status, 404);
  });

  it('IP başına 10 dk içinde 5 deneme, 6. deneme 429', async () => {
    const ip = uniqueIp();
    for (let i = 0; i < 5; i++) {
      assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, ip)).status, 404);
    }
    assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, ip)).status, 429);
    // another IP is unaffected
    assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, uniqueIp())).status, 404);
  });

  it('429 penceresi 10 dk sonra açılır', { skip: NO_CLOCK }, async () => {
    const ip = uniqueIp();
    for (let i = 0; i < 5; i++) await postPair({ code: '00000000', hardware: hw(newMac()) }, ip);
    assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, ip)).status, 429);
    advance(10 * MIN + 1000);
    assert.equal((await postPair({ code: '00000000', hardware: hw(newMac()) }, ip)).status, 404);
  });

  it('aynı MAC yeniden eşleşirse eski token geçersiz, aynı deviceId', async () => {
    const mac = newMac();
    const a = await pairDevice({ mac });
    const devA = await connectRaw(a);
    devA.send('hello', helloD());
    await devA.next('welcome');
    const b = await pairDevice({ mac });
    assert.equal(b.deviceId, a.deviceId);
    assert.notEqual(b.token, a.token);
    assert.equal((await devA.closed()).code, 4401);
    await assert.rejects(connectRaw(a), (e) => e.status === 401);
    const devB = await connectRaw(b);
    devB.send('hello', helloD());
    await devB.next('welcome');
  });
});

// ---------- websocket ----------

describe('WebSocket bağlantısı (§2.1-2.4)', { skip: NO_ADMIN }, () => {
  it('token yok / yanlış token: el sıkışmada 401', async () => {
    const creds = await pairDevice();
    await assert.rejects(connectRaw(creds, { token: null }), (e) => e.status === 401);
    await assert.rejects(connectRaw(creds, { token: 'yanlis-token' }), (e) => e.status === 401);
  });

  it('hello sonrası welcome: tam durum ile', async () => {
    const { creds, welcome } = await bringUp({ name: 'Depo' });
    assert.equal(welcome.deviceName, 'Depo');
    assert.match(welcome.serverTime, /Z$/);
    const s = welcome.state;
    assert.equal(typeof s.version, 'number');
    assert.equal(s.mode, 'normal');
    assert.equal(s.enroll, null);
    for (const k of ['displayName', 'brightness', 'volume', 'resultScreenSec']) assert.ok(k in s.config, k);
    assert.equal(typeof s.config.qr.enabled, 'boolean');
    assert.equal(typeof s.config.qr.periodSec, 'number');
    assert.ok(s.config.adminPin.salt && s.config.adminPin.hash);
    assert.equal(s.config.adminPin.length, 4);
    assert.ok(isSemver(s.firmware.latest) && isSemver(s.firmware.min), 'firmware.latest / firmware.min x.y.z');
    assert.notEqual(compareSemver(s.firmware.min, s.firmware.latest), 1);
    assert.ok(creds.deviceId);
  });

  it('aynı cihazın ikinci bağlantısı eskisini 4409 ile kapatır', async () => {
    const { creds, dev } = await bringUp();
    const dev2 = await connectRaw(creds);
    assert.equal((await dev.closed()).code, 4409);
    dev2.send('hello', helloD());
    await dev2.next('welcome');
  });

  it('hello gelmezse sunucu bağlantıyı kapatır', { timeout: 15000 }, async () => {
    const creds = await pairDevice();
    const dev = await connectRaw(creds);
    const c = await dev.closed(EXTERNAL ? 14000 : 3000);
    assert.ok(c.code);
  });

  it('hello gelmeden gelen mesaj işlenmez', async () => {
    const creds = await pairDevice();
    const staff = await addStaff('Test Kişi', '04A1B2C3D4E5F6');
    const dev = await connectRaw(creds);
    dev.send('scan', { scanId: 'x-1', uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs()), queued: false });
    assert.ok(await dev.none('scanResult', 250));
    assert.equal((await movementsOf(staff.id)).length, 0);
  });

  it('geçersiz JSON, 4 KB üstü çerçeve: error badMessage, bağlantı açık kalır; bilinmeyen t yok sayılır', async () => {
    const { dev } = await bringUp();
    dev.ws.send('{bozuk json');
    assert.equal((await dev.next('error')).code, 'badMessage');
    dev.ws.send(JSON.stringify({ t: 'report', d: { pad: 'x'.repeat(5000) } }));
    assert.equal((await dev.next('error')).code, 'badMessage');
    dev.send('bilinmeyenTur', { a: 1 });
    assert.ok(await dev.none('error', 250));
    // still alive and processing
    const staff = await addStaff('Canlı', '04A1B2C3D4E5F6');
    const r = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r.status, 'recorded');
    assert.equal((await movementsOf(staff.id)).length, 1);
  });

  it('cihazın uzak IP\'si kaydedilir (X-Forwarded-For ilk girdi)', async () => {
    const creds = await pairDevice();
    const dev = await connectRaw(creds, { ip: '203.0.113.9, 10.0.0.1' });
    dev.send('hello', helloD());
    await dev.next('welcome');
    const st = await deviceState();
    assert.equal(st.ip, '203.0.113.9');
    assert.equal(st.online, true);
    assert.equal(st.lastHello.fw, '0.1.0');
  });

  it('sunucu keepalive: pong vermeyen bağlantı koparılır', { skip: INPROC }, async () => {
    const creds = await pairDevice();
    const dev = await connectRaw(creds, { wsOpts: { autoPong: false } });
    dev.send('hello', helloD());
    await dev.next('welcome');
    const c = await dev.closed(2500);
    assert.ok(c);
    await waitFor(async () => (await deviceState()).online === false);
  });

  it('pong veren bağlantı açık kalır', { skip: INPROC }, async () => {
    const { dev } = await bringUp();
    await new Promise((r) => setTimeout(r, 700));
    assert.equal(dev.close, null);
  });
});

// ---------- scans ----------

describe('Kart okutma (§2.6)', { skip: NO_ADMIN }, () => {
  it('okutmalar sırayla giriş / çıkış olarak yazılır', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const r1 = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r1.status, 'recorded');
    assert.equal(r1.direction, 'in');
    assert.equal(r1.staffName, 'Ahmet Yılmaz');
    assert.match(r1.recordedAt, /^2026-11-05T06:00:00Z$/);
    advance(61_000);
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6' })).direction, 'out');
    advance(61_000);
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6' })).direction, 'in');
    const m = await movementsOf(staff.id);
    assert.deepEqual(m.map((x) => x.direction), ['in', 'out', 'in']);
    assert.ok(m.every((x) => x.source === 'card' && x.queued === false));
  });

  it('60 sn içinde ikinci okutma duplicate: yeni kayıt yok, yön aynı', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const r1 = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    const r2 = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r2.status, 'duplicate');
    assert.equal(r2.direction, r1.direction);
    assert.equal((await movementsOf(staff.id)).length, 1);
  });

  it('aynı scanId tekrar gelirse ilk sonuç aynen döner, yeni kayıt açılmaz', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const first = await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-900001' });
    if (clock) advance(5 * MIN);
    const again = await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-900001' });
    assert.deepEqual(again, first);
    assert.equal(first.status, 'recorded');
    assert.equal((await movementsOf(staff.id)).length, 1);
  });

  it('scanId sırası ardışık olmak zorunda değil: boşluklu ve küçülen sıra da kaydedilir', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const r1 = await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-000020' });
    if (clock) advance(61_000);
    const r2 = await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-000007', scannedAt: ist(nowMs() + 61_000) });
    assert.equal(r1.status, 'recorded');
    assert.equal(r2.status, 'recorded');
    assert.deepEqual((await movementsOf(staff.id)).map((x) => x.direction), ['in', 'out']);
  });

  it('tanımsız kart: unknownCard', async () => {
    const { dev } = await bringUp();
    const r = await scan(dev, { uid: '04FFEEDDCCBBAA' });
    assert.equal(r.status, 'unknownCard');
  });

  it('pasif personel: inactiveStaff, hareket yazılmaz', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Pasif Kişi', '04A1B2C3D4E5F6');
    await admin(`/staff/${staff.id}/active`, { active: false });
    const r = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r.status, 'inactiveStaff');
    assert.equal((await movementsOf(staff.id)).length, 0);
  });

  it('rastgele UID (4 bayt, 0x08 ile başlar) rejected; 7 baytlık 08... reddedilmez', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Kişi');
    const r = await scan(dev, { uid: '08112233' });
    assert.equal(r.status, 'rejected');
    assert.ok(r.message);
    assert.equal((await movementsOf(staff.id)).length, 0);
    assert.equal((await scan(dev, { uid: '08112233445566' })).status, 'unknownCard');
  });

  it('queued okutma hareket zamanı olarak scannedAt kullanır', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Kuyruk Kişi', '04A1B2C3D4E5F6');
    const at = nowMs() - 20 * MIN;
    const r = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: ist(at) });
    assert.equal(r.status, 'recorded');
    const m = await movementsOf(staff.id);
    assert.equal(m.length, 1);
    assert.equal(m[0].ts, Math.floor(at / 1000) * 1000);
    assert.equal(m[0].queued, true);
  });

  it('queued: false okutmada hareket zamanı sunucunun alış zamanıdır (cihaz saati değil)', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Kişi', '04A1B2C3D4E5F6');
    await scan(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(T0 - 3 * HOUR) });
    assert.equal((await movementsOf(staff.id))[0].ts, T0);
  });

  it('geç gelen queued okutma gün içi sırayı değiştirir, yönler yeniden hesaplanır', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const r1 = await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-800001' }); // 09:00 in
    assert.equal(r1.direction, 'in');
    advance(3 * HOUR);
    const r2 = await scan(dev, { uid: '04A1B2C3D4E5F6' }); // 12:00 out
    assert.equal(r2.direction, 'out');
    // a queued scan from 08:00 arrives late and lands before both
    const late = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: ist(T0 - HOUR) });
    assert.equal(late.status, 'recorded');
    assert.equal(late.direction, 'in');
    const m = await movementsOf(staff.id);
    assert.deepEqual(m.map((x) => x.direction), ['in', 'out', 'in']);
    assert.deepEqual(m.map((x) => x.queued), [true, false, false]);
    // results already handed out stay as they were (idempotent replay)
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6', scanId: '412-800001' })).direction, 'in');
  });

  it('günler Europe/Istanbul takvimine göre ayrılır', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Gece Kişi', '04A1B2C3D4E5F6');
    clock.set(Date.parse('2026-11-05T23:50:00+03:00'));
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6' })).direction, 'in');
    clock.set(Date.parse('2026-11-06T00:10:00+03:00'));
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6' })).direction, 'in'); // new day starts with in
    assert.equal((await movementsOf(staff.id)).length, 2);
  });

  it('7 günden eski / 5 dk\'dan ileri queued zaman rejected', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Kişi', '04A1B2C3D4E5F6');
    const old = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: ist(nowMs() - 7 * 24 * HOUR - MIN) });
    assert.equal(old.status, 'rejected');
    const future = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: ist(nowMs() + 6 * MIN) });
    assert.equal(future.status, 'rejected');
    assert.equal((await movementsOf(staff.id)).length, 0);
    const ok = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: ist(nowMs() - 6 * 24 * HOUR) });
    assert.equal(ok.status, 'recorded');
  });

  it('timeUnknown: hareket yazılmaz, yöneticiye gösterilir, rejected döner', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Kişi', '04A1B2C3D4E5F6');
    const r = await scan(dev, {
      uid: '04A1B2C3D4E5F6', queued: true, scannedAt: null, extra: { timeUnknown: true, scannedAt: null },
    });
    assert.equal(r.status, 'rejected');
    assert.equal((await movementsOf(staff.id)).length, 0);
    const list = (await admin('/time-unknown')).body;
    assert.equal(list.length, 1);
    assert.equal(list[0].uid, '04A1B2C3D4E5F6');
  });
});

// ---------- enroll ----------

describe('Kart tanımlama modu (§2.5)', { skip: NO_ADMIN }, () => {
  it('enrolled: kart atanır, mod normale döner, sonra okutma kaydedilir', async () => {
    const { dev, welcome } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz');
    const v0 = welcome.state.version;
    assert.equal((await admin(`/staff/${staff.id}/enroll`, {})).status, 200);
    const st = await dev.next('state', (d) => d.mode === 'enroll');
    assert.ok(st.version > v0);
    assert.equal(st.enroll.staffName, 'Ahmet Yılmaz');
    assert.match(st.enroll.sessionId, /^en_/);
    assert.ok(st.enroll.expiresAt);
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.status, 'enrolled');
    assert.equal(r.staffName, 'Ahmet Yılmaz');
    assert.ok(!r.alreadyAssigned);
    const after = await dev.next('state', (d) => d.mode === 'normal');
    assert.ok(after.version > st.version);
    assert.equal(after.enroll, null);
    assert.equal((await movementsOf(staff.id)).length, 0, 'enroll scan is not a movement');
    if (clock) advance(61_000);
    assert.equal((await scan(dev, { uid: '04AABBCCDDEEFF' })).status, 'recorded');
  });

  it('alreadyAssigned: kart zaten bu kişide', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04AABBCCDDEEFF');
    await admin(`/staff/${staff.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.status, 'enrolled');
    assert.equal(r.alreadyAssigned, true);
    await dev.next('state', (d) => d.mode === 'normal');
  });

  it('enrollConflict: kart başka aktif personelde, mod açık kalır', async () => {
    const { dev } = await bringUp();
    await addStaff('Ayşe Demir', '04AABBCCDDEEFF');
    const b = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${b.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.status, 'enrollConflict');
    assert.equal(r.otherStaffName, 'Ayşe Demir');
    assert.equal((await deviceState()).state.mode, 'enroll');
  });

  it('enrollCancel: iptal ile mod normale döner', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${staff.id}/enroll`, {});
    const st = await dev.next('state', (d) => d.mode === 'enroll');
    dev.send('enrollCancel', { sessionId: st.enroll.sessionId });
    const after = await dev.next('state', (d) => d.mode === 'normal');
    assert.ok(after.version > st.version);
  });

  it('60 sn sonra otomatik normale döner', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${staff.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    advance(59_000);
    await admin('/tick', {});
    assert.ok(await dev.none('state', 200));
    advance(2_000);
    await admin('/tick', {});
    await dev.next('state', (d) => d.mode === 'normal');
  });

  it('süresi dolmuş modda gelen okutma tanımlama sayılmaz', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${staff.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    advance(61_000);
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.status, 'unknownCard');
  });

  it('queued okutma tanımlama sayılmaz', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${staff.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    const r = await scan(dev, { uid: '04AABBCCDDEEFF', queued: true, scannedAt: ist(nowMs() - MIN) });
    assert.equal(r.status, 'unknownCard');
    assert.equal((await deviceState()).state.mode, 'enroll');
  });

  it('kart başka kişiye geçer, eski hareketler eski kişide kalır (geçmiş yeniden yazılmaz)', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const a = await addStaff('Eski Sahip', '04AABBCCDDEEFF');
    const b = await addStaff('Yeni Sahip');
    advance(10 * MIN);
    assert.equal((await scan(dev, { uid: '04AABBCCDDEEFF' })).staffName, 'Eski Sahip');
    // active holder blocks the move
    await admin(`/staff/${b.id}/enroll`, {});
    const conflictState = await dev.next('state', (d) => d.mode === 'enroll');
    const conflict = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(conflict.status, 'enrollConflict');
    // after the holder is passive the card can move
    await admin(`/staff/${a.id}/active`, { active: false });
    advance(10 * MIN);
    await admin('/tick', {}); // the 60 s window of the first attempt is over
    await admin(`/staff/${b.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll' && d.version > conflictState.version);
    const moved = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(moved.status, 'enrolled');
    await dev.next('state', (d) => d.mode === 'normal');
    advance(2 * MIN);
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.staffName, 'Yeni Sahip');
    assert.equal((await movementsOf(a.id)).length, 1);
    assert.equal((await movementsOf(b.id)).length, 1);
    // a late queued scan from before the move still resolves to the old holder
    const late = await scan(dev, { uid: '04AABBCCDDEEFF', queued: true, scannedAt: ist(nowMs() - 15 * MIN) });
    assert.equal(late.status, 'inactiveStaff');
    assert.equal(late.staffName, 'Eski Sahip');
    // history stays: two assignments, first one closed
    const cards = (await admin('/cards')).body.filter((c) => c.uid === '04AABBCCDDEEFF');
    assert.equal(cards.length, 2);
    assert.ok(cards[0].to);
    assert.equal(cards[1].to, null);
  });

  it('kişinin yeni kartı eski kartını kapatır', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUp();
    const a = await addStaff('Ahmet Yılmaz', '04AAAAAAAAAAAA');
    advance(MIN);
    await admin(`/staff/${a.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    assert.equal((await scan(dev, { uid: '04BBBBBBBBBBBB' })).status, 'enrolled');
    await dev.next('state', (d) => d.mode === 'normal');
    advance(MIN);
    assert.equal((await scan(dev, { uid: '04AAAAAAAAAAAA' })).status, 'unknownCard');
    assert.equal((await scan(dev, { uid: '04BBBBBBBBBBBB' })).status, 'recorded');
  });
});

// ---------- state, report, commands ----------

describe('Durum, rapor, komutlar (§2.5, 2.8, 2.9)', { skip: NO_ADMIN }, () => {
  it('ayar değişince sürüm artar ve tam durum itilir', async () => {
    const { dev, welcome } = await bringUp();
    const v0 = welcome.state.version;
    const r = await admin('/config', { brightness: 55, qr: { periodSec: 30 } });
    assert.equal(r.status, 200);
    const st = await dev.next('state');
    assert.equal(st.version, v0 + 1);
    assert.equal(st.config.brightness, 55);
    assert.equal(st.config.qr.periodSec, 30);
    assert.equal(st.config.volume, welcome.state.config.volume);
    assert.equal(st.mode, 'normal');
    // no-op patch does not bump
    await admin('/config', { brightness: 55 });
    assert.ok(await dev.none('state', 250));
  });

  it('PIN salt + SHA-256(salt‖pin) olarak saklanır', async () => {
    const { dev } = await bringUp();
    await admin('/config', { adminPin: '4321' });
    const st = await dev.next('state');
    const salt = Buffer.from(st.config.adminPin.salt, 'base64url');
    const hash = crypto.createHash('sha256').update(Buffer.concat([salt, Buffer.from('4321')])).digest('base64url');
    assert.equal(st.config.adminPin.hash, hash);
    assert.ok(!JSON.stringify(st).includes('4321'));
  });

  it('geçersiz ayar 400', async () => {
    await bringUp();
    assert.equal((await admin('/config', { brightness: 500 })).status, 400);
  });

  it('PIN uzunluğu state.config.adminPin.length ile gider (4-6), dışı 400', async () => {
    const { dev } = await bringUp();
    await admin('/config', { adminPin: '654321' });
    const st = await dev.next('state');
    assert.equal(st.config.adminPin.length, 6);
    const salt = Buffer.from(st.config.adminPin.salt, 'base64url');
    const hash = crypto.createHash('sha256').update(Buffer.concat([salt, Buffer.from('654321')])).digest('base64url');
    assert.equal(st.config.adminPin.hash, hash);
    for (const bad of ['123', '1234567', 'abcd']) assert.equal((await admin('/config', { adminPin: bad })).status, 400, bad);
  });

  it('firmware sürümleri welcome ile gelir, değişince tam durum itilir', async () => {
    const { creds, dev, welcome } = await bringUp();
    const v0 = welcome.state.version;
    const r = await admin('/firmware', { latest: '0.10.0', min: '0.9.1' });
    assert.equal(r.status, 200);
    const st = await dev.next('state');
    assert.equal(st.version, v0 + 1);
    assert.deepEqual(st.firmware, { latest: '0.10.0', min: '0.9.1' });
    assert.equal(st.config.brightness, welcome.state.config.brightness);
    // no-op does not bump
    await admin('/firmware', { latest: '0.10.0' });
    assert.ok(await dev.none('state', 250));
    // a reconnect gets the same values in welcome
    dev.ws.close(1000);
    await dev.closed();
    const dev2 = await connectRaw(creds);
    dev2.send('hello', helloD());
    assert.deepEqual((await dev2.next('welcome')).state.firmware, { latest: '0.10.0', min: '0.9.1' });
  });

  it('geçersiz firmware sürümü 400 (biçim, min > latest)', async () => {
    await bringUp();
    assert.equal((await admin('/firmware', { latest: '1.0' })).status, 400);
    assert.equal((await admin('/firmware', { latest: 'v1.0.0' })).status, 400);
    assert.equal((await admin('/firmware', { latest: '1.0.0', min: '1.0.1' })).status, 400);
  });

  it('semver karşılaştırması sayısal (0.10.0 > 0.9.0, metin sırası değil)', () => {
    assert.equal(compareSemver('0.10.0', '0.9.0'), 1);
    assert.equal(compareSemver('0.1.0', '0.1.0'), 0);
    assert.equal(compareSemver('1.2.3', '1.10.0'), -1);
    assert.equal(compareSemver('1.2', '1.2.0'), null);
  });

  it('otaUpdate komutu artık kabul edilmez (400) ve cihaza gitmez', async () => {
    const { dev } = await bringUp();
    const r = await admin('/command', { name: 'otaUpdate', args: { version: '9.9.9', url: 'https://x/y', sha256: 'aa', size: 1 } });
    assert.equal(r.status, 400);
    assert.ok(await dev.none('command', 250));
  });

  it('report saklanır', async () => {
    const { dev } = await bringUp();
    dev.send('report', { rssi: -63, freeHeap: 81234, freePsram: 7340032, queueLength: 2, uptimeSec: 3600, nfcOk: true, fw: '0.1.0' });
    await waitFor(async () => (await deviceState()).lastReport?.rssi === -63);
    assert.equal((await deviceState()).lastReport.queueLength, 2);
  });

  it('reboot / identify komutu gider, ack eşleşir', async () => {
    const { dev } = await bringUp();
    for (const name of ['reboot', 'identify']) {
      const r = await admin('/command', { name });
      assert.equal(r.status, 200);
      const cmd = await dev.next('command', (d) => d.name === name);
      assert.equal(cmd.commandId, r.body.commandId);
      dev.send('ack', { commandId: cmd.commandId, ok: true });
      await waitFor(async () => (await admin('/state')).body.commands.find((c) => c.commandId === cmd.commandId)?.ok === true);
    }
  });

  it('cihaz çevrimdışıyken komut 409', async () => {
    assert.equal((await admin('/command', { name: 'reboot' })).status, 409);
  });

  it('unpair ack sonrası token sunucuda da geçersiz olur', async () => {
    const { creds, dev } = await bringUp();
    await admin('/command', { name: 'unpair' });
    const cmd = await dev.next('command', (d) => d.name === 'unpair');
    dev.send('ack', { commandId: cmd.commandId, ok: true });
    assert.equal((await dev.closed()).code, 4401);
    await assert.rejects(connectRaw(creds), (e) => e.status === 401);
  });
});

// ---------- QR ----------

describe('QR ile giriş (§3, §4)', { skip: NO_ADMIN }, () => {
  const DEV_IP = '192.168.1.40';

  async function qrSetup(opts = {}) {
    const up = await bringUp({ ip: opts.ip ?? DEV_IP });
    const staff = await addStaff('Ayşe Demir');
    const staff2 = await addStaff('Mehmet Kaya');
    return { ...up, staff, staff2, period: up.welcome.state.config.qr.periodSec };
  }

  const token = (creds, win, sigWin = win) => `${creds.deviceId}.${win}.${qrSignature(creds.qrSecret, creds.deviceId, sigWin)}`;
  const curWin = (period) => qrWindow(nowMs(), period);

  async function phone(tok, staffId, ip = '192.168.1.77') {
    const r = await fetch(`${BASE}/k/${tok}/checkin`, {
      method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': ip },
      body: JSON.stringify({ staffId }),
    });
    return { status: r.status, body: await r.json() };
  }

  it('geçerli QR: hareket yazılır, cihaza checkin gider', async () => {
    const { creds, dev, staff, period } = await qrSetup();
    const r = await phone(token(creds, curWin(period)), staff.id);
    assert.equal(r.status, 200);
    assert.equal(r.body.ok, true);
    assert.equal(r.body.direction, 'in');
    const ci = await dev.next('checkin');
    assert.equal(ci.staffName, 'Ayşe Demir');
    assert.equal(ci.direction, 'in');
    assert.equal(ci.source, 'qr');
    assert.match(ci.at, /Z$/);
    const m = await movementsOf(staff.id);
    assert.equal(m.length, 1);
    assert.equal(m[0].source, 'qr');
  });

  it('komşu pencereler (±1) kabul, ±2 süresi dolmuş (410)', async () => {
    const { creds, staff, staff2, period } = await qrSetup();
    const w = curWin(period);
    assert.equal((await phone(token(creds, w - 1), staff.id)).status, 200);
    assert.equal((await phone(token(creds, w + 1), staff2.id)).status, 200);
    const exp = await phone(token(creds, w - 2), staff.id);
    assert.equal(exp.status, 410);
    assert.equal(exp.body.code, 'expired');
    assert.equal((await phone(token(creds, w + 2), staff.id)).body.code, 'expired');
  });

  it('süre ilerleyince eski kod geçersiz olur', { skip: NO_CLOCK }, async () => {
    const { creds, staff, period } = await qrSetup();
    const tok = token(creds, curWin(period));
    advance(3 * period * 1000);
    assert.equal((await phone(tok, staff.id)).body.code, 'expired');
  });

  it('bozuk imza 403, bozuk biçim 400', async () => {
    const { creds, staff, period } = await qrSetup();
    const w = curWin(period);
    const bad = await phone(token(creds, w, w + 5), staff.id);
    assert.equal(bad.status, 403);
    assert.equal(bad.body.code, 'badSignature');
    assert.equal((await phone('K7Q2.abc', staff.id)).status, 400);
  });

  it('aynı personel aynı pencereyi bir kez kullanır; başka personel kullanabilir', async () => {
    const { creds, staff, staff2, period } = await qrSetup();
    const tok = token(creds, curWin(period));
    assert.equal((await phone(tok, staff.id)).status, 200);
    const again = await phone(tok, staff.id);
    assert.equal(again.status, 409);
    assert.equal(again.body.code, 'replay');
    assert.equal((await phone(tok, staff2.id)).status, 200);
  });

  it('farklı pencerede 60 sn içinde ikinci QR yeni kayıt açmaz', { skip: NO_CLOCK }, async () => {
    const { creds, staff, period } = await qrSetup();
    assert.equal((await phone(token(creds, curWin(period)), staff.id)).body.direction, 'in');
    advance(period * 1000);
    const r = await phone(token(creds, curWin(period)), staff.id);
    assert.equal(r.status, 200);
    assert.equal(r.body.duplicate, true);
    assert.equal((await movementsOf(staff.id)).length, 1);
  });

  it('cihaz çevrimdışıysa 503 deviceOffline', async () => {
    const { creds, dev, staff, period } = await qrSetup();
    dev.ws.close();
    await waitFor(async () => (await deviceState()).online === false);
    const r = await phone(token(creds, curWin(period)), staff.id);
    assert.equal(r.status, 503);
    assert.equal(r.body.code, 'deviceOffline');
  });

  it('farklı ağ: reddedilir; aynı /24 özel ağ ve aynı genel IP kabul', async () => {
    const { creds, staff, staff2, period } = await qrSetup();
    const tok = token(creds, curWin(period));
    const other = await phone(tok, staff.id, '192.168.2.5');
    assert.equal(other.status, 403);
    assert.equal(other.body.code, 'differentNetwork');
    assert.equal((await phone(tok, staff.id, '8.8.8.8')).body.code, 'differentNetwork');
    assert.equal((await phone(tok, staff.id, '192.168.1.200')).status, 200);
    // public IPs: must be equal
    await admin('/reset', {});
    const up = await bringUp({ ip: '203.0.113.50' });
    const s = await addStaff('Ayşe Demir');
    const t2 = token(up.creds, curWin(period));
    assert.equal((await phone(t2, s.id, '203.0.113.51')).body.code, 'differentNetwork');
    assert.equal((await phone(t2, s.id, '203.0.113.50')).status, 200);
    assert.ok(staff2);
  });

  it('bilinmeyen / pasif personel reddedilir', async () => {
    const { creds, staff, period } = await qrSetup();
    const tok = token(creds, curWin(period));
    assert.equal((await phone(tok, 'yok')).body.code, 'unknownStaff');
    await admin(`/staff/${staff.id}/active`, { active: false });
    assert.equal((await phone(tok, staff.id)).body.code, 'inactiveStaff');
  });

  it('telefon sayfası açılır ve personel listesini verir', async () => {
    const { creds, period } = await qrSetup();
    const tok = token(creds, curWin(period));
    const page = await fetch(`${BASE}/k/${tok}`);
    assert.equal(page.status, 200);
    assert.match(await page.text(), /<html lang="tr">/);
    const list = await (await fetch(`${BASE}/k/${tok}/staff`)).json();
    assert.deepEqual(list.staff.map((s) => s.name).sort(), ['Ayşe Demir', 'Mehmet Kaya']);
  });
});

// ---------- fault injection ----------

describe('Hata deneme', { skip: NO_ADMIN }, () => {
  it('scanResult gecikmesi', async () => {
    const { dev } = await bringUp();
    await addStaff('Kişi', '04A1B2C3D4E5F6');
    await admin('/faults', { delayScanResult: true, delaySec: 0.4 });
    const t0 = Date.now();
    const r = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r.status, 'recorded');
    assert.ok(Date.now() - t0 >= 350);
  });

  it('bağlantıyı kopar', async () => {
    const { dev } = await bringUp();
    assert.equal((await admin('/faults/drop', {})).status, 200);
    assert.ok((await dev.closed()).code);
  });

  it('401 ile reddet / 4426 ile kapat / sunucu kapalı', async () => {
    const creds = await pairDevice();
    await admin('/faults', { reject401: true });
    await assert.rejects(connectRaw(creds), (e) => e.status === 401);
    await admin('/faults', { reject401: false, close4426: true });
    const dev = await connectRaw(creds);
    assert.equal((await dev.closed()).code, 4426);
    await admin('/faults', { close4426: false, serverDown: true });
    await assert.rejects(connectRaw(creds), (e) => e.status === 503);
    const c = await admin('/pair-code', {});
    assert.equal((await postPair({ code: c.body.code, hardware: hw(newMac()) }, uniqueIp())).status, 503);
    await admin('/faults', { serverDown: false });
    const ok = await connectRaw(creds);
    ok.send('hello', helloD());
    await ok.next('welcome');
  });
});

describe('Kapatma kodu kancaları (§2.3: 4409, 4426)', { skip: NO_ADMIN }, () => {
  it('close4426: bağlanır bağlanmaz 4426 ile kapatır, kanca kapanınca normal bağlanır', async () => {
    const creds = await pairDevice();
    await admin('/faults', { close4426: true });
    for (let i = 0; i < 2; i++) assert.equal((await (await connectRaw(creds)).closed()).code, 4426);
    await admin('/faults', { close4426: false });
    const ok = await connectRaw(creds);
    ok.send('hello', helloD());
    await ok.next('welcome');
  });

  it('close4409: bağlanır bağlanmaz 4409 ile kapatır, kanca kapanınca normal bağlanır', async () => {
    const creds = await pairDevice();
    await admin('/faults', { close4409: true });
    assert.equal((await (await connectRaw(creds)).closed()).code, 4409);
    assert.equal((await admin('/state')).body.faults.close4409, true);
    await admin('/faults', { close4409: false });
    const ok = await connectRaw(creds);
    ok.send('hello', helloD());
    await ok.next('welcome');
  });
});

describe('capabilities (§2.4)', { skip: NO_ADMIN }, () => {
  it('"qr" yeteneği bildirmeyen cihaz için QR girişi kapalı sayılır', async () => {
    const creds = await pairDevice();
    const dev = await connectRaw(creds, { ip: '192.168.1.40' });
    dev.send('hello', helloD({ capabilities: ['nfc', 'audio'] }));
    const w = await dev.next('welcome');
    const staff = await addStaff('Ayşe Demir');
    const win = qrWindow(nowMs(), w.state.config.qr.periodSec);
    const r = await fetch(`${BASE}/k/${creds.deviceId}.${win}.${qrSignature(creds.qrSecret, creds.deviceId, win)}/checkin`, {
      method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': '192.168.1.77' },
      body: JSON.stringify({ staffId: staff.id }),
    });
    assert.equal(r.status, 403);
    assert.equal((await r.json()).code, 'qrDisabled');
    assert.equal((await movementsOf(staff.id)).length, 0);
  });
});

// ---------- v3: roster, day state, local result ----------

const DAY = 24 * HOUR;
const isoZ = (ms) => new Date(ms).toISOString().replace(/\.\d{3}Z$/, 'Z');
const istDay = (ms) => new Date(ms + 3 * HOUR).toISOString().slice(0, 10);
const frameSize = (t, d) => Buffer.byteLength(JSON.stringify({ t, d }), 'utf8');

/** 50 maximal-ish people: long Turkish names, 4 cards and a birthday each. */
const bigRoster = (n, prefix = 'p') => Array.from({ length: n }, (_, i) => ({
  id: `${prefix}${i + 1}`, name: `${'Ş'.repeat(30)}${String(i).padStart(2, '0')}`, active: true,
  cards: [0, 1, 2, 3].map((j) => `04${(i * 4 + j).toString(16).toUpperCase().padStart(12, '0')}`), birthday: '03-15',
}));

describe('Liste: localResult (§2.11)', { skip: NO_ADMIN }, () => {
  it('v3 cihaz boş liste ve dayState alır (sıra: welcome, liste, dayState); yeteneksiz cihaz hiçbirini almaz', async () => {
    const { creds, dev, day, parts } = await bringUpV3();
    assert.deepEqual(parts, [{ version: 0, part: 1, parts: 1, staff: [] }]);
    assert.match(day.date, /^\d{4}-\d\d-\d\d$/);
    assert.deepEqual(day.staff, []);
    assert.deepEqual(dev.seen.slice(0, 3), ['welcome', 'rosterSnapshot', 'dayState']);
    dev.ws.close();
    await dev.closed();
    const old = await connectRaw(creds);
    old.send('hello', helloD());
    await old.next('welcome');
    assert.equal(await old.none('rosterSnapshot', 150), true);
    assert.equal(await old.none('dayState', 150), true);
    await addStaff('Yeni Kişi');
    assert.equal(await old.none('rosterDelta', 150), true);
  });

  it('hello.rosterVersion sunucuyla eşitse liste gönderilmez; farklıysa ya da null ise gönderilir', async () => {
    const a = await addStaff('A');
    assert.equal(a.id.length > 0, true);
    const ver = (await admin('/roster')).body.version;
    const first = await bringUpV3({ rosterVersion: ver });
    assert.deepEqual(first.parts, []);
    assert.deepEqual(first.dev.seen.slice(0, 2), ['welcome', 'dayState']);
    first.dev.ws.close();
    await first.dev.closed();
    for (const rosterVersion of [ver - 1, ver + 5, null]) {
      const up = await bringUpV3({ creds: first.creds, rosterVersion });
      assert.equal(up.parts.length, 1, `rosterVersion ${rosterVersion}`);
      assert.equal(up.parts[0].version, ver);
      assert.deepEqual(up.parts[0].staff.map((s) => s.id), [a.id]);
      up.dev.ws.close();
      await up.dev.closed();
    }
  });

  it('ad, aktiflik ve değişiklik yok: ardışık tam kişi delta\'ları', async () => {
    const { dev } = await bringUpV3();
    const s = await addStaff('İlk Ad');
    const first = await dev.next('rosterDelta');
    assert.equal(first.baseVersion, 0);
    assert.deepEqual(first.upsert, [{ id: s.id, name: 'İlk Ad', active: true, cards: [] }]);
    const changed = await admin('/roster/change', { upsert: [{ id: s.id, name: 'Yeni Ad', active: false, cards: [] }] });
    assert.equal(changed.status, 200);
    const delta = await dev.next('rosterDelta');
    assert.equal(delta.version, 2);
    assert.deepEqual(delta.upsert, [{ id: s.id, name: 'Yeni Ad', active: false, cards: [] }]);
    await admin('/roster/change', { upsert: delta.upsert });
    assert.equal(await dev.none('rosterDelta', 150), true);
    assert.equal((await admin('/roster')).body.version, 2);
  });

  it('kart atomik devri ve kişi silme', async () => {
    const { dev } = await bringUpV3();
    const a = await addStaff('A'); await dev.next('rosterDelta');
    const b = await addStaff('B'); await dev.next('rosterDelta');
    const uid = '04A1B2C3D4E5F6';
    assert.equal((await admin('/roster/change', { upsert: [{ id: a.id, name: 'A', active: true, cards: [uid] }] })).status, 200);
    await dev.next('rosterDelta');
    const moved = await admin('/roster/change', { upsert: [
      { id: a.id, name: 'A', active: true, cards: [] },
      { id: b.id, name: 'B', active: true, cards: [uid] },
    ] });
    assert.equal(moved.status, 200);
    const delta = await dev.next('rosterDelta');
    assert.equal(delta.upsert.length, 2);
    assert.deepEqual(delta.upsert.map((s) => s.cards), [[], [uid]]);
    assert.equal((await admin('/cards')).body.filter((x) => x.uid === uid).length, 2);
    assert.equal((await admin('/roster/change', { removed: [a.id] })).status, 200);
    assert.deepEqual((await dev.next('rosterDelta')).removed, [a.id]);
  });

  it('rosterSync tam listeyi döner', async () => {
    const { dev } = await bringUpV3();
    const s = await addStaff('A');
    await dev.next('rosterDelta');
    dev.send('rosterSync', {});
    const snap = await dev.next('rosterSnapshot');
    assert.equal(snap.version, 1);
    assert.equal(snap.part, 1);
    assert.equal(snap.parts, 1);
    assert.equal(snap.staff[0].id, s.id);
  });

  it('report.roster.version farklıysa tam liste gider; aynıysa ya da roster yoksa gitmez', async () => {
    await addStaff('A');
    const ver = (await admin('/roster')).body.version;
    const { dev } = await bringUpV3({ rosterVersion: ver });
    dev.send('report', { fw: '0.1.0', roster: { version: ver, count: 1, syncedAt: null } });
    dev.send('report', { fw: '0.1.0' });
    assert.equal(await dev.none('rosterSnapshot', 200), true);
    dev.send('report', { fw: '0.1.0', roster: { version: ver - 1, count: 0, syncedAt: null } });
    const snap = await dev.next('rosterSnapshot');
    assert.equal(snap.version, ver);
    assert.equal(snap.staff.length, 1);
    dev.send('report', { fw: '0.1.0', roster: { version: null, count: 0, syncedAt: null } });
    assert.equal((await dev.next('rosterSnapshot')).version, ver);
  });

  it('50 kişilik liste parçalanır: her mesaj ≤ 4096 bayt, parts ≤ 8, kişi bölünmez; delta yerine tam liste gider', async () => {
    const { dev } = await bringUpV3();
    const upsert = bigRoster(50);
    assert.equal((await admin('/roster/change', { upsert })).status, 200);
    const last = await dev.next('rosterSnapshot', (d) => d.part === d.parts);
    const all = [...dev.take('rosterSnapshot'), last];
    assert.ok(all.length >= 2 && all.length <= 8, `parts: ${all.length}`);
    assert.deepEqual(all.map((p) => p.part), all.map((_, i) => i + 1));
    for (const p of all) {
      assert.equal(p.parts, all.length);
      assert.equal(p.version, 1);
      assert.ok(frameSize('rosterSnapshot', p) <= 4096, `part ${p.part} is ${frameSize('rosterSnapshot', p)} bytes`);
    }
    const staff = all.flatMap((p) => p.staff);
    assert.deepEqual(staff.map((s) => s.id), upsert.map((s) => s.id));
    assert.ok(Buffer.byteLength(JSON.stringify({ version: 1, staff }), 'utf8') <= 16384);
    assert.equal(await dev.none('rosterDelta', 150), true);
  });

  it('4096 baytı aşan değişiklik delta yerine tam liste olur, küçük değişiklik delta kalır', async () => {
    const { dev } = await bringUpV3();
    const a = await addStaff('A'); await dev.next('rosterDelta');
    assert.equal((await admin('/roster/change', { upsert: bigRoster(30, 'q') })).status, 200);
    const last = await dev.next('rosterSnapshot', (d) => d.part === d.parts);
    const all = [...dev.take('rosterSnapshot'), last];
    assert.equal(all.flatMap((p) => p.staff).length, 31);
    assert.equal(last.version, 2);
    assert.equal(await dev.none('rosterDelta', 150), true);
    await admin('/roster/change', { upsert: [{ id: a.id, name: 'A2', active: true, cards: [] }] });
    assert.equal((await dev.next('rosterDelta')).version, 3);
  });

  it('51. kişi ve sınırı aşan değişiklik atomik reddedilir; silme + ekleme aynı değişiklikte sığarsa kabul', async () => {
    const { dev } = await bringUpV3();
    assert.equal((await admin('/roster/change', { upsert: bigRoster(50) })).status, 200);
    await dev.next('rosterSnapshot', (d) => d.part === d.parts);
    dev.take('rosterSnapshot');
    const base = (await admin('/roster')).body;
    assert.equal(base.staff.length, 50);
    assert.equal((await admin('/staff', { name: 'Elli Bir' })).status, 400);
    assert.equal((await admin('/roster/change', { upsert: [{ id: 'extra', name: 'X', active: true, cards: [] }] })).status, 400);
    assert.deepEqual((await admin('/roster')).body, base);
    assert.equal(await dev.none('rosterDelta', 150), true);
    assert.equal(await dev.none('rosterSnapshot', 50), true);
    const swap = await admin('/roster/change', { removed: ['p1'], upsert: [{ id: 'extra', name: 'X', active: true, cards: [] }] });
    assert.equal(swap.status, 200);
    assert.equal((await dev.next('rosterDelta')).removed[0], 'p1');
  });

  it('kapasite dışı kişi alanları (UTF-8, UID, kart sayısı) atomik reddedilir', async () => {
    const { dev } = await bringUpV3();
    const s = await addStaff('A'); await dev.next('rosterDelta');
    const base = (await admin('/roster')).body;
    const bad = [
      { id: 'ğ'.repeat(16), name: 'A', active: true, cards: [] },
      { id: s.id, name: 'ğ'.repeat(32), active: true, cards: [] },
      { id: s.id, name: 'A', active: true, cards: ['08112233'] },
      { id: s.id, name: 'A', active: true, cards: Array(5).fill('04A1B2C3D4E5F6') },
    ];
    for (const row of bad) assert.equal((await admin('/roster/change', { upsert: [row] })).status, 400);
    assert.deepEqual((await admin('/roster')).body, base);
    assert.equal(await dev.none('rosterDelta', 150), true);
  });

  it('doğum günü: varsa gider, boşsa alan yok, geçersiz değer reddedilir', async () => {
    const { dev } = await bringUpV3();
    const s = await addStaff('A'); await dev.next('rosterDelta');
    assert.equal('birthday' in (await admin('/roster')).body.staff[0], false);
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '03-15' }] })).status, 200);
    assert.equal((await dev.next('rosterDelta')).upsert[0].birthday, '03-15');
    dev.send('rosterSync', {});
    assert.equal((await dev.next('rosterSnapshot')).staff[0].birthday, '03-15');
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '02-29' }] })).status, 200);
    await dev.next('rosterDelta');
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '' }] })).status, 200);
    assert.deepEqual((await dev.next('rosterDelta')).upsert, [{ id: s.id, name: 'A', active: true, cards: [] }]);
    const base = (await admin('/roster')).body;
    for (const birthday of ['13-01', '02-30', '3-5', 'abc', '00-10', '04-31', '12-00', 315, null]) {
      assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday }] })).status, 400, String(birthday));
    }
    assert.deepEqual((await admin('/roster')).body, base);
    const created = await admin('/staff', { name: 'B', birthday: '07-04' });
    assert.equal(created.status, 201);
    assert.equal((await dev.next('rosterDelta')).upsert[0].birthday, '07-04');
    assert.equal((await admin('/staff', { name: 'C', birthday: '99-99' })).status, 400);
  });

  it('süreçteki saklı liste sınırı (50) aşıyorsa rosterError gider, kırpılmış liste gitmez', { skip: INPROC }, async () => {
    const creds = await pairDevice();
    app.core.data.staff = Array.from({ length: 51 }, (_, i) => ({ id: `st${i + 1}`, name: 'A', active: true }));
    const dev = await connectRaw(creds);
    dev.send('hello', helloD({ capabilities: ['nfc', 'localResult'] }));
    await dev.next('welcome');
    assert.equal((await dev.next('rosterError')).code, 'invalidRoster');
    assert.equal(await dev.none('rosterSnapshot', 150), true);
  });
});

describe('Okutma ve günün sayımı: localResult (§2.6, §2.12)', { skip: NO_ADMIN }, () => {
  it('queued okutma: hareket zamanı scannedAt; scanResult today taşır (date, count, lastAt)', async () => {
    const { dev } = await bringUpV3();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const t1 = nowMs() - 20 * MIN;
    const t2 = nowMs() - 10 * MIN;
    const r1 = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(t1), shownDirection: 'in' });
    assert.equal(r1.status, 'recorded');
    assert.equal(r1.staffId, staff.id);
    assert.equal(r1.direction, 'in');
    assert.equal(r1.recordedAt, isoZ(t1));
    assert.deepEqual(r1.today, { date: istDay(nowMs()), count: 1, lastAt: isoZ(t1) });
    const r2 = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(t2), shownDirection: 'out' });
    assert.equal(r2.direction, 'out');
    assert.deepEqual(r2.today, { date: istDay(nowMs()), count: 2, lastAt: isoZ(t2) });
    const m = await movementsOf(staff.id);
    assert.deepEqual(m.map((x) => x.ts), [Math.floor(t1 / 1000) * 1000, Math.floor(t2 / 1000) * 1000]);
    assert.ok(m.every((x) => x.queued === true && x.source === 'card'));
    // 60 s rule on the server: duplicate keeps the previous direction and the same day count
    const dup = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(t2 + 30_000) });
    assert.equal(dup.status, 'duplicate');
    assert.equal(dup.direction, 'out');
    assert.equal(dup.today.count, 2);
    assert.equal((await movementsOf(staff.id)).length, 2);
  });

  it('pasif personel staffId + today ile döner; tanımsız kartta staffId / today yok', async () => {
    const { dev } = await bringUpV3();
    const staff = await addStaff('Pasif', '04A1B2C3D4E5F6');
    await admin(`/staff/${staff.id}/active`, { active: false });
    const r = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - MIN) });
    assert.equal(r.status, 'inactiveStaff');
    assert.equal(r.staffId, staff.id);
    assert.deepEqual(r.today, { date: istDay(nowMs()), count: 0, lastAt: null });
    const u = await scan3(dev, { uid: '04FFEEDDCCBBAA', scannedAt: ist(nowMs() - MIN) });
    assert.equal(u.status, 'unknownCard');
    assert.equal('staffId' in u, false);
    assert.equal('today' in u, false);
  });

  it('7 günden eski / 5 dk\'dan ileri rejected; queued:false tanımlama dışında rejected; timeUnknown kabul edilmez', async () => {
    const { dev } = await bringUpV3();
    const staff = await addStaff('Kişi', '04A1B2C3D4E5F6');
    assert.equal((await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - 7 * DAY - MIN) })).status, 'rejected');
    assert.equal((await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() + 6 * MIN) })).status, 'rejected');
    const live = await scan(dev, { uid: '04A1B2C3D4E5F6' }); // queued:false outside enrollment
    assert.equal(live.status, 'rejected');
    const unk = await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, extra: { timeUnknown: true, scannedAt: null } });
    assert.equal(unk.status, 'rejected');
    assert.equal((await admin('/time-unknown')).body.length, 0);
    assert.equal((await movementsOf(staff.id)).length, 0);
    assert.equal((await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - 6 * DAY) })).status, 'recorded');
  });

  it('tanımlama canlı gider (queued:false); enrolled sonucu staffId + today taşır', async () => {
    const { dev } = await bringUpV3();
    const staff = await addStaff('Ahmet Yılmaz');
    await admin(`/staff/${staff.id}/enroll`, {});
    await dev.next('state', (d) => d.mode === 'enroll');
    const r = await scan(dev, { uid: '04AABBCCDDEEFF' });
    assert.equal(r.status, 'enrolled');
    assert.equal(r.staffId, staff.id);
    assert.deepEqual(r.today, { date: istDay(nowMs()), count: 0, lastAt: null });
    assert.equal((await movementsOf(staff.id)).length, 0);
  });

  it('shownDirection sunucunun yönüyle farklıysa günlüğe "yön uyuşmazlığı" yazılır; sonuç sunucunun yönüdür', async () => {
    const { dev } = await bringUpV3();
    await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    const bad = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - 30 * MIN), shownDirection: 'out', scanId: '412-700001' });
    assert.equal(bad.direction, 'in');
    const ok = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - 20 * MIN), shownDirection: 'out', scanId: '412-700002' });
    assert.equal(ok.direction, 'out');
    const none = await scan3(dev, { uid: '04A1B2C3D4E5F6', scannedAt: ist(nowMs() - 10 * MIN), shownDirection: null, scanId: '412-700003' });
    assert.equal(none.direction, 'in');
    const log = (await admin('/messages')).body.filter((e) => e.t === 'mismatch');
    assert.equal(log.length, 1);
    assert.match(log[0].text, /yön uyuşmazlığı/);
    assert.match(log[0].text, /412-700001/);
    const list = (await admin('/mismatches')).body;
    assert.deepEqual(list.map((x) => [x.scanId, x.shownDirection, x.direction]), [['412-700001', 'out', 'in']]);
  });

  it('QR girişi: checkin today taşır, ayrıca dayState gitmez', async () => {
    const DEV_IP = '192.168.1.40';
    const { creds, dev, welcome } = await bringUpV3({ ip: DEV_IP });
    const staff = await addStaff('Ayşe Demir');
    const win = qrWindow(nowMs(), welcome.state.config.qr.periodSec);
    const r = await fetch(`${BASE}/k/${creds.deviceId}.${win}.${qrSignature(creds.qrSecret, creds.deviceId, win)}/checkin`, {
      method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': '192.168.1.77' },
      body: JSON.stringify({ staffId: staff.id }),
    });
    assert.equal(r.status, 200);
    const ci = await dev.next('checkin');
    assert.equal(ci.staffId, staff.id);
    assert.equal(ci.today.count, 1);
    assert.equal(ci.today.date, istDay(nowMs()));
    assert.match(ci.today.lastAt, /Z$/);
    assert.equal(await dev.none('dayState', 250), true);
  });
});

describe('dayState (§2.12)', { skip: NO_ADMIN }, () => {
  it('welcome sonrası bugün hareketi olan bütün kişiler gelir', async () => {
    const a = await addStaff('A');
    const b = await addStaff('B');
    await addStaff('C');
    for (const s of [a, a, b]) assert.equal((await admin(`/staff/${s.id}/movement`, {})).status, 201);
    const { day } = await bringUpV3();
    assert.equal(day.date, istDay(nowMs()));
    assert.deepEqual(day.staff.map((s) => [s.id, s.count]), [[a.id, 2], [b.id, 1]]);
    assert.ok(day.staff.every((s) => /Z$/.test(s.lastAt)));
  });

  it('elle hareket ekleme / silme dayState tetikler; bugün dışı reddedilir', async () => {
    const { dev } = await bringUpV3();
    const a = await addStaff('A');
    const b = await addStaff('B');
    const m1 = await admin(`/staff/${a.id}/movement`, {});
    assert.equal(m1.status, 201);
    assert.equal(m1.body.movement.source, 'manual');
    let ds = await dev.next('dayState');
    assert.deepEqual(ds.staff, [{ id: a.id, count: 1, lastAt: isoZ(m1.body.movement.ts) }]);
    await admin(`/staff/${a.id}/movement`, {});
    await dev.next('dayState');
    await admin(`/staff/${b.id}/movement`, {});
    ds = await dev.next('dayState');
    assert.deepEqual(ds.staff.map((s) => [s.id, s.count]), [[a.id, 2], [b.id, 1]]);
    assert.equal((await admin(`/movements/${m1.body.movement.id}/delete`, {})).status, 200);
    ds = await dev.next('dayState');
    assert.deepEqual(ds.staff.map((s) => [s.id, s.count]), [[a.id, 1], [b.id, 1]]);
    assert.equal((await admin(`/staff/${a.id}/movement`, { time: isoZ(nowMs() - 2 * DAY) })).status, 400);
    assert.equal((await admin('/movements/m9999/delete', {})).status, 404);
    assert.equal(await dev.none('dayState', 150), true);
  });

  it('cihaz okutması dayState tetiklemez; geç kayıt araya girip yeniden hesap yapınca tetikler', async () => {
    const { dev } = await bringUpV3();
    const c = await addStaff('C', '04CCCCCCCCCCCC');
    const r = await scan3(dev, { uid: '04CCCCCCCCCCCC', scannedAt: ist(nowMs() - 5 * MIN) });
    assert.equal(r.status, 'recorded');
    assert.equal(await dev.none('dayState', 250), true);
    // a later scan from the device in time order does not trigger either
    await scan3(dev, { uid: '04CCCCCCCCCCCC', scannedAt: ist(nowMs() - 2 * MIN) });
    assert.equal(await dev.none('dayState', 250), true);
    // a late record lands before both: directions are recomputed
    const late = await scan3(dev, { uid: '04CCCCCCCCCCCC', scannedAt: ist(nowMs() - 30 * MIN) });
    assert.equal(late.status, 'recorded');
    const ds = await dev.next('dayState');
    assert.deepEqual(ds.staff.map((s) => [s.id, s.count]), [[c.id, 3]]);
    assert.deepEqual((await movementsOf(c.id)).map((m) => m.direction), ['in', 'out', 'in']);
  });
});

describe('Tanımsız okutmalar (§2.6)', { skip: NO_ADMIN }, () => {
  it('unknownCard dönen kuyruk okutması listelenir; kart atanınca okutma o kişiye hareket olur', async () => {
    const { dev } = await bringUpV3();
    const staff = await addStaff('Ayşe Demir');
    const at = nowMs() - 15 * MIN;
    const r = await scan3(dev, { uid: '04FFEEDDCCBBAA', scannedAt: ist(at) });
    assert.equal(r.status, 'unknownCard');
    // a live scan outside enrollment is rejected and not listed
    assert.equal((await scan(dev, { uid: '04FFEEDDCCBBAB' })).status, 'rejected');
    const list = (await admin('/state')).body.unknownScans;
    assert.equal(list.length, 1);
    assert.equal(list[0].uid, '04FFEEDDCCBBAA');
    assert.equal(list[0].resolved, null);
    const done = await admin(`/unknown-scans/${list[0].id}/assign`, { staffId: staff.id });
    assert.equal(done.status, 200);
    const m = await movementsOf(staff.id);
    assert.equal(m.length, 1);
    assert.equal(m[0].ts, Math.floor(at / 1000) * 1000);
    assert.equal(m[0].queued, true);
    assert.equal(m[0].direction, 'in');
    assert.deepEqual((await dev.next('rosterDelta', (d) => d.upsert[0].cards.length > 0)).upsert[0].cards, ['04FFEEDDCCBBAA']);
    assert.deepEqual((await dev.next('dayState')).staff.map((s) => [s.id, s.count]), [[staff.id, 1]]);
    const after = (await admin('/state')).body.unknownScans[0];
    assert.equal(after.resolved.staffId, staff.id);
    assert.equal(after.resolved.staffName, 'Ayşe Demir');
    assert.equal((await admin(`/unknown-scans/${list[0].id}/assign`, { staffId: staff.id })).status, 400);
    assert.equal((await admin('/unknown-scans/u999/assign', { staffId: staff.id })).status, 404);
  });

  it('kart başka aktif personelde ya da personel pasifse atama reddedilir, okutma listede kalır', async () => {
    const { dev } = await bringUpV3();
    const target = await addStaff('Hedef');
    const holder = await addStaff('Sahip');
    // assigned from now on, so a scan from 6 days ago is unknown for that moment
    assert.equal((await admin(`/staff/${holder.id}/assign-card`, { uid: '04BBBBBBBBBBBB' })).status, 200);
    const r = await scan3(dev, { uid: '04BBBBBBBBBBBB', scannedAt: ist(nowMs() - 6 * DAY) });
    assert.equal(r.status, 'unknownCard', 'card was assigned later than the scan');
    const id = (await admin('/state')).body.unknownScans[0].id;
    const conflict = await admin(`/unknown-scans/${id}/assign`, { staffId: target.id });
    assert.equal(conflict.status, 400);
    assert.match(conflict.body.error, /Sahip/);
    await admin(`/staff/${target.id}/active`, { active: false });
    assert.equal((await admin(`/unknown-scans/${id}/assign`, { staffId: target.id })).status, 400);
    assert.equal((await admin('/state')).body.unknownScans[0].resolved, null);
    assert.equal((await movementsOf(target.id)).length, 0);
  });
});

describe('Yeteneksiz (v1) cihaz', { skip: NO_ADMIN }, () => {
  it('liste, dayState ve today almaz; eski yolu korur (zaman = alış anı, tanımsız okutma yine listelenir)', async () => {
    const { dev } = await bringUp();
    const staff = await addStaff('Ahmet Yılmaz', '04A1B2C3D4E5F6');
    assert.equal(await dev.none('rosterSnapshot', 150), true);
    const r = await scan(dev, { uid: '04A1B2C3D4E5F6' });
    assert.equal(r.status, 'recorded');
    assert.equal('today' in r, false);
    await admin(`/staff/${staff.id}/movement`, {});
    dev.send('report', { fw: '0.1.0', roster: { version: 99, count: 0, syncedAt: null } });
    assert.equal(await dev.none('dayState', 250), true);
    assert.equal(await dev.none('rosterSnapshot', 50), true);
    dev.send('rosterSync', {});
    assert.equal(await dev.none('rosterSnapshot', 150), true);
    assert.equal((await scan(dev, { uid: '04FFEEDDCCBBAA', queued: true, scannedAt: ist(nowMs() - MIN) })).status, 'unknownCard');
    assert.equal((await admin('/state')).body.unknownScans.length, 1);
  });
});

describe('Rapor v3 ve cihaz durum uyarıları (§2.8, §2.9)', { skip: NO_ADMIN }, () => {
  const healthy = (extra = {}) => ({
    fw: '0.1.0', bootId: 412, uptimeSec: 3600, resetReason: 'power',
    roster: { version: 0, count: 0, syncedAt: null },
    queue: { pending: 0, oldestAt: null, freeSlots: 3810 },
    today: { scans: 23 },
    net: { ssid: 'Magaza', rssi: -63, localIp: '192.168.1.40', wsReconnects: 1 },
    time: { source: 'ntp', syncedAt: isoZ(nowMs()) },
    hw: { nfcOk: true, nfcResets: 0, freeHeap: 81234, minFreeHeap: 60211, freePsram: 7340032 },
    config: { brightness: 80, volume: 60 },
    ...extra,
  });
  const codes = async () => (await deviceState()).warnings.map((w) => w.code).sort();

  it('v3 rapor alanları saklanır; sağlıklı rapor uyarı üretmez', async () => {
    const { dev } = await bringUpV3();
    dev.send('report', healthy());
    await waitFor(async () => (await deviceState()).lastReport?.net?.rssi === -63);
    const rep = (await deviceState()).lastReport;
    assert.equal(rep.resetReason, 'power');
    assert.equal(rep.queue.freeSlots, 3810);
    assert.equal(rep.today.scans, 23);
    assert.equal(rep.hw.nfcResets, 0);
    assert.equal(rep.time.source, 'ntp');
    assert.equal(rep.config.volume, 60);
    assert.deepEqual(await codes(), []);
  });

  it('uyarılar: eski sürüm, liste farklı, eski kuyruk, NFC hatası, zayıf sinyal, tekrarlayan çökme', async () => {
    const { dev } = await bringUpV3();
    dev.send('report', healthy({
      fw: '0.0.9', roster: { version: 7, count: 3, syncedAt: null },
      queue: { pending: 2, oldestAt: isoZ(nowMs() - 2 * DAY), freeSlots: 3800 },
      net: { ssid: 'Magaza', rssi: -80, localIp: '192.168.1.40', wsReconnects: 0 },
      hw: { nfcOk: false, nfcResets: 2, freeHeap: 1, minFreeHeap: 1, freePsram: 1 },
    }));
    await waitFor(async () => (await codes()).includes('weakSignal'));
    assert.deepEqual(await codes(), ['nfc', 'oldFirmware', 'oldQueue', 'rosterMismatch', 'weakSignal']);
    // a roster mismatch also triggers the full list
    assert.equal((await dev.next('rosterSnapshot')).version, 0);
    for (const [i, reason] of ['panic', 'watchdog', 'brownout', 'panic'].entries()) {
      dev.send('report', healthy({ bootId: 500 + i, resetReason: reason }));
    }
    await waitFor(async () => (await codes()).includes('resets'));
    assert.deepEqual(await codes(), ['resets']);
  });

  it('3 çökme uyarı üretmez, aynı bootId iki kez sayılmaz', async () => {
    const { dev } = await bringUpV3();
    for (const [i, reason] of ['panic', 'watchdog', 'brownout'].entries()) dev.send('report', healthy({ bootId: 600 + i, resetReason: reason }));
    dev.send('report', healthy({ bootId: 600, resetReason: 'panic' }));
    await waitFor(async () => (await deviceState()).lastReport?.bootId === 600);
    assert.deepEqual(await codes(), []);
  });

  it('20 dakikadır rapor yoksa uyarı', { skip: NO_CLOCK }, async () => {
    const { dev } = await bringUpV3();
    dev.send('report', healthy());
    await waitFor(async () => (await deviceState()).lastReport?.bootId === 412);
    assert.deepEqual(await codes(), []);
    advance(21 * MIN);
    assert.deepEqual(await codes(), ['noReport']);
  });

  it('report komutu gider, ack eşleşir; cihaz raporu yollayınca saklanır', async () => {
    const { dev } = await bringUpV3();
    const r = await admin('/command', { name: 'report' });
    assert.equal(r.status, 200);
    const cmd = await dev.next('command', (d) => d.name === 'report');
    assert.equal(cmd.commandId, r.body.commandId);
    dev.send('ack', { commandId: cmd.commandId, ok: true });
    dev.send('report', healthy({ uptimeSec: 4242 }));
    await waitFor(async () => (await admin('/state')).body.commands.find((c) => c.commandId === cmd.commandId)?.ok === true);
    await waitFor(async () => (await deviceState()).lastReport?.uptimeSec === 4242);
  });
});

describe('Olay günlüğü: events (§2.13)', { skip: NO_ADMIN }, () => {
  const evt = (id, extra = {}) => ({ id, boot: 302, at: '2026-11-13T17:29:43+03:00', upMs: 5120, code: 'nfcLost', a: 2, b: 0, ...extra });
  const bringUpEvents = async () => {
    const creds = await pairDevice();
    const dev = await connectRaw(creds, { ip: '10.1.1.1' });
    dev.send('hello', helloD({ capabilities: ['nfc', 'qr', 'audio', 'localResult', 'events'] }));
    await dev.next('welcome');
    await dev.next('dayState');
    return { creds, dev };
  };
  const stored = async (deviceId) => (await admin(`/events?deviceId=${deviceId}`)).body;

  it('olayları kabul eder, en büyük id ile eventsAck döner, yönetim ucu yeni -> eski sıralar', async () => {
    const { creds, dev } = await bringUpEvents();
    dev.send('events', { items: [evt(116, { code: 'boot', a: 0, b: 400 }), evt(118), evt(117, { code: 'wifiDown', a: 0 })] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 118 });
    const list = await stored(creds.deviceId);
    assert.equal(list.length, 3);
    assert.deepEqual(list.map((e) => e.id), [117, 118, 116]);
    assert.equal(list.find((e) => e.id === 118).code, 'nfcLost');
    assert.equal(list.find((e) => e.id === 118).a, 2);
  });

  it('kuyruk güvenliği kodları (queueGap, queueBadSlot, queueRebuilt) saklanır', async () => {
    const { creds, dev } = await bringUpEvents();
    dev.send('events', { items: [evt(201, { code: 'queueGap', a: 1 }), evt(202, { code: 'queueBadSlot', a: 1 }), evt(203, { code: 'queueRebuilt', a: 40, b: 2 })] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 203 });
    const list = await stored(creds.deviceId);
    const r = list.find((e) => e.id === 203);
    assert.equal(r.code, 'queueRebuilt');
    assert.equal(r.a, 40);
    assert.equal(r.b, 2);
    assert.ok(list.some((e) => e.code === 'queueGap') && list.some((e) => e.code === 'queueBadSlot'));
  });

  it('aynı (boot, id) bir kez saklanır ama yine eventsAck döner; farklı boot ayrı olaydır', async () => {
    const { creds, dev } = await bringUpEvents();
    dev.send('events', { items: [evt(5)] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 5 });
    dev.send('events', { items: [evt(5)] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 5 });
    dev.send('events', { items: [evt(5, { boot: 303 })] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 5 });
    assert.equal((await stored(creds.deviceId)).length, 2);
  });

  it('events yeteneğini bildirmeyen cihazdan gelen mesaj bilinmeyen tür gibi yok sayılır', async () => {
    const { creds, dev } = await bringUp();
    dev.send('events', { items: [evt(1)] });
    assert.equal(await dev.none('eventsAck', 250), true);
    assert.equal(await dev.none('error', 50), true);
    assert.equal((await stored(creds.deviceId)).length, 0);
  });

  it('bozuk items badMessage döner, eventsAck yok, hiçbir şey saklanmaz', async () => {
    const { creds, dev } = await bringUpEvents();
    for (const items of [undefined, 'x', [], [evt(1), { id: -1, boot: 1, code: 'boot' }], [evt(1, { code: 7 })], [evt(1, { a: 1.5 })], Array.from({ length: 21 }, (_, i) => evt(i + 1))]) {
      dev.send('events', { items });
      assert.equal((await dev.next('error')).code, 'badMessage');
    }
    assert.equal(await dev.none('eventsAck', 100), true);
    assert.equal((await stored(creds.deviceId)).length, 0);
  });

  it('cihaz başına son 500 olay saklanır (en eskiler düşer)', async () => {
    const { creds, dev } = await bringUpEvents();
    for (let start = 1; start <= 520; start += 20) {
      dev.send('events', { items: Array.from({ length: Math.min(20, 521 - start) }, (_, i) => evt(start + i)) });
    }
    await waitFor(async () => (await stored(creds.deviceId))[0]?.id === 520);
    const list = await stored(creds.deviceId);
    assert.equal(list.length, 500);
    assert.equal(list[0].id, 520);
    assert.equal(list[499].id, 21);
  });

  it('bilinmeyen code reddedilmez, olduğu gibi saklanır; at null olabilir', async () => {
    const { creds, dev } = await bringUpEvents();
    dev.send('events', { items: [evt(9, { code: 'yeniKod', at: null, a: -3 })] });
    assert.deepEqual(await dev.next('eventsAck'), { upTo: 9 });
    const [e] = await stored(creds.deviceId);
    assert.equal(e.code, 'yeniKod');
    assert.equal(e.at, null);
    assert.equal(e.a, -3);
  });
});
