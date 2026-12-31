const P=globalThis.print||console.log,now=__real,S=__stats;const q=(a,p)=>a.sort((x,y)=>x-y)[Math.min(a.length-1,Math.floor(a.length*p))];const us=x=>(x*1000).toFixed(0)+' us';
class G2{constructor(){this.buf=new Float32Array(8192);this.n=0;this.calls=0}op(a,b,c,d){const n=this.n;const B=this.buf;B[n]=a;B[n+1]=b;B[n+2]=c;B[n+3]=d;this.n=n+4&8191;this.calls++}measureText(s){return{width:s.length*8}}createLinearGradient(){return{addColorStop(){}}}createRadialGradient(){return{addColorStop(){}}}setLineDash(){}}
for(const k of ['clearRect','beginPath','moveTo','lineTo','arc','ellipse','rect','roundRect','bezierCurveTo','quadraticCurveTo','closePath','stroke','fill','fillRect','strokeRect','save','restore','translate','rotate','scale','fillText','strokeText','clip','setTransform','arcTo'])G2.prototype[k]=function(a,b,c,d){this.op(a,b,c,d)};
const g=new G2();const settle=async()=>{for(let i=0;i<8;i++)await null};
const step=async()=>{const a=now();__frame(1000/60);__flush();await null;const b=now();for(const[,p]of __paints)p.draw(g,(__clock()-p.t0)/1000,372,328);return[b-a,now()-b]};
const text=n=>n.t==='text'?n.data??'':(()=>{let s='';for(let c=n.f;c;c=c.n)s+=text(c);return s})();
const all=(n,f,o=[])=>{for(let c=n.f;c;c=c.n){if(f(c))o.push(c);all(c,f,o)}return o};
(async()=>{let a=now();__go();__flush();P('mount '+(now()-a).toFixed(1)+' ms, '+S.nodes+' nodes, '+S.writes+' writes');await settle();
 for(let i=0;i<40;i++)await step(),await settle();
 const L=[],D=[];const w0=S.writes,c0=g.calls;for(let i=0;i<300;i++){const[l,d]=await step();L.push(l);D.push(d)}
 P('steady frame: logic median '+us(q(L,.5))+' p95 '+us(q(L,.95))+' | paint() median '+us(q(D,.5))+' p95 '+us(q(D,.95))+' | '+((S.writes-w0)/300).toFixed(1)+' writes, '+Math.round((g.calls-c0)/300)+' canvas calls per frame');
 for(const t of ['Songs','Liked','Albums','Songs','Voltage','Albums']){const b=all(__root,c=>c.name==='button'&&c.l?.has('click')).find(b=>text(b).trim().startsWith(t));if(!b){P('no '+t);continue}const n0=S.nodes,w=S.writes;const x=now();b.l.get('click').call(b,{type:'click',target:b,currentTarget:b,preventDefault(){},stopPropagation(){},clientX:5,clientY:5,button:0,detail:1});__flush();const m=now()-x;await settle();const[l]=await step();P('click '+t.padEnd(8)+m.toFixed(2)+' ms, next frame '+l.toFixed(2)+' ms, +'+(S.nodes-n0)+' nodes, '+(S.writes-w)+' writes');for(let i=0;i<60;i++){await step();await settle()}}
 const row=all(__root,c=>c.l?.has('click')||c.l?.has('dblclick')).length;P('interactive nodes '+row);
})().catch(e=>{P('ERR '+e.message);P(String(e.stack).slice(0,600))});
