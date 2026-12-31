<!-- Where the caret is in text fields and what a script can do with it, for scenarios/carets.mjs. The buttons are at fixed places. -->
<script lang="ts">
  import { tick } from "svelte";
  let line: HTMLInputElement, area: HTMLTextAreaElement, given: HTMLTextAreaElement, amount: HTMLInputElement;
  let one = $state("one two three"), two = $state("first line\nsecond line"), three = $state(""), log = $state<string[]>([]);

  const places = () => [line, area, given, amount].map((f) => (f.selectionStart === null ? "none" : `${f.selectionStart}-${f.selectionEnd}`)).join(", ");
  const note = (what: string) => log.push(`${what}: ${places()}`);
  const emoji = "🙂";
  /** What every chat has: a button that writes something where the caret was. */
  async function insert() {
    note("insert");
    const { selectionStart: from, selectionEnd: to } = area;
    two = two.slice(0, from!) + emoji + two.slice(to!);
    await tick();
    area.focus();
    area.setSelectionRange(from! + emoji.length, from! + emoji.length);
    note("inserted");
  }
  const actions: [string, () => void][] = [
    ["insert", insert],
    ["line.focus", () => { line.focus(); note("line.focus"); }],
    ["line.select", () => { line.select(); note("line.select"); }],
    ["area.range", () => { area.setSelectionRange(2, 5); note("area.range"); }],
    ["area.focus", () => { area.focus(); note("area.focus"); }],
    ["value", async () => { one = "something else"; await tick(); note("value"); }],
    ["too far", () => { area.setSelectionRange(4, 900); note("too far"); }],
  ];
</script>

<div onkeyup={(e) => note(e.key)} onfocusout={() => note("blur")}>
  <input bind:this={line} bind:value={one}>
  <textarea bind:this={area} bind:value={two} rows="3"></textarea>
  <textarea bind:this={given} oninput={(e) => (three = e.currentTarget.value)}>between the tags</textarea>
  <input type="number" bind:this={amount} value="12">
</div>
{#each actions as [name, act], i (name)}<button style:top="{200 + 40 * i}px" onclick={act}>{name}</button>{/each}

<style>
  input, textarea { display: block; width: 300px; margin: 6px; }
  button { position: absolute; left: 10px; width: 120px; height: 30px; }
</style>
