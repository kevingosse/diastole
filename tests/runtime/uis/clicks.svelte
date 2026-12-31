<!-- Fields of many kinds, for scenarios/clicks.mjs. Every click and every key tells what is selected then. -->
<script lang="ts">
  let log = $state<string[]>([]), places = $state<number[][]>([]);
  const areas: [string, string][] = [
    ["plain", "first line\nsecond line"],
    ["plain", "a\n\n\nlast one, then an empty line\n"],
    ["plain", "This text is far too long for one line, so it has to be broken into several of them."],
    ["center", "in the middle\n\nof  it"],
    ["loose", "lines far\napart, 🙂 emoji and more\nend"],
    ["inside", "one two\nthree"],
    ["right", "to the right\nof it all"],
    ["scrolled", "1\n2 two\n3 three\n4 four four\n5 five\n6 six\n7 seven\n8"],
  ];
  const lines: [string, string][] = [
    ["plain", "one two  three, four-five (six) 7.8 it's"],
    ["center", "in the middle"],
    ["right", "to the right"],
    ["inside", "a🙂b 👩‍👩‍👧 c é ñ"],
    ["tall", "somewhat larger"],
    ["plain", ""],
    ["scrolled", "this one is so long that its end can only be seen after a while, because it scrolls"],
  ];
  const fields: (HTMLInputElement | HTMLTextAreaElement)[] = [];
  let secret: HTMLInputElement;

  // A drag that ends outside of a field is a click on what's around it.
  let f: HTMLInputElement;
  const note = () => {
    log.push(`${f.selectionStart}-${f.selectionEnd}, scrolled ${f.scrollLeft},${f.scrollTop}`);
  };
  $effect(() => {
    places = [...fields, secret].map((f) => { const r = f.getBoundingClientRect(); return [r.x, r.y, r.width, r.height]; });
  });
</script>

<div onclick={note} onkeyup={note} onpointerdown={(e) => (f = e.target as HTMLInputElement)}>
  {#each areas as [kind, text], i (i)}<textarea bind:this={fields[i]} class={kind} rows="4" value={text}></textarea>{/each}
  {#each lines as [kind, text], i (i)}<input bind:this={fields[areas.length + i]} class={kind} value={text}>{/each}
  <input bind:this={secret} type="password" value="two words">
</div>

<style>
  div { display: grid; grid-template-columns: repeat(4, 260px); gap: 14px; padding: 12px; align-items: start; }
  textarea, input { font: 15px "Segoe UI"; }
  .center { text-align: center; }
  .right { text-align: right; }
  .loose { line-height: 2; }
  .inside { padding: 9px 25px 4px 14px; border: 3px solid teal; }
  .tall { font-size: 26px; height: 60px; }
</style>
