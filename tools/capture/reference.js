// Reference stills of every start point plus the camera pose of each, for side-by-side checks.
const { open } = require('/cap/page.js'); const fs = require('fs');
(async () => {
  const out = '/out/reference'; fs.mkdirSync(out, { recursive: true });
  const { b, p } = await open('qa&stream=0&quality=low', { width: 1600, height: 900 });
  const starts = ['', 'filters', 'passage', 'changing', 'showers', 'basin2', 'slide', 'splash', 'gallery2', 'iris', 'lantern', 'archive', 'foyer3', 'theatre', 'regie', 'plunge', 'vigie', 'jardin', 'marees', 'ecume', 'promenade', 'cabines', 'nocturne', 'diner', 'flipper', 'minuit'];
  const poses = {};
  await p.evaluate(() => { for (const id of ['intro', 'loader', 'panel']) document.getElementById(id).hidden = true; document.getElementById('edr').hidden = true; });
  for (const s of starts) {
    const t = Date.now();
    const pose = await p.evaluate(async s => { const a = window.afterlight; await a.visit(s); a.render(14, 1 / 20); const c = a.camera, w = a.walker; return { pos: c.position.toArray(), rot: [c.rotation.x, c.rotation.y, c.rotation.z], fov: c.fov, foot: w.motion.position?.toArray?.() ?? w.motion.position, yaw: w.motion.yaw, pitch: w.motion.pitch }; }, s);
    const url = await p.evaluate(() => document.getElementById('world').toDataURL('image/jpeg', .93));
    const n = s || 'bassin'; fs.writeFileSync(`${out}/${n}.jpg`, Buffer.from(url.split(',')[1], 'base64')); poses[n] = pose;
    fs.writeFileSync(`${out}/poses.json`, JSON.stringify(poses, null, 1));
    console.log(n, Math.round((Date.now() - t) / 1000) + 's', pose.pos.map(v => v.toFixed(2)).join(' '), 'yaw', (+pose.yaw).toFixed(2));
  }
  process.exit(0);
})().catch(e => { console.error('FAIL', e); process.exit(1); });
