// Device simulator: behaves like the device against contract v1.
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

const args = {};
for (let i = 2; i < process.argv.length; i++) {
  const a = process.argv[i];
  if (a.startsWith('--')) args[a.slice(2)] = process.argv[i + 1]?.startsWith('--') || i + 1 >= process.argv.length ? true : process.argv[++i];
}

const say = (...a) => console.log(new Date().toLocaleTimeString('tr-TR'), ...a);
const load = () => { try { return JSON.parse(fs.readFileSync(FILE, 'utf8')); } catch { return null; } };
const save = (o) => fs.writeFileSync(FILE, JSON.stringify(o, null, 1));

let dev = load();
let bootId = Math.floor(Math.random() * 1000) + 1;
let seq = 0;
const bootMs = Date.now();
const queue = []; // offline-style queued scans
const pending = new Map(); // scanId -> { timer, scan }
let state = { version: 0, mode: 'normal', enroll: null, config: { qr: { enabled: true, periodSec: 20 } } };
let ws = null;
let attempt = 0;
let connectedAt = 0;
let reconnectTimer = null;
let welcomed = false;
let stopped = false;

const istOffset = (ms) => new Date(ms + 3 * 3600_000).toISOString().replace(/\.\d{3}Z$/, '+03:00');
const nextScanId = () => `${bootId}-${String(++seq).padStart(6, '0')}`;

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
  save(dev);
  say(`Eşleşti: ${dev.deviceId} (${dev.deviceName})`);
}

function send(t, d) {
  if (!ws || ws.readyState !== 1) return false;
  ws.send(JSON.stringify({ t, d }));
  return true;
}

function describeResult(r) {
  switch (r.status) {
    case 'recorded': case 'duplicate': return `${r.direction === 'in' ? 'GİRİŞ' : 'ÇIKIŞ'} ${r.staffName}${r.status === 'duplicate' ? ' (tekrar)' : ''}`;
    case 'unknownCard': return 'Tanımsız kart';
    case 'inactiveStaff': return `Personel pasif (${r.staffName})`;
    case 'enrolled': return `Kart atandı — ${r.staffName}${r.alreadyAssigned ? ' (zaten tanımlıydı)' : ''}`;
    case 'enrollConflict': return `Bu kart ${r.otherStaffName}'a tanımlı`;
    case 'rejected': return `Reddedildi: ${r.message ?? ''}`;
    default: return JSON.stringify(r);
  }
}

function onMessage(raw) {
  let m;
  try { m = JSON.parse(raw.toString()); } catch { return; }
  const d = m.d ?? {};
  switch (m.t) {
    case 'welcome':
      welcomed = true;
      say(`welcome: ${d.deviceName}, sunucu saati ${d.serverTime}`);
      applyState(d.state);
      break;
    case 'state': applyState(d); break;
    case 'scanResult': {
      const p = pending.get(d.scanId);
      if (p) { clearTimeout(p.timer); pending.delete(d.scanId); say(`Sonuç: ${describeResult(d)}`); }
      const qi = queue.findIndex((q) => q.scanId === d.scanId);
      if (qi >= 0) {
        queue.splice(qi, 1);
        if (!p) say(`Kuyruktan gönderilen ${d.scanId}: ${d.status} (kuyrukta ${queue.length})`);
        flushNext();
      }
      break;
    }
    case 'checkin': say(`Telefonla giriş: ${d.staffName} ${d.direction === 'in' ? 'GİRİŞ' : 'ÇIKIŞ'} (${d.source})`); break;
    case 'command': onCommand(d); break;
    case 'error': say(`Sunucu hatası: ${d.code} ${d.message}`); break;
    default: // unknown types are ignored
  }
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
  const known = ['reboot', 'identify', 'unpair'].includes(d.name);
  send('ack', { commandId: d.commandId, ok: known }); // unknown command (e.g. removed otaUpdate): ok:false
  if (!known) return;
  if (d.name === 'identify') say('*** BİP BİP — ekran yanıp sönüyor ***');
  if (d.name === 'reboot') {
    say('Yeniden başlatılıyor...');
    bootId += 1; seq = 0;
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
  const mine = ws;

  ws.on('open', () => {
    connectedAt = Date.now();
    say('Bağlandı');
    mine.send(JSON.stringify({ t: 'hello', d: {
      model: 'JC4827W543', fw: FW, capabilities: ['nfc', 'qr', 'audio'],
      deviceTime: istOffset(Date.now()), timeSynced: true, bootId, queueLength: queue.length,
      stateVersion: state.version, rssi: -60, localIp: '192.168.1.40',
    } }));
    // device-side keepalive: ping every 15 s, expect pong within 10 s
    pingTimer = setInterval(() => {
      mine.ping();
      pongTimer = setTimeout(() => { say('pong gelmedi, bağlantı kapatılıyor'); mine.terminate(); }, 10_000);
    }, 15_000);
    mine.on('pong', () => clearTimeout(pongTimer));
    setTimeout(() => { if (mine.readyState === 1) attempt = 0; }, 60_000); // 60 s stable -> reset backoff
    setInterval(() => { if (mine === ws) sendReport(); }, 60_000).unref();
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
    clearInterval(pingTimer); clearTimeout(pongTimer);
    if (mine !== ws) return;
    say(`Bağlantı kapandı (kod ${code})`);
    if (code === 4401) return setupScreen('Token iptal edildi (4401)');
    if (code === 4409) return scheduleReconnect(30);
    if (code === 4426) { say('Güncelleme gerekli (4426); 10 dk\'da bir denenecek.'); reconnectTimer = setTimeout(connect, 600_000); return; }
    scheduleReconnect();
  });
}

function sendReport() {
  const ok = send('report', {
    rssi: -60, freeHeap: 81234, freePsram: 7340032, queueLength: queue.length,
    uptimeSec: Math.round((Date.now() - bootMs) / 1000), nfcOk: true, fw: FW,
  });
  say(ok ? 'report gönderildi' : 'bağlı değil, report gönderilemedi');
}

function isRandomUid(uid) { return uid.length === 8 && uid.startsWith('08'); }

function normalizeUid(u) {
  const uid = (u ?? '').toUpperCase().replace(/[^0-9A-F]/g, '');
  if (![8, 14, 20].includes(uid.length)) { say('UID 4, 7 veya 10 bayt (8/14/20 hex) olmalı'); return null; }
  if (isRandomUid(uid)) { say('Bu kart kullanılamaz (rastgele kimlik) — gönderilmedi'); return null; }
  return uid;
}

function liveScan(uid) {
  const scan = { scanId: nextScanId(), uid, scannedAt: istOffset(Date.now()), bootId, uptimeMs: Date.now() - bootMs, queued: false };
  if (!send('scan', scan)) { queue.push({ ...scan, queued: true }); say(`Bağlı değil; kuyruğa alındı (${queue.length})`); return; }
  const timer = setTimeout(() => {
    pending.delete(scan.scanId);
    queue.push({ ...scan, queued: true });
    say(`3 sn içinde sonuç yok: "Kaydedildi" gösterilir, kuyruğa alındı (${queue.length})`);
  }, 3000);
  pending.set(scan.scanId, { timer, scan });
}

function queueScan(uid, minutesAgo) {
  const at = Date.now() - minutesAgo * 60_000;
  queue.push({ scanId: nextScanId(), uid, scannedAt: istOffset(at), bootId, uptimeMs: at - bootMs, queued: true });
  say(`Kuyruğa eklendi (${minutesAgo} dk önce), kuyrukta ${queue.length}. Göndermek için: f`);
}

function flushNext() {
  const item = queue.find((q) => !pending.has(q.scanId));
  if (!item || !ws || ws.readyState !== 1 || !welcomed) return;
  // one at a time: the next one goes out when this scanResult arrives
  const timer = setTimeout(() => pending.delete(item.scanId), 5000);
  pending.set(item.scanId, { timer, scan: item, silent: true });
  send('scan', item);
}

function printQr() {
  if (!dev) return;
  const period = state.config.qr?.periodSec ?? 20;
  const win = Math.floor(Date.now() / 1000 / period);
  const sig = crypto.createHmac('sha256', Buffer.from(dev.qrSecret, 'base64url'))
    .update(`${dev.deviceId}.${win}`, 'ascii').digest('base64url').slice(0, 16);
  say(`QR: ${dev.qrBaseUrl}${dev.deviceId}.${win}.${sig}`);
}

function help() {
  console.log('Tuşlar: s <uid> kart okut · q <uid> [dk] kuyruğa ekle · f kuyruğu boşalt · r rapor · p QR adresi · c tanımlamayı iptal · t <uid> zamansız okutma · x çık');
}

async function main() {
  if (args.code) await pair();
  if (!dev?.token) { console.error('Kayıtlı eşleşme yok. Önce: npm run sim -- --code <8 hane> [--url http://IP:8080]'); process.exit(1); }
  say(`Simülatör başladı: ${dev.deviceId} (${dev.wsUrl})`);
  help();
  connect();

  const rl = readline.createInterface({ input: process.stdin });
  rl.on('line', (line) => {
    const [cmd, a1, a2] = line.trim().split(/\s+/);
    switch (cmd) {
      case 's': { const u = normalizeUid(a1); if (u) liveScan(u); break; }
      case 'q': { const u = normalizeUid(a1); if (u) queueScan(u, Number(a2) || 5); break; }
      case 'f': say(`Kuyruk boşaltılıyor (${queue.length})`); flushNext(); break;
      case 'r': sendReport(); break;
      case 'p': printQr(); break;
      case 'c': if (state.enroll) { send('enrollCancel', { sessionId: state.enroll.sessionId }); } else say('Tanımlama modu açık değil'); break;
      case 't': {
        const u = normalizeUid(a1);
        if (u) send('scan', { scanId: nextScanId(), uid: u, scannedAt: null, timeUnknown: true, bootId, uptimeMs: Date.now() - bootMs, queued: true });
        break;
      }
      case 'x': stopped = true; clearTimeout(reconnectTimer); ws?.close(1000); setTimeout(() => process.exit(0), 100); break;
      case '': case undefined: break;
      default: help();
    }
  });
  rl.on('close', () => { if (!process.stdin.isTTY) setTimeout(() => process.exit(0), args['exit-delay'] ? Number(args['exit-delay']) : 1500); });
}

main().catch((e) => { console.error(e.message); process.exit(1); });
