// Makes the game's sounds with SongForge (http://127.0.0.1:8080): node tools/sounds.js <folder> [names]
// Beds become seamless loops, walks are cut into single steps. What exists is kept; delete a file to make it anew.
const fs = require('fs'), path = require('path');
const OUT = process.argv[2] || '.work/sounds', ONLY = process.argv[3]?.split(','), API = 'http://127.0.0.1:8080/api';
const dry = ', field recording, no music, no voices';
const BEDS = {
  hall: 'Quiet abandoned indoor swimming hall with broken windows at golden hour, distant birdsong outside, soft wind through leaves, long reverb, rare water drip',
  plant: 'Old water filtration plant room, low electric pump hum, pipes gurgling softly, slow drips on concrete',
  lapping: 'Indoor swimming pool, gentle water lapping against tiled edges and overflow gutters, soft ventilation hum, large reverberant hall, nobody there',
  shower: 'Several showers running in a tiled communal shower room, steady water spray on floor tiles',
  fountain: 'Shallow childrens pool with a mushroom fountain, curtain of water falling steadily into water, indoor reverb',
  marble: 'Very quiet marble bath hall, faint ripples of still water, airy silence, distant soft drip with long cathedral reverb',
  deep: 'Dark underground room next to a huge water tank, deep low rumble, muffled water pressure groans, slow metallic creaks',
  garden: 'Old winter garden greenhouse, leaves rustling in light wind, a few birds, glass panes ticking',
  storm: 'Heavy rain falling on an outdoor swimming pool and concrete terrace, steady downpour, gusts of sea wind',
  surf: 'Ocean waves rolling and breaking slowly on a shore, foam hissing back',
  glassrain: 'Rain pattering on a large glass roof heard from inside an empty hall, dripping into water, echo',
  neon: 'Electric neon sign buzzing steadily, mains hum, slight crackle, close up',
  diner: 'Empty diner at night, old refrigerator humming, faint rain outside the window, quiet room tone',
  under: 'Underwater ambience inside a swimming pool, deep muffled rumble, slow bubbles',
  projector: 'Vintage 35mm film projector running, steady mechanical clatter of film through the gate',
};
const SHOTS = {
  thunder1: ['Distant rolling thunder, long deep rumble', 14], thunder2: ['Close thunder crack followed by long rolling rumble', 14], thunder3: ['Very far thunder, low soft rumble', 14],
  plunge1: ['Single large splash, a person jumping into a swimming pool', 4], plunge2: ['Person diving into water, one big splash with bubbles', 4],
  stroke1: ['One gentle swimming stroke, hands moving through water at the surface', 3], stroke2: ['Single soft water swoosh, arm stroke in a pool', 3],
  surface: ['Head coming up out of the water, water dripping, short', 3], drip: ['Single water drop falling into a puddle in a large echoing hall', 3],
  bounce1: ['Single bounce of an inflatable beach ball on tile', 2], bounce2: ['Light plastic ball hit, one hollow thump', 2],
  door: ['Swinging double door pushed open, hinges creak, flaps back and settles', 5], switch: ['Old wall light switch, single loud click', 1], catch: ['Fluorescent tube light flickering on, clinks and ballast hum', 3],
  valve: ['Squeaky old shower valve turned, metal squeak', 2], phone: ['Old telephone handset picked up, then steady European dial tone', 8], pinball: ['Vintage electromechanical pinball machine, ball launched, bumpers, bells and score reels', 14],
  arcade: ['1980s arcade cabinet, coin inserted, 8-bit game sounds', 12], radio: ['Old tube radio playing a slow nostalgic 1950s French waltz with accordion, thin crackling speaker', 30], bell: ['Brass counter bell, one clear ring', 3],
};
const WALKS = {
  tile: 'Slow footsteps of bare rubber soles on dry ceramic tiles, each step clearly separated, echoing hall', wet: 'Slow footsteps in a shallow puddle of water, each step clearly separated', grit: 'Slow footsteps on broken tiles, gravel and rubble, each step clearly separated',
  steel: 'Slow footsteps on metal stairs, each step clearly separated, hollow ring', wood: 'Slow footsteps on old wooden floorboards, each step clearly separated',
};
const wait = ms => new Promise(r => setTimeout(r, ms));
async function make(prompt, duration) {
  const made = await (await fetch(`${API}/sounds`, { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify({ prompt, duration, variations: 1 }) })).json();
  const id = made.songs?.[0]?.id; if (!id) throw new Error(JSON.stringify(made).slice(0, 300));
  for (; ;) {
    const s = await (await fetch(`${API}/songs/${id}`)).json();
    if (s.status === 'complete') break;
    if (s.status === 'failed' || s.status === 'error') throw new Error(`failed: ${prompt}`);
    await wait(2000);
  }
  const wav = Buffer.from(await (await fetch(`${API}/songs/${id}/download?format=wav`)).arrayBuffer());
  await fetch(`${API}/songs/${id}`, { method: 'DELETE' }); // our own sketch: the user's library stays as it was
  return read(wav);
}
function read(b) {
  let at = 12, rate, channels, data;
  while (at + 8 <= b.length) { const id = b.toString('latin1', at, at + 4), n = b.readUInt32LE(at + 4); if (id === 'fmt ') { channels = b.readUInt16LE(at + 10); rate = b.readUInt32LE(at + 12); } if (id === 'data') { data = b.subarray(at + 8, Math.min(b.length, at + 8 + n)); break; } at += 8 + n + (n & 1); }
  const frames = Math.floor(data.length / 2 / channels), c = Array.from({ length: channels }, () => new Float32Array(frames));
  for (let i = 0; i < frames; i++) for (let k = 0; k < channels; k++) c[k][i] = data.readInt16LE((i * channels + k) * 2) / 32768;
  return { rate, c };
}
function write(file, { rate, c }, peak = .8) {
  let top = 1e-6; for (const x of c) for (const v of x) top = Math.max(top, Math.abs(v)); const g = peak / top, n = c[0].length, b = Buffer.alloc(44 + n * c.length * 2);
  b.write('RIFF', 0); b.writeUInt32LE(b.length - 8, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(c.length, 22); b.writeUInt32LE(rate, 24); b.writeUInt32LE(rate * c.length * 2, 28); b.writeUInt16LE(c.length * 2, 32); b.writeUInt16LE(16, 34); b.write('data', 36); b.writeUInt32LE(n * c.length * 2, 40);
  for (let i = 0; i < n; i++) for (let k = 0; k < c.length; k++) b.writeInt16LE(Math.round(Math.max(-1, Math.min(1, c[k][i] * g)) * 32767), 44 + (i * c.length + k) * 2);
  fs.writeFileSync(file, b);
}
/** Lays the end over the beginning, so that it runs round without a seam. */
function loop({ rate, c }, skip = .6, fade = 4) {
  const a = Math.round(skip * rate), f = Math.round(fade * rate), n = c[0].length - 2 * a - f;
  return { rate, c: c.map(x => { const y = new Float32Array(n); for (let i = 0; i < n; i++) { y[i] = x[a + i]; if (i < f) { const t = i / f * Math.PI / 2; y[i] = x[a + i] * Math.sin(t) + x[a + n + i] * Math.cos(t); } } return y; }) };
}
const mono = ({ rate, c }) => ({ rate, c: [c[0].map((v, i) => c.reduce((s, x) => s + x[i], 0) / c.length)] });
function trim({ rate, c }, floor = .012) {
  const x = c[0]; let top = 0; for (const v of x) top = Math.max(top, Math.abs(v)); let a = 0, b = x.length - 1; while (a < b && Math.abs(x[a]) < floor * top * 2) a++; while (b > a && Math.abs(x[b]) < floor * top) b--;
  a = Math.max(0, a - rate * .004 | 0); const fade = Math.min(rate * .05 | 0, (b - a) / 4 | 0); return { rate, c: c.map(x => { const y = x.slice(a, b); for (let i = 0; i < fade; i++) y[y.length - 1 - i] *= i / fade; return y; }) };
}
/** Single steps out of a walk: where the loudness jumps. */
function steps({ rate, c: [x] }) {
  const hop = rate * .005 | 0, e = []; for (let i = 0; i + hop < x.length; i += hop) { let s = 0; for (let k = 0; k < hop; k++) s += x[i + k] ** 2; e.push(Math.sqrt(s / hop)); }
  const top = [...e].sort((a, b) => a - b)[e.length * .985 | 0], at = []; for (let i = 4; i < e.length; i++) if (e[i] > top * .45 && e[i] > 2.2 * e[i - 4] && (!at.length || i - at.at(-1) > 56)) at.push(i);
  return at.map((i, k) => { const a = Math.max(0, i * hop - rate * .012 | 0), b = Math.min(x.length, a + rate * .5 | 0, at[k + 1] ? at[k + 1] * hop - rate * .03 | 0 : 1e12), y = x.slice(a, b); for (let j = 0; j < y.length; j++) y[j] *= Math.min(1, j / (rate * .003), (y.length - j) / (rate * .14)); return { rate, c: [y] }; }).filter(s => s.c[0].length > rate * .18);
}
(async () => {
  fs.mkdirSync(OUT, { recursive: true });
  const want = n => (!ONLY || ONLY.includes(n)), has = n => fs.existsSync(path.join(OUT, n + '.wav'));
  for (const [n, p] of Object.entries(BEDS)) if (want(n) && !has('bed_' + n)) { write(path.join(OUT, `bed_${n}.wav`), loop(await make(p + dry, 30)), .6); console.log('bed', n); }
  for (const [n, [p, d]] of Object.entries(SHOTS)) if (want(n) && !has('one_' + n)) { const s = await make(p + (n === 'radio' ? '' : dry), d); write(path.join(OUT, `one_${n}.wav`), n === 'radio' ? mono(loop(s, .5, 1.5)) : mono(trim(s)), .85); console.log('shot', n); }
  for (const [n, p] of Object.entries(WALKS)) if (want(n) && !has(`step_${n}_1`)) {
    let cut = []; for (let t = 0; t < 4 && cut.length < 6; t++) cut.push(...steps(mono(await make(p + dry, 12))));
    cut.slice(0, 10).forEach((s, i) => write(path.join(OUT, `step_${n}_${i + 1}.wav`), s, .75)); console.log('steps', n, cut.length);
  }
})().catch(e => { console.error(e.message); process.exit(1); });
