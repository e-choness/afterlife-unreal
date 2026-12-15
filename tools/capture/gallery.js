// The link gallery is drawn by its own little scene instead of batches: writes it as one more section,
// /out/export/gallery/batches.json and NNN.bin, in the layout export.js uses.
const { open, sink } = require('/cap/page.js');
(async () => {
  await sink('/out/export');
  const { b, p } = await open();
  console.log(await p.evaluate(async () => {
    const post = (n, d) => fetch('http://127.0.0.1:8099/' + encodeURIComponent(n), { method: 'POST', body: d }).then(r => { if (!r.ok) throw Error(n); });
    const name = t => t && t.isTexture ? { name: t.name || '', src: t.image?.src || t.source?.data?.src || t.userData?.url || t.userData?.map || '', w: t.image?.width, h: t.image?.height, kind: t.image?.constructor?.name } : null;
    // Pictures are handed over as bitmaps without a name: find each by the section batches that share it.
    const W = window.afterlight.world, known = new Map();
    for (const s of [W.second, W.theatre, W.marees, W.nocturne]) for (const bt of s.batches) for (const k of ['surface', 'relief', 'normalMap']) { const t = bt.material?.uniforms?.[k]?.value; if (t?.isTexture) known.set(t, k === 'surface' ? bt.map : bt.normalMap); }
    // Its scene is private to a closure: stand inside and see what the renderer is asked to draw.
    const A = window.afterlight, R = A.pipeline.renderer, render = R.render, seen = new Set();
    R.render = function (scene, camera) { if (scene?.isScene || scene?.isObject3D) seen.add(scene); return render.call(this, scene, camera); };
    const held = new Set([W.second, W.theatre, W.marees, W.nocturne, W].flatMap(s => s.batches.map(b => b.geometry)));
    const log = []; for (const [start, at] of [['cabines'], ['cabines', { x: 2, z: -191, yaw: 1.57 }], ['cabines', { x: -12, z: -191, yaw: 1.57 }], ['cabines', { x: -19, z: -200, yaw: 0 }], ['nocturne'], ['nocturne', { x: 20, z: -231, yaw: 3.14 }]]) try { await A.visit(start); if (at) A.walker.teleport({ ...at, y: 0, pitch: 0 }); A.render(1, 1 / 20); log.push(start + ' ' + seen.size); } catch (e) { log.push(String(e)); }
    R.render = render;
    const count = sc => { let n = 0, v = 0; sc.traverse(m => { if (m.geometry?.attributes.tint && !held.has(m.geometry)) { n++; v += m.geometry.attributes.position.count; } }); return [n, v]; };
    const found = [...seen].map(sc => [sc, count(sc)]).filter(([sc, c]) => c[0] && sc !== W.gallery.lamp).sort((a, b) => b[1][1] - a[1][1]);
    log.push(found.map(f => f[1].join('/')).join(' ')); console.log('scenes ' + seen.size + ': ' + log.join('; '));
    // One of them is everything merged for shadows (three meshes): leave it. The small ones hold the curtains and beads.
    const list = [], done = new Set(); let i = 0; const jobs = [];
    for (const [scene, size] of found.filter(f => f[1][0] !== 3)) { scene.updateMatrixWorld(true); scene.traverse(m => {
      if (!m.geometry?.attributes.tint || held.has(m.geometry) || done.has(m.geometry)) return; done.add(m.geometry); const g = m.geometry, e = { i, attributes: {}, part: 'gallery', scene: size[0] }; const parts = []; let off = 0;
      const put = a => { const arr = a.isInterleavedBufferAttribute ? Float32Array.from({ length: a.count * a.itemSize }, (_, q) => a.getComponent(q / a.itemSize | 0, q % a.itemSize)) : a.array; const pad = (4 - off % 4) % 4; if (pad) { parts.push(new Uint8Array(pad)); off += pad; } const o = off; parts.push(arr); off += arr.byteLength; return { type: arr.constructor.name, item: a.itemSize, count: a.count, normalized: a.normalized, offset: o }; };
      for (const [n, a] of Object.entries(g.attributes)) e.attributes[n] = put(a); if (g.index) e.index = put(g.index);
      const u = m.material.uniforms || {}; e.matrix = Array.from(m.matrixWorld.elements); e.side = m.material.side; e.transparent = m.material.transparent; e.defines = m.material.defines;
      e.uniforms = Object.fromEntries(Object.entries(u).map(([k, v]) => [k, v?.value?.isTexture ? { ...name(v.value), known: known.get(v.value) } : typeof v?.value === 'number' || typeof v?.value === 'boolean' ? v.value : undefined]));
      jobs.push(post(`gallery/${String(i).padStart(3, '0')}.bin`, new Blob(parts))); list.push(e); i++;
    }); }
    await Promise.all(jobs); await post('gallery/batches.json', JSON.stringify(list));
    const draw = W.gallery.draw, b0 = W.marees.batches[0];
    return list.map(e => [e.i, e.scene, e.attributes.position.count, Object.keys(e.attributes).join(), 'side', e.side, e.transparent ? 'clear' : '', e.uniforms.surface?.name, e.uniforms.relief?.name || e.uniforms.normalMap?.name, e.uniforms.alphaCut, JSON.stringify(e.defines), e.matrix.slice(12, 15)].join(' | ')).join('\n');
  }));
  await b.close(); process.exit(0);
})().catch(e => { console.error('FAIL', e); process.exit(1); });
