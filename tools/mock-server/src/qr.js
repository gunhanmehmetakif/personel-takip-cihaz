import crypto from 'node:crypto';

/** Contract §3: base64url(HMAC-SHA256(qrSecret bytes, "<deviceId>.<window>")), first 16 chars. */
export function qrSignature(qrSecret, deviceId, window) {
  const key = Buffer.from(qrSecret, 'base64url');
  return crypto.createHmac('sha256', key).update(`${deviceId}.${window}`, 'ascii').digest('base64url').slice(0, 16);
}

export function qrWindow(nowMs, periodSec) {
  return Math.floor(nowMs / 1000 / periodSec);
}

export function qrUrl(qrBaseUrl, qrSecret, deviceId, nowMs, periodSec) {
  const w = qrWindow(nowMs, periodSec);
  return `${qrBaseUrl}${deviceId}.${w}.${qrSignature(qrSecret, deviceId, w)}`;
}

export function safeEqual(a, b) {
  const x = Buffer.from(String(a));
  const y = Buffer.from(String(b));
  return x.length === y.length && crypto.timingSafeEqual(x, y);
}
