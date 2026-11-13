import crypto from 'node:crypto';
import fs from 'node:fs';
import { EventEmitter } from 'node:events';
import { istanbulDay, iso } from './clock.js';
import { compareSemver, isSemver } from './semver.js';

export const DUPLICATE_WINDOW_MS = 60_000;
export const ENROLL_MS = 60_000;
export const PAIR_CODE_MS = 10 * 60_000;
const MAX_AGE_MS = 7 * 86_400_000;
const MAX_FUTURE_MS = 5 * 60_000;
const ID_ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
const UID_RE = /^([0-9A-F]{8}|[0-9A-F]{14}|[0-9A-F]{20})$/;
const utf8Size = (value) => Buffer.byteLength(JSON.stringify(value), 'utf8');

// Contract §2.11 roster limits
export const MAX_STAFF = 50;
export const MAX_ROSTER_BYTES = 16384;
export const MAX_MESSAGE_BYTES = 4096;
export const MAX_PARTS = 8;
export const MAX_EVENTS = 500;
export const MAX_EVENT_ITEMS = 20;
const BAD_RESETS = ['panic', 'watchdog', 'brownout'];
const DAY_MS = 86_400_000;

/**
 * Splits a full roster into rosterSnapshot parts (§2.11): every message (whole envelope) is at most
 * 4096 bytes and a person is never split. An empty roster is one part with an empty list.
 */
export function chunkRoster(version, staff) {
  // part/parts are single digits (parts <= 8); 9/9 is the widest case
  const size = (list) => utf8Size({ t: 'rosterSnapshot', d: { version, part: 9, parts: 9, staff: list } });
  const groups = [[]];
  for (const s of staff) {
    const cur = groups[groups.length - 1];
    if (cur.length && size([...cur, s]) > MAX_MESSAGE_BYTES) groups.push([s]);
    else cur.push(s);
  }
  return groups.map((g, i) => ({ version, part: i + 1, parts: groups.length, staff: g }));
}

const b64 = (buf) => Buffer.from(buf).toString('base64url');
export const sha256hex = (s) => crypto.createHash('sha256').update(s).digest('hex');

function emptyData() {
  return {
    seq: 0,
    pairCodes: [],
    device: null,
    staff: [],
    archivedStaff: [],
    rosterVersion: 0,
    rosterIdSeq: 0,
    assignments: [], // { uid, staffId, from, to } — half-open [from, to)
    movements: [],
    scanResults: {}, // "<deviceId>|<scanId>" -> first scanResult.d
    timeUnknownScans: [], // legacy (pre-localResult) devices only
    unknownSeq: 0,
    unknownScans: [], // queued scans answered unknownCard (§2.6); { id, deviceId, scanId, uid, scannedAt, receivedAt, resolved }
    mismatches: [], // scan.shownDirection differed from the server's direction (§2.6)
    resetLog: [], // { bootId, reason, at } for panic / watchdog / brownout reports
    qrUses: {}, // "<deviceId>|<staffId>|<window>" -> true
    events: {}, // deviceId -> last MAX_EVENTS device events (§2.13), arrival order
  };
}

export function hashPin(pin) {
  const salt = crypto.randomBytes(16);
  const hash = crypto.createHash('sha256').update(Buffer.concat([salt, Buffer.from(pin, 'utf8')])).digest();
  return { salt: b64(salt), hash: b64(hash), length: pin.length };
}

/** Firmware versions announced to the device (§2.5); defaults come from the environment. */
export function defaultFirmware() {
  const latest = isSemver(process.env.FW_LATEST) ? process.env.FW_LATEST : '0.1.0';
  const min = isSemver(process.env.FW_MIN) ? process.env.FW_MIN : '0.1.0';
  return { latest, min };
}

function defaultState() {
  return {
    version: 1,
    mode: 'normal',
    enroll: null,
    firmware: defaultFirmware(),
    config: {
      displayName: 'Dağcı Doğal',
      brightness: 80,
      volume: 60,
      resultScreenSec: 3,
      qr: { enabled: true, periodSec: 20 },
      adminPin: hashPin('1234'), // dev default PIN: 1234
    },
  };
}

const isInt = (v, min, max) => Number.isInteger(v) && v >= min && v <= max;

/** Applies a partial config patch; returns { config } or { error }. */
function applyConfigPatch(cfg, patch) {
  const next = structuredClone(cfg);
  if (!patch || typeof patch !== 'object') return { error: 'Geçersiz ayar' };
  if ('displayName' in patch) {
    if (typeof patch.displayName !== 'string' || !patch.displayName.trim() || patch.displayName.length > 40) {
      return { error: 'Görünen ad 1-40 karakter olmalı' };
    }
    next.displayName = patch.displayName.trim();
  }
  if ('brightness' in patch) {
    if (!isInt(patch.brightness, 0, 100)) return { error: 'Parlaklık 0-100 olmalı' };
    next.brightness = patch.brightness;
  }
  if ('volume' in patch) {
    if (!isInt(patch.volume, 0, 100)) return { error: 'Ses 0-100 olmalı' };
    next.volume = patch.volume;
  }
  if ('resultScreenSec' in patch) {
    if (!isInt(patch.resultScreenSec, 1, 10)) return { error: 'Sonuç ekranı süresi 1-10 sn olmalı' };
    next.resultScreenSec = patch.resultScreenSec;
  }
  if (patch.qr && typeof patch.qr === 'object') {
    if ('enabled' in patch.qr) {
      if (typeof patch.qr.enabled !== 'boolean') return { error: 'QR açık/kapalı değeri geçersiz' };
      next.qr.enabled = patch.qr.enabled;
    }
    if ('periodSec' in patch.qr) {
      if (!isInt(patch.qr.periodSec, 5, 120)) return { error: 'QR süresi 5-120 sn olmalı' };
      next.qr.periodSec = patch.qr.periodSec;
    }
  }
  let pinChanged = false;
  if ('adminPin' in patch && patch.adminPin !== '' && patch.adminPin != null) {
    if (typeof patch.adminPin !== 'string' || !/^\d{4,6}$/.test(patch.adminPin)) {
      return { error: 'PIN 4-6 haneli rakam olmalı' };
    }
    next.adminPin = hashPin(patch.adminPin);
    pinChanged = true;
  }
  const changed = pinChanged || JSON.stringify(next) !== JSON.stringify(cfg);
  return { config: next, changed };
}

/**
 * Domain model + persistence. No network code. Emits:
 *  'change' — any persisted/visible data changed
 *  'state'  — device state (version bumped) must be pushed to the device
 *  'reset'  — all data wiped
 */
export class Core extends EventEmitter {
  constructor({ clock, dataFile }) {
    super();
    this.clock = clock;
    this.dataFile = dataFile;
    this.enrollMeta = null; // { staffId, expiresMs } (internal, not persisted)
    this.dirty = false;
    this.saveScheduled = false;
    this.data = this.load();
    this.data.rosterIdSeq = Math.max(this.data.rosterIdSeq, ...this.data.staff.map((s) => Number(/^st(\d+)$/.exec(s.id)?.[1] ?? 0)));
    const st = this.data.device?.state;
    if (st && st.mode === 'enroll') { st.mode = 'normal'; st.enroll = null; st.version += 1; }
  }

  load() {
    try {
      if (this.dataFile && fs.existsSync(this.dataFile)) {
        return { ...emptyData(), ...JSON.parse(fs.readFileSync(this.dataFile, 'utf8')) };
      }
    } catch (e) {
      console.warn('data.json okunamadı, boş başlıyor:', e.message);
    }
    return emptyData();
  }

  markChanged() {
    this.dirty = true;
    if (!this.saveScheduled) {
      this.saveScheduled = true;
      setImmediate(() => { this.saveScheduled = false; this.flush(); });
    }
    this.emit('change');
  }

  /** Atomic write: tmp file + rename. */
  flush() {
    if (!this.dirty || !this.dataFile) return;
    this.dirty = false;
    const tmp = `${this.dataFile}.tmp`;
    fs.writeFileSync(tmp, JSON.stringify(this.data, null, 1));
    fs.renameSync(tmp, this.dataFile);
  }

  reset() {
    this.data = emptyData();
    this.enrollMeta = null;
    this.emit('reset');
    this.markChanged();
  }

  now() { return this.clock.now(); }

  // ---------- pairing ----------

  createPairCode(deviceName) {
    const now = this.now();
    this.data.pairCodes = this.data.pairCodes.filter((c) => !c.used && c.expiresMs > now);
    let code;
    do { code = String(crypto.randomInt(0, 100_000_000)).padStart(8, '0'); }
    while (this.data.pairCodes.some((c) => c.code === code));
    const entry = {
      code, expiresMs: now + PAIR_CODE_MS, used: false,
      deviceName: (deviceName || '').trim().slice(0, 40) || 'Mağaza Girişi',
    };
    this.data.pairCodes.push(entry);
    this.markChanged();
    return entry;
  }

  activePairCodes() {
    const now = this.now();
    return this.data.pairCodes.filter((c) => !c.used && c.expiresMs > now);
  }

  /** Returns null for unknown/expired/used code, else { device, token, replacedConnection }. */
  pair(code, hardware) {
    const now = this.now();
    const entry = this.data.pairCodes.find((c) => c.code === code && !c.used && c.expiresMs > now);
    if (!entry) return null;
    entry.used = true;
    const old = this.data.device;
    const sameDevice = old && old.mac === hardware.mac;
    const token = b64(crypto.randomBytes(32));
    const device = {
      deviceId: sameDevice ? old.deviceId : this.newDeviceId(),
      deviceName: entry.deviceName,
      mac: hardware.mac,
      hardware,
      tokenHash: sha256hex(token),
      qrSecret: b64(crypto.randomBytes(32)),
      pairedAt: iso(now),
      state: sameDevice ? old.state : defaultState(),
      lastHello: sameDevice ? old.lastHello : null,
      lastReport: sameDevice ? old.lastReport : null,
      lastIp: sameDevice ? old.lastIp : null,
      lastSeen: sameDevice ? old.lastSeen : null,
    };
    this.data.device = device;
    if (!sameDevice) this.enrollMeta = null;
    this.markChanged();
    return { device, token, replacedConnection: !!old };
  }

  newDeviceId() {
    let id = '';
    for (let i = 0; i < 4; i++) id += ID_ALPHABET[crypto.randomInt(ID_ALPHABET.length)];
    return id;
  }

  /** Constant-time token check; returns the device or null. */
  verifyToken(token) {
    const dev = this.data.device;
    if (!dev || !dev.tokenHash || !token) return null;
    const a = Buffer.from(sha256hex(token));
    const b = Buffer.from(dev.tokenHash);
    return a.length === b.length && crypto.timingSafeEqual(a, b) ? dev : null;
  }

  invalidateToken() {
    if (this.data.device) {
      this.data.device.tokenHash = null;
      this.markChanged();
    }
  }

  // ---------- device state ----------

  get device() { return this.data.device; }

  publicState() {
    const s = this.data.device.state;
    return { version: s.version, mode: s.mode, enroll: s.enroll, firmware: s.firmware ?? defaultFirmware(), config: s.config };
  }

  bumpState() {
    this.data.device.state.version += 1;
    this.markChanged();
    this.emit('state');
  }

  updateConfig(patch) {
    if (!this.device) return { error: 'Cihaz eşleşmemiş' };
    const r = applyConfigPatch(this.device.state.config, patch);
    if (r.error) return r;
    if (r.changed) {
      this.device.state.config = r.config;
      this.bumpState();
    }
    return { ok: true, version: this.device.state.version };
  }

  /** Sets announced firmware versions ({ latest?, min? }); min must not exceed latest. */
  updateFirmware(patch) {
    if (!this.device) return { error: 'Cihaz eşleşmemiş' };
    const cur = this.device.state.firmware ?? defaultFirmware();
    const next = { ...cur };
    for (const k of ['latest', 'min']) {
      if (!(patch && k in patch)) continue;
      if (!isSemver(patch[k])) return { error: 'Sürüm x.y.z biçiminde olmalı' };
      next[k] = patch[k];
    }
    if (compareSemver(next.min, next.latest) > 0) return { error: 'En düşük sürüm en son sürümden büyük olamaz' };
    if (next.latest !== cur.latest || next.min !== cur.min || !this.device.state.firmware) {
      this.device.state.firmware = next;
      this.bumpState();
    }
    return { ok: true, version: this.device.state.version, firmware: next };
  }

  startEnroll(staffId) {
    if (!this.device) return { error: 'Cihaz eşleşmemiş' };
    const staff = this.data.staff.find((s) => s.id === staffId);
    if (!staff) return { error: 'Personel bulunamadı' };
    if (!staff.active) return { error: 'Pasif personele kart tanımlanamaz' };
    const now = this.now();
    this.enrollMeta = { staffId, expiresMs: now + ENROLL_MS };
    const st = this.device.state;
    st.mode = 'enroll';
    st.enroll = {
      sessionId: `en_${crypto.randomBytes(2).toString('hex')}`,
      staffName: staff.name,
      expiresAt: iso(now + ENROLL_MS),
    };
    this.bumpState();
    return { ok: true, enroll: st.enroll };
  }

  closeEnroll() {
    if (!this.device) return false;
    const st = this.device.state;
    if (st.mode !== 'enroll') return false;
    st.mode = 'normal';
    st.enroll = null;
    this.enrollMeta = null;
    this.bumpState();
    return true;
  }

  cancelEnroll(sessionId) {
    const en = this.device?.state.enroll;
    if (!en || (sessionId && sessionId !== en.sessionId)) return false;
    return this.closeEnroll();
  }

  /** Auto-close when the 60 s window is over (called from a timer and before each scan). */
  expireEnroll() {
    if (this.enrollMeta && this.now() >= this.enrollMeta.expiresMs) this.closeEnroll();
  }

  setHello(hello, ip) {
    const dev = this.device;
    dev.lastHello = { ...hello, receivedAt: iso(this.now()) };
    dev.lastIp = ip;
    dev.lastSeen = iso(this.now());
    this.markChanged();
  }

  setReport(d) {
    const dev = this.device;
    const now = this.now();
    dev.lastReport = { ...d, receivedAt: iso(now) };
    dev.lastSeen = iso(now);
    if (BAD_RESETS.includes(d.resetReason) && Number.isInteger(d.bootId)
      && !this.data.resetLog.some((x) => x.bootId === d.bootId && x.reason === d.resetReason)) {
      this.data.resetLog.push({ bootId: d.bootId, reason: d.resetReason, at: now });
      if (this.data.resetLog.length > 100) this.data.resetLog.shift();
    }
    this.markChanged();
  }

  /** Panel warnings of §2.9 computed from the last hello / report (v1/v2 short reports are understood too). */
  deviceWarnings() {
    const dev = this.device;
    if (!dev || !dev.tokenHash) return [];
    const now = this.now();
    const rep = dev.lastReport;
    const out = [];
    const add = (code, text) => out.push({ code, text });
    const fw = rep?.fw ?? dev.lastHello?.fw;
    const latest = dev.state.firmware?.latest;
    if (isSemver(fw) && isSemver(latest) && compareSemver(fw, latest) === -1) add('oldFirmware', `Eski sürüm (${fw}, en son ${latest})`);
    if (rep?.roster && rep.roster.version !== this.data.rosterVersion) {
      add('rosterMismatch', `Liste farklı (cihaz ${rep.roster.version ?? 'yok'}, sunucu ${this.data.rosterVersion})`);
    }
    const oldest = rep?.queue?.oldestAt ? Date.parse(rep.queue.oldestAt) : NaN;
    if (!Number.isNaN(oldest) && now - oldest > DAY_MS) add('oldQueue', 'Kuyrukta 1 günden eski okutma var');
    const today = istanbulDay(now);
    const resets = this.data.resetLog.filter((x) => istanbulDay(x.at) === today).length;
    if (resets > 3) add('resets', `Bugün ${resets} kez çökme / watchdog / voltaj düşmesi`);
    if ((rep?.hw?.nfcOk ?? rep?.nfcOk) === false) add('nfc', 'Kart okuyucu (NFC) hatalı');
    const rssi = rep?.net?.rssi ?? rep?.rssi;
    if (typeof rssi === 'number' && rssi < -75) add('weakSignal', `Zayıf Wi-Fi sinyali (${rssi} dBm)`);
    const ref = rep?.receivedAt ?? dev.lastHello?.receivedAt;
    if (ref && now - Date.parse(ref) > 20 * 60_000) add('noReport', '20 dakikadır rapor yok');
    return out;
  }

  /**
   * Contract §2.13: validates and stores an `events` message. Returns { upTo } or { error }.
   * Dedup key is (deviceId, boot, id); a repeated event is not stored again but still counts for upTo.
   * Unknown codes are kept as they are.
   */
  addEvents(items) {
    if (!Array.isArray(items) || items.length < 1 || items.length > MAX_EVENT_ITEMS) return { error: `events.items 1-${MAX_EVENT_ITEMS} olay içermeli` };
    const u32 = (v) => isInt(v, 0, 4294967295);
    const i32 = (v) => isInt(v, -2147483648, 2147483647);
    for (const e of items) {
      if (!e || typeof e !== 'object' || Array.isArray(e) || !u32(e.id) || !u32(e.boot)
        || typeof e.code !== 'string' || !e.code || e.code.length > 32
        || !(e.at == null || typeof e.at === 'string') || !(e.upMs == null || u32(e.upMs))
        || !(e.a == null || i32(e.a)) || !(e.b == null || i32(e.b))) return { error: 'events.items biçimi geçersiz' };
    }
    const deviceId = this.device.deviceId;
    const list = (this.data.events[deviceId] ??= []);
    const receivedAt = iso(this.now());
    let added = false;
    for (const e of items) {
      if (list.some((x) => x.boot === e.boot && x.id === e.id)) continue;
      list.push({ id: e.id, boot: e.boot, at: e.at ?? null, upMs: e.upMs ?? 0, code: e.code, a: e.a ?? 0, b: e.b ?? 0, receivedAt });
      added = true;
    }
    if (list.length > MAX_EVENTS) list.splice(0, list.length - MAX_EVENTS);
    if (added) this.markChanged();
    return { upTo: Math.max(...items.map((e) => e.id)) };
  }

  /** Admin view of §2.13: newest first. */
  eventsOf(deviceId) {
    return [...(this.data.events[deviceId] ?? [])].reverse();
  }

  touchSeen() {
    if (this.device) this.device.lastSeen = iso(this.now());
  }

  // ---------- staff & cards ----------

  rosterStaff() {
    return this.data.staff.map(({ id, name, active, birthday }) => ({
      id, name, active,
      cards: this.data.assignments.filter((a) => a.staffId === id && a.to == null).map((a) => a.uid),
      ...(birthday ? { birthday } : {}),
    }));
  }

  /** "MM-DD" with a real month/day (Feb 29 allowed); empty string and undefined mean "no birthday". */
  static validBirthday(v) {
    if (v === undefined || v === '') return true;
    const m = typeof v === 'string' ? /^(\d{2})-(\d{2})$/.exec(v) : null;
    if (!m) return false;
    const month = Number(m[1]);
    const day = Number(m[2]);
    return month >= 1 && month <= 12 && day >= 1 && day <= [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][month - 1];
  }

  rosterSnapshot() { return { version: this.data.rosterVersion, staff: this.rosterStaff() }; }

  /** The current full roster as rosterSnapshot parts (§2.11). */
  rosterParts() {
    const { version, staff } = this.rosterSnapshot();
    return chunkRoster(version, staff);
  }

  validateRoster(staff, version = this.data.rosterVersion + 1) {
    if (!Array.isArray(staff) || staff.length > MAX_STAFF) return `Personel listesi en fazla ${MAX_STAFF} kişi olabilir`;
    const ids = new Set();
    const uids = new Set();
    for (const s of staff) {
      if (!s || typeof s.id !== 'string' || !s.id || Buffer.byteLength(s.id, 'utf8') > 31 || ids.has(s.id)) return 'Personel kimliği geçersiz veya tekrarlı';
      if (typeof s.name !== 'string' || !s.name.trim() || Buffer.byteLength(s.name, 'utf8') > 63 || typeof s.active !== 'boolean') return 'Personel adı veya aktiflik geçersiz';
      if (!Array.isArray(s.cards) || s.cards.length > 4) return 'Kişi başına en fazla 4 kart olabilir';
      if (!Core.validBirthday(s.birthday)) return 'Doğum günü AA-GG biçiminde ve geçerli bir tarih olmalı';
      ids.add(s.id);
      for (const uid of s.cards) {
        if (typeof uid !== 'string' || !UID_RE.test(uid) || (uid.length === 8 && uid.startsWith('08')) || uids.has(uid)) return 'Kart UID geçersiz veya birden fazla kişide';
        uids.add(uid);
      }
    }
    if (utf8Size({ version, staff }) > MAX_ROSTER_BYTES) return `Personel listesi ${MAX_ROSTER_BYTES} UTF-8 baytı aşamaz`;
    if (chunkRoster(version, staff).length > MAX_PARTS) return `Personel listesi ${MAX_PARTS} parçaya sığmıyor`;
    return null;
  }

  publishRoster(before) {
    const after = this.rosterStaff();
    const old = new Map(before.map((s) => [s.id, s]));
    const upsert = after.filter((s) => JSON.stringify(s) !== JSON.stringify(old.get(s.id)));
    const removed = before.filter((s) => !after.some((n) => n.id === s.id)).map((s) => s.id);
    if (!upsert.length && !removed.length) return;
    const baseVersion = this.data.rosterVersion;
    this.data.rosterVersion += 1;
    this.markChanged();
    this.emit('roster', { baseVersion, version: this.data.rosterVersion, upsert, removed });
  }

  updateRoster(change) {
    if (!change || typeof change !== 'object' || Array.isArray(change)) return { error: 'Geçersiz liste değişikliği' };
    const { upsert = [], removed = [] } = change;
    if (!Array.isArray(upsert) || !Array.isArray(removed)) return { error: 'Geçersiz liste değişikliği' };
    const before = this.rosterStaff();
    const next = structuredClone(before);
    const seen = new Set();
    for (const id of removed) {
      if (typeof id !== 'string' || seen.has(id) || !next.some((s) => s.id === id)) return { error: 'Silinecek personel geçersiz' };
      seen.add(id);
      next.splice(next.findIndex((s) => s.id === id), 1);
    }
    for (const s of upsert) {
      if (!s || typeof s.id !== 'string' || seen.has(s.id) || Object.keys(s).some((k) => !['id', 'name', 'active', 'cards', 'birthday'].includes(k))) return { error: 'Personel değişikliği geçersiz' };
      seen.add(s.id);
      const i = next.findIndex((x) => x.id === s.id);
      if (i < 0 && this.data.archivedStaff.some((x) => x.id === s.id)) return { error: 'Silinmiş personel kimliği tekrar kullanılamaz' };
      const person = { ...s };
      if (person.birthday === '') delete person.birthday; // normalized: empty means no birthday
      if (i < 0) next.push(person); else next[i] = person;
    }
    const error = this.validateRoster(next);
    if (error) return { error };
    if (JSON.stringify(before) === JSON.stringify(next)) return { ok: true, version: this.data.rosterVersion };
    // a delta over 4096 bytes is not an error: the app sends the full list instead (§2.11)
    const oldOwners = new Map(before.flatMap((s) => s.cards.map((uid) => [uid, s.id])));
    const newOwners = new Map(next.flatMap((s) => s.cards.map((uid) => [uid, s.id])));
    const now = this.now();
    for (const a of this.data.assignments) if (a.to == null && newOwners.get(a.uid) !== a.staffId) a.to = now;
    for (const [uid, id] of newOwners) if (oldOwners.get(uid) !== id) this.data.assignments.push({ uid, staffId: id, from: now, to: null });
    const prior = new Map(this.data.staff.map((s) => [s.id, s]));
    for (const id of removed) this.data.archivedStaff.push({ ...prior.get(id), active: false });
    this.data.staff = next.map((s) => {
      const { birthday: _old, ...rest } = prior.get(s.id) ?? {};
      return { ...rest, id: s.id, name: s.name, active: s.active, ...(s.birthday ? { birthday: s.birthday } : {}), createdAt: prior.get(s.id)?.createdAt ?? iso(now) };
    });
    this.publishRoster(before);
    return { ok: true, version: this.data.rosterVersion };
  }

  addStaff(name, birthday) {
    const n = typeof name === 'string' ? name.trim() : '';
    const id = `st${++this.data.rosterIdSeq}`;
    const person = { id, name: n, active: true, cards: [] };
    if (birthday !== undefined && birthday !== null) person.birthday = birthday;
    const r = this.updateRoster({ upsert: [person] });
    if (r.error) { this.data.rosterIdSeq -= 1; return r; }
    return { staff: this.staffById(id) };
  }

  setStaffActive(id, active) {
    const s = this.data.staff.find((x) => x.id === id);
    if (!s) return null;
    if (typeof active !== 'boolean') return { error: 'Aktiflik değeri geçersiz' };
    const r = this.updateRoster({ upsert: [{ ...this.rosterStaff().find((x) => x.id === id), active }] });
    return r.error ? r : this.staffById(id);
  }

  staffById(id) { return this.data.staff.find((s) => s.id === id) ?? this.data.archivedStaff.find((s) => s.id === id) ?? null; }

  currentCard(staffId) {
    return this.data.assignments.find((a) => a.staffId === staffId && a.to == null)?.uid ?? null;
  }

  /**
   * Assigns a card to a staff member. History is never rewritten: previous assignments
   * are closed (to = now), never deleted. An active holder blocks the move.
   */
  assignCard(uid, staffId, at = this.now()) {
    const before = this.rosterStaff();
    const now = at;
    const cur = this.data.assignments.find((a) => a.uid === uid && a.to == null);
    if (cur && cur.staffId === staffId) return { ok: true, alreadyAssigned: true };
    if (cur) {
      const holder = this.staffById(cur.staffId);
      if (holder?.active) return { ok: false, conflict: holder };
    }
    const mine = this.data.assignments.find((a) => a.staffId === staffId && a.to == null);
    const candidate = structuredClone(before);
    for (const s of candidate) s.cards = s.cards.filter((card) => card !== uid && !(s.id === staffId && card === mine?.uid));
    const target = candidate.find((s) => s.id === staffId);
    if (!target) return { ok: false, error: 'Personel bulunamadı' };
    target.cards.push(uid);
    const error = this.validateRoster(candidate);
    if (error) return { ok: false, error };
    if (cur) cur.to = now;
    if (mine) mine.to = now;
    this.data.assignments.push({ uid, staffId, from: now, to: null });
    this.publishRoster(before);
    return { ok: true, alreadyAssigned: false };
  }

  cardOwnerAt(uid, t) {
    const a = this.data.assignments.find((x) => x.uid === uid && x.from <= t && (x.to == null || t < x.to));
    return a ? this.staffById(a.staffId) : null;
  }

  // ---------- movements ----------

  /**
   * Adds a movement unless the same staff has one within 60 s (either side — late queued
   * scans may land before existing movements). Directions of that Istanbul day are then
   * recomputed from scratch (parity by time order).
   */
  addMovement({ staff, time, source, queued, uid = null, scanId = null, deviceId = null, deviceTime = null, manual = false }) {
    let nearest = null;
    for (const m of manual ? [] : this.data.movements) { // manual entries skip the 60 s rule
      if (m.staffId !== staff.id) continue;
      const d = Math.abs(m.time - time);
      if (d < DUPLICATE_WINDOW_MS && (!nearest || d < Math.abs(nearest.time - time))) nearest = m;
    }
    if (nearest) return { duplicate: true, movement: nearest };
    const m = {
      id: `m${++this.data.seq}`, seq: this.data.seq, staffId: staff.id, time, source, queued,
      uid, scanId, deviceId, deviceTime, direction: 'in', recordedAt: this.now(),
    };
    this.data.movements.push(m);
    this.recomputeDay(staff.id, istanbulDay(time));
    this.markChanged();
    return { duplicate: false, movement: m };
  }

  recomputeDay(staffId, day) {
    const list = this.data.movements
      .filter((m) => m.staffId === staffId && istanbulDay(m.time) === day)
      .sort((a, b) => a.time - b.time || a.seq - b.seq);
    list.forEach((m, i) => { m.direction = i % 2 === 0 ? 'in' : 'out'; });
  }

  movementView(m) {
    return {
      id: m.id, time: iso(m.time), ts: m.time, staffId: m.staffId, staffName: this.staffById(m.staffId)?.name ?? '?',
      direction: m.direction, source: m.source, queued: m.queued, uid: m.uid, scanId: m.scanId,
    };
  }

  movements({ staffId, day } = {}) {
    return this.data.movements
      .filter((m) => (!staffId || m.staffId === staffId) && (!day || istanbulDay(m.time) === day))
      .sort((a, b) => a.time - b.time || a.seq - b.seq)
      .map((m) => this.movementView(m));
  }

  /** Contract §2.12: the staff member's daily summary for the server's current Istanbul day. */
  todayOf(staffId, ms = this.now()) {
    const day = istanbulDay(ms);
    let count = 0;
    let last = null;
    for (const m of this.data.movements) {
      if (m.staffId !== staffId || istanbulDay(m.time) !== day) continue;
      count += 1;
      if (last == null || m.time > last) last = m.time;
    }
    return { date: day, count, lastAt: last == null ? null : iso(last) };
  }

  /** dayState.d: everyone with at least one movement today. */
  dayStateMessage() {
    const date = istanbulDay(this.now());
    const staff = [];
    for (const s of this.data.staff) {
      const t = this.todayOf(s.id);
      if (t.count > 0) staff.push({ id: s.id, count: t.count, lastAt: t.lastAt });
    }
    return { date, staff };
  }

  /** Admin: adds today's movement by hand (no 60 s rule); the device gets a dayState (§2.12). */
  addManualMovement(staffId, time = this.now()) {
    const staff = this.data.staff.find((s) => s.id === staffId);
    if (!staff) return { error: 'Personel bulunamadı', status: 404 };
    if (!Number.isFinite(time) || istanbulDay(time) !== istanbulDay(this.now())) return { error: 'Yalnız bugünkü hareket eklenebilir' };
    const r = this.addMovement({ staff, time, source: 'manual', queued: false, manual: true });
    this.emit('dayState');
    return { ok: true, movement: this.movementView(r.movement) };
  }

  /** Admin: deletes one of today's movements and recomputes the day. */
  deleteMovement(id) {
    const i = this.data.movements.findIndex((m) => m.id === id);
    if (i < 0) return { error: 'Hareket bulunamadı', status: 404 };
    const m = this.data.movements[i];
    const day = istanbulDay(m.time);
    if (day !== istanbulDay(this.now())) return { error: 'Yalnız bugünkü hareket silinebilir' };
    this.data.movements.splice(i, 1);
    this.recomputeDay(m.staffId, day);
    this.markChanged();
    this.emit('dayState');
    return { ok: true };
  }

  staffStatus(staffId, day) {
    const n = this.data.movements.filter((m) => m.staffId === staffId && istanbulDay(m.time) === day).length;
    return n === 0 ? 'absent' : n % 2 === 1 ? 'inside' : 'out';
  }

  // ---------- scans ----------

  /** Contract §2.6. Returns scanResult.d; the first result per (deviceId, scanId) is final. */
  processScan(scan, ctx = {}) {
    this.expireEnroll();
    const key = `${this.device.deviceId}|${scan.scanId}`;
    const stored = this.data.scanResults[key];
    if (stored) return stored;
    const body = this.evaluateScan(scan, ctx);
    if (ctx.localResult && body.staffId) body.today = this.todayOf(body.staffId); // §2.12
    const res = { scanId: scan.scanId, ...body };
    this.data.scanResults[key] = res;
    this.markChanged();
    return res;
  }

  /** ctx.localResult: the device announced the v3 `localResult` capability (§2.6 v3 rules). */
  evaluateScan(scan, ctx = {}) {
    const v3 = ctx.localResult === true;
    const now = this.now();
    const rejected = (message) => ({ status: 'rejected', message });
    const uid = scan.uid;
    if (typeof uid !== 'string' || !UID_RE.test(uid)) return rejected('Geçersiz kart kimliği');
    if (uid.length === 8 && uid.startsWith('08')) return rejected('Rastgele kimlikli kart kabul edilmez');

    if (!v3 && scan.timeUnknown === true) {
      this.data.timeUnknownScans.push({
        deviceId: this.device.deviceId, scanId: scan.scanId, uid, receivedAt: iso(now),
        staffName: this.cardOwnerAt(uid, now)?.name ?? null,
      });
      return rejected('Okutma zamanı bilinmiyor; yöneticiye iletildi, hareket yazılmadı');
    }

    let scannedMs = null;
    if (scan.scannedAt != null) {
      scannedMs = Date.parse(scan.scannedAt);
      if (Number.isNaN(scannedMs)) scannedMs = null;
    }
    if (scan.queued === true) {
      if (scannedMs == null) return rejected('scannedAt eksik veya geçersiz');
      if (scannedMs < now - MAX_AGE_MS) return rejected('Okutma 7 günden eski');
      if (scannedMs > now + MAX_FUTURE_MS) return rejected('Okutma zamanı 5 dakikadan fazla ileride');
    }
    const time = scan.queued === true ? scannedMs : now;
    const deviceTime = scan.scannedAt ?? null;

    if (this.device.state.mode === 'enroll' && scan.queued !== true && this.enrollMeta) {
      const staff = this.staffById(this.enrollMeta.staffId);
      if (staff?.active) {
        const r = this.assignCard(uid, staff.id);
        if (!r.ok) return { status: 'enrollConflict', otherStaffName: r.conflict.name };
        this.closeEnroll();
        return r.alreadyAssigned
          ? { status: 'enrolled', staffId: staff.id, staffName: staff.name, alreadyAssigned: true }
          : { status: 'enrolled', staffId: staff.id, staffName: staff.name };
      }
      this.closeEnroll();
    }
    // v3: a live (queued:false) scan is only ever an enrollment scan; it never opens a movement
    if (v3 && scan.queued !== true) return rejected('Tanımlama oturumu açık değil');

    const owner = this.cardOwnerAt(uid, time);
    if (!owner) {
      if (scan.queued === true) this.recordUnknownScan(scan, uid, time);
      return { status: 'unknownCard' };
    }
    if (!owner.active) return { status: 'inactiveStaff', staffId: owner.id, staffName: owner.name };
    const r = this.addMovement({
      staff: owner, time, source: 'card', queued: scan.queued === true, uid,
      scanId: scan.scanId, deviceId: this.device.deviceId, deviceTime,
    });
    const shown = scan.shownDirection;
    if ((shown === 'in' || shown === 'out') && shown !== r.movement.direction) {
      const entry = {
        scanId: scan.scanId, uid, staffId: owner.id, shownDirection: shown, direction: r.movement.direction, at: iso(now),
      };
      this.data.mismatches.push(entry);
      if (this.data.mismatches.length > 50) this.data.mismatches.shift();
      this.emit('mismatch', entry);
    }
    // a late scan landing before existing movements recomputes the day: tell the device (§2.12)
    if (!r.duplicate && scan.queued === true
      && this.data.movements.some((m) => m.staffId === owner.id && m.id !== r.movement.id && m.time > r.movement.time && istanbulDay(m.time) === istanbulDay(r.movement.time))) {
      this.emit('dayState');
    }
    return {
      status: r.duplicate ? 'duplicate' : 'recorded',
      staffId: owner.id,
      staffName: owner.name,
      direction: r.movement.direction,
      recordedAt: iso(r.movement.time),
    };
  }

  // ---------- unknown scans ----------

  recordUnknownScan(scan, uid, time) {
    this.data.unknownScans.push({
      id: `u${++this.data.unknownSeq}`, deviceId: this.device.deviceId, scanId: scan.scanId, uid,
      scannedAt: time, receivedAt: this.now(), resolved: null,
    });
    if (this.data.unknownScans.length > 200) this.data.unknownScans.shift();
  }

  /** Admin hook: assigns the card to a staff member and books that scan as a movement at its original time. */
  assignUnknownScan(id, staffId) {
    const u = this.data.unknownScans.find((x) => x.id === id);
    if (!u) return { error: 'Tanımsız okutma bulunamadı', status: 404 };
    if (u.resolved) return { error: 'Bu okutma zaten işlendi' };
    const staff = this.data.staff.find((s) => s.id === staffId);
    if (!staff) return { error: 'Personel bulunamadı', status: 404 };
    if (!staff.active) return { error: 'Pasif personele kart atanamaz' };
    const a = this.assignCard(u.uid, staffId);
    if (!a.ok) return { error: a.conflict ? `Kart ${a.conflict.name} üzerinde aktif` : a.error };
    const r = this.addMovement({
      staff, time: u.scannedAt, source: 'card', queued: true, uid: u.uid, scanId: u.scanId, deviceId: u.deviceId,
    });
    u.resolved = { staffId, at: iso(this.now()), movementId: r.movement.id, duplicate: r.duplicate };
    this.markChanged();
    this.emit('dayState');
    return { ok: true, duplicate: r.duplicate, movement: this.movementView(r.movement) };
  }

  // ---------- QR ----------

  qrAlreadyUsed(staffId, window) {
    return !!this.data.qrUses[`${this.device.deviceId}|${staffId}|${window}`];
  }

  recordQrCheckin(staff, window) {
    const now = this.now();
    const keyPrefix = `${this.device.deviceId}|`;
    this.data.qrUses[`${keyPrefix}${staff.id}|${window}`] = true;
    for (const k of Object.keys(this.data.qrUses)) {
      if (Number(k.split('|')[2]) < window - 10) delete this.data.qrUses[k];
    }
    const r = this.addMovement({ staff, time: now, source: 'qr', queued: false, deviceId: this.device.deviceId });
    return { duplicate: r.duplicate, direction: r.movement.direction, at: iso(r.movement.time) };
  }

  // ---------- admin snapshot ----------

  snapshotData() {
    const now = this.now();
    const today = istanbulDay(now);
    const names = new Map([...this.data.archivedStaff, ...this.data.staff].map((s) => [s.id, s.name]));
    return {
      now,
      today,
      pairCodes: this.activePairCodes().map((c) => ({ code: c.code, expiresMs: c.expiresMs, deviceName: c.deviceName })),
      staff: this.data.staff.map((s) => ({
        ...s, card: this.currentCard(s.id), cards: this.rosterStaff().find((x) => x.id === s.id)?.cards ?? [], status: this.staffStatus(s.id, today),
      })),
      movementsToday: this.movements({ day: today }).reverse(),
      timeUnknown: this.data.timeUnknownScans.slice(-20).reverse(),
      unknownScans: this.data.unknownScans.slice(-30).reverse().map((u) => ({
        id: u.id, scanId: u.scanId, uid: u.uid, scannedAt: iso(u.scannedAt), receivedAt: iso(u.receivedAt),
        resolved: u.resolved ? { ...u.resolved, staffName: names.get(u.resolved.staffId) ?? '?' } : null,
      })),
      mismatches: this.data.mismatches.slice(-10).reverse(),
      cardHistory: this.data.assignments.slice(-30).reverse().map((a) => ({
        uid: a.uid, staffName: names.get(a.staffId) ?? '?', from: iso(a.from), to: a.to ? iso(a.to) : null,
      })),
      enrollExpiresMs: this.enrollMeta?.expiresMs ?? null,
      enrollStaffId: this.enrollMeta?.staffId ?? null,
    };
  }
}
