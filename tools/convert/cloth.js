// The hall's fabric that moves, as the web build finds it (I7 in its pool module): every vertex of a fabric batch that
// belongs to a panel (a towel, the divider curtain, a bench cloth, a pennant, a bin liner, a carrier bag, a bag's tie)
// with its weight, 0 where the panel holds on and 1 where it swings freely. The web bends those panels by two modes;
// in Unreal each panel is cloth that NeDO solves.
//   owners(batch, P, UV, ties) -> { panel: Array(n) of panel names | undefined, weight: Float32Array(n) }
const { sin, abs, min, max, round, sqrt, atan2, cos } = Math;
const clamp01 = x => min(1, max(0, x)), smooth = x => { x = clamp01(x); return x * x * (3 - 2 * x); };

const KINDS = new Set(['fabric', 'squat-fabric', 'litter-rags', 'polyfilm', 'litter-polyfilm', 'litter-film']);

// Which vertices of a bag are its tie: those on uv rows 0..9 of the tie strip (j4).
function tieMask(P, UV, idx) {
  const n = P.length / 3, row = new Int8Array(n), on = new Uint8Array(n);
  for (let i = 0; i < n; i++) { const l = (UV[i * 2 + 1] - .54) * 9 / .21, r = round(l); row[i] = r >= 0 && r <= 9 && abs(l - r) < .03 ? r : -1; }
  for (let t = 0; t < idx.length; t += 3) { const a = idx[t], b = idx[t + 1], c = idx[t + 2], lo = min(row[a], row[b], row[c]), hi = max(row[a], row[b], row[c]); if (lo >= 0 && hi > lo && !(lo === 6 && hi === 9)) on[a] = on[b] = on[c] = 1; }
  for (let t = 0; t < idx.length; t += 3) { const a = idx[t], b = idx[t + 1], c = idx[t + 2]; if ((on[a] || on[b] || on[c]) && min(row[a], row[b], row[c]) === 6 && max(row[a], row[b], row[c]) === 9) on[a] = on[b] = on[c] = 1; }
  return on;
}

// The knots bags are tied by: the tops of the tie strips (uv.y = 1) of litter-polyfilm, within 0.13 m of each other merged.
function findTies(batches) {
  const ties = [];
  for (const { b, P, UV } of batches) {
    if (b.material.name !== 'litter-polyfilm') continue;
    for (let i = 0; i < P.length / 3; i++) {
      if (UV[i * 2 + 1] < .999) continue;
      const x = P[i * 3], y = P[i * 3 + 1], z = P[i * 3 + 2];
      if (!ties.some(p => (x - p.x) ** 2 + (y - p.y) ** 2 + (z - p.z) ** 2 < .018)) ties.push({ name: 'tie' + ties.length, x, y, z });
    }
  }
  return ties;
}

function owners(b, P, UV, idx, ties, carriers) {
  const name = b.material.name, n = P.length / 3, panel = new Array(n), weight = new Float32Array(n);
  if (b.outside || !KINDS.has(name)) return null;
  const mask = name === 'litter-polyfilm' ? tieMask(P, UV, idx) : null;
  let any = false;
  for (let i = 0; i < n; i++) {
    const x = P[i * 3], y = P[i * 3 + 1], z = P[i * 3 + 2], v = UV[i * 2 + 1];
    let g, w = 0;
    if (mask) {
      if (!mask[i]) continue;
      let best = .32 ** 2;
      for (const t of ties) { const d = (t.x - x) ** 2 + (t.y - y) ** 2 + (t.z - z) ** 2; if (d < best) { g = t.name; best = d; } }
      w = min(smooth((v - .565) / .185), clamp01((sqrt(best) - .018) / .103));
    } else if (name === 'polyfilm') {
      const [gn, gx, gz, face] = x < 0 ? ['laundry', -10.397, 13.419, 1.484] : z > 0 ? ['rubbish', 1.396, 9.694, -1.137] : ['scraps', 1.373, -1.134, -.694];
      g = gn;
      const a = atan2(x - gx, z - gz);
      w = smooth((v - .52) / .433) * smooth((1 + sin(a - face) - .027) * 6);
    } else if (name === 'litter-film' && b.bake && y < .055) {
      const floor = y < -.5 ? -1.12 : 0;
      if (y <= floor + .002) continue;
      let c = carriers.find(c => (x - c.x) ** 2 + (z - c.z) ** 2 < 1);
      if (!c) carriers.push(c = { name: 'carrier' + carriers.length, x, z });
      g = c.name;
      w = clamp01((y - floor - .002) / .032);
    } else if (name === 'fabric' && abs(abs(z) - 7) < .39 && y > 2.2 && y < 4.8 && x < 1.2) {
      const k = v * 19.14893617021277;
      if (k < .98 || k > 12.02 || abs(k - round(k)) > .02) continue;
      const f = round((x + 13.27) / .47527), fx = -13.27 + f * .47527;
      g = 'flag' + (z > 0 ? 's' : 'n') + f;
      const s = (x + 14.176) / 15.356, j = z > 0 ? 4.719 : 4.335, top = j + (4.82 - j) * s - (z > 0 ? 1.087 : 1.419) * 4 * s * (1 - s);
      w = clamp01((top - .007 - y) / .58);
      void fx;
    } else if (name === 'fabric' && x < -13.46 && x > -14.46 && y > .09 && y < .98 && (abs(z - 2.66) < .45 || abs(z - 4.81) < .47)) {
      g = z < 3.5 ? 'bench_west' : 'bench_plank';
      w = x > -13.69 ? smooth((.445 - y) / .28) : x < -14.29 ? smooth((.935 - y) / .31) : 0;
    } else if ((name === 'squat-fabric' || name === 'fabric') && x > 4 && x < 5.43 && abs(z + 21.15) < .2 && y > .54 && y < 2.17) {
      g = 'divider';
      w = smooth((2.112 - y) / 1.52) * smooth((4.9 - x) / .26);
    } else if (name === 'litter-rags' && z < -17.9 && z > -21.4 && y > .7 && y < 2.3) {
      if (abs(x - 2.78) < .17 && abs(z + 21.24) < .1) g = 'towel_line';
      if (abs(x + 2.2) < .17 && abs(z + 18.04) < .1) g = 'towel_hook';
      if (!g) continue;
      const top = g === 'towel_line' ? 2.24 : 1.64;
      w = smooth((top - y - .045) / .411);
    }
    if (!g || w <= 1e-4) continue;
    panel[i] = g; weight[i] = w; any = true;
  }
  return any ? { panel, weight } : null;
}

// Les Marées' fabric, as its vertex shader moves it: items 1 to 5 in the first flag byte (plus one) hang from a line and
// swing by how far below it they are; pennants and canopies (kind 33) are sewn into the rigging at uv.y = 1. Each piece
// of fabric becomes a panel of its own; small pieces (pegs' cloth, labels) join the nearest large one of their item.
const ITEMS = {
  1: { name: 'beachtowel', span: .984, depth: (x, y, z) => 1.146 + .411 * z - .065 - y },
  2: { name: 'lingerie', span: .76, depth: (x, y) => { const t = (6.524 - x) / 2.587; return 2.733 - .151 * t - 1.256 * t * (1 - t) - .058 - y; } },
  3: { name: 'lost', span: .413, depth: (x, y) => .457 - y },
  5: { name: 'garment', span: 1.03, depth: (x, y) => 1.581 - y },
}; // item 4 is a rubber strap held at both ends: not cloth
const WOVEN = new Set([10, 11, 40, 45]); // kinds the shader lights as fabric (40 and 45 as 10 and 1, coated)

// counter numbers the panels across a section's batches.
function maree(b, P, UV, idx, flags, flagItem, finish, counter) {
  const n = P.length / 3, which = new Array(n), weight = new Float32Array(n), depth = new Float32Array(n), span = new Float32Array(n);
  let any = false;
  for (let i = 0; i < n; i++) {
    const kind = finish ? finish[i * 4 + 2] : 0, item = ITEMS[flags[i * flagItem] - 1];
    if (kind === 33) { which[i] = 'pennants'; weight[i] = clamp01(1 - UV[i * 2 + 1]); any = true; }
    else if (item && WOVEN.has(kind)) {
      const d = item.depth(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]);
      which[i] = item.name; depth[i] = d; span[i] = item.span; any = true; // weighed below once its piece is known
    }
  }
  if (!any) return null;
  // Pieces: equal positions welded, then joined through triangles among the moving vertices.
  const par = Int32Array.from({ length: n }, (_, i) => i), find = i => { while (par[i] !== i) i = par[i] = par[par[i]]; return i; };
  const join = (a, c) => { a = find(a); c = find(c); if (a !== c) par[max(a, c)] = min(a, c); };
  const seen = new Map();
  for (let i = 0; i < n; i++) if (which[i]) { const k = `${round(P[i * 3] * 4000)},${round(P[i * 3 + 1] * 4000)},${round(P[i * 3 + 2] * 4000)}`; if (seen.has(k)) join(i, seen.get(k)); else seen.set(k, i); }
  for (let t = 0; t < idx.length; t += 3) { const a = idx[t], c = idx[t + 1], d = idx[t + 2]; if (which[a] && which[a] === which[c] && which[a] === which[d]) { join(a, c); join(a, d); } }
  const pieces = new Map();
  for (let i = 0; i < n; i++) if (which[i]) {
    const r = find(i); let p = pieces.get(r);
    if (!p) pieces.set(r, p = { name: which[i], count: 0, c: [0, 0, 0] });
    p.count++; for (let k = 0; k < 3; k++) p.c[k] += P[i * 3 + k];
  }
  for (const p of pieces.values()) p.c = p.c.map(v => v / p.count);
  const SMALL = 60, big = [...pieces.values()].filter(p => p.count >= SMALL).sort((a, c) => a.c[0] - c.c[0] || a.c[2] - c.c[2]);
  for (const p of big) { const key = `${b.part}_${p.name}`; counter[key] = (counter[key] ?? -1) + 1; p.panel = key + counter[key]; }
  for (const p of pieces.values()) if (p.count < SMALL) {
    let best = null, bestD = .4 ** 2;
    for (const q of big) if (q.name === p.name) { const d = (q.c[0] - p.c[0]) ** 2 + (q.c[1] - p.c[1]) ** 2 + (q.c[2] - p.c[2]) ** 2; if (d < bestD) { bestD = d; best = q; } }
    p.panel = best ? best.panel : undefined; // a stray scrap stays where it is
  }
  // A woven piece swings about its own top, where its hanger or peg holds it, as far as its depth below that over its span.
  for (let i = 0; i < n; i++) if (span[i]) { const p = pieces.get(find(i)); p.top = min(p.top ?? Infinity, depth[i]); }
  for (let i = 0; i < n; i++) if (span[i]) { const d = depth[i] - pieces.get(find(i)).top; weight[i] = d <= .015 ? 0 : clamp01(d / span[i]); }
  const panel = new Array(n);
  for (let i = 0; i < n; i++) if (which[i]) { panel[i] = pieces.get(find(i)).panel; if (!panel[i]) weight[i] = 0; }
  return { panel, weight };
}

// La Nocturne's drapes, as its shader moves them (bw in the web's index module): the pinball machine's four strips
// (0-3), two cloths slung between two holds (4, 5: still at the top and the bottom) and the diner's two short curtains
// (6, 7). The page tags each woven vertex (finish kind 10 or 11) of a drape before the batches were taken: the first
// flag byte holds the drape's number (<< 5) and the extent's first channel its swing, 255 where it swings freely.
function drape(b, flags, finish, extent, extentItem) {
  if (!flags || !finish || !extent) return null;
  const n = finish.length / 4, panel = new Array(n), weight = new Float32Array(n);
  let any = false;
  for (let i = 0; i < n; i++) {
    const kind = finish[i * 4 + 2], tag = flags[i * 4];
    if (kind !== 10 && kind !== 11 || !tag) continue;
    panel[i] = `${b.part}_drape${tag >> 5}`; weight[i] = extent[i * extentItem] / 255; any = true;
  }
  return any ? { panel, weight } : null;
}

module.exports = { KINDS, findTies, owners, maree, drape };
void cos;
