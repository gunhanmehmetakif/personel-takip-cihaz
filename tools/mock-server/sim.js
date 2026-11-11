// Device simulator: behaves like the device against contract v3 (localResult).
// The device shows the result itself from its roster and the day counts, writes the scan to a queue and
// sends the queue in the background; only enrollment (and an unknown card while connected) waits for the server.
// Usage: npm run sim -- --code 12345678 [--url http://localhost:8080] [--mac AA:BB:CC:DD:EE:FF]
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import WebSocket from 'ws';
import { compareSemver } from './src/semver.js';

const FILE = process.env.SIM_FILE ?? path.join(path.dirname(fileURLToPath(import.meta.url)), 'sim-device.json');
const BACKOFF = [1, 2, 4, 8, 16, 30];
const FW = process.env.SIM_FW ?? '0.1.0'; // reported firmware version (x.y.z)
const MAX_STAFF = 50;
const REPORT_MS = 15 * 60_000;
const PART_TIMEOUT_MS = 20_000;
const DUP_MS = 60_000;

const args = {};
for (let i = 2; i < process.argv.length; i++) {
  const a = process.argv[i];
  if (a.startsWith('--')) args[a.slice(2)] = process.argv[i + 1]?.startsWith('--') || i + 1 >= process.argv.length ? true : process.argv[++i];
}

const say = (...a) => console.log(new Date().toLocaleTimeString('tr-TR'), ...a);
const load = () => { try { return JSON.parse(fs.readFileSync(FILE, 'utf8')); } catch { return null; } };

let dev = load();
let roster = dev?.roster ?? { version: null, staff: [] }; // persisted with the pairing, like the device's flash copy
let rosterSyncedAt = dev?.rosterSyncedAt ?? null;
const persist = () => { if (dev) fs.writeFileSync(FILE, JSON.stringify({ ...dev, roster, rosterSyncedAt }, null, 1)); };

let bootId = Math.floor(Math.random() * 1000) + 1;
let seq = 0;
let bootMs = Date.now();
const queue = []; // { scanId, staffId, msg } — written before anything is shown or sent
const inflight = new Map(); // scanId -> timer (one queued scan on the wire at a time)
const waiting = new Map(); // scanId -> timer (unknown card: wait up to 2 s for a live result)
let state = { version: 0, mode: 'normal', enroll: null, config: { brightness: 80, volume: 60, qr: { enabled: true, periodSec: 20 } } };
let ws = null;
let attempt = 0;
let reconnectTimer = null;
let welcomed = false;
let timeKnown = false; // learned from welcome (stands in for NTP); cleared on reboot
let stopped = false;
let wsReconnects = 0;
let scansToday = 0;
let collecting = null; // { version, parts, next, staff, timer }
const day = { date: null, counts: new Map() }; // staffId -> { count, lastAt(ms|null) }
const unsent = new Map(); // staffId -> scans written but not yet answered

const istOffset = (ms) => new Date(ms + 3 * 3600_000).toISOString().replace(/\.\d{3}Z$/, '+03:00');
const isoZ = (ms) => new Date(ms).toISOString().replace(/\.\d{3}Z$/, 'Z');
const istDay = (ms) => new Date(ms + 3 * 3600_000).toISOString().slice(0, 10);
const nextScanId = () => `${bootId}-${String(++seq).padStart(6, '0')}`;

function ensureDay() {
  const today = istDay(Date.now());
  if (day.date !== today) { day.date = today; day.counts.clear(); unsent.clear(); }
}
const counts = (id) => day.counts.get(id) ?? { count: 0, lastAt: null };
const dirName = (dir) => (dir === 'in' ? 'GİRİŞ' : 'ÇIKIŞ');

async function pair() {
  const base = String(args.url ?? 'http://localhost:8080').replace(/\/$/, '');
  const mac = args.mac ?? (dev?.mac ?? 'AA:BB:CC:DD:EE:01');
  const r = await fetch(`${base}/api/device/v1/pair`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ code: String(args.code), hardware: { model: 'JC4827W543', mac, fw: FW } }),
  });
  const body = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(`Eşleştirme başarısız: HTTP ${r.status} ${JSON.stringify(body)}`);
  dev = { ...body, mac, serverUrl: base };
  roster = { version: null, staff: [] };
  rosterSyncedAt = null;
  persist();
  say(`Eşleşti: ${dev.deviceId} (${dev.deviceName})`);
}

function send(t, d) {
  if (!ws || ws.readyState !== 1) return false;
  ws.send(JSON.stringify({ t, d }));
  return true;
}

function describeResult(r) {
  switch (r.status) {
    case 'recorded': case 'duplicate': return `${dirName(r.direction)} ${r.staffName}${r.status === 'duplicate' ? ' (tekrar)' : ''}`;
    case 'unknownCard': return 'Tanımsız kart';
    case 'inactiveStaff': return `Personel pasif (${r.staffName})`;
    case 'enrolled': return `Kart atandı — ${r.staffName}${r.alreadyAssigned ? ' (zaten tanımlıydı)' : ''}`;
    case 'enrollConflict': return `Bu kart ${r.otherStaffName}'a tanımlı`;
    case 'rejected': return `Reddedildi: ${r.message ?? ''}`;
    default: return JSON.stringify(r);
  }
}

// ---------- roster (§2.11) ----------

function validRoster(staff) {
  if (!Array.isArray(staff) || staff.length > MAX_STAFF) return false;
  const ids = new Set();
  const uids = new Set();
  for (const s of staff) {
    if (!s || typeof s.id !== 'string' || !s.id || ids.has(s.id) || typeof s.name !== 'string' || !s.name || !Array.isArray(s.cards)) return false;
    ids.add(s.id);
    for (const u of s.cards) { if (uids.has(u)) return false; uids.add(u); }
  }
  return true;
}

function dropCollection(why) {
  if (collecting) clearTimeout(collecting.timer);
  collecting = null;
  say(`Liste parçaları atıldı (${why}); rosterSync isteniyor, eski liste kullanılıyor`);
  send('rosterSync', {});
}

function onRosterPart(d) {
  if (d.part === 1) {
    if (collecting) clearTimeout(collecting.timer);
    collecting = { version: d.version, parts: d.parts, next: 1, staff: [], timer: null };
  }
  if (!collecting || d.version !== collecting.version || d.parts !== collecting.parts || d.part !== collecting.next) return dropCollection('sıra dışı parça');
  clearTimeout(collecting.timer);
  collecting.staff.push(...d.staff);
  collecting.next += 1;
  say(`Liste parçası ${d.part}/${d.parts} (v${d.version})`);
  if (d.part < d.parts) {
    collecting.timer = setTimeout(() => dropCollection(`${PART_TIMEOUT_MS / 1000} sn içinde parça gelmedi`), PART_TIMEOUT_MS);
    return;
  }
  const { version, staff } = collecting;
  collecting = null;
  if (!validRoster(staff)) { say('Liste geçersiz, uygulanmadı (rosterError gönderiliyor)'); send('rosterError', { code: 'invalidRoster', message: 'geçersiz liste' }); return; }
  roster = { version, staff };
  rosterSyncedAt = Date.now();
  persist();
  say(`Liste uygulandı: v${version}, ${staff.length} kişi`);
}

function onRosterDelta(d) {
  if (d.version <= (roster.version ?? -1)) return;
  if (roster.version == null || d.baseVersion !== roster.version || d.version !== d.baseVersion + 1) { send('rosterSync', {}); return; }
  const next = roster.staff.filter((s) => !(d.removed ?? []).includes(s.id));
  for (const p of d.upsert ?? []) {
    const i = next.findIndex((s) => s.id === p.id);
    if (i >= 0) next[i] = p; else next.push(p);
  }
  if (!validRoster(next)) { send('rosterError', { code: 'invalidRoster', message: 'geçersiz delta' }); return; }
  roster = { version: d.version, staff: next };
  rosterSyncedAt = Date.now();
  persist();
  say(`Delta uygulandı: v${d.version}, ${next.length} kişi`);
}

// ---------- day counts (§2.12) ----------

function applyToday(staffId, t) {
  if (!t || t.date !== day.date || (unsent.get(staffId) ?? 0) > 0) return; // own count wins while scans are unanswered
  day.counts.set(staffId, { count: t.count, lastAt: t.lastAt ? Date.parse(t.lastAt) : null });
}

function onDayState(d) {
  ensureDay();
  if (d.date !== day.date) return;
  const listed = new Map((d.staff ?? []).map((s) => [s.id, s]));
  for (const s of roster.staff) {
    if ((unsent.get(s.id) ?? 0) > 0) continue;
    const e = listed.get(s.id);
    day.counts.set(s.id, e ? { count: e.count, lastAt: e.lastAt ? Date.parse(e.lastAt) : null } : { count: 0, lastAt: null });
  }
  say(`dayState ${d.date}: ` + ((d.staff ?? []).map((s) => `${roster.staff.find((x) => x.id === s.id)?.name ?? s.id} ${s.count}`).join(', ') || 'kimse yok'));
}

// ---------- messages ----------

function onMessage(raw) {
  let m;
  try { m = JSON.parse(raw.toString()); } catch { return; }
  const d = m.d ?? {};
  switch (m.t) {
    case 'welcome':
      welcomed = true;
      timeKnown = true;
      say(`welcome: ${d.deviceName}, sunucu saati ${d.serverTime}`);
      applyState(d.state);
      setTimeout(() => { if (ws?.readyState === 1) sendReport(); }, 1500); // report once after welcome (and roster / dayState)
      break;
    case 'state': applyState(d); break;
    case 'rosterSnapshot': onRosterPart(d); break;
    case 'rosterDelta': onRosterDelta(d); break;
    case 'rosterError': say(`Sunucu liste hatası: ${d.code} ${d.message}`); break;
    case 'dayState': onDayState(d); break;
    case 'scanResult': onScanResult(d); break;
    case 'checkin':
      ensureDay();
      applyToday(d.staffId, d.today);
      say(`Telefonla giriş: ${d.staffName} ${dirName(d.direction)} (${d.source})`);
      break;
    case 'command': onCommand(d); break;
    case 'error': say(`Sunucu hatası: ${d.code} ${d.message}`); break;
    default: // unknown types are ignored
  }
}

function onScanResult(d) {
  const w = waiting.get(d.scanId);
  if (w) { clearTimeout(w); waiting.delete(d.scanId); say(`Sonuç (sunucudan): ${describeResult(d)}`); }
  const qi = queue.findIndex((q) => q.scanId === d.scanId);
  if (qi < 0) { if (!w) say(`Sonuç: ${describeResult(d)}`); return; } // live scan (enrollment)
  const [q] = queue.splice(qi, 1);
  clearTimeout(inflight.get(d.scanId));
  inflight.delete(d.scanId);
  if (q.staffId) unsent.set(q.staffId, Math.max(0, (unsent.get(q.staffId) ?? 1) - 1));
  ensureDay();
  if (d.staffId) applyToday(d.staffId, d.today);
  if (!w) say(`Kuyruktan gönderilen ${d.scanId}: ${d.status}${d.status === 'rejected' ? ` (${d.message})` : ''} (kuyrukta ${queue.length})`);
  flushNext();
}

function applyState(s) {
  if (s.version <= state.version && welcomed && state.version !== 0) return;
  if (s.version < state.version) return;
  state = s;
  const fwNote = fwStatus(s.firmware);
  if (fwNote) say(fwNote);
  say(`Durum v${s.version}: mod=${s.mode}` + (s.enroll ? ` (${s.enroll.staffName}, ${s.enroll.expiresAt} kadar)` : '') +
    ` · parlaklık ${s.config.brightness} · ses ${s.config.volume} · QR ${s.config.qr.enabled ? s.config.qr.periodSec + ' sn' : 'kapalı'}`);
}

// Contract §2.5: fw < min -> "Güncelleme gerekli" screen (scans and queue keep working); fw < latest -> "Güncelleme var"
function fwStatus(fwInfo) {
  if (!fwInfo) return null;
  if (compareSemver(FW, fwInfo.min) === -1) return `*** GÜNCELLEME GEREKLİ (cihaz ${FW}, en düşük ${fwInfo.min}); okutma ve kuyruk çalışmaya devam eder ***`;
  if (compareSemver(FW, fwInfo.latest) === -1) return `Güncelleme var (cihaz ${FW}, en son ${fwInfo.latest})`;
  return null;
}

function onCommand(d) {
  say(`Komut: ${d.name} (${d.commandId})`);
  const known = ['reboot', 'identify', 'unpair', 'report'].includes(d.name);
  send('ack', { commandId: d.commandId, ok: known }); // unknown command (e.g. removed otaUpdate): ok:false
  if (!known) return;
  if (d.name === 'identify') say('*** BİP BİP — ekran yanıp sönüyor ***');
  if (d.name === 'report') sendReport();
  if (d.name === 'reboot') {
    say('Yeniden başlatılıyor...');
    bootId += 1; seq = 0; bootMs = Date.now(); timeKnown = false; scansToday = 0;
    setTimeout(() => ws?.close(1001), 100);
  }
  if (d.name === 'unpair') {
    say('Eşleşme kaldırıldı, kurulum ekranı.');
    try { fs.unlinkSync(FILE); } catch {}
    stopped = true;
    setTimeout(() => process.exit(0), 200);
  }
}

function scheduleReconnect(minDelaySec = 0) {
  if (stopped) return;
  const base = Math.max(minDelaySec, BACKOFF[Math.min(attempt, BACKOFF.length - 1)]);
  const delay = Math.round(base * (0.8 + Math.random() * 0.4) * 1000);
  attempt += 1;
  say(`${(delay / 1000).toFixed(1)} sn sonra yeniden bağlanılacak`);
  reconnectTimer = setTimeout(connect, delay);
}

function setupScreen(why) {
  say(`Kurulum ekranı: ${why}. Yeniden denenmeyecek.`);
  try { fs.unlinkSync(FILE); } catch {}
  stopped = true;
  setTimeout(() => process.exit(2), 200);
}

function connect() {
  if (stopped) return;
  welcomed = false;
  ws = new WebSocket(dev.wsUrl, { headers: { Authorization: `Bearer ${dev.token}` } });
  let pongTimer = null;
  let pingTimer = null;
  let reportTimer = null;
  const mine = ws;

  ws.on('open', () => {
    say('Bağlandı');
    mine.send(JSON.stringify({ t: 'hello', d: {
      model: 'JC4827W543', fw: FW, capabilities: ['nfc', 'qr', 'audio', 'localResult'],
      deviceTime: timeKnown ? istOffset(Date.now()) : null, bootId, queueLength: queue.length,
      stateVersion: state.version, rosterVersion: roster.version, rssi: -60, localIp: '192.168.1.40',
    } }));
    // device-side keepalive: ping every 15 s, expect pong within 10 s
    pingTimer = setInterval(() => {
      mine.ping();
      pongTimer = setTimeout(() => { say('pong gelmedi, bağlantı kapatılıyor'); mine.terminate(); }, 10_000);
    }, 15_000);
    mine.on('pong', () => clearTimeout(pongTimer));
    setTimeout(() => { if (mine.readyState === 1) attempt = 0; }, 60_000); // 60 s stable -> reset backoff
    reportTimer = setInterval(() => { if (mine === ws) sendReport(); }, REPORT_MS);
    reportTimer.unref();
    setTimeout(() => flushNext(), 500);
  });

  ws.on('message', onMessage);
  ws.on('error', () => {});
  ws.on('unexpected-response', (req, res) => {
    res.resume();
    if (res.statusCode === 401) return setupScreen('Eşleşme geçersiz (401)');
    say(`El sıkışma hatası: HTTP ${res.statusCode}`);
    scheduleReconnect();
  });
  ws.on('close', (code) => {
    clearInterval(pingTimer); clearTimeout(pongTimer); clearInterval(reportTimer);
    if (mine !== ws) return;
    for (const t of inflight.values()) clearTimeout(t);
    inflight.clear();
    if (collecting) { clearTimeout(collecting.timer); collecting = null; } // an unfinished roster is dropped
    say(`Bağlantı kapandı (kod ${code})`);
    wsReconnects += 1;
    if (code === 4401) return setupScreen('Token iptal edildi (4401)');
    if (code === 4409) return scheduleReconnect(30);
    if (code === 4426) { say('Güncelleme gerekli (4426); 10 dk\'da bir denenecek.'); reconnectTimer = setTimeout(connect, 600_000); return; }
    scheduleReconnect();
  });
}

function sendReport() {
  const oldest = queue.length ? Math.min(...queue.map((q) => Date.parse(q.msg.scannedAt))) : null;
  const ok = send('report', {
    fw: FW, bootId, uptimeSec: Math.round((Date.now() - bootMs) / 1000), resetReason: 'power',
    roster: { version: roster.version, count: roster.staff.length, syncedAt: rosterSyncedAt ? isoZ(rosterSyncedAt) : null },
    queue: { pending: queue.length, oldestAt: oldest ? isoZ(oldest) : null, freeSlots: 1024 - queue.length },
    today: { scans: scansToday },
    net: { ssid: 'Magaza', rssi: -60, localIp: '192.168.1.40', wsReconnects },
    time: { source: timeKnown ? 'server' : 'none', syncedAt: timeKnown ? isoZ(Date.now()) : null },
    hw: { nfcOk: true, nfcResets: 0, freeHeap: 81234, minFreeHeap: 60211, freePsram: 7340032 },
    config: { brightness: state.config.brightness, volume: state.config.volume },
  });
  say(ok ? 'report gönderildi' : 'bağlı değil, report gönderilemedi');
}

// ---------- scans ----------

function isRandomUid(uid) { return uid.length === 8 && uid.startsWith('08'); }

function normalizeUid(u) {
  const uid = (u ?? '').toUpperCase().replace(/[^0-9A-F]/g, '');
  if (![8, 14, 20].includes(uid.length)) { say('UID 4, 7 veya 10 bayt (8/14/20 hex) olmalı'); return null; }
  if (isRandomUid(uid)) { say('Bu kart kullanılamaz (rastgele kimlik) — gönderilmedi'); return null; }
  return uid;
}

/** Enrollment scan: live (queued:false), never queued; the screen follows the scanResult. */
function enrollScan(uid) {
  if (!send('scan', { scanId: nextScanId(), uid, scannedAt: istOffset(Date.now()), bootId, queued: false, shownDirection: null })) {
    say('Bağlı değil: tanımlama kapatılır');
  }
}

/**
 * Card scan (§2.6 v3): needs a known time and a roster. Writes to the queue first, then shows the
 * result from the roster and the day counts. hold=true keeps the queue from being sent right away.
 */
function cardScan(uid, atMs = Date.now(), hold = false) {
  if (state.mode === 'enroll' && !hold) return enrollScan(uid);
  if (!timeKnown || roster.version == null) { say('Saat ya da liste henüz yok: okutma kabul edilmez'); return; }
  ensureDay();
  scansToday += 1;
  const person = roster.staff.find((s) => s.cards.includes(uid));
  const msg = { scanId: nextScanId(), uid, scannedAt: istOffset(atMs), bootId, queued: true, shownDirection: null };
  if (!person) {
    const wasEmpty = queue.length === 0;
    queue.push({ scanId: msg.scanId, staffId: null, msg });
    if (!hold && wasEmpty && ws?.readyState === 1 && welcomed) {
      // connected and nothing else pending: wait up to 2 s for the server to know the card (stale roster)
      waiting.set(msg.scanId, setTimeout(() => { waiting.delete(msg.scanId); say('Tanımsız kart'); }, 2000));
    } else say('Tanımsız kart');
    if (!hold) flushNext();
    return;
  }
  if (!person.active) {
    say(`Personel pasif (${person.name})`);
    queue.push({ scanId: msg.scanId, staffId: null, msg });
    if (!hold) flushNext();
    return;
  }
  const t = counts(person.id);
  if (t.lastAt != null && Math.abs(atMs - t.lastAt) < DUP_MS) {
    say(`${dirName((t.count - 1) % 2 === 0 ? 'in' : 'out')} ${person.name} (60 sn kuralı: önceki sonuç, kuyruğa yazılmadı)`);
    return;
  }
  const dir = t.count % 2 === 0 ? 'in' : 'out';
  msg.shownDirection = dir;
  day.counts.set(person.id, { count: t.count + 1, lastAt: atMs });
  unsent.set(person.id, (unsent.get(person.id) ?? 0) + 1);
  queue.push({ scanId: msg.scanId, staffId: person.id, msg });
  const birthday = person.birthday && person.birthday === istDay(Date.now()).slice(5) && dir === 'in' && t.count === 0;
  say(`${dirName(dir)} ${person.name}${birthday ? ' — DOĞUM GÜNÜ KUTLAMASI' : ''} (kuyrukta ${queue.length})`);
  if (!hold) flushNext();
}

function flushNext() {
  const item = queue.find((q) => !inflight.has(q.scanId));
  if (!item || inflight.size > 0 || !ws || ws.readyState !== 1 || !welcomed) return;
  // one at a time: the next one goes out when this scanResult arrives
  inflight.set(item.scanId, setTimeout(() => inflight.delete(item.scanId), 5000));
  send('scan', item.msg);
}

function printQr() {
  if (!dev) return;
  const period = state.config.qr?.periodSec ?? 20;
  const win = Math.floor(Date.now() / 1000 / period);
  const sig = crypto.createHmac('sha256', Buffer.from(dev.qrSecret, 'base64url'))
    .update(`${dev.deviceId}.${win}`, 'ascii').digest('base64url').slice(0, 16);
  say(`QR: ${dev.qrBaseUrl}${dev.deviceId}.${win}.${sig}`);
}

function printLocal() {
  ensureDay();
  say(`Liste v${roster.version ?? 'yok'} (${roster.staff.length} kişi), gün ${day.date}, kuyruk ${queue.length}`);
  for (const s of roster.staff) {
    const t = counts(s.id);
    console.log(`  ${s.name}${s.active ? '' : ' (pasif)'} · kartlar ${s.cards.join(', ') || '-'} · bugün ${t.count}${t.lastAt ? ' · son ' + isoZ(t.lastAt) : ''}`);
  }
}

function help() {
  console.log('Tuşlar: s <uid> kart okut · q <uid> [dk] kuyruğa ekle (gönderme) · f kuyruğu boşalt · r rapor · l liste ve günlük sayım · p QR adresi · c tanımlamayı iptal · x çık');
}

async function main() {
  if (args.code) await pair();
  if (!dev?.token) { console.error('Kayıtlı eşleşme yok. Önce: npm run sim -- --code <8 hane> [--url http://IP:8080]'); process.exit(1); }
  say(`Simülatör başladı: ${dev.deviceId} (${dev.wsUrl}), kayıtlı liste v${roster.version ?? 'yok'}`);
  help();
  connect();

  const rl = readline.createInterface({ input: process.stdin });
  rl.on('line', (line) => {
    const [cmd, a1, a2] = line.trim().split(/\s+/);
    switch (cmd) {
      case 's': { const u = normalizeUid(a1); if (u) cardScan(u); break; }
      case 'q': { const u = normalizeUid(a1); if (u) cardScan(u, Date.now() - (Number(a2) || 5) * 60_000, true); break; }
      case 'f': say(`Kuyruk boşaltılıyor (${queue.length})`); flushNext(); break;
      case 'r': sendReport(); break;
      case 'l': printLocal(); break;
      case 'p': printQr(); break;
      case 'c': if (state.enroll) { send('enrollCancel', { sessionId: state.enroll.sessionId }); } else say('Tanımlama modu açık değil'); break;
      case 'x': stopped = true; clearTimeout(reconnectTimer); ws?.close(1000); setTimeout(() => process.exit(0), 100); break;
      case '': case undefined: break;
      default: help();
    }
  });
  rl.on('close', () => { if (!process.stdin.isTTY) setTimeout(() => process.exit(0), args['exit-delay'] ? Number(args['exit-delay']) : 1500); });
}

main().catch((e) => { console.error(e.message); process.exit(1); });
