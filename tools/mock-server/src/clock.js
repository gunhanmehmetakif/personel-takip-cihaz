// Injectable clock: the server never calls Date.now() directly.
export const systemClock = { now: () => Date.now() };

export function createManualClock(startMs) {
  let t = startMs;
  return {
    now: () => t,
    set(ms) { t = ms; },
    advance(ms) { t += ms; },
  };
}

export const TIME_ZONE = 'Europe/Istanbul';

const dayFmt = new Intl.DateTimeFormat('en-CA', {
  timeZone: TIME_ZONE, year: 'numeric', month: '2-digit', day: '2-digit',
});

/** Calendar day (YYYY-MM-DD) of an instant in Europe/Istanbul. */
export function istanbulDay(ms) {
  return dayFmt.format(ms);
}

/** ISO 8601 UTC without milliseconds, like the contract examples. */
export function iso(ms) {
  return new Date(ms).toISOString().replace(/\.\d{3}Z$/, 'Z');
}
