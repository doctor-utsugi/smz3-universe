// Which app versions may play online together. Any two may, unless a release between them is listed here: a new release
// goes in a list only when an older app would build another game from the same room, or could not follow it.
const BLOCKED_BEFORE = '';   // versions older than this tag make and join no room; '' blocks none
const COOP = ['v0.18.0', 'v0.18.3'];                       // the partners' pose layout; original item placement
const RACE = [...COOP, 'v0.18.4', 'v0.19.0', 'v0.19.1'];   // options an older app would play without

// [major, minor, patch], or null for a name that is no tag ("dev", ""), taken as the newest.
function parse(v) {
  const m = /^v(\d+)\.(\d+)\.(\d+)/.exec(String(v || ''));
  return m ? m.slice(1).map(Number) : null;
}
function older(a, b) {
  const x = parse(a), y = parse(b);
  if (!x || !y) return !!x && !y;
  for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] < y[i];
  return false;
}
const era = (v, breaks) => breaks.filter(b => !older(v, b)).length;

// What stops app version v from entering a room made with version made: null, or the answer's error ('version' reads
// "update the app" in the apps, any other text is shown as it is).
function refusal(v, made, breaks) {
  if (blocked(v)) return 'version';
  const mine = era(v, breaks), its = era(made, breaks);
  return mine < its ? 'version' : mine > its ? 'Room made with ' + (parse(made) || []).join('.') : null;
}
const blocked = v => !!BLOCKED_BEFORE && older(v, BLOCKED_BEFORE);

module.exports = { COOP, RACE, blocked, refusal };
