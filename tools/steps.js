// Makes the footsteps, the knocks on a cabin door and the lifeguard's whistle: node tools/steps.js [.work/sounds]
// Each is a heel and then the ball of the foot, on tile, grit, a wet floor, steel or wood, and dies away within a
// fifth of a second: nothing of it is left to pile up when the steps come quickly.
const fs = require('fs'), path = require('path');
const OUT = process.argv[2] || path.join(__dirname, '..', '.work', 'sounds');
const RATE = 44100, LENGTH = .34;

let seed = 1;
const random = () => ((seed = (seed * 1664525 + 1013904223) >>> 0) / 4294967296);
const around = (v, spread) => v * (1 + (random() * 2 - 1) * spread);

/** A two-pole filter (RBJ cookbook). */
function biquad(kind, f, q) {
  const w = 2 * Math.PI * f / RATE, c = Math.cos(w), a = Math.sin(w) / (2 * q);
  const k = { low: [(1 - c) / 2, 1 - c, (1 - c) / 2], high: [(1 + c) / 2, -(1 + c), (1 + c) / 2], band: [a, 0, -a] }[kind];
  const a0 = 1 + a, b = k.map(v => v / a0), a1 = -2 * c / a0, a2 = (1 - a) / a0;
  let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  return x => { const y = b[0] * x + b[1] * x1 + b[2] * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; };
}
const noise = () => random() * 2 - 1;

/** One contact of the sole: a thump of the body, a click of the surface, and its own ring. */
function contact(out, at, level, s) {
  const start = Math.round(at * RATE);
  const click = s.click.map(([k, f, q]) => biquad(k, around(f, .12), q));
  const modes = s.modes.map(([f, tau, g]) => ({ f: around(f, .04), tau: around(tau, .2), g: g * around(1, .25), p: random() * 6.283 }));
  const thump = around(s.thump[0], .1), thumpTau = s.thump[1];
  for (let i = 0; start + i < out.length; i++) {
    const t = i / RATE, attack = Math.min(1, t / .0012);
    let v = 0;
    let n = noise() * Math.exp(-t / s.clickTau);
    for (const f of click) n = f(n);
    v += n * s.clickGain;
    v += Math.sin(2 * Math.PI * thump * t * (1 - t * 2)) * Math.exp(-t / thumpTau) * s.thump[2];
    for (const m of modes) v += Math.sin(2 * Math.PI * m.f * t + m.p) * Math.exp(-t / m.tau) * m.g;
    out[start + i] += v * attack * level;
    if (t > .25) break;
  }
}

/** Crumbs under the sole: tiny bursts thinning out. */
function grains(out, at, count, span, level, band) {
  const f = biquad('high', band, .7);
  for (let g = 0; g < count; g++) {
    const t0 = at + Math.pow(random(), 1.8) * span, len = .0003 + random() * .0012, amp = level * (.3 + random()) * Math.exp(-(t0 - at) / (span * .5));
    const s = Math.round(t0 * RATE);
    for (let i = 0; i < len * RATE && s + i < out.length; i++) out[s + i] += noise() * amp * Math.sin(Math.PI * i / (len * RATE));
  }
  for (let i = 0; i < out.length; i++) out[i] = f(out[i]) + out[i] * .15;
}

/** Water thrown off the sole: a hiss that swells and goes, and a few drops. */
function splash(out, at, level) {
  const band = biquad('band', around(2600, .2), .6), low = biquad('low', 5200, .7);
  const s = Math.round(at * RATE), len = around(.11, .2);
  for (let i = 0; i < len * RATE * 1.6 && s + i < out.length; i++) {
    const t = i / RATE, env = Math.sin(Math.min(1, t / len) * Math.PI) ** 1.5 * Math.exp(-t / (len * .7));
    out[s + i] += low(band(noise())) * env * level;
  }
  for (let d = 0; d < 3 + Math.floor(random() * 4); d++) {
    const t0 = at + .01 + random() * .12, f0 = 1400 + random() * 2400, len2 = .006 + random() * .01, s2 = Math.round(t0 * RATE);
    for (let i = 0; i < len2 * RATE && s2 + i < out.length; i++) {
      const t = i / RATE;
      out[s2 + i] += Math.sin(2 * Math.PI * f0 * t * (1 + t * 40)) * Math.exp(-t / (len2 * .35)) * level * .25 * random();
    }
  }
}

const SURFACES = {
  // Rubber soles on glazed tile: a dull heel and a short bright click.
  tile: { thump: [115, .018, .55], click: [['band', 2600, 1.1], ['high', 900, .7]], clickTau: .006, clickGain: 1.1, modes: [[1850, .012, .08], [3300, .008, .05]] },
  grit: { thump: [105, .016, .45], click: [['band', 2000, .8]], clickTau: .007, clickGain: .7, modes: [[1500, .01, .04]], grains: [70, .11, .35, 2200] },
  wet: { thump: [100, .02, .5], click: [['band', 1500, .9]], clickTau: .008, clickGain: .55, modes: [], splash: .55 },
  // Steps on a steel ladder or grating ring a little: inharmonic plate modes.
  steel: { thump: [130, .015, .5], click: [['band', 3200, 1.2], ['high', 1400, .7]], clickTau: .004, clickGain: .9, modes: [[460, .045, .16], [1170, .038, .12], [2230, .03, .09], [3490, .022, .06]] },
  wood: { thump: [85, .026, .7], click: [['band', 1300, .9]], clickTau: .007, clickGain: .65, modes: [[190, .03, .2], [335, .025, .14], [640, .018, .08]] },
};

function step(s) {
  const out = new Float64Array(Math.round(LENGTH * RATE));
  const heel = .004, ball = heel + around(.055, .25);
  contact(out, heel, 1, s);
  contact(out, ball, around(.5, .25), { ...s, thump: [s.thump[0] * 1.3, s.thump[1] * .7, s.thump[2] * .6] });
  if (s.grains) grains(out, heel, s.grains[0], s.grains[1], s.grains[2], s.grains[3]);
  if (s.splash) splash(out, heel + .006, s.splash);
  // Nothing may linger: the last 60 ms close to silence.
  for (let i = 0; i < out.length; i++) { const t = i / RATE; if (t > LENGTH - .06) out[i] *= Math.cos((t - (LENGTH - .06)) / .06 * Math.PI / 2) ** 2; }
  const peak = out.reduce((m, v) => Math.max(m, Math.abs(v)), 0) || 1;
  return out.map(v => v / peak * .75);
}

function write(file, data) {
  const b = Buffer.alloc(44 + data.length * 2);
  b.write('RIFF', 0); b.writeUInt32LE(36 + data.length * 2, 4); b.write('WAVEfmt ', 8);
  b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22); b.writeUInt32LE(RATE, 24); b.writeUInt32LE(RATE * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34);
  b.write('data', 36); b.writeUInt32LE(data.length * 2, 40);
  data.forEach((v, i) => b.writeInt16LE(Math.round(Math.max(-1, Math.min(1, v)) * 32767), 44 + i * 2));
  fs.writeFileSync(file, b);
}

/** Knuckles on a thin wooden door: a few knocks, the last a little softer. From behind it, duller and fewer. */
function knock(count, gap, behind) {
  const out = new Float64Array(Math.round((count * gap + .3) * RATE));
  const door = { thump: [140, .02, .5], click: [['band', behind ? 700 : 1600, 1]], clickTau: .004, clickGain: behind ? .4 : .9, modes: [[230, .05, .25], [410, .04, .16], [870, .025, .08]] };
  for (let k = 0; k < count; k++) contact(out, .01 + k * around(gap, .08), k === count - 1 ? .8 : 1, door);
  if (behind) { const low = biquad('low', 900, .7); for (let i = 0; i < out.length; i++) out[i] = low(out[i]); }
  const peak = out.reduce((m, v) => Math.max(m, Math.abs(v)), 0) || 1;
  return out.map(v => v / peak * (behind ? .45 : .8));
}

/** A pea whistle: a tone near 3 kHz that the pea rattles, with breath under it. */
function whistle() {
  const length = .62, out = new Float64Array(Math.round((length + .1) * RATE)), air = biquad('band', 3100, 2);
  let phase = 0;
  for (let i = 0; i < out.length; i++) {
    const t = i / RATE, env = Math.min(1, t / .02) * Math.min(1, Math.max(0, (length - t) / .07));
    const rattle = .55 + .45 * Math.sin(2 * Math.PI * 38 * t + 2 * Math.sin(2 * Math.PI * 5 * t));
    phase += 2 * Math.PI * (2950 + 120 * Math.sin(2 * Math.PI * 38 * t)) / RATE;
    out[i] = env * (Math.sin(phase) * rattle * .8 + Math.sin(2 * phase) * .08 + air(noise()) * .5);
  }
  const peak = out.reduce((m, v) => Math.max(m, Math.abs(v)), 0) || 1;
  return out.map(v => v / peak * .7);
}

seed = 99;
write(path.join(OUT, 'one_knock.wav'), knock(3, .19, false));
write(path.join(OUT, 'one_reply.wav'), knock(2, .42, true));
write(path.join(OUT, 'one_whistle.wav'), whistle());
console.log('knock, reply, whistle');

for (const [name, s] of Object.entries(SURFACES)) {
  seed = name.split('').reduce((h, c) => h * 31 + c.charCodeAt(0), 7) >>> 0;
  for (let i = 1; i <= 10; i++) write(path.join(OUT, `step_${name}_${i}.wav`), step(s));
  console.log('steps', name);
}
