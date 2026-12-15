// Copies a finished MetaHuman and everything it refers to from another project into this one.
//   node tools/metahuman.js D:/Projects/meta-human-explorer/Content /Game/MetaHumans/Builds/MH_Vivian/BP_MH_Vivian
// Unreal's packages name what they use in plain text, so following the names finds all of it.
const fs = require('fs'), path = require('path');
const [, , SRC, ...roots] = process.argv, OUT = path.join(__dirname, '../Content');
const seen = new Set(), queue = [...roots]; let bytes = 0;
while (queue.length) {
  const name = queue.pop(); if (seen.has(name)) continue; seen.add(name);
  const rel = name.replace(/^\/Game\//, '') + '.uasset', from = path.join(SRC, rel);
  if (!fs.existsSync(from)) { if (!/\/Script\//.test(name)) console.log('not there:', name); continue; }
  const data = fs.readFileSync(from);
  for (const m of data.toString('latin1').matchAll(/\/Game\/[A-Za-z0-9_\-\/]+/g)) if (!seen.has(m[0])) queue.push(m[0]);
  for (const ext of ['.uasset', '.ubulk', '.uexp', '.uptnl']) {
    const f = from.replace(/\.uasset$/, ext); if (!fs.existsSync(f)) continue;
    const to = path.join(OUT, rel.replace(/\.uasset$/, ext)); fs.mkdirSync(path.dirname(to), { recursive: true }); fs.copyFileSync(f, to); bytes += fs.statSync(f).size;
  }
}
console.log(seen.size, 'names,', (bytes / 1e6).toFixed(0), 'MB');
