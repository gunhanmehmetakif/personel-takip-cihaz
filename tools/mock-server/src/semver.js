// Contract §2.5: firmware versions are "x.y.z", compared numerically part by part.
const SEMVER_RE = /^(\d{1,4})\.(\d{1,4})\.(\d{1,4})$/;

export const isSemver = (v) => typeof v === 'string' && SEMVER_RE.test(v);

/** Returns -1, 0 or 1; null when either side is not a valid x.y.z. */
export function compareSemver(a, b) {
  const ma = SEMVER_RE.exec(a ?? '');
  const mb = SEMVER_RE.exec(b ?? '');
  if (!ma || !mb) return null;
  for (let i = 1; i <= 3; i++) {
    const d = Number(ma[i]) - Number(mb[i]);
    if (d !== 0) return d < 0 ? -1 : 1;
  }
  return 0;
}
