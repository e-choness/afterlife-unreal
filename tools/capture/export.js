// Exports everything the port needs from the running web build into /out/export.
const { open, sink } = require('/cap/page.js');
const fs = require('fs');
(async () => {
  const out = '/out/export'; fs.rmSync(out, { recursive: true, force: true }); fs.mkdirSync(out, { recursive: true });
  await sink(out);
  const { b, p } = await open();
  const r = await p.evaluate(async () => {
    const post = (n, d) => fetch('http://127.0.0.1:8099/' + encodeURIComponent(n), { method: 'POST', body: d }).then(r => { if (!r.ok) throw Error(n); });
    const A = window.afterlight, W = A.world, log = [];
    const tex = t => t ? { name: t.name || '', w: t.image?.width, h: t.image?.height, wrap: [t.wrapS, t.wrapT], rep: t.repeat && [t.repeat.x, t.repeat.y], cs: t.colorSpace, src: (t.image?.src || t.source?.data?.src || t.userData?.url || '') } : null;
    const plain = (o, d = 4) => {
      if (o === undefined) return undefined;
      if (o === null || typeof o === 'number' || typeof o === 'string' || typeof o === 'boolean') return Number.isFinite(o) || typeof o !== 'number' ? o : String(o);
      if (typeof o === 'function') return { fn: String(o).slice(0, 6000) };
      if (ArrayBuffer.isView(o)) return o.length <= 4096 ? Array.from(o) : { typed: o.constructor.name, n: o.length };
      if (o.isTexture) return { tex: tex(o) };
      if (o.isColor) return [o.r, o.g, o.b];
      if (o.isVector2 || o.isVector3 || o.isVector4 || o.isQuaternion) return o.toArray();
      if (o.isMatrix4 || o.isMatrix3) return Array.from(o.elements);
      if (o.isBufferGeometry) return { geometry: Object.fromEntries(Object.entries(o.attributes).map(([n, a]) => [n, a.count])) };
      if (o.isMaterial) { const m = { type: o.type, name: o.name }; for (const k of ['side', 'transparent', 'opacity', 'alphaTest', 'depthWrite', 'blending', 'roughness', 'metalness', 'polygonOffset', 'polygonOffsetFactor', 'visible']) m[k] = o[k]; for (const k of ['color', 'emissive']) if (o[k]) m[k] = [o[k].r, o[k].g, o[k].b]; if (o.emissiveIntensity != null) m.emissiveIntensity = o.emissiveIntensity; if (o.normalScale) m.normalScale = o.normalScale.toArray(); for (const k of ['map', 'normalMap', 'roughnessMap', 'metalnessMap', 'alphaMap', 'emissiveMap', 'aoMap', 'bumpMap']) if (o[k]) m[k] = tex(o[k]); m.userData = plain(o.userData, 3); if (o.defines) m.defines = o.defines; return m; }
      if (o.isObject3D) { o.updateMatrixWorld?.(); return { object: o.type, name: o.name, matrix: Array.from(o.matrixWorld.elements), position: o.position.toArray(), userData: plain(o.userData, 3), color: o.color ? [o.color.r, o.color.g, o.color.b] : undefined, intensity: o.intensity, distance: o.distance, children: o.children.length }; }
      if (o instanceof Map) return { map: [...o.entries()].slice(0, 400).map(e => plain(e, d - 1)) };
      if (o instanceof Set) return { set: [...o].slice(0, 400).map(e => plain(e, d - 1)) };
      if (d <= 0) return '…';
      if (Array.isArray(o)) return o.slice(0, 6000).map(x => plain(x, d - 1));
      const q = {}; for (const k of Object.keys(o)) { try { q[k] = plain(o[k], d - 1); } catch { } } return q;
    };
    const sections = { hall: W, second: W.second, theatre: W.theatre, marees: W.marees, nocturne: W.nocturne };
    const manifest = {};
    for (const [sn, s] of Object.entries(sections)) {
      const list = [];
      for (let i = 0; i < s.batches.length; i++) {
        const bt = s.batches[i], g = bt.geometry, e = { i }; if (!g) { e.missing = true; list.push(e); continue; }
        for (const k of Object.keys(bt)) if (!['geometry', 'drawSpans', 'drawFine'].includes(k)) e[k] = plain(bt[k], 3);
        e.attributes = {}; const parts = []; let off = 0;
        const put = (a) => { const arr = a.isInterleavedBufferAttribute ? Float32Array.from({ length: a.count * a.itemSize }, (_, q) => a.getComponent(q / a.itemSize | 0, q % a.itemSize)) : a.array; const pad = (4 - off % 4) % 4; if (pad) { parts.push(new Uint8Array(pad)); off += pad; } const o = off; parts.push(arr); off += arr.byteLength; return { type: arr.constructor.name, item: a.itemSize, count: a.count, normalized: a.normalized, offset: o, gpu: a.gpuType }; };
        for (const [n, a] of Object.entries(g.attributes)) e.attributes[n] = put(a);
        if (g.index) e.index = put(g.index);
        e.range = plain(g.drawRange); e.geoUserData = plain(g.userData, 2);
        await post(`${sn}/${String(i).padStart(3, '0')}.bin`, new Blob(parts));
        list.push(e);
      }
      manifest[sn] = list; log.push(sn + ' ' + list.length);
      const rest = {}; for (const k of Object.keys(s)) if (!['batches', 'second', 'theatre', 'marees', 'nocturne', 'gallery', 'scree', 'lighting', 'atlas', 'lamp'].includes(k)) rest[k] = plain(s[k], 5);
      await post(`${sn}/section.json`, JSON.stringify(rest));
      await post(`${sn}/batches.json`, JSON.stringify(list));
    }
    const G = W.gallery; await post('gallery/section.json', JSON.stringify(plain({ ...G, lamp: undefined }, 4)));
    // Scenes as actually drawn: every mesh with its material and uniforms (names of textures), for what is not a batch.
    const scenes = { hall: A.pipeline.set.scene, marees: A.pipeline.marees.scene, nocturne: A.pipeline.nocturne.scene, lampHall: null, lampSecond: W.second.lamp, lampTheatre: W.theatre.lamp, lampMarees: W.marees.lamp, lampNocturne: W.nocturne.lamp, lampGallery: G.lamp };
    for (const [n, s] of Object.entries(scenes)) if (s) { const o = []; s.updateMatrixWorld(true); s.traverse(m => { const e = plain(m, 2); e.parent = m.parent?.id; e.id = m.id; if (m.geometry) { e.geo = Object.fromEntries(Object.entries(m.geometry.attributes).map(([k, a]) => [k, a.count])); e.geoId = m.geometry.id; e.index = m.geometry.index?.count; e.instances = m.geometry.instanceCount ?? m.count; } if (m.material) e.mat = { t: m.material.type, name: m.material.name, side: m.material.side, tr: m.material.transparent, defines: m.material.defines, u: m.material.uniforms ? Object.keys(m.material.uniforms) : undefined, fsl: m.material.fragmentShader?.length }; o.push(e); }); await post(`scenes/${n}.json`, JSON.stringify(o)); }
    // Uniforms of every pipeline: values small enough to print.
    const uni = u => { const o = {}; for (const [k, v] of Object.entries(u || {})) o[k] = plain(v?.value, 3); return o; };
    const P = A.pipeline;
    await post('uniforms.json', JSON.stringify({ shared: uni(P.set.shared), extension: uni(P.extension.pass), theatre: uni(P.theatre.pass), marees: uni(P.marees.u), nocturne: uni(P.nocturne.u), water: uni(P.extension.water.uniforms), iris: uni(P.extension.irisWater.uniforms), tank: uni(P.theatre.tank.uniforms), wave: uni(P.marees.wave.uniforms), night: uni(P.nocturne.water.uniforms), final: uni(P.final.uniforms), settings: A.s }));
    // Procedural textures held as raw data.
    const seen = new Set(), tl = [];
    for (const u of [P.set.shared, P.extension.pass, P.theatre.pass, P.marees.u, P.nocturne.u, P.extension.water.uniforms, P.extension.irisWater.uniforms, P.theatre.tank.uniforms, P.marees.wave.uniforms, P.nocturne.water.uniforms, ...A.world.batches.map(b => b.material?.uniforms).filter(Boolean)])
      for (const [k, v] of Object.entries(u || {})) { const t = v?.value; if (t?.isTexture && !seen.has(t)) { seen.add(t); const im = t.image; const d = im?.data; const e = { uniform: k, name: t.name, w: im?.width, h: im?.height, d: im?.depth, type: t.type, format: t.format, kind: d ? d.constructor.name : im?.constructor?.name, src: im?.src, mips: t.mipmaps?.length, wrap: [t.wrapS, t.wrapT] }; tl.push(e); if (d && d.byteLength < 2e8) { e.file = `textures/${k}_${tl.length}.bin`; await post(e.file, d); } } }
    await post('textures.json', JSON.stringify(tl));
    const sc = W.scree; await post('scree/data.bin', sc.data); await post('scree/scree.json', JSON.stringify(plain({ ...sc, data: undefined }, 4)));
    await post('walker.json', JSON.stringify(plain(A.walker, 3)));
    log.push('textures ' + tl.length); return log;
  });
  console.log(r.join('\n'));
  await b.close(); process.exit(0);
})().catch(e => { console.error('FAIL', e); process.exit(1); });
