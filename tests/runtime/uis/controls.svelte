<!-- Borders and native controls, without any text, for scenarios/scales.mjs. Everything stands on multiples of 4 px, which are
     whole pixels at 125 %, 150 % and 175 %, too. -->
<script lang="ts">
  const lines = ["solid", "dashed", "dotted", "double"], widths = [1, 2, 3, 5], ways = ["skewX(40deg)", "scale(2, 1.2)", "rotate(24deg)"];
</script>

<main>
  <div><input type="checkbox"><input type="checkbox" checked><input type="checkbox" indeterminate={true}><input type="checkbox" disabled checked></div>
  <div><input type="radio"><input type="radio" checked><input type="radio" disabled></div>
  <div><select><option></option></select></div>
  <div><select style="border: 3px solid #a26"><option></option></select></div>
  <div><input type="range" value="60"></div>
  <div><input type="range" value="0" disabled></div>
  <div><input></div>
  <div><button aria-label="nothing"></button></div>
  <div><textarea></textarea></div>
  {#each lines as line}{#each widths as width}<div><i style="border: {width}px {line} #246"></i><i style="border: {width}px {line} #a42; border-radius: 12px"></i></div>{/each}{/each}
  {#each widths as width}<div><i style="outline: {width}px solid #283; outline-offset: 2px"></i><i style="border-left: {width}px solid #283; border-top: 3px solid #c80"></i></div>{/each}
  {#each lines as line}{#each ways as way}<div><i class="moved" style="border: 3px {line} #246; transform: {way}"></i></div>{/each}{/each}
  {#each ["light", "dark"] as scheme}{#each ["#000", "#48c"] as ground}
    <div class="off" style="color-scheme: {scheme}; background: {ground}">
      <input type="checkbox" disabled><input type="checkbox" disabled checked><input type="radio" disabled><input type="radio" disabled checked>
      <input disabled><button disabled aria-label="nothing"></button><select disabled><option></option></select><input type="range" value="50" disabled>
    </div>
  {/each}{/each}
  <div><input type="checkbox" checked style="left: 50px; top: 16px; scale: 2.5"></div>
  <div><input type="checkbox" indeterminate={true} style="left: 50px; top: 16px; rotate: 30deg; scale: 2"></div>
  <div><input type="radio" checked style="left: 50px; top: 16px; scale: 2.5"></div>
  <div><select style="left: 32px; top: 12px; width: 56px; height: 24px; border: 2px solid #a26; scale: 1.5"><option></option></select></div>
</main>

<style>
  :global(body) { background: #dde4ea; overflow: hidden; }
  main { display: grid; grid-template-columns: repeat(6, 120px); grid-auto-rows: 48px; }
  div { position: relative; }
  div > :global(*) { position: absolute; margin: 0; left: 8px; top: 8px; width: 96px; height: 28px; box-sizing: border-box; }
  input[type="checkbox"], input[type="radio"] { width: 13px; height: 13px; }
  i { width: 40px; }
  div > .moved { left: 40px; top: 12px; height: 24px; }
  .off { display: flex; flex-wrap: wrap; align-content: start; }
  .off > :global(*) { position: static; margin: 4px; width: 16px; height: 16px; flex: none; }
  div > :global(* + *) { left: 56px; }
  input[type="checkbox"] + input, input[type="radio"] + input { left: 32px; }
  input[type="checkbox"] + input + input, input[type="radio"] + input + input { left: 56px; }
  input[type="checkbox"] + input + input + input { left: 80px; }
</style>
