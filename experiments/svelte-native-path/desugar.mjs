// Rewrites what Svelte's custom renderer mode refuses into plain attributes the engine would run natively.
export function desugar(src,parse,MagicString){const s=new MagicString(src);const n={};const hit=k=>n[k]=(n[k]||0)+1;const ex=e=>src.slice(e.start,e.end);
 const walk=x=>{if(!x||typeof x!=='object')return;if(Array.isArray(x))return x.forEach(walk);
  if(x.type==='TransitionDirective'){hit(x.intro&&x.outro?'transition:':x.intro?'in:':'out:');s.overwrite(x.start,x.end,`${x.intro&&x.outro?'both':x.intro?'enter':'exit'}={() => [${x.name}, ${x.expression?ex(x.expression):'{}'}]}`);return}
  if(x.type==='AnimateDirective'){hit('animate:');s.overwrite(x.start,x.end,`moves={() => [${x.name}, ${x.expression?ex(x.expression):'{}'}]}`);return}
  if(x.type==='BindDirective'&&x.name!=='this'){hit('bind:'+x.name);const e=ex(x.expression);s.overwrite(x.start,x.end,/^client|^offset|^scroll/.test(x.name)?`measure-${x.name.toLowerCase()}={(v) => { ${e} = v; }}`:`${x.name}={${e}} bound-${x.name}={(v) => { ${e} = v; }}`);return}
  if(x.type==='SvelteWindow'){hit('<svelte:window>');s.remove(x.start,x.end);return}
  if(x.type==='Component'){x.attributes.filter(a=>a.type!=='BindDirective').forEach(walk);walk(x.fragment);return}
 for(const k in x)if(k!=='parent'&&k!=='loc')walk(x[k])};
 walk(parse(src,{modern:true}).fragment);return{code:s.toString(),n}}
