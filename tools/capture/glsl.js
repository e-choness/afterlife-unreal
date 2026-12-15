// Pulls every template literal that looks like GLSL out of the bundles, with its offset, for reading.
const fs=require('fs');const out=process.argv[2];fs.mkdirSync(out,{recursive:true});
for(const f of fs.readdirSync('assets').filter(f=>f.endsWith('.js'))){const s=fs.readFileSync('assets/'+f,'utf8');
 const re=/`((?:[^`\\]|\\.)*)`/g;let m,n=0,o='';while(m=re.exec(s)){if(m[1].length>300&&/(void main|vec[234]|uniform|float )/.test(m[1])){o+=`\n//#### ${f} @${m.index} len ${m[1].length}  <<${s.slice(Math.max(0,m.index-50),m.index).replace(/\n/g,' ')}>>\n`+m[1];n++}}
 if(n){fs.writeFileSync(out+'/'+f.split('-')[0]+'.glsl',o);console.log(f,n,o.length)}}
