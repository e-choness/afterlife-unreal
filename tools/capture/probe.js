// Opens the web build in QA mode (whole world resident) and reports its structure.
const puppeteer = require('puppeteer-core');
const fs = require('fs');
const URL = 'https://afterlight-piscine-des-ormes.openai.chatgpt.site/?qa&stream=0&quality=low';
(async () => {
  const b = await puppeteer.launch({ executablePath: '/usr/bin/chromium', headless: 'new', protocolTimeout: 1800000,
    args: ['--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--js-flags=--max-old-space-size=12000'] });
  const p = await b.newPage();
  await p.setViewport({ width: 640, height: 360 });
  p.on('console', m => console.log('[page]', m.type(), m.text().slice(0, 400)));
  p.on('pageerror', e => console.log('[err]', String(e).slice(0, 400)));
  const t = Date.now();
  await p.goto(URL, { waitUntil: 'domcontentloaded', timeout: 120000 });
  for (let i = 0; i < 160; i++) {
    const s = await p.evaluate(() => ({ ok: !!window.afterlight, t: document.getElementById('loading')?.textContent, w: document.getElementById('progress')?.style.width }));
    if (i % 4 === 0) console.log(Math.round((Date.now() - t) / 1000) + 's', JSON.stringify(s));
    if (s.ok) break;
    await new Promise(r => setTimeout(r, 5000));
  }
  const out = await p.evaluate(() => {
    const seen = new WeakSet();
    const sum = (o, d, k) => {
      if (o === null || typeof o !== 'object') return typeof o === 'function' ? 'fn' : (typeof o === 'string' ? o.slice(0, 80) : o);
      if (ArrayBuffer.isView(o)) return o.constructor.name + '(' + o.length + ')';
      if (seen.has(o)) return '<seen ' + (o.type || o.constructor?.name) + '>';
      seen.add(o);
      if (o.isObject3D) return `Object3D:${o.type}:${o.name} children=${o.children.length} geo=${o.geometry ? Object.entries(o.geometry.attributes).map(([n, a]) => n + a.itemSize + 'x' + a.count).join(',') : ''} inst=${o.count ?? ''} mat=${o.material?.type}/${o.material?.name}`;
      if (o.isMaterial) return 'Material:' + o.type + ':' + o.name;
      if (o.isTexture) return `Texture:${o.name} ${o.image?.width}x${o.image?.height} ${o.image?.src?.slice(-60) || ''}`;
      if (o.isBufferGeometry) return 'Geometry ' + Object.entries(o.attributes).map(([n, a]) => n + a.itemSize + 'x' + a.count).join(',');
      if (d <= 0) return Array.isArray(o) ? `Array(${o.length})` : '{' + Object.keys(o).slice(0, 30).join(',') + '}';
      if (Array.isArray(o)) return { len: o.length, first: o.slice(0, 3).map(x => sum(x, d - 1)) };
      const r = {}; for (const key of Object.keys(o).slice(0, 80)) r[key] = sum(o[key], d - 1); return r;
    };
    const a = window.afterlight;
    return { world: sum(a.world, 4), pipeline: sum(a.pipeline, 2), walker: sum(a.walker, 2) };
  });
  fs.writeFileSync('/out/probe.json', JSON.stringify(out, null, 1));
  await p.evaluate(() => { window.afterlight.render(3); });
  await p.screenshot({ path: '/out/probe.png' });
  console.log('done', Math.round((Date.now() - t) / 1000) + 's');
  await b.close();
})().catch(e => { console.error('FAIL', e); process.exit(1); });
