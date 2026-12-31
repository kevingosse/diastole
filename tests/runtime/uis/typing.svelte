<!-- Fields that change what is typed into them, some slower than the user types. For scenarios/typing.mjs. -->
<script lang="ts">
  let text = $state(""), upper = $state(""), short = $state(""), digits = $state(""), loud = $state("hello");
  let number = $state<number | null>(null), amount = $state<number>(), volume = $state<number>(), log = $state<string[]>([]), keys = $state(0);
  const note = (e: Event) => { const at = e.currentTarget as HTMLInputElement; log.push(`${e.type} ${at.value}`); };
  const slow = (e: Event) => { note(e); for (const end = performance.now() + 60; performance.now() < end;); };
</script>

<input bind:value={text} oninput={slow} onchange={note} onkeyup={() => keys++}>
<input value={upper} oninput={(e) => { slow(e); upper = e.currentTarget.value.toUpperCase(); }} onchange={note}>
<input bind:value={() => short, (v) => (short = v.slice(0, 5))} oninput={slow} onchange={note}>
<input bind:value={() => digits, (v) => (digits = v.replace(/\D/g, ""))} oninput={note} onchange={note}>
<input bind:value={() => loud, (v) => (loud = v.toUpperCase())} oninput={note} onchange={note}>
<input type="number" bind:value={number} oninput={note} onchange={note}>
<input type="number" min="3" max="20" step="0.5" bind:value={amount} oninput={note} onchange={note}>
<input type="range" bind:value={volume}>

<style>
  input { position: absolute; left: 10px; width: 300px; height: 30px; box-sizing: border-box; }
  input:nth-of-type(1) { top: 10px; } input:nth-of-type(2) { top: 50px; } input:nth-of-type(3) { top: 90px; } input:nth-of-type(4) { top: 130px; }
  input:nth-of-type(5) { top: 170px; } input:nth-of-type(6) { top: 210px; } input:nth-of-type(7) { top: 250px; } input:nth-of-type(8) { top: 290px; }
</style>
