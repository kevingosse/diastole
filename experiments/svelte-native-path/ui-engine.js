const P=globalThis.__paints=new Map();export const paint=draw=>node=>{P.set(node,{draw,t0:globalThis.__clock()});return()=>P.delete(node)};export const scrollIntoView=()=>{};
