// Shared: opens the web build in QA mode with the whole world resident, plus a local sink for binary data.
const puppeteer = require('puppeteer-core');
const http = require('http'), fs = require('fs'), path = require('path');
const BASE = 'https://afterlight-piscine-des-ormes.openai.chatgpt.site/';
exports.BASE = BASE;
exports.sink = (dir, port = 8099) => new Promise(ok => {
  const s = http.createServer((q, r) => {
    r.setHeader('Access-Control-Allow-Origin', '*'); r.setHeader('Access-Control-Allow-Headers', '*');
    r.setHeader('Access-Control-Allow-Private-Network', 'true');
    if (q.method !== 'POST') return r.end();
    const rel = decodeURIComponent(q.url.slice(1)).replace(/\.\./g, '_');
    const f = path.join(dir, rel); fs.mkdirSync(path.dirname(f), { recursive: true });
    const w = fs.createWriteStream(f); q.pipe(w); w.on('finish', () => r.end('ok'));
  }).listen(port, '127.0.0.1', () => ok(s));
});
exports.open = async (query = 'qa&stream=0&quality=low', size = { width: 640, height: 360 }) => {
  const b = await puppeteer.launch({ executablePath: '/usr/bin/chromium', headless: 'new', protocolTimeout: 3600000,
    args: ['--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist',
      '--disable-features=LocalNetworkAccessChecks,BlockInsecurePrivateNetworkRequests', '--js-flags=--max-old-space-size=12000'] });
  const p = await b.newPage();
  await p.setViewport(size);
  p.on('console', m => { if (!/No available adapters|GPU stall/.test(m.text())) console.log('[page]', m.text().slice(0, 500)); });
  p.on('pageerror', e => console.log('[err]', String(e).slice(0, 500)));
  // Keep vertex arrays after their GPU upload (the app frees them), for this local browser only.
  await p.setRequestInterception(true);
  p.on('request', async q => {
    if (!/assets\/index-[^/]*\.js$/.test(q.url())) return q.continue();
    const t = await (await fetch(q.url())).text();
    const u = t.replace('function e3(){this.array=null}', 'function e3(){}');
    if (u === t) console.log('[warn] release patch did not apply');
    q.respond({ status: 200, contentType: 'text/javascript', headers: { 'Access-Control-Allow-Origin': '*' }, body: u });
  });
  await p.goto(BASE + '?' + query, { waitUntil: 'domcontentloaded', timeout: 120000 });
  await p.waitForFunction(() => !!window.afterlight, { timeout: 1200000, polling: 1000 });
  return { b, p };
};
