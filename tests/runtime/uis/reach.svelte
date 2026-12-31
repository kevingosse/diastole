<!-- What the pointer and the keyboard can reach, for scenarios/reach.mjs. It has to be the same in the engine and in a web view. -->
<script lang="ts">
  let off = $state(true), away = $state(true), hidden = $state(true), used = $state(false), text = $state("text"), secret = $state("one two");
  let log = $state<string[]>([]);
  const say = (what: string) => () => { log.push(what); };
</script>

<fieldset disabled={off}>
  <legend><input type="checkbox" class="switch" bind:checked={() => !off, (on) => (off = !on)}></legend>
  <button class="inside" onclick={say("inside")} onfocus={say("inside has the focus")} onblur={say("inside lost it")}>Inside</button>
  <input class="text" bind:value={text}>
</fieldset>
<div class="stack">
  <button onclick={say("under")}>Under</button>
  <div class="over" inert={away}><button onclick={say("over")}>Over</button></div>
</div>
<button class="swap" onclick={() => (away = !away)}>Swap</button>
<input class="secret" type={hidden ? "password" : "text"} bind:value={secret}>
<button class="show" onclick={() => (hidden = !hidden)}>Show</button>
<button class="last" disabled={used} onclick={() => { used = true; log.push("last"); }} onblur={say("last lost it")}>Last</button>

<style>
  fieldset, .stack, .over, .stack button, .switch, .inside, .text, .swap, .secret, .show, .last { position: absolute; margin: 0; }
  fieldset { left: 0; top: 0; width: 400px; height: 100px; border: 0; padding: 0; }
  legend { height: 0; padding: 0; }
  .switch { left: 10px; top: 10px; width: 20px; height: 20px; }
  .inside { left: 100px; top: 10px; width: 80px; height: 30px; }
  .text { left: 200px; top: 10px; width: 150px; height: 30px; }
  .stack { left: 0; top: 100px; width: 400px; height: 50px; }
  .stack button { left: 0; top: 0; width: 200px; height: 50px; }
  .over { inset: 0; }
  .swap { left: 0; top: 160px; width: 80px; height: 30px; }
  .secret { left: 100px; top: 160px; width: 150px; height: 30px; }
  .show { left: 260px; top: 160px; width: 80px; height: 30px; }
  .last { left: 0; top: 200px; width: 80px; height: 30px; }
</style>
