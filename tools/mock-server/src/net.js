export function normalizeIp(ip) {
  if (!ip) return '';
  ip = String(ip).trim();
  if (ip.startsWith('::ffff:')) ip = ip.slice(7);
  return ip;
}

/** Remote IP of a request; first X-Forwarded-For entry wins (reverse proxy). */
export function clientIp(req) {
  const xff = req.headers['x-forwarded-for'];
  if (xff) {
    const first = String(xff).split(',')[0].trim();
    if (first) return normalizeIp(first);
  }
  return normalizeIp(req.socket.remoteAddress);
}

function parseV4(ip) {
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(ip);
  if (!m) return null;
  const p = m.slice(1).map(Number);
  return p.every((n) => n <= 255) ? p : null;
}

export function isPrivateV4(ip) {
  const p = parseV4(ip);
  if (!p) return false;
  return p[0] === 10 || (p[0] === 172 && p[1] >= 16 && p[1] <= 31) || (p[0] === 192 && p[1] === 168);
}

/** Same-network rule: equal IP, or both private and in the same /24. */
export function sameNetwork(a, b) {
  if (!a || !b) return false;
  if (a === b) return true;
  if (isPrivateV4(a) && isPrivateV4(b)) {
    return a.split('.').slice(0, 3).join('.') === b.split('.').slice(0, 3).join('.');
  }
  return false;
}
