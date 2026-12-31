// usage: node framelog.mjs <rune-frames.jsonl> [skipFirstSeconds]
import fs from 'fs';
const L=fs.readFileSync(process.argv[2],'utf8').trim().split('\n').map(l=>{try{return JSON.parse(l)}catch{return null}}).filter(Boolean);
const keys=Object.keys(L.at(-1)); console.log('frames',L.length,'keys',keys.join(' '));
const num=k=>L.slice(Math.floor(L.length*.3)).map(l=>l[k]).filter(v=>typeof v==='number');
const q=(a,p)=>{a=[...a].sort((x,y)=>x-y);return a[Math.min(a.length-1,Math.floor(a.length*p))]};
for(const k of keys){const a=num(k); if(a.length) console.log(k.padEnd(18),'p50',q(a,.5),'p95',q(a,.95),'max',q(a,1));}
