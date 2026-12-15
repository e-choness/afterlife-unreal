// Prints what the export holds: kinds, triangles, actors, lights.
const fs=require('fs');const R='.work/capture/export/';const J=f=>JSON.parse(fs.readFileSync(R+f));
for(const s of ['hall','second','theatre','marees','nocturne']){const L=J(s+'/batches.json');let tri=0,v=0;const kinds={},flags=new Set(),rows=new Set();
 for(const b of L){if(b.missing)continue;const buf=fs.readFileSync(R+s+'/'+String(b.i).padStart(3,'0')+'.bin');const n=b.attributes.position.count;v+=n;const t=(b.index?b.index.count:n)/3;tri+=t;
  const f=b.attributes.finish,g=b.attributes.flags;if(f){const a=new Uint8Array(buf.buffer,buf.byteOffset+f.offset,n*4),h=new Uint8Array(buf.buffer,buf.byteOffset+g.offset,n*4);for(let i=0;i<n;i++){const k=a[i*4+2];kinds[k]=(kinds[k]||0)+1;if(h[i*4])rows.add(h[i*4])}}
  else{const k=b.material?.defines?.SURFACE??('m:'+b.material?.name);kinds[k]=(kinds[k]||0)+n}}
 console.log('\n##',s,'batches',L.length,'verts',v,'tris',Math.round(tri),'rows',rows.size);console.log(' kinds',JSON.stringify(kinds));
 const b=L[0];console.log(' attrs',Object.entries(b.attributes).map(([k,a])=>k+':'+a.type+a.item+(a.normalized?'n':'')).join(' '),b.index?.type);
 if(s!='hall')console.log(' parts',[...new Set(L.map(b=>b.part))].join(','));
 console.log(' maps',[...new Set(L.map(b=>b.map||b.material?.map?.name||''))].length)}
