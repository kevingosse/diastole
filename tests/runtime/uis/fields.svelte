<!-- Every kind of field, for scenarios/fields.mjs. The same keys must have the same effect in the engine and in a web view. -->
<script lang="ts">
  const fruits = [{ id: 1, name: "Apple" }, { id: 2, name: "Banana" }, { id: 3, name: "Cherry" }];
  let log = $state<string[]>([]);
  let text = $state("start"), city = $state("b"), fruit = $state(fruits[1]), size = $state<number | null>(null), none = $state<string>();
  let some = $state(true), all = $state(false), yes = $state(false), side = $state("left"), volume = $state(30), lines = $state("one");
  let more = $state(false), late = $state("z"), given = $state("");
  const note = (what: string) => (e: Event) => { const at = e.currentTarget as HTMLSelectElement; log.push(`${what} ${e.type} ${at.value} ${at.selectedIndex}`); };
</script>

<input bind:value={text}>
<select bind:value={city} oninput={note("city")} onchange={note("city")}>
  <option value="a">Amsterdam</option>
  <option value="b">Berlin</option>
  <option value="c" disabled>Copenhagen</option>
  <option value="d">Dresden</option>
  <option value="e">Essen</option>
  <option value="f">Dortmund</option>
</select>
<select bind:value={fruit}>
  {#each fruits as f (f.id)}<option value={f}>{f.name}</option>{/each}
</select>
<select bind:value={size}>
  <option value={null}>any size</option>
  <optgroup label="Small"><option value={1}>one</option><option value={2}>two</option></optgroup>
  <optgroup label="Large" disabled><option value={3}>three</option></optgroup>
  <optgroup label="Huge"><option value={4}>four</option></optgroup>
</select>
<select bind:value={none}><option>plain text</option><option>another</option></select>
<select value="y" onchange={note("fixed")}><option value="x">x</option><option value="y">y</option><option value="z">z</option></select>
<select bind:value={late}><option value="y">y</option>{#if more}<option value="z">z</option>{/if}</select>
<select disabled><option>nobody gets here</option></select>
<input type="checkbox" bind:checked={all} bind:indeterminate={some}>
<input type="checkbox" bind:checked={yes} onchange={() => (more = yes)}>
<input type="radio" name="side" value="left" bind:group={side}><input type="radio" name="side" value="right" bind:group={side}>
<input type="range" min="0" max="100" step="10" bind:value={volume}>
<textarea bind:value={lines}></textarea>
<textarea oninput={(e) => (given = e.currentTarget.value)}>
Written between the tags,
&amp; in two lines</textarea>
