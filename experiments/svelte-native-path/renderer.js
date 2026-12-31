import {createRenderer} from 'svelte/renderer';
const st=globalThis.__stats={nodes:0,writes:0,listeners:0,reads:0};
const mk=(t,name,data)=>{st.nodes++;return{t,name,data,a:null,l:null,p:null,f:null,z:null,n:null,b:null}};
const out=x=>{const p=x.p;if(!p)return;if(x.b)x.b.n=x.n;else p.f=x.n;if(x.n)x.n.b=x.b;else p.z=x.b;x.p=x.n=x.b=null};
const ins=(p,x,ref)=>{if(x.t==='fragment'){let c=x.f;while(c){const n=c.n;ins(p,c,ref);c=n}return}out(x);x.p=p;st.writes++;if(ref){x.n=ref;x.b=ref.b;if(ref.b)ref.b.n=x;else p.f=x;ref.b=x}else{x.b=p.z;if(p.z)p.z.n=x;else p.f=x;p.z=x}};
export const root=globalThis.__root=mk('element','root',null);
export default createRenderer({createFragment:()=>mk('fragment','',null),createElement:n=>mk('element',n,null),createText:d=>mk('text','',d),createComment:d=>mk('comment','',d),getNodeType:n=>n.t,getText:n=>n.data,getAttribute:(e,k)=>e.a?.get(k)??null,setAttribute(e,k,v){(e.a??=new Map()).set(k,v);st.writes++},removeAttribute(e,k){e.a?.delete(k);st.writes++},hasAttribute:(e,k)=>!!e.a?.has(k),setText(n,s){n.data=s;st.writes++},getFirstChild:n=>n.f,getLastChild:n=>n.z,getNextSibling:n=>n.n,insert:ins,remove(n){out(n);st.writes++},getParent:n=>n.p,addEventListener(e,t,h){(e.l??=new Map()).set(t,h);st.listeners++},removeEventListener(e,t){e.l?.delete(t)}});
