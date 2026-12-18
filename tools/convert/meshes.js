// Turns the exported batches into mesh cells for the Unreal importer.
//   node tools/convert/meshes.js <export dir> <out dir>
// Every vertex is written as: pos3 nrm3 (Unreal axes, cm, relative to the mesh origin) | colour rgba8 | uv0..uv3 (2 floats each).
// Web axes (x right, y up, z towards the viewer, metres) become Unreal's (X=x, Y=z, Z=y) * 100.
//   uv0 surface chart   uv1 tile pitch in mm + roughness, metalness (+2 on things that move)   uv2 emissive, normal strength   uv3 piece size in metres
//   the first hall keeps its own layout: colour = sqrt(rgb/2), uv1 = light.xy, uv2 = light.z, 0
const fs = require('fs'), path = require('path'), cloth = require('./cloth.js');
const [, , SRC, OUT] = process.argv; fs.mkdirSync(OUT, { recursive: true });
const OFFSET = { hall: [0, 0, 0], second: [0, 0, 0], theatre: [0, 0, 0], marees: [29, 0, -178], nocturne: [29, 0, -260], gallery: [29, 0, -178] };
const ROOM = { foyer: 1, lobby: 1, house: 2, seats: 2, tank: 3, regie: 4, stair: 5, plunge: 6, sheet: 6, roller: 6, jardin: 7, outside: 8 };
const CELL = 8, VB = 6 * 4 + 4 + 8 * 4, SLOTS = 60; // Nanite keeps four UV sets and 64 materials
const SOFT = new Set([10, 11, 17, 18, 19, 20, 21, 22, 23, 31, 33, 44]);
const half = h => { const s = h & 0x8000 ? -1 : 1, e = (h >> 10) & 31, f = h & 1023; return e === 0 ? s * f * 2 ** -24 : e === 31 ? s * 65504 : s * (1 + f / 1024) * 2 ** (e - 15); };
// Only here do flags name a moving thing; Les Marées and Nocturne keep the number of a fabric there.
const mover = (section, row) => section === 'second' || section === 'theatre' && row <= 88 ? row : 0;
const surfaceOf = (b) => { const t = b.material.name; return b.wet === 3 ? 9 : b.wet ? 1 : t === 'yardShade' || t === 'courtyardContact' ? 11 : t === 'yardPaving' ? 12 : t === 'glass' ? 2 : t.startsWith('yardLeaf') ? 3 : t.startsWith('graf') ? 4 : t === 'paneBroken' ? 8 : t.startsWith('pane') ? 5 : t === 'glint' ? 6 : t === 'ceiling' ? 10 : t === 'plaster' || t === 'paint' || t === 'damaged' ? 7 : 0; };

for (const section of (process.argv[4] || 'hall,second,theatre,marees,nocturne,gallery').split(',')) {
  const L = JSON.parse(fs.readFileSync(`${SRC}/${section}/batches.json`)), hall = section === 'hall', off = OFFSET[section];
  const materials = new Map(), groups = new Map(), collision = new Map(), lights = [], floorTris = [];
  let total = 0;
  // Where lamps shine: their sockets, shades and housings stand around the light that replaces them and must not shade it.
  const NEAR = .16, shining = new Set(), slot = (x, y, z) => `${Math.floor(x / NEAR)}_${Math.floor(y / NEAR)}_${Math.floor(z / NEAR)}`;
  const shine = (x, y, z, reach = 1) => { for (let i = -reach; i <= reach; i++) for (let j = -reach; j <= reach; j++) for (let k = -reach; k <= reach; k++) shining.add(slot(x + i * NEAR, y + j * NEAR, z + k * NEAR)); };
  // The gallery keeps three flags a vertex, every other section four.
  const four = (f, a) => { if (!f || a.item === 4) return f; const o = new Uint8Array(a.count * 4); for (let i = 0; i < a.count; i++) for (let k = 0; k < a.item; k++) o[i * 4 + k] = f[i * a.item + k]; return o; };
  for (const b of L) {
    if (b.missing || !b.attributes?.flags || !b.attributes.position || b.transparent) continue;
    const buf = fs.readFileSync(`${SRC}/${section}/${String(b.i).padStart(3, '0')}.bin`), ab = buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength);
    const f = four(new Uint8Array(ab, b.attributes.flags.offset, b.attributes.flags.count * b.attributes.flags.item), b.attributes.flags), p = new Float32Array(ab, b.attributes.position.offset, b.attributes.position.count * 3);
    for (let i = 0; i < b.attributes.position.count; i++) if (f[i * 4 + 1] > 0 && !mover(section, f[i * 4])) shine(p[i * 3], p[i * 3 + 1], p[i * 3 + 2]);
  }
  if (section === 'theatre') { const F = JSON.parse(fs.readFileSync(`${SRC}/uniforms.json`)).theatre.fixture; for (let i = 0; i + 11 < F.length; i += 12) shine(F[i], F[i + 1], F[i + 2], 2); }
  // The passage's outer shell is never seen, only felt as shadow: last, so that it takes no other material's number.
  // The hall's fabric that moves: each panel becomes a mesh of its own, which the importer makes into NeDO cloth.
  const ties = [], carriers = [], panels = {};
  if (hall) {
    const T = { Float32Array, Int8Array, Int16Array, Uint16Array, Uint8Array, Uint32Array };
    const fabric = L.filter(b => !b.missing && b.material && cloth.KINDS.has(b.material.name)).map(b => {
      const buf = fs.readFileSync(`${SRC}/${section}/${String(b.i).padStart(3, '0')}.bin`), ab = buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength);
      const at = n => { const a = b.attributes[n]; return new T[a.type](ab, a.offset, a.count * a.item); };
      return { b, P: at('position'), UV: at('uv'), idx: new T[b.index.type](ab, b.index.offset, b.index.count) };
    });
    ties.push(...cloth.findTies(fabric));
    for (const g of fabric) g.b.cloth = cloth.owners(g.b, g.P, g.UV, g.idx, ties, carriers);
  }
  if (hall) L.sort((a, c) => (a.material?.name === 'linkEnvelope') - (c.material?.name === 'linkEnvelope'));
  for (const b of L) {
    if (b.missing || hall && b.material.name === 'blackwater') continue;
    if (section === 'gallery') { if ([44, 49, 50].includes(b.i)) continue; /* empty: the page fills them while it runs */ b.map = b.uniforms.surface?.name || b.uniforms.art?.name || null; b.normalMap ||= b.uniforms.normalMap?.name || null; b.cut = b.uniforms.alphaCut || (/ivy/.test(b.map || '') ? .45 : 0); }
    const buf = fs.readFileSync(`${SRC}/${section}/${String(b.i).padStart(3, '0')}.bin`); const ab = buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength);
    const T = { Float32Array, Int8Array, Int16Array, Uint16Array, Uint8Array, Uint32Array }; const at = n => { const a = b.attributes[n]; return a && new T[a.type](ab, a.offset, a.count * a.item); };
    const n = b.attributes.position.count, P = at('position'), N = at('normal'), UV = at('uv');
    const idx = b.index ? new T[b.index.type](ab, b.index.offset, b.index.count) : Uint32Array.from({ length: n }, (_, i) => i);
    const tint = at('tint'), fin = at('finish'), flg = four(at('flags'), b.attributes.flags), ext = at('extent'), col = at('color'), lit = at('lightData'), mar = at('margins');
    // Les Marées' towels, laundry, lost property, the stands' garments and the pennants: NeDO cloth as in the hall.
    if (section === 'marees' && flg && UV) b.cloth = cloth.maree(b, P, UV, idx, flg, 4, fin, panels);
    // La Nocturne's drapes: the pinball machine's strips, two slung cloths, the diner's curtains.
    if (section === 'nocturne') b.cloth = cloth.drape(b, flg, fin, ext, b.attributes.extent?.item ?? 1);
    // Weld equal positions, then join through triangles: one root per physical piece.
    const par = new Int32Array(n); for (let i = 0; i < n; i++) par[i] = i;
    const find = i => { while (par[i] !== i) { par[i] = par[par[i]]; i = par[i]; } return i; }; const join = (a, c) => { a = find(a); c = find(c); if (a !== c) par[Math.max(a, c)] = Math.min(a, c); };
    const size = 1 << Math.ceil(Math.log2(n * 2 + 2)), tab = new Int32Array(size).fill(-1), q = i => [Math.round(P[i * 3] * 4000), Math.round(P[i * 3 + 1] * 4000), Math.round(P[i * 3 + 2] * 4000)];
    for (let i = 0; i < n; i++) { const [x, y, z] = q(i), r = flg ? mover(section, flg[i * 4]) : 0; let h = (Math.imul(x, 73856093) ^ Math.imul(y, 19349663) ^ Math.imul(z, 83492791) ^ r) & (size - 1); for (; ;) { const j = tab[h]; if (j < 0) { tab[h] = i; break; } const [a, c, d] = q(j); if (a === x && c === y && d === z && (!flg || mover(section, flg[j * 4]) === r)) { join(i, j); break; } h = (h + 1) & (size - 1); } }
    for (let t = 0; t < idx.length; t += 3) { join(idx[t], idx[t + 1]); join(idx[t], idx[t + 2]); }
    const lo = new Float32Array(n * 3).fill(Infinity), hi = new Float32Array(n * 3).fill(-Infinity);
    for (let i = 0; i < n; i++) { const r = find(i); for (let k = 0; k < 3; k++) { const v = P[i * 3 + k]; if (v < lo[r * 3 + k]) lo[r * 3 + k] = v; if (v > hi[r * 3 + k]) hi[r * 3 + k] = v; } }
    const em = new Map();
    const matOf = kind => {
      let key, m;
      if (hall) { const s = surfaceOf(b); key = `hall|${b.material.name}|${s}|${b.finished ? 1 : 0}|${b.wet}`; m = { section, name: b.material.name, surface: s, finished: !!b.finished, wet: b.wet, outside: !!b.outside, map: b.material.userData.map || null, normalMap: b.material.userData.normalMap || null, rough: b.material.roughness, metal: b.material.metalness, opacity: b.material.opacity, cut: b.material.alphaTest, side: b.material.side, transparent: b.material.transparent, bump: b.material.userData.bump }; }
      else { const room = ROOM[b.part] || 0; key = `${section}|${b.map || ''}|${b.normalMap || ''}|${kind}|${b.cut}|${b.side}|${b.transparent ? 1 : 0}|${section === 'theatre' ? room : 0}`; m = { section, kind, map: b.map || null, normalMap: b.normalMap || null, cut: b.cut || 0, side: b.side, transparent: !!b.transparent, room, repeat: !!b.repeat }; }
      let e = materials.get(key); if (!e) { e = { id: materials.size, key, ...m, tris: 0 }; materials.set(key, e); } return e;
    };
    const part = hall ? b.sector : b.part; const hallMat = hall ? matOf(0) : null;
    const translucent = kind => hall ? b.material.transparent : b.transparent || kind === 19 || kind === 31;
    for (let t = 0; t < idx.length; t += 3) {
      const a = idx[t], r = find(a); let kind = fin ? fin[a * 4 + 2] : 0; const row = flg ? mover(section, flg[a * 4]) : 0; // a row of the web build's table of moving things
      // Ivy from the yard does not grow through the walls of the passage.
      if (hall && b.sector === 'yard' && /leaf|ivy/i.test(b.material.name)) { const inside = i => P[i * 3] > -4.6 && P[i * 3] < -1.2 && P[i * 3 + 1] < 3.2 && P[i * 3 + 2] > -42.2 && P[i * 3 + 2] < -31.3; if (inside(a) || inside(idx[t + 1]) || inside(idx[t + 2])) continue; }
      const ex = hi[r * 3] - lo[r * 3], ey = hi[r * 3 + 1] - lo[r * 3 + 1], ez = hi[r * 3 + 2] - lo[r * 3 + 2], big = Math.max(ex, ey, ez);
      let cx, cy, cz; if (big <= CELL) { cx = (lo[r * 3] + hi[r * 3]) / 2; cy = (lo[r * 3 + 1] + hi[r * 3 + 1]) / 2; cz = (lo[r * 3 + 2] + hi[r * 3 + 2]) / 2; } else { const c = idx[t + 1], d = idx[t + 2]; cx = (P[a * 3] + P[c * 3] + P[d * 3]) / 3; cy = (P[a * 3 + 1] + P[c * 3 + 1] + P[d * 3 + 1]) / 3; cz = (P[a * 3 + 2] + P[c * 3 + 2] + P[d * 3 + 2]) / 3; }
      const glassy = translucent(kind), m = hallMat || matOf(kind); m.tris++;
      const cell = row ? `m${row}` : `${Math.floor(cx / CELL)}_${Math.floor(cy / CELL)}_${Math.floor(cz / CELL)}`;
      // What glows goes apart: it must not shade the lamp that stands for it.
      const glow = !row && !glassy && shining.size > 0 && shining.has(slot((P[a * 3] + P[idx[t + 1] * 3] + P[idx[t + 2] * 3]) / 3, (P[a * 3 + 1] + P[idx[t + 1] * 3 + 1] + P[idx[t + 2] * 3 + 1]) / 3, (P[a * 3 + 2] + P[idx[t + 1] * 3 + 2] + P[idx[t + 2] * 3 + 2]) / 3));
      const rolls = section === 'theatre' && (kind === 32 || kind === 34); // the pool cover and its drum
      const envelope = hall && b.material.name === 'linkEnvelope';
      const stream = kind === 19 && !row && !hall; // falling water, which a valve can stop
      const panel = b.cloth && (b.cloth.panel[a] || b.cloth.panel[idx[t + 1]] || b.cloth.panel[idx[t + 2]]);
      let key = panel ? `cloth|${panel}` : rolls ? `cell|R|${kind}` : envelope ? 'cell|E|0' : `${row ? 'move' : 'cell'}|${stream ? 'S' : glassy ? 'T' : glow ? 'G' : 'O'}|${cell}`;
      let g = groups.get(key); while (g && g.tris.size >= SLOTS && !g.tris.has(m.id)) g = groups.get(key += '+'); if (!g) { g = { key, part, row, glassy, glow, stream, panel, tris: new Map(), lo: [1e9, 1e9, 1e9], hi: [-1e9, -1e9, -1e9] }; groups.set(key, g); }
      let list = g.tris.get(m.id); if (!list) g.tris.set(m.id, list = []); list.push(b.i, idx[t], idx[t + 1], idx[t + 2]);
      for (const i of [idx[t], idx[t + 1], idx[t + 2]]) for (let k = 0; k < 3; k++) { const v = P[i * 3 + k]; if (v < g.lo[k]) g.lo[k] = v; if (v > g.hi[k]) g.hi[k] = v; }
      // Collision: pieces you would bump into or stand on.
      const solid = !row && !glassy && !rolls && !envelope && (hall ? !/Leaf|paper|litter|fabric|graf|rags|rug|canvas|polyfilm|glint|Shade|Contact|film|kraft/i.test(b.material.name) : !SOFT.has(kind) && !b.cut) && (big > .7 || (big > .35 && Math.min(ex, ez) > .3));
      // Scenery nobody can reach stands where other rooms are: it must not be felt there.
      const far = hall ? part === 'yard' : ['gardens', 'east', 'outside', 'horizon'].includes(part) || part === 'hotel' && cz + off[2] > -171;
      if (solid && !far) { const ck = `${Math.floor(cx / 12)}_${Math.floor(cz / 12)}`; let c = collision.get(ck); if (!c) collision.set(ck, c = []); for (const i of [idx[t], idx[t + 1], idx[t + 2]]) c.push(P[i * 3] + off[0], P[i * 3 + 1] + off[1], P[i * 3 + 2] + off[2]); }
      if (flg && flg[a * 4 + 1] > 0 && !row) { const c = idx[t + 1], d = idx[t + 2]; const u = [0, 1, 2].map(k => P[c * 3 + k] - P[a * 3 + k]), v = [0, 1, 2].map(k => P[d * 3 + k] - P[a * 3 + k]); const X = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]; const area = Math.hypot(...X) / 2; let e = em.get(r); if (!e) em.set(r, e = { area: 0, c: [0, 0, 0], n: [0, 0, 0], rgb: [0, 0, 0], p: 0, lo: [...lo.subarray(r * 3, r * 3 + 3)], hi: [...hi.subarray(r * 3, r * 3 + 3)], kind, map: b.map || null, part }); const pw = flg[a * 4 + 1] / 255 * 16; e.area += area; e.p += pw * area; for (let k = 0; k < 3; k++) { e.c[k] += area * (P[a * 3 + k] + P[c * 3 + k] + P[d * 3 + k]) / 3; e.n[k] += X[k] / 2; e.rgb[k] += area * pw * (tint[a * 4 + k] / 255) ** 2; } }
    }
    for (const e of em.values()) if (e.area > 1e-5) lights.push({ part: e.part, kind: e.kind, map: e.map, at: e.c.map((v, k) => +(v / e.area + off[k]).toFixed(3)), area: +e.area.toFixed(5), power: +(e.p / e.area).toFixed(3), rgb: e.rgb.map(v => +(v / e.p).toFixed(3)), n: e.n.map(v => +(v / e.area).toFixed(3)), size: [0, 1, 2].map(k => +(e.hi[k] - e.lo[k]).toFixed(3)) });
    b.data = { P, N, UV, tint, fin, flg, ext, col, lit, mar }; total += idx.length / 3;
  }
  // Write the cells.
  const byI = new Map(L.map(b => [b.i, b])); const fd = fs.openSync(`${OUT}/${section}.bin`, 'w'); let pos = 0; const meshes = [];
  const put = d => { const u = Buffer.from(d.buffer, d.byteOffset, d.byteLength); let o = 0; while (o < u.length) o += fs.writeSync(fd, u, o, Math.min(u.length - o, 1 << 28)); const r = pos; pos += u.length; return r; };
  for (const g of groups.values()) {
    const origin = g.row ? [0, 0, 0] : [0, 1, 2].map(k => (g.lo[k] + g.hi[k]) / 2);
    const ids = [...g.tris.keys()].sort((a, c) => a - c); let seen = new Map(), count = 0; const I = [], src = [], sections = [];
    for (const id of ids) { const l = g.tris.get(id), start = I.length; for (let t = 0; t < l.length; t += 4) { const bi = l[t]; for (let k = 1; k < 4; k++) { const key = bi * 8388608 + l[t + k]; let v = seen.get(key); if (v === undefined) { v = count++; seen.set(key, v); src.push(bi, l[t + k]); } I.push(v); } } sections.push([id, start, I.length - start]); }
    const vb = Buffer.allocUnsafe(count * VB);
    for (let v = 0; v < count; v++) {
      const d = byI.get(src[v * 2]).data, i = src[v * 2 + 1]; let o = v * VB; const f = x => { vb.writeFloatLE(x, o); o += 4; };
      f((d.P[i * 3] - origin[0]) * 100); f((d.P[i * 3 + 2] - origin[2]) * 100); f((d.P[i * 3 + 1] - origin[1]) * 100);
      f(d.N[i * 3] / 32767); f(d.N[i * 3 + 2] / 32767); f(d.N[i * 3 + 1] / 32767);
      if (hall) { for (let k = 0; k < 3; k++) vb[o++] = Math.round(255 * Math.min(1, Math.sqrt(Math.max(0, half(d.col[i * 3 + k])) / 2))); vb[o++] = 255; f(d.UV[i * 2]); f(d.UV[i * 2 + 1]); f(d.lit[i * 3]); f(d.lit[i * 3 + 1]); f(d.lit[i * 3 + 2]); f(0); f(0); f(0); }
      else { for (let k = 0; k < 4; k++) vb[o++] = d.tint[i * 4 + k]; f(d.UV ? d.UV[i * 2] : 0); f(d.UV ? d.UV[i * 2 + 1] : 0); f(d.fin[i * 4 + 3] + .01 + .98 * d.fin[i * 4] / 255); f(d.fin[i * 4 + 1] / 255 + (g.row ? 2 : 0)); f(d.flg ? d.flg[i * 4 + 1] / 255 * 16 : 0); f(d.flg ? d.flg[i * 4 + 2] / 255 : 0); f(d.ext ? d.ext[i * 2] * .001 : 1); f(d.ext ? d.ext[i * 2 + 1] * .001 : 1); }
    }
    let weights; // how freely each vertex of a cloth panel swings, 0 where it holds on
    if (g.panel) { const w = new Float32Array(count); for (let v = 0; v < count; v++) { const c = byI.get(src[v * 2]).cloth; w[v] = c && c.panel[src[v * 2 + 1]] === g.panel ? c.weight[src[v * 2 + 1]] : 0; } weights = w; }
    meshes.push({ ...(weights ? { cloth: g.panel, wOffset: put(weights) } : {}), name: `${section}_${g.key.replace(/[|]/g, '_').replace(/\+/g, 'x').replace(/-/g, 'n')}`, part: g.part, row: g.row, translucent: g.glassy, glow: g.glow, stream: g.stream, origin: g.row ? off : origin.map((v, k) => v + off[k]), verts: count, vOffset: put(vb), indices: I.length, iOffset: put(Uint32Array.from(I)), sections });
  }
  const solids = []; for (const [k, c] of collision) { const a = Float32Array.from(c); solids.push({ name: `${section}_solid_${k.replace(/-/g, 'n')}`, verts: a.length / 3, offset: put(a) }); }
  fs.closeSync(fd); fs.writeFileSync(`${OUT}/${section}.json`, JSON.stringify({ section, offset: off, stride: VB, materials: [...materials.values()], meshes, solids, lights }));
  const big = meshes.reduce((a, m) => Math.max(a, m.sections.length), 0);
  console.log(section, 'tris', Math.round(total), 'meshes', meshes.length, 'movers', meshes.filter(m => m.row).length, 'materials', materials.size, 'max slots', big, 'solids', solids.length, 'solid tris', Math.round(solids.reduce((a, s) => a + s.verts / 3, 0)), 'emissive pieces', lights.length, 'MB', (pos / 1e6).toFixed(0));
}
