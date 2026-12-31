<script lang="ts">
  let log = $state<string[]>([]);
  const say = (what: string) => () => { log.push(what); };
</script>

<svelte:window onfocus={say("window focus")} onblur={say("window blur")} />
<form onfocusin={say("form focusin")} onfocusout={say("form focusout")}>
  <input class="a" onfocus={say("a focus")} onblur={say("a blur")} />
  <button type="button" onclick={say("click")}>Button</button>
</form>
<p>Text</p>

<style>
  form { display: flex; gap: 20px; padding: 20px; }
  .a { width: 200px; height: 30px; }
  button { width: 100px; height: 30px; }
</style>
