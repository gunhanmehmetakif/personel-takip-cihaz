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
    ws.on('message', (data) => { this.inbox.push(JSON.parse(data.toString())); this.pump(); });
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
  deviceTime: '2026-11-05T09:00:03+03:00', timeSynced: true, bootId: 412, queueLength: 0,
  stateVersion: 0, rssi: -61, localIp: '192.168.1.40', ...extra,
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

describe('localRoster (§2.11)', { skip: NO_ADMIN }, () => {
  async function rosterDevice() {
    const creds = await pairDevice();
    const dev = await connectRaw(creds);
    dev.send('hello', helloD({ capabilities: ['nfc', 'qr', 'audio', 'localRoster'] }));
    await dev.next('welcome');
    return { creds, dev, roster: await dev.next('rosterSnapshot') };
  }

  it('capability negotiation and empty snapshot; old device receives no roster', async () => {
    const { creds, dev, roster } = await rosterDevice();
    assert.deepEqual(roster, { version: 0, staff: [] });
    dev.ws.close();
    await dev.closed();
    const old = await connectRaw(creds);
    old.send('hello', helloD());
    await old.next('welcome');
    assert.equal(await old.none('rosterSnapshot', 150), true);
    await addStaff('Yeni Kişi');
    assert.equal(await old.none('rosterDelta', 150), true);
  });

  it('rename, active and no-op produce sequential full-person deltas', async () => {
    const { dev } = await rosterDevice();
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

  it('atomic card reassignment and person removal', async () => {
    const { dev } = await rosterDevice();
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

  it('rosterSync returns current full snapshot after stale base', async () => {
    const { dev } = await rosterDevice();
    const s = await addStaff('A');
    await dev.next('rosterDelta');
    dev.send('rosterSync', {});
    const snap = await dev.next('rosterSnapshot');
    assert.equal(snap.version, 1);
    assert.equal(snap.staff[0].id, s.id);
  });

  it('capacity, UTF-8, UID and frame limits reject atomically', async () => {
    const { dev } = await rosterDevice();
    const s = await addStaff('A'); await dev.next('rosterDelta');
    const base = (await admin('/roster')).body;
    const bad = [
      { id: 'ğ'.repeat(16), name: 'A', active: true, cards: [] },
      { id: s.id, name: 'ğ'.repeat(32), active: true, cards: [] },
      { id: s.id, name: 'A', active: true, cards: ['08112233'] },
      { id: s.id, name: 'A', active: true, cards: Array(5).fill('04A1B2C3D4E5F6') },
    ];
    for (const row of bad) assert.equal((await admin('/roster/change', { upsert: [row] })).status, 400);
    const many = Array.from({ length: 32 }, (_, i) => ({ id: `new${i}`, name: 'Ş'.repeat(31), active: true, cards: [] }));
    assert.equal((await admin('/roster/change', { upsert: many })).status, 400);
    assert.equal((await admin('/roster/change', { upsert: Array.from({ length: 33 }, (_, i) => ({ id: `x${i}`, name: 'A', active: true, cards: [] })) })).status, 400);
    assert.deepEqual((await admin('/roster')).body, base);
    assert.equal(await dev.none('rosterDelta', 150), true);
  });

  it('birthday: shown when set, absent when empty, invalid values rejected', async () => {
    const { dev } = await rosterDevice();
    const s = await addStaff('A'); await dev.next('rosterDelta');
    assert.equal('birthday' in (await admin('/roster')).body.staff[0], false);
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '03-15' }] })).status, 200);
    assert.equal((await dev.next('rosterDelta')).upsert[0].birthday, '03-15');
    dev.send('rosterSync', {});
    assert.equal((await dev.next('rosterSnapshot')).staff[0].birthday, '03-15');
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '02-29' }] })).status, 200);
    await dev.next('rosterDelta');
    // empty string clears the field entirely
    assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '' }] })).status, 200);
    assert.deepEqual((await dev.next('rosterDelta')).upsert, [{ id: s.id, name: 'A', active: true, cards: [] }]);
    const base = (await admin('/roster')).body;
    for (const birthday of ['13-01', '02-30', '3-5', 'abc', '00-10', '04-31', '12-00', 315, null]) {
      assert.equal((await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday }] })).status, 400, String(birthday));
    }
    assert.deepEqual((await admin('/roster')).body, base);
    assert.equal(await dev.none('rosterDelta', 150), true);
    const created = await admin('/staff', { name: 'B', birthday: '07-04' });
    assert.equal(created.status, 201);
    assert.equal((await dev.next('rosterDelta')).upsert[0].birthday, '07-04');
    assert.equal((await admin('/staff', { name: 'C', birthday: '99-99' })).status, 400);
  });

  it('birthday-only change produces a delta', async () => {
    const { dev } = await rosterDevice();
    const s = await addStaff('A'); await dev.next('rosterDelta');
    await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '01-02' }] });
    const d1 = await dev.next('rosterDelta');
    assert.equal(d1.version, 2);
    await admin('/roster/change', { upsert: [{ id: s.id, name: 'A', active: true, cards: [], birthday: '01-03' }] });
    const d2 = await dev.next('rosterDelta');
    assert.equal(d2.version, 3);
    assert.deepEqual(d2.upsert, [{ id: s.id, name: 'A', active: true, cards: [], birthday: '01-03' }]);
    // same value again is a no-op
    await admin('/roster/change', { upsert: d2.upsert });
    assert.equal(await dev.none('rosterDelta', 150), true);
  });

  it('typical 32-person roster with birthdays fits the 3584 / 4096 byte limits', async () => {
    const { dev } = await rosterDevice();
    const upsert = Array.from({ length: 32 }, (_, i) => ({
      id: `st${i + 1}`, name: `Personel Adı Soyadı ${String(i + 1).padStart(2, '0')}`.slice(0, 20), active: true,
      cards: [`04A1B2C3D4${(i + 1).toString(16).toUpperCase().padStart(4, '0')}`], birthday: '03-15',
    }));
    const r = await admin('/roster/change', { upsert });
    assert.equal(r.status, 200);
    dev.send('rosterSync', {});
    const snap = await dev.next('rosterSnapshot');
    assert.equal(snap.staff.length, 32);
    assert.ok(Buffer.byteLength(JSON.stringify({ version: snap.version, staff: snap.staff }), 'utf8') <= 3584);
    assert.ok(Buffer.byteLength(JSON.stringify({ t: 'rosterSnapshot', d: snap }), 'utf8') <= 4096);
  });

  it('oversized stored roster sends rosterError, not a truncated snapshot', { skip: INPROC }, async () => {
    const creds = await pairDevice();
    app.core.data.staff = Array.from({ length: 32 }, (_, i) => ({ id: `st${i + 1}`, name: 'Ş'.repeat(31), active: true }));
    app.core.data.assignments = app.core.data.staff.flatMap((s, i) => Array.from({ length: 4 }, (_, j) => ({ uid: `04${(i * 4 + j).toString(16).toUpperCase().padStart(12, '0')}`, staffId: s.id, from: T0, to: null })));
    const dev = await connectRaw(creds);
    dev.send('hello', helloD({ capabilities: ['nfc', 'localRoster'] }));
    await dev.next('welcome');
    assert.equal((await dev.next('rosterError')).code, 'invalidRoster');
    assert.equal(await dev.none('rosterSnapshot', 150), true);
  });

  it('scanResult and QR checkin include staffId; legacy scan remains accepted', async () => {
    const { creds, dev } = await rosterDevice();
    const staff = await addStaff('Ayşe Demir', '04A1B2C3D4E5F6');
    await dev.next('rosterDelta'); await dev.next('rosterDelta');
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6' })).staffId, staff.id);
    const period = (await deviceState()).state.config.qr.periodSec;
    const win = qrWindow(nowMs(), period);
    const tok = `${creds.deviceId}.${win}.${qrSignature(creds.qrSecret, creds.deviceId, win)}`;
    const r = await fetch(`${BASE}/k/${tok}/checkin`, { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': '10.1.1.2' }, body: JSON.stringify({ staffId: staff.id }) });
    assert.equal(r.status, 200);
    assert.equal((await dev.next('checkin')).staffId, staff.id);
    assert.equal((await scan(dev, { uid: '04A1B2C3D4E5F6', queued: true, scannedAt: null, extra: { timeUnknown: true } })).status, 'rejected');
  });
});
