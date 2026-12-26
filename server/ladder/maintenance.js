// The weekly maintenance window, only while a server patch waits for it: tools/server-stage.sh writes
// data/maintenance.json ({"start": ms, "end": ms}) and the patch goes in at start (server/deploy/maint).
// Without the file there is no window and nothing is announced or refused.
const fs = require('fs');
const path = require('path');

const ROOMS_BEFORE_MS = 60 * 60 * 1000;   // new rooms stop an hour early

module.exports = function maintenance(DIR, clock = Date.now) {
  const file = path.join(DIR, 'maintenance.json');
  let cache = { at: 0, win: null };
  function windowNow() {
    const now = clock();
    if (now - cache.at > 10000) {
      let win = null;
      try {
        const j = JSON.parse(fs.readFileSync(file, 'utf8'));
        if (Number.isFinite(j.start) && Number.isFinite(j.end) && j.end > j.start) win = { start: j.start, end: j.end };
      } catch (e) { /* no patch waiting */ }
      cache = { at: now, win };
    }
    return cache.win && now < cache.win.end ? cache.win : null;
  }
  const mins = ms => { const m = Math.ceil(ms / 60000); return m >= 60 ? `${Math.floor(m / 60)}h ${String(m % 60).padStart(2, '0')}m` : `${m}m`; };
  return {
    // What /api/version adds: absolute times for the site, seconds from now for the apps (whose clock may be off).
    announce() {
      const w = windowNow();
      if (!w) return {};
      const now = clock();
      return { maint: { start: w.start, end: w.end, in: Math.max(0, Math.round((w.start - now) / 1000)), left: Math.round((w.end - now) / 1000) } };
    },
    // The refusal for a new race or co-op room, or null; at most 39 characters, the apps' notice line. Never for a
    // join: who closed the game gets back to their run at any time.
    refuse(p) {
      const w = windowNow();
      if (!w || !/^\/api\/(race|coop)\/create$/.test(p)) return null;
      const now = clock();
      if (now < w.start - ROOMS_BEFORE_MS) return null;
      return now < w.start ? `Online maintenance in ${mins(w.start - now)}: no new rooms`
        : `Maintenance: new rooms in ${mins(w.end - now)}`;
    },
  };
};
