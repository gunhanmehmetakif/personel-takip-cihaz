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
    timeUnknownScans: [],
    qrUses: {}, // "<deviceId>|<staffId>|<window>" -> true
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
    dev.lastReport = { ...d, receivedAt: iso(this.now()) };
    dev.lastSeen = iso(this.now());
    this.markChanged();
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

  validateRoster(staff, version = this.data.rosterVersion + 1) {
    if (!Array.isArray(staff) || staff.length > 32) return 'Personel listesi en fazla 32 kişi olabilir';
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
    if (utf8Size({ version, staff }) > 3584) return 'Personel listesi 3584 UTF-8 baytı aşamaz';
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
    const previous = new Map(before.map((s) => [s.id, s]));
    const delta = {
      baseVersion: this.data.rosterVersion, version: this.data.rosterVersion + 1,
      upsert: next.filter((s) => JSON.stringify(s) !== JSON.stringify(previous.get(s.id))),
      removed: before.filter((s) => !next.some((n) => n.id === s.id)).map((s) => s.id),
    };
    if (utf8Size({ t: 'rosterDelta', d: delta }) > 4096) return { error: 'Liste değişikliği 4096 baytlık mesaj sınırını aşıyor' };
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
  addMovement({ staff, time, source, queued, uid = null, scanId = null, deviceId = null, deviceTime = null }) {
    let nearest = null;
    for (const m of this.data.movements) {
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

  staffStatus(staffId, day) {
    const n = this.data.movements.filter((m) => m.staffId === staffId && istanbulDay(m.time) === day).length;
    return n === 0 ? 'absent' : n % 2 === 1 ? 'inside' : 'out';
  }

  // ---------- scans ----------

  /** Contract §2.6. Returns scanResult.d; the first result per (deviceId, scanId) is final. */
  processScan(scan) {
    this.expireEnroll();
    const key = `${this.device.deviceId}|${scan.scanId}`;
    const stored = this.data.scanResults[key];
    if (stored) return stored;
    const res = { scanId: scan.scanId, ...this.evaluateScan(scan) };
    this.data.scanResults[key] = res;
    this.markChanged();
    return res;
  }

  evaluateScan(scan) {
    const now = this.now();
    const rejected = (message) => ({ status: 'rejected', message });
    const uid = scan.uid;
    if (typeof uid !== 'string' || !UID_RE.test(uid)) return rejected('Geçersiz kart kimliği');
    if (uid.length === 8 && uid.startsWith('08')) return rejected('Rastgele kimlikli kart kabul edilmez');

    if (scan.timeUnknown === true) {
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

    const owner = this.cardOwnerAt(uid, time);
    if (!owner) return { status: 'unknownCard' };
    if (!owner.active) return { status: 'inactiveStaff', staffId: owner.id, staffName: owner.name };
    const r = this.addMovement({
      staff: owner, time, source: 'card', queued: scan.queued === true, uid,
      scanId: scan.scanId, deviceId: this.device.deviceId, deviceTime,
    });
    return {
      status: r.duplicate ? 'duplicate' : 'recorded',
      staffId: owner.id,
      staffName: owner.name,
      direction: r.movement.direction,
      recordedAt: iso(r.movement.time),
    };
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
      cardHistory: this.data.assignments.slice(-30).reverse().map((a) => ({
        uid: a.uid, staffName: names.get(a.staffId) ?? '?', from: iso(a.from), to: a.to ? iso(a.to) : null,
      })),
      enrollExpiresMs: this.enrollMeta?.expiresMs ?? null,
      enrollStaffId: this.enrollMeta?.staffId ?? null,
    };
  }
}
