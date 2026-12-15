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
    const scene = W.gallery.lamp, list = []; scene.updateMatrixWorld(true); let i = 0; const jobs = [];
    scene.traverse(m => {
      if (!m.geometry) return; const g = m.geometry, e = { i, attributes: {}, part: 'gallery' }; const parts = []; let off = 0;
      const put = a => { const arr = a.isInterleavedBufferAttribute ? Float32Array.from({ length: a.count * a.itemSize }, (_, q) => a.getComponent(q / a.itemSize | 0, q % a.itemSize)) : a.array; const pad = (4 - off % 4) % 4; if (pad) { parts.push(new Uint8Array(pad)); off += pad; } const o = off; parts.push(arr); off += arr.byteLength; return { type: arr.constructor.name, item: a.itemSize, count: a.count, normalized: a.normalized, offset: o }; };
      for (const [n, a] of Object.entries(g.attributes)) e.attributes[n] = put(a); if (g.index) e.index = put(g.index);
      const u = m.material.uniforms || {}; e.matrix = Array.from(m.matrixWorld.elements); e.side = m.material.side; e.transparent = m.material.transparent; e.defines = m.material.defines;
      e.uniforms = Object.fromEntries(Object.entries(u).map(([k, v]) => [k, v?.value?.isTexture ? { ...name(v.value), known: known.get(v.value) } : typeof v?.value === 'number' || typeof v?.value === 'boolean' ? v.value : undefined]));
      jobs.push(post(`gallery/${String(i).padStart(3, '0')}.bin`, new Blob(parts))); list.push(e); i++;
    });
    await Promise.all(jobs); await post('gallery/batches.json', JSON.stringify(list));
    const draw = W.gallery.draw, b0 = W.marees.batches[0];
    return JSON.stringify({ n: list.length, first: list[0], mapped: list.slice(3).map(e => e.uniforms), drawKeys: Object.keys(draw || {}).slice(0, 20), galleryKeys: Object.keys(W.gallery), batchKeys: Object.keys(b0), batchUniforms: Object.keys(b0.material?.uniforms || {}) }).slice(0, 9000);
  }));
  await b.close(); process.exit(0);
})().catch(e => { console.error('FAIL', e); process.exit(1); });
