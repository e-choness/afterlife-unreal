// Downloads every picture the exported batches use: from the app's packets, the rest one by one.
const fs=require('fs'),path=require('path');const R='.work/capture/export/';const BASE='https://afterlight-piscine-des-ormes.openai.chatgpt.site/r/04b7480c39211536c305';const OUT='.work/capture/pictures';
const used=new Set();for(const q of ['hall','second','theatre','marees','nocturne'])for(const b of JSON.parse(fs.readFileSync(R+q+'/batches.json'))){for(const k of [b.map,b.normalMap,b.material?.userData?.map,b.material?.userData?.normalMap])if(k)used.add(k)}
for(const b of JSON.parse(fs.readFileSync(R+'gallery/batches.json')))if(b.uniforms.surface?.name)used.add(b.uniforms.surface.name);
for(const t of JSON.parse(fs.readFileSync(R+'textures.json')))if(/^\//.test(t.name)&&!/lighting|\/light\//.test(t.name))used.add(t.name);
for(const t of ['/surface/plaster.webp','/surface/paint-n.webp','/surface/hardware-n.webp','/surface/fabric-n.webp','/surface/paper-n.webp','/surface/polyfilm-n.webp','/surface/weather.webp','/surface/weather-n.webp','/surface/traces.webp','/passage/pump.webp','/passage/relic-atelier.webp','/passage/till-guichet.webp'])used.add(t);
const save=(n,d)=>{const f=OUT+n;fs.mkdirSync(path.dirname(f),{recursive:true});fs.writeFileSync(f,d)};
(async()=>{const s=JSON.parse(fs.readFileSync('.work/web-src/surfaces.json'));let k=0;
 for(const p of s.packets){const u=`${BASE}/surfaces/tiles-${p.mask.toString(16)}-${p.hash}.bin`;const r=await fetch(u);if(!r.ok){console.log(r.status,u);continue}const d=Buffer.from(await r.arrayBuffer());let o=0;for(const [n,len] of p.entries){save(n.slice(1),d.subarray(o,o+len));o+=len;k++}if(o!==d.length)console.log('length',o,d.length)}
 const miss=[];let extra=0;for(const n of used)if(!fs.existsSync(OUT+n)){const r=await fetch(BASE+n);if(r.ok){save(n,Buffer.from(await r.arrayBuffer()));extra++}else miss.push(n)}
 console.log('packets',k,'extra',extra,'used',used.size,'missing',miss)})()
